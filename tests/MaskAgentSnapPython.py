"""Verify isolated Python and MCP snap requests against the native test worker."""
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
            session.create_document(64, 64)
            session.render_clouds("clouds", 0xff000000, 0xffffffff, 1)
            before = session.call("state")
            state = session.set_snap_settings(enabled=True, grid=False, document_bounds=True)
            assert state["snap_enabled"] and state["snap_document_bounds"]
            assert state["revision"] == before["revision"]
            point = session.snap_position(60, 59, scale_x=2, scale_y=2,
                                          grid_visible=False, tolerance=8)
            assert point == {"x": 64.0, "y": 59.0, "matched_x": True, "matched_y": False}
            requests = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 2, "method": "tools/list", "params": {}},
                {"jsonrpc": "2.0", "id": 3, "method": "tools/call", "params": {
                    "name": "snap_position", "arguments": {"x": 60, "y": 59, "scale_x": 2,
                        "scale_y": 2, "grid_visible": False, "tolerance": 8}}},
                {"jsonrpc": "2.0", "id": 4, "method": "tools/call", "params": {
                    "name": "set_snap_settings", "arguments": {"enabled": True, "grid": False,
                        "document_bounds": False, "layers": True}}},
                {"jsonrpc": "2.0", "id": 5, "method": "tools/call", "params": {
                    "name": "snap_position", "arguments": {"x": 60, "y": 30, "scale_x": 1,
                        "scale_y": 1, "grid_visible": False, "tolerance": 8, "frame": 0}}},
            ]) + "\n")
            replies = io.StringIO()
            module.serve_mcp(session, requests, replies)
            values = [json.loads(line) for line in replies.getvalue().splitlines()]
            names = {item["name"] for item in values[1]["result"]["tools"]}
            assert {"snap_position", "set_snap_settings"} <= names
            assert not values[2]["result"]["isError"]
            assert json.loads(values[2]["result"]["content"][0]["text"]) == point
            assert not values[3]["result"]["isError"] and not values[4]["result"]["isError"]
            assert json.loads(values[4]["result"]["content"][0]["text"])["x"] == 64
            state = session.set_snap_settings(enabled=True, grid=False, document_bounds=False, layers=True)
            assert state["snap_layers"]
            point = session.snap_position(60, 30, scale_x=1, scale_y=1,
                                          grid_visible=False, tolerance=8, frame=0)
            assert point["x"] == 64 and point["matched_x"]
            point = session.snap_position(60, 30, scale_x=1, scale_y=1,
                                          grid_visible=False, tolerance=8, frame=0,
                                          excluded_layer_ids=[state["layer_id"]])
            assert point["x"] == 60 and not point["matched_x"]
            assert session.call("state")["revision"] == before["revision"]


if __name__ == "__main__":
    main()
