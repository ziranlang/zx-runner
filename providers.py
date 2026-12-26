"""Mount only the shared sources required by the Linux provider recipes."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

from provider_inputs import MOUNTS

runner = Path(__file__).resolve().parent
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('runtime', type=Path)
parser.add_argument('destination', type=Path)
parser.add_argument('--sdk', type=Path, help='link the existing development sources in place')
args = parser.parse_args()
runtime = args.runtime.resolve()
destination = args.destination.resolve()
lock = json.loads((runner / 'providers.json').read_text())
if not args.sdk and runtime.name != 'zx-runtime-' + lock['runtime']:
    sys.exit('Regenerate providers.json for this runtime revision')
if destination.parent != runner / '.deps' or not destination.name.startswith('linux-'):
    sys.exit('Use the Linux dependency directory under .deps')
if destination.exists():
    sys.exit(0)
destination.parent.mkdir(exist_ok=True)
with tempfile.TemporaryDirectory(dir=destination.parent) as tmp:
    root = Path(tmp) / 'sources'
    root.mkdir()
    modules = root / 'modules'
    if args.sdk:
        for name, pin in lock['modules'].items():
            mount = MOUNTS.get(name, 'modules/' + name)
            for path in pin['files']:
                target = modules / name / path
                target.parent.mkdir(parents=True, exist_ok=True)
                target.symlink_to((args.sdk / mount / path).resolve(strict=True))
    else:
        manifest = Path(tmp) / 'modules.json'
        manifest.write_text(json.dumps(lock['modules']))
        subprocess.run([sys.executable, runtime / 'restore.py', '--manifest', manifest],
                       cwd=root, check=True)
    for name, mount in MOUNTS.items():
        folder = modules / name
        (root / mount).mkdir(parents=True, exist_ok=True)
        for item in folder.iterdir():
            item.rename(root / mount / item.name)
        folder.rmdir()
    (root / 'zx-runtime').symlink_to(os.path.relpath(runtime, destination))
    (root / 'zx-runner').symlink_to(os.path.relpath(runner, destination))
    (root / 'spec').mkdir()
    (root / 'spec/zx-spec').symlink_to('../zx-runtime/.deps/spec')
    for path, link in lock['links'].items():
        target = root / path
        target.parent.mkdir(parents=True, exist_ok=True)
        target.symlink_to(link)
    root.rename(destination)
