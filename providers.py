"""Mount only the shared sources required by the native hosts."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

from profile_data import MOUNTS, ROOT, locked_inputs

runner = ROOT
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('runtime', type=Path)
parser.add_argument('destination', type=Path)
parser.add_argument('--apple', action='store_true', help='restore only portable renderer dependencies')
parser.add_argument('--desktop', action='store_true', help='mount the local desktop SDK inputs')
parser.add_argument('--sdk', type=Path, help='link the existing development sources in place')
args = parser.parse_args()
runtime = args.runtime.resolve()
destination = args.destination.resolve()
lock = locked_inputs()
if args.apple:
    wanted = {*lock['apple'], *lock['apple_headers'], 'site/assets/logo-capybara.png'}
    for name, pin in list(lock['modules'].items()):
        mount = Path(MOUNTS.get(name, 'modules/' + name))
        pin['files'] = {path: digest for path, digest in pin['files'].items()
                        if str(mount / path) in wanted}
        if not pin['files']:
            del lock['modules'][name]
        else:
            pin['sparse'] = True
if not args.sdk and runtime.name != 'zx-runtime-' + lock['runtime']:
    sys.exit('Regenerate providers.json for this runtime revision')
if destination.parent != runner / '.deps' or not destination.name.startswith('hosts-'):
    sys.exit('Use the host dependency directory under .deps')
if destination.exists():
    sys.exit(0)
destination.parent.mkdir(exist_ok=True)
with tempfile.TemporaryDirectory(dir=destination.parent) as tmp:
    root = Path(tmp) / 'sources'
    root.mkdir()
    if args.sdk and args.desktop:
        # A local Makefile needs its matching headers and toolchain scripts.
        # Only standalone builds use the sparse list from the pinned SDK.
        for name in ('Makefile', 'src', 'modules', 'tools', 'site', 'spec'):
            (root / name).symlink_to((args.sdk / name).resolve(strict=True))
        (root / 'zx-runtime').symlink_to(runtime)
        (root / 'zx-runner').symlink_to(runner)
        root.rename(destination)
        sys.exit(0)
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
        if name not in lock['modules']:
            continue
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
    # Compiler include roots can be empty when a service uses only SDK sources.
    if not args.apple:
        for directory in lock['web']['linked']['includes']:
            (root / directory).mkdir(parents=True, exist_ok=True)
    root.rename(destination)
