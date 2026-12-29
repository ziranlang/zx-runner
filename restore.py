"""Fetch the locked runtime dependency. The runtime restores its own modules."""
from pathlib import Path
import subprocess
import sys
import tempfile

revision, destination = sys.argv[1:]
target = Path(destination)
if target.exists():
    if not (target / 'portable.mk').is_file():
        sys.exit(f'Invalid runtime directory: {target}')
    sys.exit(0)
if target != Path('.deps') / ('zx-runtime-' + revision):
    sys.exit('RUNTIME must point to an existing runtime source directory')
target.parent.mkdir(exist_ok=True)
with tempfile.TemporaryDirectory(dir=target.parent) as tmp:
    # The commit ID covers every file, so the fetched source needs no digest of its own.
    source = Path(tmp) / 'zx-runtime'
    subprocess.run(['git', 'init', '-q', source], check=True)
    subprocess.run(['git', '-C', source, 'fetch', '-q', '--depth', '1',
                    'https://git.waozi.xyz/ziran/zx-runtime.git', revision], check=True)
    subprocess.run(['git', '-C', source, 'checkout', '-q', '--detach', revision], check=True)
    source.rename(target)
