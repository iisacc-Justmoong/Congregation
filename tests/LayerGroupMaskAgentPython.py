"""Exercise group mask ownership through the native agent, Python, and MCP."""

import importlib.util
import io
import json
from pathlib import Path
import subprocess
import sys
import tempfile


def group(state):
    """Return the one group whose identity belongs to this test."""
    return next(row for row in state["groups"] if row["id"] == "mask-group")


def main():
    worker, resources, module_path = map(Path, sys.argv[1:4])
    spec = importlib.util.spec_from_file_location("congregation_mask", module_path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    with tempfile.TemporaryDirectory(dir=resources) as directory:
        root = Path(directory)
        original = root / "original.iisc"
        child = subprocess.check_output([worker, "--fixture", root, original], text=True).strip()
        with module.MaskSession(command=[str(worker), "--serve", str(root)]) as session:
            opened = session.open(original)
            initial_child_mask = next(row for row in opened["layers"] if row["id"] == child)["has_mask"]
            session.select_layer(child)
            session.group_layers("mask-group", "Mask Group")
            session.select_layer_nodes(["mask-group"], "mask-group")
            session.select_rectangle(1, 1, 10, 10)
            created = session.create_layer_mask(mode="reveal_selection")
            assert group(created)["has_mask"] and group(created)["mask_enabled"]
            assert next(row for row in created["layers"] if row["id"] == child)["has_mask"] == initial_child_mask
            assert not group(session.undo())["has_mask"]
            assert group(session.redo())["has_mask"]
            session.select_layer_nodes(["mask-group"], "mask-group")
            requests = io.StringIO("\n".join(json.dumps(row) for row in [
                {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 2, "method": "tools/call", "params": {
                    "name": "set_layer_mask_enabled", "arguments": {"enabled": False}}},
                {"jsonrpc": "2.0", "id": 3, "method": "tools/call", "params": {
                    "name": "remove_layer_mask", "arguments": {}}},
            ]) + "\n")
            replies = io.StringIO()
            module.serve_mcp(session, requests, replies)
            results = [json.loads(row) for row in replies.getvalue().splitlines()]
            assert [row["id"] for row in results] == [1, 2, 3]
            assert all(not row["result"]["isError"] for row in results[1:])
            current = session.state()
            assert not group(current)["has_mask"]
            assert next(row for row in current["layers"] if row["id"] == child)["has_mask"] == initial_child_mask
            restored = session.undo()
            assert group(restored)["has_mask"] and not group(restored)["mask_enabled"]
            session.save(root / "group-mask.iisc")
        with module.MaskSession(command=[str(worker), "--serve", str(root)]) as reopened:
            saved = reopened.open(root / "group-mask.iisc")
            assert group(saved)["has_mask"] and not group(saved)["mask_enabled"]
            assert next(row for row in saved["layers"] if row["id"] == child)["has_mask"] == initial_child_mask
    print("LAYER_GROUP_MASK_AGENT_OK")


if __name__ == "__main__":
    main()
