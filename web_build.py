"""Publish the compiler-selected runner profile with the shared web build tools."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

from profile_data import ROOT, digest, locked_inputs

IMAGE = ROOT / 'web-profile.zx'


def record(sdk, files):
    stage = ROOT / 'build'
    selection = stage / 'web-profile.json'
    selection.unlink(missing_ok=True)
    subprocess.run(['tools/native-env', 'make', '-s', '-j1', 'runner-web'], cwd=sdk,
                   env=dict(os.environ, NODE_OPTIONS='--import=' + (ROOT / 'web-profile.mjs').as_uri()),
                   check=True)
    web = json.loads(selection.read_text())
    files.extend(web.pop('files'))
    files.extend(web['linked']['sources'])
    files.extend(path + '/service.json' for path in web['services'].values() if path)
    for name in ('engines', 'zx-reader'):
        sources = json.loads((sdk / f'tools/web/{name}.json').read_text())['sources']
        files.extend(p for p in sources if not p.startswith(('spec/', 'zx-runtime/')) and (sdk / p).is_file())
    IMAGE.write_bytes((stage / IMAGE.name).read_bytes())
    web['inputs'] = {p: digest(ROOT / p) for p in ('web-providers.tsx', 'providers.tsx', IMAGE.name)}
    return web


def publish(output):
    web = locked_inputs()['web']
    if any(digest(ROOT / name) != expected for name, expected in web['inputs'].items()):
        sys.exit('Refresh the web profile with the SDK before building')
    output.parent.mkdir(parents=True, exist_ok=True)
    # Local module inputs are symlinks. The service loader checks containment
    # against each provider's canonical directory.
    services = {key: str((Path(path) / 'service.json').resolve(strict=True).parent) if path else None
                for key, path in web['services'].items()}
    scratch = output.parent / 'web'
    scratch.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=scratch) as stage:
        (Path(stage) / 'app.zx').write_bytes(IMAGE.read_bytes())
        result = subprocess.run(
            ['node', '--preserve-symlinks-main', '--preserve-symlinks',
             'tools/web/publish.mjs', stage, output, json.dumps(services),
             json.dumps(web['linked'])],
            env=dict(os.environ, ZIRAN_ROOT=str(Path.cwd()), ZIRAN_WEB_RUNNER='1'))
        if result.returncode:
            sys.exit(result.returncode)


if __name__ == '__main__':
    publish(Path(sys.argv[1]).resolve())
