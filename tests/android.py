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
    # Android merges all data elements in one filter. A binary association must
    # stay separate so opaque content URIs with an explicit ZX MIME still work.
    binary, = (part for part in manifest.split('E: intent-filter')
               if 'application/octet-stream' in part)
    assert 'android.intent.action.VIEW' in binary and '"content"' in binary
    assert 'android:host(' in binary and 'android:pathPattern(' in binary
    assert r'".*\.zx"' in binary and 'android:pathSuffix(' in binary and '".zx"' in binary
    assert 'application/vnd.ziran.zx' not in binary and 'application/x-ziran-bundle' not in binary
    with zipfile.ZipFile(apk) as files:
        assert files.testzip() is None
        assert not any(name.endswith('.zx') for name in files.namelist())
        for abi in ('arm64-v8a', 'armeabi-v7a'):
            assert files.getinfo(f'lib/{abi}/libziran.so').file_size > 0
        for density in (160, 240, 320, 480, 640):
            icon = info.split(f"application-icon-{density}:'", 1)[1].split("'", 1)[0]
            assert files.read(icon).startswith(b'\x89PNG\r\n\x1a\n')
    print('PASS', apk, 'signature, launcher, icons, MIME types and ARM hosts')
