"""Verify independent Python and MCP pattern requests without opening a GUI."""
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
            initial = session.call("state")
            catalog = session.define_pattern_preset("sample", "Sample", frame=0)
            assert len(catalog["entries"]) == 1 and catalog["generation"] == 2
            assert session.call("state")["revision"] == initial["revision"]
            applied = session.apply_pattern_preset("sample", frame=0,
                                                   expected_revision=initial["revision"])
            assert len(applied["layers"]) == len(initial["layers"]) + 1
            requests = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 2, "method": "tools/list", "params": {}},
                {"jsonrpc": "2.0", "id": 3, "method": "tools/call", "params": {
                    "name": "pattern_preset_catalog", "arguments": {}}},
                {"jsonrpc": "2.0", "id": 4, "method": "tools/call", "params": {
                    "name": "define_pattern_preset", "arguments": {"id": "second", "name": "Second", "frame": 0}}},
                {"jsonrpc": "2.0", "id": 5, "method": "tools/call", "params": {
                    "name": "apply_pattern_preset", "arguments": {"id": "second", "frame": 0}}},
            ]) + "\n")
            replies = io.StringIO()
            module.serve_mcp(session, requests, replies)
            values = [json.loads(line) for line in replies.getvalue().splitlines()]
            names = {item["name"] for item in values[1]["result"]["tools"]}
            assert {"pattern_preset_catalog", "define_pattern_preset", "apply_pattern_preset"} <= names
            assert all(not item["result"]["isError"] for item in values[2:])
            assert len(json.loads(values[4]["result"]["content"][0]["text"])["layers"]) == len(initial["layers"]) + 2


if __name__ == "__main__":
    main()
