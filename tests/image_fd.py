"""An inherited image owns all arguments, including runner option names."""
import os
from pathlib import Path
import subprocess
import sys

runner = Path(sys.argv[1]).resolve()
with Path(__file__).with_name('hello.zx').open('rb') as image:
    fd = image.fileno()
    env = dict(os.environ, ZIRAN_RUN_IMAGE_FD=str(fd))
    for option in ['--help', '--exports', '--call', '--config', '--embed-parent']:
        result = subprocess.run(['/guest/hello.zx', option, 'two words'], executable=runner,
                                pass_fds=(fd,), env=env, capture_output=True, timeout=10)
        assert result.returncode == 0 and result.stdout.strip() == b'Hello World', result
    for invalid in [{'ZIRAN_RUN_CONFIG_FD': str(fd)}, {'ZIRAN_RUN_CONFIG': 'app.json'},
                    *({'ZIRAN_RUN_IMAGE_FD': value} for value in ['', '2', '+3', '3x', '999999999999'])]:
        result = subprocess.run([runner, '--help'], env={**env, **invalid}, pass_fds=(fd,),
                                capture_output=True, timeout=10)
        assert result.returncode == 1 and b'invalid ZX image descriptor' in result.stderr, result
print('PASS inherited ZX image, literal app options and invalid descriptor rejection')
