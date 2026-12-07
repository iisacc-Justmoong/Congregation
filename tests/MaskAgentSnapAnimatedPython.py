"""Exercise animated layer targets through isolated Python and MCP sessions."""

import importlib.util
import io
import json
from pathlib import Path
import sys
import tempfile


def main():
    worker, resources, module_path = map(Path, sys.argv[1:4])
    spec = importlib.util.spec_from_file_location("congregation_mask", module_path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    with tempfile.TemporaryDirectory(dir=resources) as directory:
        with module.MaskSession(command=[str(worker), "--serve", directory]) as session:
            session.create_document(32, 32)
            background = session.state()["layer_id"]
            created = session.new_blank_video_layer(0)
            assert created["layer_id"] != background
            session.render_clouds("clouds", 0xff000000, 0xffffffff, 1, frame=0)
            session.set_snap_settings(enabled=True, grid=False, document_bounds=False, layers=True)
            before = session.state()
            arguments = {"x": 28, "y": 16, "scale_x": 1, "scale_y": 1,
                         "grid_visible": False, "tolerance": 8,
                         "excluded_layer_ids": [background]}
            first = session.snap_position(**arguments, frame=0)
            assert first == {"x": 32.0, "y": 16.0, "matched_x": True, "matched_y": False}
            following = session.snap_position(**arguments, frame=1)
            assert following == {"x": 28.0, "y": 16.0, "matched_x": False, "matched_y": False}

            requests = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 2, "method": "tools/call", "params": {
                    "name": "snap_position", "arguments": dict(arguments, frame=0)}},
            ]) + "\n")
            replies = io.StringIO()
            module.serve_mcp(session, requests, replies)
            result = json.loads(replies.getvalue().splitlines()[-1])["result"]
            assert not result["isError"]
            assert json.loads(result["content"][0]["text"]) == first
            assert session.state()["revision"] == before["revision"]
    print("MASK_AGENT_SNAP_ANIMATED_OK")


if __name__ == "__main__":
    main()
