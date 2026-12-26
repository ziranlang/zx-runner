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
for _ in range(2):
    subprocess.run([sys.executable, root / 'install.py'], check=True)
program = home / '.local/bin/zx'
hello, view = map(Path, sys.argv[1:])
for flags in [[], ['run']]:
    assert subprocess.check_output([program, *flags, hello], text=True).strip() == 'Hello World'
bad = home / 'truncated.zx'
bad.write_bytes(hello.read_bytes()[:10])
assert subprocess.run([program, bad], stderr=subprocess.PIPE).returncode != 0
entry = home / '.local/share/applications/org.ziran_lang.zx.desktop'
subprocess.run(['desktop-file-validate', entry], check=True)
assert subprocess.check_output(['xdg-mime', 'query', 'default', 'application/x-ziran-bundle'], text=True).strip() == entry.name
screen = display.Display()
child = subprocess.Popen([program, view])
try:
    for _ in range(150):
        assert child.poll() is None
        for window in screen.screen().root.query_tree().children:
            if window.get_attributes().map_state != 2 or window.get_wm_class() != ('org.ziran_lang.zx',) * 2:
                continue
            data = window.get_full_property(screen.intern_atom('_NET_WM_ICON'), Xatom.CARDINAL).value
            for size in [16, 32, 48, 64, 128]:
                assert tuple(data[:2]) == (size, size) and any(data[2:2+size*size])
                data = data[2+size*size:]
            assert not data
            print('Console, malformed image, MIME handler, UI class and icon sizes passed')
            sys.exit(0)
        time.sleep(.1)
    raise TimeoutError('No ZX window')
finally:
    child.terminate()
    child.wait(timeout=5)
