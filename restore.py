"""Fetch the locked runtime dependency. The runtime restores its own modules."""
import hashlib
from pathlib import Path
import subprocess
import sys
import tarfile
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
    archive = Path(tmp) / 'runtime.tar.gz'
    url = f'https://git.waozi.xyz/ziran/zx-runtime/archive/{revision}.tar.gz'
    subprocess.run(['curl', '-fsSL', '--retry', '2', '-o', archive, url], check=True)
    with archive.open('rb') as stream:
        digest = hashlib.file_digest(stream, 'sha256').hexdigest()
    if digest != '6f8e4a374c9ad3c9382855b0798ae1924b520047461c8d2ca06b172ad361d57f':
        sys.exit('Unexpected ZX runtime archive digest')
    with tarfile.open(archive) as source:
        source.extractall(tmp, filter='data')
    (Path(tmp) / 'zx-runtime').rename(target)
