"""Verify packaged model bytes and notices link to owned source resources."""
import hashlib
import json
import os
from pathlib import Path
import sys


def main():
    source, destination = map(Path, sys.argv[1:3])
    manifest = json.loads((source / "models.json").read_text())
    names = set(manifest["sha256"]) | {"models.json", "NOTICE.txt"}
    for name in names:
        left, right = source / name, destination / name
        assert left.is_file() and right.is_file() and os.path.samefile(left, right), name
        if name in manifest["sha256"]:
            assert hashlib.sha256(right.read_bytes()).hexdigest() == manifest["sha256"][name], name


if __name__ == "__main__":
    main()
