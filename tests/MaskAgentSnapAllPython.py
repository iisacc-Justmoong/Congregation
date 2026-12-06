"""Check the available-target snap command in isolated Python and MCP sessions."""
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
    assert callable(getattr(module.MaskSession, "snap_to_all", None))
    with tempfile.TemporaryDirectory(dir=resources) as directory:
        with module.MaskSession(command=[str(worker), "--serve", directory]) as session, \
             module.MaskSession(command=[str(worker), "--serve", directory]) as other:
            session.create_document(8, 8)
            other.create_document(8, 8)
            initial = other.state()
            hidden = session.snap_to_all(grid_visible=False)
            assert hidden["snap_enabled"] and not hidden["snap_grid"]
            assert hidden["snap_document_bounds"] and hidden["snap_layers"]
            assert other.state()["snap_enabled"] == initial["snap_enabled"]
            visible = session.snap_to_all(grid_visible=True)
            assert visible["snap_enabled"] and visible["snap_grid"]
            assert visible["snap_document_bounds"] and visible["snap_layers"]
            requests = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 2, "method": "tools/list", "params": {}},
                {"jsonrpc": "2.0", "id": 3, "method": "tools/call", "params": {
                    "name": "snap_to_all", "arguments": {"grid_visible": False}}},
            ]) + "\n")
            replies = io.StringIO()
            module.serve_mcp(session, requests, replies)
            values = [json.loads(line) for line in replies.getvalue().splitlines()]
            assert "snap_to_all" in {item["name"] for item in values[1]["result"]["tools"]}
            assert not values[2]["result"]["isError"]
            state = json.loads(values[2]["result"]["content"][0]["text"])
            assert state["snap_enabled"] and not state["snap_grid"] and state["snap_layers"]
            try:
                module._validate_tool("snap_to_all", {"grid_visible": "yes"})
            except ValueError:
                pass
            else:
                raise AssertionError("MCP accepted a non-boolean grid visibility")


if __name__ == "__main__":
    main()
