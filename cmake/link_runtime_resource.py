"""Link a development resource without overwriting an unrelated file."""

import os
from pathlib import Path
import sys


def link_resource(source: Path, destination: Path, *, hardlink_only: bool = False) -> None:
    """Create one idempotent symbolic or hard link to an existing resource.

    The caller owns both paths. A collision or unsupported filesystem raises an
    error, and existing unrelated content is never removed or replaced. When
    hardlink_only is set, the linked file survives moving a packaged bundle
    away from the source tree and a filesystem without hardlinks fails closed.
    """
    source = source.resolve(strict=True)
    if not source.is_file():
        raise ValueError(f"Resource is not a regular file: {source}")
    destination.parent.mkdir(parents=True, exist_ok=True)
    if os.path.lexists(destination):
        if os.path.samefile(source, destination):
            return
        raise FileExistsError(f"Resource destination already exists: {destination}")
    if hardlink_only:
        os.link(source, destination)
        return
    try:
        os.symlink(source, destination)
    except OSError as symlink_error:
        try:
            os.link(source, destination)
        except OSError as hardlink_error:
            raise OSError(f"Cannot link resource {source}: {symlink_error}; {hardlink_error}") from hardlink_error


if __name__ == "__main__":
    if len(sys.argv) == 4 and sys.argv[1] == "--hardlink":
        link_resource(Path(sys.argv[2]), Path(sys.argv[3]), hardlink_only=True)
    elif len(sys.argv) == 3:
        link_resource(Path(sys.argv[1]), Path(sys.argv[2]))
    else:
        raise SystemExit("usage: link_runtime_resource.py [--hardlink] SOURCE DESTINATION")
