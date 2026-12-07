"""Exercise effects-only cache rendering through Python and MCP sessions."""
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
        source = root / "effects.iisc"
        subprocess.run([str(fixture), "--fixture", str(root), str(source)], check=True)
        original = source.read_bytes()
        bitmaps = [
            dict(track_id="captions", clip_id="first", x=0, y=0, width=1, height=1,
                 pixels_argb=[0xffff0000]),
            dict(track_id="captions", clip_id="second", x=1, y=1, width=1, height=1,
                 pixels_argb=[0xff0000ff]),
        ]
        args = dict(resource_directory=resources, start_frame=0, end_frame=10, caption_bitmaps=bitmaps)
        with module.MaskSession(command=[str(worker), "--serve", str(root)]) as session:
            session.open(source)
            state = session.sequence_cache("render_effects", **args)
            assert state["cached_frames"] == 4
            assert session.sequence_cache("frame", frame=1, maximum_pixels=4)["pixels_argb"][0] == 0xffff0000
            assert session.sequence_cache("frame", frame=6, maximum_pixels=4)["pixels_argb"][-1] == 0xff0000ff
            try:
                session.sequence_cache("frame", frame=4, maximum_pixels=4)
            except RuntimeError:
                pass
            else:
                raise AssertionError("effects-only rendering cached an unrelated gap")
            assert session.sequence_cache("render_effects", **args)["cached_frames"] == 4
            assert session.sequence_cache("render", **args)["cached_frames"] == 10
            session.sequence_cache("clear")
            messages = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 2, "method": "tools/call", "params": {
                    "name": "sequence_cache", "arguments": {
                        "operation": "render_effects", "resource_directory": str(resources),
                        "start_frame": 0, "end_frame": 10, "caption_bitmaps": bitmaps}}},
            ]) + "\n")
            responses = io.StringIO()
            module.serve_mcp(session, messages, responses)
            result = json.loads(responses.getvalue().splitlines()[-1])["result"]
            assert not result["isError"]
            assert json.loads(result["content"][0]["text"])["cached_frames"] == 4
        assert source.read_bytes() == original
    print("SEQUENCE_EFFECTS_RENDER_AGENT_OK")


if __name__ == "__main__":
    main()
