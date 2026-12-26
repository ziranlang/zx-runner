"""Record the SDK recipes' prerequisites and the compiler's transitive includes."""
import hashlib
import json
import os
from pathlib import Path
import shlex
import subprocess
import sys

MOUNTS = {'ziran': '.', 'ziran-compiler': 'src/compiler'}


def dependencies(args):
    split = args.index('--')
    command = args[split + 1:]
    output = command.index('-o')
    del command[output:output + 2]
    result = subprocess.check_output([*command, '-MM', '-MT', 'provider'], text=True)
    for path in args[:split] + shlex.split(result.replace('\\\n', ' ')):
        if path != 'provider:' and not os.path.isabs(path):
            print(os.path.normpath(path))


def git(root, *args):
    return subprocess.check_output(['git', '-C', root, *args])


def lock():
    sdk = Path(__file__).resolve().parent.parent
    revision = git(sdk, 'rev-parse', 'HEAD').decode().strip()
    files = subprocess.check_output([
        'tools/native-env', 'make', '-Bs', '--no-print-directory', '-j1',
        'FRONTEND_MAKEFILES=', 'STEADY=python3 zx-runner/provider_inputs.py $^ --',
        'PUBLISH=:', 'linux-providers'], cwd=sdk, text=True).splitlines()
    files.append('tools/build-steady.sh')
    runtime = git(sdk, 'rev-parse', f'{revision}:zx-runtime').decode().strip()
    shared = json.loads(git(sdk / 'zx-runtime', 'show', f'{runtime}:dependencies.json'))
    pins, links = {}, {}
    for path in sorted(set(files)):
        if path.startswith(('zx-runner/', 'zx-runtime/')):
            continue
        if (sdk / path).is_symlink():
            links[path] = git(sdk, 'show', f'{revision}:{path}').decode()
            continue
        if path.startswith('modules/'):
            _, name, path = path.split('/', 2)
            mount = 'modules/' + name
        else:
            name, mount = max(((key, base) for key, base in MOUNTS.items()
                               if Path(path).is_relative_to(base)), key=lambda pair: len(pair[1]))
            path = str(Path(path).relative_to(mount))
        if name not in pins:
            commit = revision if mount == '.' else git(sdk, 'rev-parse', f'{revision}:{mount}').decode().strip()
            pins[name] = {'commit': commit, 'files': {}}
        pin = pins[name]
        data = git(sdk / mount, 'show', f"{pin['commit']}:{path}")
        digest = hashlib.sha256(data).hexdigest()
        if shared.get(name, {}).get('files', {}).get(path) == digest:
            source = Path(mount) / path
            links[str(source)] = os.path.relpath(Path('zx-runtime') / source, source.parent)
        else:
            pin['files'][path] = digest
    pins = {name: pin for name, pin in pins.items() if pin['files']}
    Path(__file__).with_name('providers.json').write_text(json.dumps(
        {'runtime': runtime, 'modules': pins, 'links': links}, sort_keys=True, indent=2) + '\n')


if __name__ == '__main__':
    if len(sys.argv) > 1:
        dependencies(sys.argv[1:])
    else:
        lock()
