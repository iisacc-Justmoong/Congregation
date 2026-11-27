"""Exercise the Python session and MCP adapter against the native test server."""

import importlib.util
import io
import json
from pathlib import Path
import subprocess
import sys
import tempfile


def main():
    """Create an isolated document and call both agent-facing interfaces."""
    worker, resources, module_path = map(Path, sys.argv[1:])
    spec = importlib.util.spec_from_file_location("congregation_mask", module_path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    with tempfile.TemporaryDirectory(dir=resources) as directory:
        root = Path(directory)
        original, output = root / "original.iisc", root / "python.iisc"
        layer = subprocess.check_output([worker, "--fixture", root, original], text=True).strip()
        with module.MaskSession(command=[str(worker), "--serve", str(root)]) as session:
            opened = session.open(original)
            assert any(item["id"] == layer for item in opened["layers"])
            session.select_layer(layer)
            session.create_layer_mask()
            session.paint_layer_mask(4, 4, 10, 4, size=6, argb=0xFF000000)
            session.undo()
            session.redo()
            session.set_clipping_mask(True)
            assert session.state()["has_mask"] and session.state()["clipped"]
            session.save(output)
            assert output.is_file() and original.is_file()
            session.set_clipping_mask(False)
            session.save(output)
            assert not session.state()["clipped"]
            incoming = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {"protocolVersion": "2025-11-25", "capabilities": {}, "clientInfo": {"name": "test", "version": "1"}}},
                {"jsonrpc": "2.0", "method": "notifications/initialized"},
                {"jsonrpc": "2.0", "id": 2, "method": "tools/list"},
                {"jsonrpc": "2.0", "id": 3, "method": "tools/call", "params": {"name": "state", "arguments": {}}},
                {"jsonrpc": "2.0", "id": 4, "method": "tools/call", "params": {"name": "create_layer_mask", "arguments": {"frame": -1}}},
            ]) + "\n")
            outgoing = io.StringIO()
            module.serve_mcp(session, incoming, outgoing)
            replies = [json.loads(line) for line in outgoing.getvalue().splitlines()]
            assert [reply["id"] for reply in replies] == [1, 2, 3, 4]
            assert any(tool["name"] == "create_layer_mask" for tool in replies[1]["result"]["tools"])
            assert replies[2]["result"]["isError"] is False
            assert replies[3]["result"]["isError"] is True


if __name__ == "__main__":
    main()
