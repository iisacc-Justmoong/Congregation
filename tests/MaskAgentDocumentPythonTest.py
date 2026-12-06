"""Verify Python and MCP document commands against the native test worker."""
import importlib.util
import io
import json
from pathlib import Path
import subprocess
import sys
import tempfile


def main():
    worker, resources, module_path = map(Path, sys.argv[1:4])
    spec = importlib.util.spec_from_file_location("congregation_mask", module_path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    with tempfile.TemporaryDirectory(dir=resources) as directory:
        root = Path(directory)
        first, second = root / "first.iisc", root / "second.iisc"
        layer = subprocess.check_output([worker, "--fixture", root, first], text=True).strip()
        subprocess.check_output([worker, "--fixture", root, second], text=True)
        with module.MaskSession(command=[str(worker), "--serve", str(root)]) as session:
            session.open(first)
            first_id = session.document_state()["active"]
            session.rename_layer(layer, "Edited in Python")
            session.open(second)
            snapshot = session.document_state()
            assert len(snapshot["documents"]) == 2 and snapshot["active"] != first_id
            session.activate_document(first_id)
            assert session.call("state")["can_undo"]
            pending = session.close_document(first_id)
            assert pending["effect"]["kind"] == "decide_close"
            requests = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 2, "method": "tools/call", "params": {
                    "name": "decide_document_close", "arguments": {
                        "token": pending["effect"]["token"], "decision": "discard"}}},
                {"jsonrpc": "2.0", "id": 3, "method": "tools/call", "params": {
                    "name": "document_state", "arguments": {}}},
            ]) + "\n")
            replies = io.StringIO()
            module.serve_mcp(session, requests, replies)
            values = [json.loads(line) for line in replies.getvalue().splitlines()]
            assert not values[1]["result"]["isError"] and not values[2]["result"]["isError"]
            state = json.loads(values[2]["result"]["content"][0]["text"])
            assert len(state["documents"]) == 1 and state["documents"][0]["id"] != first_id
            alias = root / "first.png"
            alias.hardlink_to(first)
            try:
                session.open_as(alias, "png")
            except RuntimeError:
                pass
            else:
                raise AssertionError("Python accepted a mismatched explicit decoder")
            session.open_as(alias, "iisc")
            assert len(session.document_state()["documents"]) == 2
            requests = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 4, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 5, "method": "tools/call", "params": {
                    "name": "open_as", "arguments": {"path": str(alias), "format": "iisc"}}},
            ]) + "\n")
            replies = io.StringIO()
            module.serve_mcp(session, requests, replies)
            assert not json.loads(replies.getvalue().splitlines()[1])["result"]["isError"]
            copied = session.duplicate_document("복사본", merge_visible=True)
            assert len(copied["documents"]) == 3 and copied["documents"][-1]["name"] == "복사본"
            requests = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 6, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 7, "method": "tools/call", "params": {
                    "name": "duplicate_document", "arguments": {"name": "MCP copy", "merge_visible": False}}},
            ]) + "\n")
            replies = io.StringIO()
            module.serve_mcp(session, requests, replies)
            assert not json.loads(replies.getvalue().splitlines()[1])["result"]["isError"]
            assert len(session.document_state()["documents"]) == 4
            assert len(session.pixel_ratio_catalog()["entries"]) == 8
            ratios = session.define_pixel_ratio("python-ratio", "Python 비율", "1.25")
            assert len(ratios["entries"]) == 9
            applied = session.apply_pixel_ratio("python-ratio")
            assert (applied["pixel_aspect_numerator"], applied["pixel_aspect_denominator"]) == (5, 4)
            requests = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 8, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 9, "method": "tools/call", "params": {
                    "name": "delete_pixel_ratio", "arguments": {"id": "python-ratio"}}},
                {"jsonrpc": "2.0", "id": 10, "method": "tools/call", "params": {
                    "name": "reset_pixel_ratios", "arguments": {"mode": "append"}}},
                {"jsonrpc": "2.0", "id": 11, "method": "tools/call", "params": {
                    "name": "pixel_ratio_catalog", "arguments": {}}},
            ]) + "\n")
            replies = io.StringIO()
            module.serve_mcp(session, requests, replies)
            values = [json.loads(line) for line in replies.getvalue().splitlines()]
            assert all(not value["result"]["isError"] for value in values[1:])
            assert len(json.loads(values[3]["result"]["content"][0]["text"])["entries"]) == 8
            assert session.call("state")["pixel_aspect_numerator"] == 5
            history_first = session.create_document(8, 8)["active"]
            session.rename_layer("paint-layer", "First history")
            session.create_document(8, 8)
            session.rename_layer("paint-layer", "Second history")
            requests = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 12, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 13, "method": "tools/call", "params": {
                    "name": "purge_histories", "arguments": {}}},
            ]) + "\n")
            replies = io.StringIO()
            module.serve_mcp(session, requests, replies)
            assert not json.loads(replies.getvalue().splitlines()[1])["result"]["isError"]
            assert not session.call("state")["can_undo"]
            session.activate_document(history_first)
            assert not session.call("state")["can_undo"], "MCP purge left another document's history"
            session.rename_layer("paint-layer", "Undo purge from Python")
            assert session.call("state")["can_undo"]
            assert not session.purge_undo()["can_undo"]
            session.rename_layer("paint-layer", "Undo purge from MCP")
            requests = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 14, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 15, "method": "tools/call", "params": {
                    "name": "purge_undo", "arguments": {}}},
            ]) + "\n")
            replies = io.StringIO()
            module.serve_mcp(session, requests, replies)
            assert not json.loads(replies.getvalue().splitlines()[1])["result"]["isError"]
            assert not session.call("state")["can_undo"]
            try:
                module._validate_tool("decide_document_close", {"token": True, "decision": "discard"})
            except ValueError:
                pass
            else:
                raise AssertionError("MCP accepted a boolean effect token")
    print("MASK_AGENT_DOCUMENT_PYTHON_OK")


if __name__ == "__main__":
    main()
