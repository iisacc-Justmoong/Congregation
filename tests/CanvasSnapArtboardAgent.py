"""Exercise clipped artboard snap targets through Python and MCP."""
import importlib.util
import io
import json
from pathlib import Path
import subprocess
import sys
import tempfile


def main():
    worker, fixture, scratch, module_path = map(Path, sys.argv[1:5])
    spec = importlib.util.spec_from_file_location("congregation_mask", module_path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    with tempfile.TemporaryDirectory(dir=scratch) as directory:
        root = Path(directory)
        source = root / "artboard-snap.iisc"
        subprocess.run([str(fixture), "--fixture", str(root), str(source)], check=True)
        original = source.read_bytes()
        with module.MaskSession(command=[str(worker), "--serve", str(root)]) as session:
            session.open(source)
            session.set_snap_settings(enabled=True, grid=False, document_bounds=False, layers=True)
            before = session.state()
            arguments = dict(x=24, y=40, scale_x=1, scale_y=1, grid_visible=False,
                             tolerance=3, frame=0, excluded_layer_ids=["moving"])
            result = session.snap_position(**arguments)
            assert result == {"x": 26.0, "y": 40.0, "matched_x": True, "matched_y": False}
            requests = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 2, "method": "tools/call", "params": {
                    "name": "snap_position", "arguments": arguments}},
            ]) + "\n")
            replies = io.StringIO()
            module.serve_mcp(session, requests, replies)
            response = json.loads(replies.getvalue().splitlines()[-1])["result"]
            assert not response["isError"]
            assert json.loads(response["content"][0]["text"]) == result
            assert session.state()["revision"] == before["revision"]
        assert source.read_bytes() == original
    print("CANVAS_SNAP_ARTBOARD_AGENT_OK")


if __name__ == "__main__":
    main()
