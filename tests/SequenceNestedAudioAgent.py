"""Render a document-owned nested audio mix through Python and MCP."""
import importlib.util
import io
import json
from pathlib import Path
import subprocess
import sys
import tempfile


def main():
    worker, fixture, scratch, module_path, resources = map(Path, sys.argv[1:6])
    spec = importlib.util.spec_from_file_location("congregation_mask", module_path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    with tempfile.TemporaryDirectory(dir=scratch) as directory:
        root = Path(directory)
        source = root / "nested-audio.iisc"
        subprocess.run([str(fixture), "--fixture", str(root), str(source)], check=True)
        original = source.read_bytes()
        with module.MaskSession(command=[str(worker), "--serve", str(root)]) as session:
            session.open(source)
            state = session.sequence_cache("render_audio", resource_directory=resources)
            assert state["cached_audio_previews"] == 1
            audio = session.sequence_cache("audio", maximum_samples=256)
            assert (audio["sample_rate"], audio["channels"], len(audio["samples"])) == (8000, 2, 160)
            assert abs(audio["samples"][0]) < 0.00002
            assert abs(audio["samples"][-2] - 0.45703125) < 0.00002
            assert abs(audio["samples"][-1] - 0.609375) < 0.00002
            messages = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 2, "method": "tools/call", "params": {
                    "name": "sequence_cache", "arguments": {
                        "operation": "render_audio", "resource_directory": str(resources)}}},
            ]) + "\n")
            responses = io.StringIO()
            module.serve_mcp(session, messages, responses)
            result = json.loads(responses.getvalue().splitlines()[-1])["result"]
            assert not result["isError"]
            assert json.loads(result["content"][0]["text"])["cached_audio_previews"] == 2
        assert source.read_bytes() == original
    print("SEQUENCE_NESTED_AUDIO_AGENT_OK")


if __name__ == "__main__":
    main()
