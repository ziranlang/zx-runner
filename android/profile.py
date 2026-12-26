"""Reuse the SDK compiler's Android service selection for the document runner."""
import hashlib
import json
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
PROFILE = ROOT / 'providers.tsx'


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def record(sdk):
    # The SDK build resolves the providers and verifies the capability image.
    stage = ROOT / 'build/android'
    files = {p.name: p.read_text().replace(str(sdk) + '/', '')
             for p in sorted(stage.glob('services.*'))}
    if not files.get('services.h') or not files.get('services.sources'):
        raise SystemExit('Build the Android runner with the SDK first')
    return {'profile': digest(PROFILE), 'files': files}


def prepare(source, stage, edition):
    locked = json.loads((ROOT / 'providers.json').read_text())['android']
    if edition != 'direct' or source.resolve() != PROFILE or digest(source) != locked['profile']:
        raise SystemExit('Rebuild this Android profile with the SDK and refresh providers.json')
    for name, data in locked['files'].items():
        if Path(name).name != name or not name.startswith('services.'):
            raise SystemExit('Invalid Android service filename')
        (stage / name).write_text(data)


if __name__ == '__main__':
    prepare(Path(sys.argv[1]), Path(sys.argv[2]), sys.argv[3])
