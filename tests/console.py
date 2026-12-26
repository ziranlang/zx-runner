"""Run the SDK-built examples/hello-world/main.ts and reject damaged images."""
from pathlib import Path
import subprocess
import sys
import tempfile

host = Path(sys.argv[1]).resolve()
image = Path(__file__).with_name('hello.zx').read_bytes()
with tempfile.TemporaryDirectory() as tmp:
    program = Path(tmp) / 'Hello World.zx'
    for data in (image, b'', image[:12], b'Not a ZX program', image):
        program.write_bytes(data)
        result = subprocess.run([host, program], capture_output=True, timeout=10)
        if data == image:
            assert result.returncode == 0 and result.stdout.strip() == b'Hello World', result
        else:
            assert result.returncode == 1 and result.stderr.strip(), result
print('PASS console execution, spaces in paths and malformed image rejection')
