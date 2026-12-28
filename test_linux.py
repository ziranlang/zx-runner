"""Run only on a private X display with a disposable HOME."""
from pathlib import Path
import os
import subprocess
import sys
import time
import tempfile
from Xlib import Xatom, display

root = Path(__file__).resolve().parent
home = Path.home()
assert os.environ.get('ZX_TEST_HOME') == str(home)


def check_window(command, identity, env, color=None):
    screen = display.Display()
    child = subprocess.Popen(command, env=env)
    try:
        for _ in range(150):
            assert child.poll() is None
            for window in screen.screen().root.query_tree().children:
                if window.get_attributes().map_state != 2 or window.get_wm_class() != (identity,) * 2:
                    continue
                app_id = window.get_full_property(screen.intern_atom('_GTK_APPLICATION_ID'), screen.intern_atom('UTF8_STRING'))
                assert app_id and app_id.value == identity.encode()
                data = window.get_full_property(screen.intern_atom('_NET_WM_ICON'), Xatom.CARDINAL).value
                for size in [16, 32, 48, 64, 128]:
                    assert tuple(data[:2]) == (size, size) and any(data[2:2+size*size])
                    if color is not None:
                        assert data[2 + (size // 2) * (size + 1)] == color
                    data = data[2+size*size:]
                assert not data
                print(command[0], 'passed window identity and all icon sizes')
                return
            time.sleep(.1)
        raise TimeoutError('No ZX window')
    finally:
        child.terminate()
        child.wait(timeout=5)
        screen.close()


if sys.argv[1:2] == ['--native']:
    from PIL import Image
    binary = Path(sys.argv[2]).resolve()
    env = {key: value for key, value in os.environ.items() if key not in
           ('ZIRAN_DESKTOP_ID', 'ZIRAN_DESKTOP_ICON', 'ZIRAN_INSTALLED_APP')}
    check_window([binary], binary.name, env)
    artwork = home / 'test icon.png'
    Image.new('RGBA', (32, 32), (255, 0, 0, 128)).save(artwork)
    check_window([binary], 'org.ziran.Test', dict(env, ZIRAN_DESKTOP_ID='org.ziran.Test',
                 ZIRAN_DESKTOP_ICON=str(artwork)), 0x80ff0000)
    sys.exit(0)

built = sys.argv[1:2] == ['--built']
hello, view = map(Path, sys.argv[2:] if built else sys.argv[1:])
if built:
    program = root / 'build/ziran-run'
    os.environ['ZIRAN_DESKTOP_ID'] = 'org.ziran_lang.zx'
else:
    from gi.repository import Gio, GLib
    from PIL import Image
    install = [sys.executable, root / 'install.py']
    subprocess.run(install, check=True)
    program = home / '.local/bin/zx'
    entry = home / '.local/share/applications/org.ziran_lang.zx.desktop'
    action = '[Desktop Action Custom]\nName=Custom\nIcon=other\nExec=other\n'
    original = entry.read_text()
    entry.write_text(original.replace('Icon=org.ziran_lang.zx\n', 'Name[fr]=Lecteur ZX\nActions=Custom;\n') + action)
    subprocess.run(install, check=True)
    repaired = entry.read_text()
    assert repaired.endswith(action) and 'Name[fr]=Lecteur ZX\n' in repaired
    binary = program.with_name('zx-runner')
    # A direct launch must not need external path utilities or an SDK.
    assert binary.samefile(binary.resolve().with_name('ziran-run'))
    for direct in ([program, hello], [program, 'run', hello], [binary, hello]):
        assert subprocess.check_output(direct, env=dict(os.environ, PATH='')).strip() == b'Hello World'
    print('PASS native launcher and zx run without PATH utilities')
    legacy = home / '.local/share/ziran/bootstrap/build/bin/zx'
    sdk = home / 'SDK directory/ziran'
    for old, command in [(legacy, f'{legacy} %f'),
                         (sdk, f'env ZIRAN_DESKTOP_ID={entry.stem} "{sdk}" run %f')]:
        previous = repaired.replace(f'Exec="{binary}" %f', f'Exec={command}', 1)
        entry.write_text(previous.replace(f'TryExec={binary}', f'TryExec={old}', 1))
        subprocess.run(install, check=True)
        assert entry.read_text() == repaired
    custom = repaired.replace('Exec="', 'Exec=other "', 1)
    entry.write_text(custom)
    assert subprocess.run(install, capture_output=True).returncode != 0
    assert entry.read_text() == custom
    entry.write_text(repaired)
    subprocess.run(['desktop-file-validate', entry], check=True)
    assert subprocess.check_output(['xdg-mime', 'query', 'default', 'application/x-ziran-bundle'], text=True).strip() == entry.name
    # Resolve and open the actual association, including a path with spaces.
    sample = home / 'Hello World.zx'
    sample.write_bytes(hello.read_bytes())
    file = Gio.File.new_for_path(str(sample))
    app = file.query_default_handler(None)
    assert app.get_id() == entry.name and app.get_startup_wm_class() == entry.stem
    assert app.get_string('Icon') == entry.stem
    for group, icon in [('apps', entry.stem), ('mimetypes', 'application-x-ziran-bundle')]:
        for size in (16, 22, 24, 32, 48, 64, 128, 256, 512):
            with Image.open(home / f'.local/share/icons/hicolor/{size}x{size}/{group}/{icon}.png') as image:
                assert image.size == (size, size) and image.getbbox()
    with tempfile.TemporaryFile() as output:
        children = []
        assert app.launch_uris_as_manager_with_fds([file.get_uri()], None,
            GLib.SpawnFlags.DO_NOT_REAP_CHILD, None, None,
            lambda _app, pid, _data: children.append(pid), None, -1, output.fileno(), -1)
        pid, = children
        assert os.waitpid(pid, 0) == (pid, 0)
        output.seek(0)
        assert output.read().strip() == b'Hello World'
    print('PASS desktop upgrade, app and MIME icons, GIO association and execution')
for flags in ([[]] if built else [[], ['run']]):
    assert subprocess.check_output([program, *flags, hello], text=True).strip() == 'Hello World'
subprocess.run([sys.executable, root / 'tests/console.py', program], check=True)
check_window([program, view], 'org.ziran_lang.zx', os.environ)
