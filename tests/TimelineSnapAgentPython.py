"""Exercise the isolated Python and MCP timeline snap contract."""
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
            before = session.state()
            state = session.call("set_timeline_snap", enabled=True)
            assert state["timeline_snap_enabled"] and state["revision"] == before["revision"]
            point = session.snap_timeline_position(0.4, pixels_per_frame=4, tolerance=2)
            assert point == {"position": 0.0, "matched": True}
            state = session.set_timeline_snap(False)
            assert not state["timeline_snap_enabled"] and state["revision"] == before["revision"]
            assert session.snap_timeline_position(0.4, pixels_per_frame=4, tolerance=2) == {
                "position": 0.4, "matched": False}
            try:
                session.snap_timeline_position(0.4, pixels_per_frame=0, tolerance=2)
            except (RuntimeError, ValueError):
                pass
            else:
                raise AssertionError("A zero timeline scale was accepted")
            requests = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 2, "method": "tools/list", "params": {}},
                {"jsonrpc": "2.0", "id": 3, "method": "tools/call", "params": {
                    "name": "set_timeline_snap", "arguments": {"enabled": True}}},
                {"jsonrpc": "2.0", "id": 4, "method": "tools/call", "params": {
                    "name": "snap_timeline_position", "arguments": {
                        "position": 0.4, "pixels_per_frame": 4, "tolerance": 2}}},
            ]) + "\n")
            replies = io.StringIO(); module.serve_mcp(session, requests, replies)
            values = [json.loads(line) for line in replies.getvalue().splitlines()]
            names = {item["name"] for item in values[1]["result"]["tools"]}
            assert {"set_timeline_snap", "snap_timeline_position"} <= names
            assert not values[2]["result"]["isError"] and not values[3]["result"]["isError"]
            assert json.loads(values[3]["result"]["content"][0]["text"]) == point
            assert session.state()["revision"] == before["revision"]
    print("TIMELINE_SNAP_AGENT_GREEN")


if __name__ == "__main__":
    main()
