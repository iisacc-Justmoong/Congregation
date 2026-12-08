"""Check time-ranged sequence effects through the Python and MCP entry points."""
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
        source = root / "timed-effects.iisc"
        subprocess.run([str(fixture), "--fixture", str(root), str(source)], check=True)
        original = source.read_bytes()
        with module.MaskSession(command=[str(worker), "--serve", str(root)]) as session:
            session.open(source)
            options = dict(maximum_items=4096, maximum_matches=128, maximum_media_bytes=1048576,
                           maximum_input_bytes=1048576, maximum_frame_pixels=25, maximum_total_pixels=4096,
                           maximum_output_pixels=25, maximum_video_frames=0, maximum_video_decoded_bytes=0,
                           maximum_video_packets=0, track_order="first_is_bottom", crop_units="pixels",
                           skew_units="factor")
            assert session.sequence_render_frame(3, **options)["pixels_argb"][0] == 0xff000000
            assert session.sequence_render_frame(4, **options)["pixels_argb"][0] == 0xffffffff
            args = dict(resource_directory=resources, start_frame=0, end_frame=12)
            assert session.sequence_cache("render_effects", **args)["cached_frames"] == 4
            assert session.sequence_cache("frame", frame=4, maximum_pixels=25)["pixels_argb"][0] == 0xffffffff
            try:
                session.sequence_cache("frame", frame=3, maximum_pixels=25)
            except RuntimeError:
                pass
            else:
                raise AssertionError("effects-only rendering cached an inactive frame")
            session.sequence_cache("clear")
            messages = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 2, "method": "tools/call", "params": {
                    "name": "sequence_cache", "arguments": {
                        "operation": "render_effects", "resource_directory": str(resources),
                        "start_frame": 0, "end_frame": 12}}},
            ]) + "\n")
            responses = io.StringIO()
            module.serve_mcp(session, messages, responses)
            result = json.loads(responses.getvalue().splitlines()[-1])["result"]
            assert not result["isError"]
            assert json.loads(result["content"][0]["text"])["cached_frames"] == 4
        assert source.read_bytes() == original
    print("SEQUENCE_TIMED_EFFECTS_AGENT_OK")


if __name__ == "__main__":
    main()
