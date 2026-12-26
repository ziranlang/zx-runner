"""Package the SDK's native hosts without copying source trees or compiler tools."""
import hashlib
import json
from pathlib import Path
import sys
import zipfile

root = Path(__file__).resolve().parent
target, *inputs = sys.argv[1:]
output = root / 'hosts'
output.mkdir(exist_ok=True)
files = [Path(name) for name in inputs]
if target == 'android':
    apk, = files
    import shutil
    artifact = output / apk.name
    with apk.open('rb') as source, artifact.open('wb') as dest:
        shutil.copyfileobj(source, dest)
else:
    artifact = output / (target + '.zip')
    if target == 'web':
        from PIL import Image
        output_dir = root / 'build'
        output_dir.mkdir(exist_ok=True)
        page = output_dir / 'zx-runner.html'
        page.write_text(files[0].read_text().replace('<title>Ziran</title>',
            '<title>ZX Runner</title><link rel="manifest" href="runner.webmanifest">'
            '<link rel="icon" href="capybara-192.png">'))
        files[0] = page
        with Image.open(files.pop()) as logo:
            for size in (192, 512):
                icon = output_dir / f'capybara-{size}.png'
                logo.resize((size, size), Image.Resampling.LANCZOS).save(icon)
                files.append(icon)
        files.append(root / 'runner.webmanifest')
        worker = output_dir / 'offline.js'
        assets = json.dumps([p.name for p in files])
        # A changed host must change the worker itself for browser update detection.
        build = hashlib.sha256(assets.encode())
        for asset in files:
            with asset.open('rb') as stream:
                build.update(hashlib.file_digest(stream, 'sha256').digest())
        worker.write_text(f'const assets = {assets};\nconst build = "{build.hexdigest()}";\n' +
                          (root / 'offline.js').read_text())
        files.append(worker)
    if target.startswith('windows-'):
        from PIL import Image
        icon = root / 'build/zx.ico'
        icon.parent.mkdir(exist_ok=True)
        with Image.open(files.pop()) as source:
            source.save(icon, format='ICO', sizes=[(n, n) for n in (16, 32, 48, 64, 128, 256)])
        files.append(icon)
    if target.startswith('linux-'):
        files.extend([root / 'zx-runner', root / 'ziran-zx.xml'])
    files.append(root / "LICENSE")
    with zipfile.ZipFile(artifact, 'w') as archive:
        for path in files:
            if not path.stat().st_size or path.name in archive.namelist():
                raise ValueError(path)
            info = zipfile.ZipInfo(path.name)
            info.compress_type = zipfile.ZIP_DEFLATED
            with archive.open(info, 'w') as stream, path.open('rb') as source:
                while block := source.read(1024 * 1024):
                    stream.write(block)
with artifact.open('rb') as file:
    print(target, hashlib.file_digest(file, 'sha256').hexdigest(), artifact)
