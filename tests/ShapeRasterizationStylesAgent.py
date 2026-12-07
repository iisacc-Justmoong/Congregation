"""Exercise styled shape rasterization in isolated Python and MCP sessions."""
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
    with tempfile.TemporaryDirectory(dir=resources) as directory:
        root = Path(directory)
        source, result = root / "source.iisc", root / "result.iisc"
        subprocess.run([str(fixture), "--fixture", directory, str(source)], check=True)
        original = source.read_bytes()
        with module.MaskSession(command=[str(worker), "--serve", directory]) as session:
            session.open(source)
            selected = session.select_layer("first")
            try:
                session.rasterize_shape(expected_revision=selected["revision"] + 1)
                raise AssertionError("stale styled shape request was accepted")
            except RuntimeError:
                pass
            changed = session.rasterize_shape(expected_revision=selected["revision"])
            assert changed["revision"] > selected["revision"]
            session.save_copy(result)
            subprocess.run([str(fixture), "--compare", str(source), str(result)], check=True)
            session.undo()
            requests = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 2, "method": "tools/call", "params": {
                    "name": "rasterize_shape", "arguments": {}}},
            ]) + "\n")
            responses = io.StringIO()
            module.serve_mcp(session, requests, responses)
            assert not json.loads(responses.getvalue().splitlines()[-1])["result"]["isError"]
            session.save_copy(result)
            subprocess.run([str(fixture), "--compare", str(source), str(result)], check=True)
        assert source.read_bytes() == original
    print("SHAPE_RASTERIZATION_STYLES_AGENT_OK")


if __name__ == "__main__":
    main()
