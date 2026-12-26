"""Run only on a private X display with a disposable HOME."""
from pathlib import Path
import os
import subprocess
import sys
import time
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
    for _ in range(2):
        subprocess.run([sys.executable, root / 'install.py'], check=True)
    program = home / '.local/bin/zx'
    entry = home / '.local/share/applications/org.ziran_lang.zx.desktop'
    subprocess.run(['desktop-file-validate', entry], check=True)
    assert subprocess.check_output(['xdg-mime', 'query', 'default', 'application/x-ziran-bundle'], text=True).strip() == entry.name
for flags in ([[]] if built else [[], ['run']]):
    assert subprocess.check_output([program, *flags, hello], text=True).strip() == 'Hello World'
bad = home / 'truncated.zx'
bad.write_bytes(hello.read_bytes()[:10])
assert subprocess.run([program, bad], stderr=subprocess.PIPE).returncode != 0
check_window([program, view], 'org.ziran_lang.zx', os.environ)
