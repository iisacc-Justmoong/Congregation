"""Portable linked print resources survive removal of their source path."""
import importlib.util
from pathlib import Path
import sys
import tempfile

spec = importlib.util.spec_from_file_location("link_resource", sys.argv[1])
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)

with tempfile.TemporaryDirectory(prefix=".print-link-test-", dir=sys.argv[2]) as temporary:
    root = Path(temporary)
    source, destination = root / "resource.icc", root / "bundle" / "resource.icc"
    source.write_bytes(b"detached resource fixture")
    module.link_resource(source, destination, hardlink_only=True)
    assert destination.is_file() and not destination.is_symlink() and source.samefile(destination)
    module.link_resource(source, destination, hardlink_only=True)
    source.unlink()
    assert destination.read_bytes() == b"detached resource fixture"
    source.write_bytes(b"new source")
    try:
        module.link_resource(source, destination, hardlink_only=True)
    except FileExistsError:
        pass
    else:
        raise AssertionError("A different existing resource was overwritten")
    assert destination.read_bytes() == b"detached resource fixture"
print("PRINT_RESOURCE_LINKS_OK")
