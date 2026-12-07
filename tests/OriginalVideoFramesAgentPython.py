"""Exercise source-video frame edits through a private Python/MCP worker."""

import importlib.util
import io
import json
import subprocess
import sys
import tempfile
from pathlib import Path


def main():
    worker, fixture, resources, module_path = map(Path, sys.argv[1:5])
    spec = importlib.util.spec_from_file_location("congregation_mask", module_path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    with tempfile.TemporaryDirectory(dir=resources) as directory:
        root = Path(directory)
        source = root / "source.iisc"
        subprocess.run([str(fixture), "--fixture", directory, str(source)], check=True)
        original = source.read_bytes()
        with module.MaskSession(command=[str(worker), "--serve", directory]) as session:
            session.open(source)
            session.select_layers(["video"], "video")
            for operation in ("insert", "duplicate", "delete"):
                state = session.state()
                try:
                    session.edit_video_frame(operation, 3, expected_revision=state["revision"] + 1)
                except RuntimeError:
                    pass
                else:
                    raise AssertionError("A stale source-video edit was accepted")
                if operation == "delete":
                    requests = io.StringIO("\n".join(json.dumps(item) for item in [
                        {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {}},
                        {"jsonrpc": "2.0", "id": 2, "method": "tools/call", "params": {
                            "name": "edit_video_frame", "arguments": {"operation": operation, "frame": 3}}},
                    ]) + "\n")
                    replies = io.StringIO()
                    module.serve_mcp(session, requests, replies)
                    assert not json.loads(replies.getvalue().splitlines()[-1])["result"]["isError"]
                else:
                    session.edit_video_frame(operation, 3, expected_revision=state["revision"],
                                             expected_generation=state["history_generation"])
                output = root / (operation + ".iisc")
                session.save_copy(output)
                subprocess.run([str(fixture), "--inspect", str(output), operation], check=True)
                session.undo()
                session.redo()
                output = root / (operation + "-redo.iisc")
                session.save_copy(output)
                subprocess.run([str(fixture), "--inspect", str(output), operation], check=True)
                session.undo()
        assert source.read_bytes() == original
    print("ORIGINAL_VIDEO_FRAMES_AGENT_GREEN")


if __name__ == "__main__":
    main()
