"""Verify isolated Python and MCP sampled-brush operations without a window."""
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
            session.create_document(8, 8)
            session.render_clouds("clouds", 0xff000000, 0xffffffff, 1)
            session.select_rectangle(1, 1, 5, 5)
            revision = session.call("state")["revision"]
            catalog = session.define_brush_preset("sample", "Sample", frame=0)
            assert len(catalog["entries"]) == 1 and catalog["generation"] == 2
            assert session.select_brush_preset("sample")["selected_id"] == "sample"
            assert session.call("state")["revision"] == revision
            requests = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 2, "method": "tools/list", "params": {}},
                {"jsonrpc": "2.0", "id": 3, "method": "tools/call", "params": {
                    "name": "brush_preset_catalog", "arguments": {}}},
                {"jsonrpc": "2.0", "id": 4, "method": "tools/call", "params": {
                    "name": "define_brush_preset", "arguments": {"id": "second", "name": "Second", "frame": 0}}},
                {"jsonrpc": "2.0", "id": 5, "method": "tools/call", "params": {
                    "name": "select_brush_preset", "arguments": {"id": "second"}}},
            ]) + "\n")
            replies = io.StringIO()
            module.serve_mcp(session, requests, replies)
            values = [json.loads(line) for line in replies.getvalue().splitlines()]
            names = {item["name"] for item in values[1]["result"]["tools"]}
            assert {"brush_preset_catalog", "define_brush_preset", "select_brush_preset"} <= names
            assert all(not item["result"]["isError"] for item in values[2:])
            assert json.loads(values[4]["result"]["content"][0]["text"])["selected_id"] == "second"
            assert session.call("state")["revision"] == revision


if __name__ == "__main__":
    main()
