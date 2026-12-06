"""Exercise vector presets through isolated Python and MCP agent sessions."""
import importlib.util
import io
import json
from pathlib import Path
import subprocess
import sys
import tempfile


def main():
    worker, fixture, resources, module_path = map(Path, sys.argv[1:5])
    spec = importlib.util.spec_from_file_location("congregation_mask", module_path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    assert callable(getattr(module.MaskSession, "shape_preset_catalog", None))
    assert callable(getattr(module.MaskSession, "define_shape_preset", None))
    assert callable(getattr(module.MaskSession, "apply_shape_preset", None))
    with tempfile.TemporaryDirectory(dir=resources) as directory:
        source = Path(directory) / "fixture.iisc"
        subprocess.run([str(fixture), "--fixture", str(source)], check=True)
        original = source.read_bytes()
        with module.MaskSession(command=[str(worker), "--serve", directory]) as session, \
             module.MaskSession(command=[str(worker), "--serve", directory]) as other:
            initial = session.open(source)
            other.open(source)
            catalog = session.define_shape_preset("sample", "Triangle", frame=0,
                                                  expected_revision=initial["revision"])
            assert catalog["generation"] == 2 and len(catalog["entries"]) == 1
            assert not other.shape_preset_catalog()["entries"]
            assert session.state()["revision"] == initial["revision"]
            applied = session.apply_shape_preset("sample", x=2, y=3, color=0xffa03020, frame=0,
                                                 expected_revision=initial["revision"], expected_generation=2)
            assert len(applied["layers"]) == len(initial["layers"]) + 1
            assert len(session.undo()["layers"]) == len(initial["layers"])
            requests = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 2, "method": "tools/list", "params": {}},
                {"jsonrpc": "2.0", "id": 3, "method": "tools/call", "params": {
                    "name": "shape_preset_catalog", "arguments": {}}},
                {"jsonrpc": "2.0", "id": 4, "method": "tools/call", "params": {
                    "name": "apply_shape_preset", "arguments": {"id": "sample", "x": 1, "y": 1,
                                                              "color": 4294901760, "frame": 0}}},
            ]) + "\n")
            replies = io.StringIO()
            module.serve_mcp(session, requests, replies)
            values = [json.loads(line) for line in replies.getvalue().splitlines()]
            names = {item["name"] for item in values[1]["result"]["tools"]}
            assert {"shape_preset_catalog", "define_shape_preset", "apply_shape_preset"} <= names
            assert all(not item["result"]["isError"] for item in values[2:])
            assert len(json.loads(values[3]["result"]["content"][0]["text"])["layers"]) == len(initial["layers"]) + 1
        assert source.read_bytes() == original


if __name__ == "__main__":
    main()
