"""Check group mask filters through the independent Python and MCP sessions."""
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
        source = root / "source.iisc"
        child = subprocess.check_output([worker, "--fixture", root, source], text=True).strip()
        with module.MaskSession(command=[str(worker), "--serve", str(root)]) as session:
            session.open(source)
            session.select_layer(child)
            session.group_layers("group", "Group")
            session.select_layer_nodes(["group"], "group")
            initial = session.create_layer_mask(mode="reveal_all")
            filtered = session.adjust_image("invert", expected_revision=initial["revision"])
            assert filtered["revision"] > initial["revision"] and filtered["mask_selected"]
            assert not next(row for row in filtered["layers"] if row["id"] == child)["has_mask"]
            session.undo()
            session.redo()
            requests = io.StringIO("\n".join(json.dumps(row) for row in [
                {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 2, "method": "tools/call", "params": {
                    "name": "adjust_image", "arguments": {"operation": "invert"}}},
            ]) + "\n")
            responses = io.StringIO()
            module.serve_mcp(session, requests, responses)
            replies = [json.loads(line) for line in responses.getvalue().splitlines()]
            assert [reply["id"] for reply in replies] == [1, 2]
            assert not replies[1]["result"]["isError"]
            assert session.state()["mask_selected"]
    print("GROUP_MASK_FILTERS_AGENT_OK")


if __name__ == "__main__":
    main()
