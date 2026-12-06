"""Check build resource links and collision safety without starting the app."""

from pathlib import Path
import importlib.util
import os
import subprocess
import sys
import tempfile
from unittest.mock import patch


def main():
    script, test_root = map(Path, sys.argv[1:])
    with tempfile.TemporaryDirectory(dir=test_root) as temporary:
        root = Path(temporary)
        source = root / "source.txt"
        source.write_text("resource", encoding="utf-8")
        target = root / "output" / "resources" / "resource.txt"
        command = [sys.executable, "-B", str(script), str(source), str(target)]
        subprocess.run(command, check=True)
        assert os.path.samefile(source, target), "resource was copied instead of linked"
        source.write_text("updated", encoding="utf-8")
        assert target.read_text(encoding="utf-8") == "updated"
        subprocess.run(command, check=True)
        spec = importlib.util.spec_from_file_location("link_runtime_resource", script)
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        fallback = root / "output" / "resources" / "hardlink.txt"
        with patch.object(module.os, "symlink", side_effect=PermissionError("symlinks unavailable")):
            module.link_resource(source, fallback)
        assert not fallback.is_symlink() and os.path.samefile(source, fallback)
        conflict = root / "output" / "resources" / "conflict.txt"
        conflict.write_text("preserve me", encoding="utf-8")
        result = subprocess.run([sys.executable, "-B", str(script), str(source), str(conflict)],
                                capture_output=True, text=True)
        assert result.returncode != 0 and conflict.read_text(encoding="utf-8") == "preserve me"
        missing = root / "missing.txt"
        result = subprocess.run([sys.executable, "-B", str(script), str(missing), str(root / "absent")],
                                capture_output=True, text=True)
        assert result.returncode != 0 and not (root / "absent").exists()


if __name__ == "__main__":
    main()
