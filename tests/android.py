"""Check development APKs with Android's own signing and resource tools."""
from pathlib import Path
import subprocess
import sys
import zipfile


tools = Path(sys.argv[1])
for apk in sys.argv[2:]:
    subprocess.run([tools / 'apksigner', 'verify', apk], check=True)
    info = subprocess.check_output([tools / 'aapt2', 'dump', 'badging', apk], text=True)
    assert "package: name='org.ziranlang.runner'" in info
    assert "launchable-activity: name='com.ziran.app.RunnerActivity'" in info
    manifest = subprocess.check_output([tools / 'aapt2', 'dump', 'xmltree', '--file',
                                        'AndroidManifest.xml', apk], text=True)
    for mime in ('application/vnd.ziran.zx', 'application/x-ziran-bundle'):
        assert mime in manifest
    with zipfile.ZipFile(apk) as files:
        assert files.testzip() is None
        assert not any(name.endswith('.zx') for name in files.namelist())
        for abi in ('arm64-v8a', 'armeabi-v7a'):
            assert files.getinfo(f'lib/{abi}/libziran.so').file_size > 0
        for density in (160, 240, 320, 480, 640):
            icon = info.split(f"application-icon-{density}:'", 1)[1].split("'", 1)[0]
            assert files.read(icon).startswith(b'\x89PNG\r\n\x1a\n')
    print('PASS', apk, 'signature, launcher, icons, MIME types and ARM hosts')
