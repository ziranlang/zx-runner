"""Inputs shared by the standalone host builders and lock generator."""
import hashlib
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parent
MOUNTS = {'ziran': '.', 'ziran-compiler': 'src/compiler',
          'ziran-ui': 'src/ui', 'ziran-platform': 'src/platform'}


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def locked_inputs():
    return json.loads((ROOT / 'providers.json').read_text())
