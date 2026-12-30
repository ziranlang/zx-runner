"""Check provider ownership against the enclosing development SDK."""
import hashlib
from pathlib import Path
import sys

runner = Path(__file__).resolve().parents[1]
sys.path[0] = str(runner)
from provider_inputs import git, provider_sources

sdk = runner.parent
revision = git(sdk, 'rev-parse', 'HEAD').decode().strip()
files = ['src/ui/graphical.mk', 'src/platform/x11/gpu.c', 'src/platform/posix/host.c', 'ziran']
pins, links = provider_sources(sdk, revision, files, {})
assert links == {files[2]: '../../../zx-runner/src/platform/posix/host.c'}
for name, mount, path in [('ziran-ui', 'src/ui', 'graphical.mk'),
                          ('ziran-platform', 'src/platform', 'x11/gpu.c'), ('ziran', '.', 'ziran')]:
    pin = revision if mount == '.' else git(sdk, 'rev-parse', revision + ':' + mount).decode().strip()
    assert pins[name]['commit'] == pin
    data = git(sdk / mount, 'show', pin + ':' + path)
    assert pins[name]['files'] == {path: hashlib.sha256(data).hexdigest()}
