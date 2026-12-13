"""Verify explicit caption rasters through the isolated Python and MCP interfaces."""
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
        source = root / "captions.iisc"
        subprocess.run([fixture, "--fixture", root, source], check=True)
        with module.MaskSession(command=[str(worker), "--serve", str(root)]) as session:
            session.open(source)
            selected = session.sequence_frame_sources(15, maximum_items=1024, maximum_matches=64,
                                                       maximum_media_bytes=1024)
            assert [(c["track_id"], c["clip_id"], c["text"]) for c in selected["captions"]] == [
                ("captions", "first", "first")]
            arguments = dict(frame=15, maximum_items=1024, maximum_matches=64, maximum_media_bytes=1024,
                             maximum_input_bytes=1024, maximum_frame_pixels=4, maximum_total_pixels=64,
                             maximum_output_pixels=4, maximum_video_frames=0, maximum_video_decoded_bytes=0,
                             maximum_video_packets=0, track_order="first_is_bottom", crop_units="pixels",
                             skew_units="factor", expected_revision=selected["revision"])
            try:
                session.sequence_render_frame(**arguments)
            except RuntimeError as error:
                assert "caption raster" in str(error).lower()
            else:
                raise AssertionError("an active caption was silently omitted")
            bitmap = dict(caption_track_id="captions", caption_clip_id="first", caption_x=0, caption_y=0,
                          caption_width=1, caption_height=1, caption_pixels_argb=[0xffff0000])
            result = session.sequence_render_frame(**arguments, **bitmap)
            assert result["pixels_argb"] == [0xffff0000, 0, 0, 0]
            for invalid in (-1, 0x100000000):
                try:
                    session.sequence_render_frame(**arguments, **dict(bitmap, caption_pixels_argb=[invalid]))
                except (RuntimeError, ValueError):
                    pass
                else:
                    raise AssertionError("out-of-range caption pixel was accepted")
            messages = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 2, "method": "tools/call", "params": {
                    "name": "sequence_render_frame", "arguments": {**arguments, **bitmap}}},
            ]) + "\n")
            responses = io.StringIO()
            module.serve_mcp(session, messages, responses)
            reply = [json.loads(line) for line in responses.getvalue().splitlines()][1]
            assert not reply["result"]["isError"]
            assert json.loads(reply["result"]["content"][0]["text"])["pixels_argb"] == [0xffff0000, 0, 0, 0]
    print("SEQUENCE_CAPTION_RENDER_AGENT_OK")


if __name__ == "__main__":
    main()
