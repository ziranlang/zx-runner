"""Exercise repeat installation and the registered command on a disposable CI user."""
import os
from pathlib import Path
import struct
import subprocess
import sys
import winreg

if os.getenv('GITHUB_ACTIONS') != 'true':
    sys.exit('Run on an isolated GitHub Windows worker only')


def registered(key):
    return winreg.QueryValue(winreg.HKEY_CURRENT_USER, 'Software\\Classes\\' + key)


for _ in range(2):
    executable = subprocess.check_output([sys.executable, 'install.py'], text=True).strip()
identity = registered('.zx')
assert identity == 'org.ziran_lang.zx'
command = registered(identity + r'\shell\open\command')
assert Path(executable).name == 'ziran-runw.exe'
assert command == f'"{executable}" "%1"', command
# A console build renamed to runw would pass the output checks but still
# open a second window. Only the PE subsystem should differ between hosts.
console = Path(executable).with_name('ziran-run.exe')
image = bytearray(console.read_bytes())
header, = struct.unpack_from('<I', image, 60)
assert image[header:header + 4] == b'PE\0\0'
subsystem = header + 24 + 68
assert struct.unpack_from('<H', image, subsystem) == (3,)
struct.pack_into('<H', image, subsystem, 2)
assert Path(executable).read_bytes() == image
assert Path(registered(identity + r'\DefaultIcon')).is_file()
program = Path(os.environ['RUNNER_TEMP']) / 'Hello World.zx'
program.write_bytes(Path('tests/hello.zx').read_bytes())
result = subprocess.run(command.replace('%1', str(program)), check=True,
                        capture_output=True, timeout=20)
assert result.stdout.strip() == b'Hello World', result
print('PASS Windows install, icon, windowless association and execution')
subprocess.run([sys.executable, 'tests/console.py', executable], check=True)
subprocess.run([sys.executable, 'tests/console.py', console], check=True)
