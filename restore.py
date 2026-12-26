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
    if digest != 'ac0818a67cc689c3b0406d182ed0b6a46bde65de722066e003ae1c7b183b231e':
        sys.exit('Unexpected ZX runtime archive digest')
    with tarfile.open(archive) as source:
        source.extractall(tmp, filter='data')
    (Path(tmp) / 'zx-runtime').rename(target)
