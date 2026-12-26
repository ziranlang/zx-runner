#!/usr/bin/env python3
"""Install a checked host for this user. No SDK, compiler or network required."""
import argparse
import hashlib
import os
from pathlib import Path
import platform
import shlex
import shutil
import subprocess
import sys
import tempfile
import zipfile

ROOT = Path(__file__).resolve().parent
APP = 'org.ziran_lang.zx'


def link(path, target):
    path.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=path.parent) as stage:
        pending = Path(stage) / 'link'
        pending.symlink_to(target)
        pending.replace(path)


def runner_entry(path, binary, data):
    escaped = str(binary).replace('%', '%%').replace('"', r'\"')
    execute = f'Exec="{escaped}" %f'
    entry = f'''[Desktop Entry]
Type=Application
Name=ZX Runner
Comment=Open a portable ZX program
{execute}
TryExec={binary}
Terminal=false
MimeType=application/x-ziran-bundle;
Categories=Development;
'''
    if path.is_symlink() or (path.exists() and not path.is_file()):
        raise SystemExit(f'Preserving unrelated launcher at {path}')
    if path.is_file():
        old = path.read_text()
        section = old.split('\n[', 1)[0].splitlines()
        commands = [line for line in section if line.startswith('Exec=')]
        if len(commands) != 1:
            raise SystemExit(f'Preserving customized launcher at {path}')
        command = commands[0]
        try:
            args = shlex.split(command[5:])
        except ValueError:
            raise SystemExit(f'Preserving customized launcher at {path}') from None
        legacy = str(data / 'ziran/bootstrap/build/bin/zx')
        if command == execute:
            entry = old
        elif (command == f'Exec={legacy} %f' or
              (len(args) == 5 and args[:2] == ['env', f'ZIRAN_DESKTOP_ID={APP}'] and
               Path(args[2]).name == 'ziran' and args[3:] == ['run', '%f'])):
            previous = legacy if command == f'Exec={legacy} %f' else args[2]
            entry = old.replace(command, execute, 1)
            if f'TryExec={previous}' in section:
                entry = entry.replace(f'TryExec={previous}\n', f'TryExec={binary}\n', 1)
        else:
            raise SystemExit(f'Preserving customized launcher at {path}')
    return entry


def linux(host):
    sys.path.insert(0, str(host))
    from desktop import DATA, launcher, mascot, publish

    for command in ('update-desktop-database', 'update-mime-database', 'xdg-mime', 'zenity'):
        if not shutil.which(command):
            raise SystemExit(f'Missing desktop tool: {command}')
    subprocess.run([host / 'ziran-run', '--help'], check=True, stdout=subprocess.DEVNULL)
    binary = Path.home() / '.local/bin/zx-runner'
    alias = binary.with_name('zx')
    for path in (binary, alias):
        if path.is_symlink() and path.resolve().is_relative_to(host.parent):
            continue
        if path.exists() or path.is_symlink():
            if path == alias and not path.is_symlink() and path.is_file():
                sdk = alias.with_name('ziran')
                if sdk.is_file() and path.stat().st_size < 1024 and path.read_bytes() == sdk.read_bytes():
                    continue
            raise SystemExit(f'Unrelated command at {path}. Preserving it.')
    apps = DATA / 'applications'
    path = apps / (APP + '.desktop')
    entry = runner_entry(path, binary, DATA)
    mime = DATA / 'mime'
    publish(mime / 'packages/ziran-zx.xml', (host / 'ziran-zx.xml').read_bytes())
    subprocess.run(['update-mime-database', mime], check=True)
    mascot(host / 'logo-capybara.png')
    link(binary, host / 'zx-runner')
    link(alias, binary.name)
    launcher(path, entry, APP, APP)
    subprocess.run(['update-desktop-database', apps], check=True)
    Path(os.environ.get("XDG_CONFIG_HOME") or Path.home() / ".config").mkdir(parents=True, exist_ok=True)
    subprocess.run(['xdg-mime', 'default', APP + '.desktop', 'application/x-ziran-bundle'], check=True)
    if shutil.which('gtk-update-icon-cache'):
        subprocess.run(['gtk-update-icon-cache', '-ft', DATA / 'icons/hicolor'], check=True)
    print(binary)


def windows(host):
    import winreg
    exe = host / 'ziran-run.exe'
    subprocess.run([exe, '--help'], check=True, stdout=subprocess.DEVNULL)
    with winreg.CreateKey(winreg.HKEY_CURRENT_USER, r'Software\Classes') as classes:
        winreg.SetValue(classes, APP, winreg.REG_SZ, 'ZX program')
        winreg.SetValue(classes, APP + r'\DefaultIcon', winreg.REG_SZ, str(host / 'zx.ico'))
        winreg.SetValue(classes, APP + r'\shell\open\command', winreg.REG_SZ, f'"{exe}" "%1"')
        winreg.SetValue(classes, '.zx', winreg.REG_SZ, APP)
    print(exe)


def install(target, base):
    archive = ROOT / 'hosts' / (target + '.zip')
    with archive.open('rb') as source:
        digest = hashlib.file_digest(source, 'sha256').hexdigest()
    base.mkdir(parents=True, exist_ok=True)
    host = base / digest
    if not host.exists():
        with tempfile.TemporaryDirectory(dir=base) as tmp:
            stage = Path(tmp) / 'host'
            if target == 'macos':
                subprocess.run(['ditto', '-x', '-k', archive, stage], check=True)
                subprocess.run(['codesign', '--verify', '--deep', '--strict',
                                stage / 'ZX Runner.app'], check=True)
            else:
                with zipfile.ZipFile(archive) as bundle:
                    bundle.extractall(stage)
            if target.startswith('linux-'):
                for name in ('ziran-run', 'zx-runner'):
                    (stage / name).chmod(0o755)
            stage.rename(host)
    return host


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--web', type=Path, help='extract a static web host under this directory')
    args = parser.parse_args()
    if args.web:
        print(install('web', args.web) / 'zx-runner.html')
        return
    if sys.platform == 'darwin':
        if platform.machine().lower() not in ('arm64', 'x86_64'):
            parser.error('The bundled Mac app needs Apple silicon or Intel x86-64.')
        host = install('macos', Path.home() / 'Applications/ZX Runner')
        app = host / 'ZX Runner.app'
        subprocess.run(['/System/Library/Frameworks/CoreServices.framework/Frameworks/'
                        'LaunchServices.framework/Support/lsregister', '-f', app], check=True)
        print(app)
        return
    if platform.machine().lower() not in ('x86_64', 'amd64') or sys.platform not in ('linux', 'win32'):
        parser.error('Use --web for this system or install hosts/zx-runner.apk on Android')
    if sys.platform == 'linux':
        linux(install('linux-x86_64', Path.home() / '.local/libexec/zx-runner'))
    else:
        windows(install('windows-x86_64', Path(os.environ['LOCALAPPDATA']) / 'ZX Runner'))


if __name__ == '__main__':
    main()
