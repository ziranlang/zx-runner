"""An unchanged image is hashed on its first launch only, and a changed one never keeps
its digest. Run with a runner and any console image of at least 256 KiB."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time

runner, source = (Path(path).resolve() for path in sys.argv[1:3])
assert source.stat().st_size >= 256 * 1024

with tempfile.TemporaryDirectory() as folder:
    home = Path(folder)
    image = home / 'program.zx'
    # The data folder is empty, as on a new machine.
    env = dict(os.environ, HOME=folder, XDG_DATA_HOME=str(home / 'data'),
               XDG_CACHE_HOME=str(home / 'cache'))
    env.pop('ZIRAN_APPS_ROOT', None)
    (home / 'data').mkdir()
    store = home / 'data/ziran/apps/verified'

    def launch():
        result = subprocess.run([runner, image], env=env, capture_output=True, timeout=30)
        return result.returncode, result.stdout

    def records():
        return {path.name: path.stat().st_mtime_ns for path in store.iterdir()}

    shutil.copyfile(source, image)
    expected = launch()
    assert expected[0] == 0
    fresh = records()
    assert launch() == expected and records() == fresh, 'a file this new must be hashed again'
    time.sleep(4)
    assert launch() == expected
    known = records()
    assert len(known) == len(fresh) + 1, 'the digest of a settled file must be kept'
    assert launch() == expected and records() == known

    # The same length and the same modification time do not hide a change.
    before = image.stat()
    data = bytearray(source.read_bytes())
    data[4:8] = b'\xff' * 4
    with image.open('r+b') as file:
        file.write(data)
    os.utime(image, ns=(before.st_atime_ns, before.st_mtime_ns))
    assert launch()[0] != 0, 'a changed image must be checked again'
    time.sleep(4)
    assert launch()[0] != 0

    # A damaged record is not believed.
    shutil.copyfile(source, image)
    time.sleep(4)
    assert launch() == expected
    for path in store.iterdir():
        path.write_bytes(path.read_bytes()[:-3] + b'000')
    assert launch() == expected
print('PASS image digests are kept for unchanged files only')
