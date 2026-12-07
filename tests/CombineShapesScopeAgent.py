"""Exercise grouped artboard shapes through the isolated Python/MCP worker."""
import importlib.util
import io
import json
from pathlib import Path
import subprocess
import sys
import tempfile


def main():
    worker, fixture, resources, module_path = map(Path, sys.argv[1:5])
    spec = importlib.util.spec_from_file_location("congregation_mask", module_path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    with tempfile.TemporaryDirectory(dir=resources) as directory:
        root = Path(directory)
        source, result = root / "source.iisc", root / "result.iisc"
        subprocess.run([str(fixture), "--fixture", directory, str(source)], check=True)
        original = source.read_bytes()
        with module.MaskSession(command=[str(worker), "--serve", directory]) as session:
            session.open(source)
            selected = session.select_layers(["left", "right"], "right")
            requests = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 2, "method": "tools/call", "params": {
                    "name": "combine_shapes", "arguments": {"operation": "union",
                    "expected_revision": selected["revision"]}}},
            ]) + "\n")
            replies = io.StringIO()
            module.serve_mcp(session, requests, replies)
            assert not json.loads(replies.getvalue().splitlines()[-1])["result"]["isError"]
            session.save_copy(result)
            subprocess.run([str(fixture), "--inspect", str(result)], check=True)
            session.undo()
        assert source.read_bytes() == original
    print("COMBINE_SHAPES_SCOPE_AGENT_OK")


if __name__ == "__main__":
    main()
