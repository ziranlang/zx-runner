"""Reuse the SDK compiler's Android service selection for the document runner."""
from pathlib import Path
import sys

if __name__ == '__main__':
    sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from profile_data import ROOT, digest, locked_inputs

PROFILE = ROOT / 'providers.tsx'


def record(sdk):
    # The SDK build resolves the providers and verifies the capability image.
    stage = ROOT / 'build/android'
    files = {p.name: p.read_text().replace(str(sdk) + '/', '')
             for p in sorted(stage.glob('services.*'))}
    if not files.get('services.h') or not files.get('services.sources'):
        raise SystemExit('Build the Android runner with the SDK first')
    return {'profile': digest(PROFILE), 'files': files}


def prepare(source, stage, edition):
    locked = locked_inputs()['android']
    if edition != 'direct' or source.resolve() != PROFILE or digest(source) != locked['profile']:
        raise SystemExit('Rebuild this Android profile with the SDK and refresh providers.json')
    for name, data in locked['files'].items():
        if Path(name).name != name or not name.startswith('services.'):
            raise SystemExit('Invalid Android service filename')
        (stage / name).write_text(data)


if __name__ == '__main__':
    prepare(Path(sys.argv[1]), Path(sys.argv[2]), sys.argv[3])
