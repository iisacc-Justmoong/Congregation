"""Exercise nested caption and transition rendering through Python and MCP."""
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
        source = root / "nested-video.iisc"
        subprocess.run([str(fixture), "--fixture", str(root), str(source)], check=True)
        original = source.read_bytes()
        with module.MaskSession(command=[str(worker), "--serve", str(root)]) as session:
            session.open(source)
            state = session.sequence_frame_sources(6, maximum_items=4096, maximum_matches=128,
                                                   maximum_media_bytes=4096)
            assert [(row["sequence_id"], row["frame"]) for row in state["nested_frames"]] == [
                ("middle", 6), ("child", 6)]
            caption, = state["captions"]
            assert (caption["sequence_id"], caption["track_id"], caption["clip_id"],
                    caption["sequence_width"], caption["sequence_height"]) == (
                        "child", "child-subtitle", "child-caption", 2, 2)
            bitmap = dict(sequence_id="child", track_id="child-subtitle", clip_id="child-caption",
                          x=0, y=0, width=1, height=1, pixels_argb=[0xffffffff])
            arguments = dict(frame=6, maximum_items=4096, maximum_matches=128, maximum_media_bytes=4096,
                             maximum_input_bytes=4096, maximum_frame_pixels=16, maximum_total_pixels=4096,
                             maximum_output_pixels=16, maximum_video_frames=0, maximum_video_decoded_bytes=0,
                             maximum_video_packets=0, track_order="first_is_bottom", crop_units="percent",
                             skew_units="degrees", caption_bitmaps=[bitmap])
            image = session.sequence_render_frame(**arguments)["pixels_argb"]
            assert image[0] == 0 and image[1] == 0xffffffff
            assert abs(((image[2] >> 16) & 255) - 128) <= 1 and abs((image[2] & 255) - 128) <= 1
            try:
                session.sequence_render_frame(**dict(arguments, caption_bitmaps=[
                    {key: value for key, value in bitmap.items() if key != "sequence_id"}]))
            except RuntimeError as error:
                assert "caption" in str(error).lower()
            else:
                raise AssertionError("a root bitmap was incorrectly accepted as a child caption")
            session.sequence_cache("render", resource_directory=resources, start_frame=6, end_frame=7,
                                   caption_bitmaps=[bitmap])
            assert session.sequence_cache("frame", frame=6, maximum_pixels=6)["pixels_argb"] == image
            messages = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 2, "method": "tools/call", "params": {
                    "name": "sequence_frame_sources", "arguments": {
                        "frame": 6, "maximum_items": 4096, "maximum_matches": 128,
                        "maximum_media_bytes": 4096}}},
            ]) + "\n")
            responses = io.StringIO()
            module.serve_mcp(session, messages, responses)
            result = json.loads(responses.getvalue().splitlines()[-1])["result"]
            assert not result["isError"]
            assert json.loads(result["content"][0]["text"])["captions"][0]["sequence_id"] == "child"
        assert source.read_bytes() == original
    print("SEQUENCE_NESTED_VIDEO_AGENT_OK")


if __name__ == "__main__":
    main()
