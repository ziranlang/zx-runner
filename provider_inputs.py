"""Record the SDK recipes' prerequisites and the compiler's transitive includes."""
import hashlib
import json
import os
from pathlib import Path
import shlex
import subprocess
import sys

from android import profile
from profile_data import MOUNTS
import web_build


def dependencies(args, root=None):
    split = args.index('--')
    command = args[split + 1:]
    output = command.index('-o')
    del command[output:output + 2]
    result = subprocess.check_output([*command, '-MM', '-MT', 'provider'], text=True, cwd=root)
    for path in args[:split] + shlex.split(result.replace('\\\n', ' ')):
        path = os.path.normpath(path)
        if path != 'provider:' and not os.path.isabs(path) and not path.startswith('build/'):
            yield path


def git(root, *args):
    return subprocess.check_output(['git', '-C', root, *args])


def apple_headers(sdk, units):
    # Discover the transitive C includes with the same portable view configuration.
    # Framework imports stay in Objective-C, outside the portable source graph.
    args = ['--', 'cc', '-std=gnu11', '-Isrc', '-Izx-runner/native', '-DZX_PORTABLE',
            '-DZX_EMBEDDED_VIEW', '-o', '/dev/null', *units, 'zx-runner/native/display.c',
            'zx-runner/native/console.c', 'zx-runner/tests/display.c', 'zx-runner/apple/Provider.h']
    return sorted(path for path in set(dependencies(args, sdk)).difference(units)
                  if not path.startswith(('zx-runner/', 'zx-runtime/', 'spec/zx-spec/')))


def provider_sources(sdk, revision, files, shared):
    """Group each prerequisite under the repository pinned by the SDK."""
    pins, links = {}, {}
    for path in sorted(set(map(os.path.normpath, files))):
        if path.startswith(('zx-runner/', 'zx-runtime/', 'spec/zx-spec/')):
            continue
        original = path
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
        if (sdk / original).is_symlink():
            links[original] = data.decode()
            continue
        digest = hashlib.sha256(data).hexdigest()
        if shared.get(name, {}).get('files', {}).get(path) == digest:
            source = Path(mount) / path
            links[str(source)] = os.path.relpath(Path('zx-runtime') / source, source.parent)
        else:
            pin['files'][path] = digest
    pins = {name: pin for name, pin in pins.items() if pin['files']}
    for name, pin in pins.items():
        if name in MOUNTS or len(pin['files']) <= 8:
            pin['sparse'] = True
    return pins, links


def lock():
    sdk = Path(__file__).resolve().parent.parent
    revision = git(sdk, 'rev-parse', 'HEAD').decode().strip()
    files = subprocess.check_output([
        'tools/native-env', 'make', '-Bs', '--no-print-directory', '-j1',
        'FRONTEND_MAKEFILES=', 'STEADY=python3 zx-runner/provider_inputs.py $^ --',
        'PUBLISH=:', 'linux-providers', 'runner-driver-inputs'], cwd=sdk, text=True).splitlines()
    # The dependency scan produces no executable for windowless.py to convert.
    files.extend(subprocess.check_output([
        'tools/native-env', 'make', '-s', '--no-print-directory', '-j1', '-W', 'Makefile',
        'FRONTEND_MAKEFILES=', 'RUNNER_STANDALONE=1',
        'WINDOWS_CC=python3 zx-runner/provider_inputs.py $^ -- $(or $(ZIRAN_WINDOWS_CC),x86_64-w64-mingw32-gcc)',
        'build/ziran-run.exe'], cwd=sdk, text=True).splitlines())
    files.extend(['tools/build-steady.sh', 'tools/desktop.py',
                  'src/compiler/tools/cache-retain.c',
                  'src/compiler/driver/cache_retention.h'])
    subprocess.run(['tools/native-env', 'make', '-s', '-j1', 'runner-android'],
                   cwd=sdk, check=True)
    android = profile.record(sdk)
    services = android['files']['services.sources'].splitlines()
    files.extend(services)
    # Lua's source-to-image service imports the shared compiler headers.
    units = [path for path in services if path.startswith('src/compiler/')]
    if units:
        files.extend(dependencies(['--', 'cc', '-std=gnu11', '-Isrc', '-o', '/dev/null', *units], sdk))
    files.extend(android['files']['services.java'].splitlines())
    files.extend(git(sdk, 'ls-tree', '-r', '--name-only', revision, 'android/java',
                     'android/res').decode().splitlines())
    platform = git(sdk, 'rev-parse', f'{revision}:src/platform').decode().strip()
    files.extend('src/platform/' + path for path in git(sdk / 'src/platform', 'ls-tree', '-r',
                 '--name-only', platform, 'android', 'web').decode().splitlines())
    files.extend(['android/build.sh', 'android/build-id.py', 'android/packages.sh',
                  'android/permissions.py', 'android/sqlite_config.h', 'tools/android-object-key.py',
                  'src/compiler/tools/icons.c', 'ziran'])
    compiler = sdk / 'src/compiler'
    compiler_rev = git(sdk, 'rev-parse', f'{revision}:src/compiler').decode().strip()
    files.extend('src/compiler/' + path for path in git(compiler, 'ls-tree', '-r', '--name-only',
                 compiler_rev, 'tools/android_crypto').decode().splitlines())
    apple = subprocess.check_output([
        'tools/native-env', 'make', '-s', '--no-print-directory', '-j1',
        'FRONTEND_MAKEFILES=', 'runner-apple-sources'], cwd=sdk, text=True).splitlines()
    files.extend(apple)
    headers = apple_headers(sdk, apple)
    files.extend(headers)
    web = web_build.record(sdk, files)
    files.extend(git(sdk, 'ls-tree', '-r', '--name-only', revision,
                     'src/zx/compiled.c', 'src/zx/wasm', 'src/zx/format.ts', 'src/zx/opcodes.ts', 'src/zx/reader.ts',
                     'tools/web', 'tools/windows').decode().splitlines())
    runtime = git(sdk, 'rev-parse', f'{revision}:zx-runtime').decode().strip()
    shared = json.loads(git(sdk / 'zx-runtime', 'show', f'{runtime}:dependencies.json'))
    pins, links = provider_sources(sdk, revision, files, shared)
    Path(__file__).with_name('providers.json').write_text(json.dumps(
        {'runtime': runtime, 'modules': pins, 'links': links, 'android': android, 'web': web, 'apple': apple,
         'apple_headers': sorted(set(headers).difference(links))}, sort_keys=True, indent=2) + '\n')


if __name__ == '__main__':
    if len(sys.argv) > 1:
        print(*dependencies(sys.argv[1:]), sep='\n')
    else:
        lock()
