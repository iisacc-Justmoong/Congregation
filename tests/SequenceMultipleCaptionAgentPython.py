"""Exercise concurrent captions and cache input identity through Python and MCP."""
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
        source = root / "multi-captions.iisc"
        subprocess.run([fixture, "--fixture", root, source], check=True)
        with module.MaskSession(command=[str(worker), "--serve", str(root)]) as session:
            session.open(source)
            observed = session.sequence_frame_sources(15, maximum_items=1024, maximum_matches=64,
                                                      maximum_media_bytes=1024)
            assert [(row["track_id"], row["clip_id"]) for row in observed["captions"]] == [
                ("track-a", "caption-a"), ("track-b", "caption-b")]
            a = dict(track_id="track-a", clip_id="caption-a", x=0, y=0, width=1, height=1,
                     pixels_argb=[0xffff0000])
            b = dict(track_id="track-b", clip_id="caption-b", x=1, y=1, width=1, height=1,
                     pixels_argb=[0xff0000ff])
            arguments = dict(frame=15, maximum_items=1024, maximum_matches=64, maximum_media_bytes=1024,
                             maximum_input_bytes=1024, maximum_frame_pixels=4, maximum_total_pixels=64,
                             maximum_output_pixels=4, maximum_video_frames=0, maximum_video_decoded_bytes=0,
                             maximum_video_packets=0, track_order="first_is_bottom", crop_units="pixels",
                             skew_units="factor", expected_revision=observed["revision"])
            assert session.sequence_render_frame(**arguments, caption_bitmaps=[a, b])["pixels_argb"] == [
                0xffff0000, 0, 0, 0xff0000ff]
            try:
                session.sequence_render_frame(**arguments, caption_bitmaps=[a])
            except RuntimeError as error:
                assert "caption raster" in str(error).lower()
            else:
                raise AssertionError("a missing concurrent caption raster was ignored")
            try:
                session.sequence_render_frame(**arguments, caption_bitmaps=[a, a])
            except RuntimeError as error:
                assert "duplicate" in str(error).lower()
            else:
                raise AssertionError("duplicate caption raster identities were accepted")
            for invalid in ([dict(a, pixels_argb=[True])], [dict(a, width=0)], [dict(a, unexpected=1)]):
                try:
                    session.sequence_render_frame(**arguments, caption_bitmaps=invalid)
                except ValueError:
                    pass
                else:
                    raise AssertionError("an invalid nested caption bitmap passed schema validation")
            cache_args = dict(resource_directory=resources, start_frame=15, end_frame=16,
                              caption_bitmaps=[a, b], expected_revision=observed["revision"])
            session.sequence_cache("render", **cache_args)
            assert session.sequence_cache("frame", frame=15, maximum_pixels=4)["pixels_argb"] == [
                0xffff0000, 0, 0, 0xff0000ff]
            session.sequence_cache("render", **dict(cache_args, caption_bitmaps=[b, a]))
            session.sequence_cache("render", **dict(cache_args, start_frame=16, end_frame=17))
            alternate = root / "alternate-policy"
            alternate.mkdir()
            policy = json.loads((resources / "sequence-render-policy.json").read_text())
            policy["track_order"] = "first_is_top"
            (alternate / "sequence-render-policy.json").write_text(json.dumps(policy))
            try:
                session.sequence_cache("render", **dict(cache_args, resource_directory=alternate))
            except RuntimeError as error:
                assert "clear" in str(error).lower()
            else:
                raise AssertionError("a changed render policy reused a stale cache entry")
            changed = dict(a, pixels_argb=[0xff00ff00])
            try:
                session.sequence_cache("render", **dict(cache_args, caption_bitmaps=[changed, b]))
            except RuntimeError as error:
                assert "clear" in str(error).lower()
            else:
                raise AssertionError("changed caption pixels reused a stale cache entry")
            assert session.sequence_cache("frame", frame=15, maximum_pixels=4)["pixels_argb"][0] == 0xffff0000
            session.sequence_cache("clear", start_frame=15, end_frame=16)
            try:
                session.sequence_cache("render", **dict(cache_args, caption_bitmaps=[changed, b]))
            except RuntimeError as error:
                assert "clear" in str(error).lower()
            else:
                raise AssertionError("a partial clear lost the remaining cache input identity")
            session.sequence_cache("clear", start_frame=16, end_frame=17)
            session.sequence_cache("render", **dict(cache_args, caption_bitmaps=[changed, b]))
            assert session.sequence_cache("frame", frame=15, maximum_pixels=4)["pixels_argb"][0] == 0xff00ff00
            messages = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 2, "method": "tools/call", "params": {
                    "name": "sequence_render_frame", "arguments": {**arguments, "caption_bitmaps": [a, b]}}},
                {"jsonrpc": "2.0", "id": 3, "method": "tools/call", "params": {
                    "name": "sequence_cache", "arguments": {"operation": "render", "resource_directory": str(resources),
                        "start_frame": 16, "end_frame": 17, "caption_bitmaps": [changed, b]}}},
            ]) + "\n")
            responses = io.StringIO()
            module.serve_mcp(session, messages, responses)
            replies = [json.loads(line) for line in responses.getvalue().splitlines()]
            assert not replies[1]["result"]["isError"] and not replies[2]["result"]["isError"]
            assert json.loads(replies[1]["result"]["content"][0]["text"])["pixels_argb"] == [
                0xffff0000, 0, 0, 0xff0000ff]
    print("SEQUENCE_MULTIPLE_CAPTION_AGENT_OK")


if __name__ == "__main__":
    main()
