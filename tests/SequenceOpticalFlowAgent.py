"""Verify optical-flow rendering and bounded policies through Python and MCP."""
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
        source = root / "flow.iisc"
        subprocess.run([str(fixture), "--fixture", str(root), str(source)], check=True)
        original = source.read_bytes()
        render_policy = json.loads((resources / "sequence-render-policy.json").read_text())
        render_policy.update(optical_flow_search_radius=2, optical_flow_patch_radius=1,
                             optical_flow_strip_rows=2, optical_flow_maximum_comparisons=1000000)
        (root / "sequence-render-policy.json").write_text(json.dumps(render_policy))
        optical_flow = dict(search_radius=2, patch_radius=1, strip_rows=2, maximum_comparisons=1000000)
        arguments = dict(frame=1, maximum_items=4096, maximum_matches=128, maximum_media_bytes=4096,
                         maximum_input_bytes=4096, maximum_frame_pixels=64, maximum_total_pixels=4096,
                         maximum_output_pixels=64, maximum_video_frames=0, maximum_video_decoded_bytes=0,
                         maximum_video_packets=0, track_order="first_is_bottom", crop_units="percent",
                         skew_units="degrees", optical_flow=optical_flow)
        with module.MaskSession(command=[str(worker), "--serve", str(root)]) as session:
            session.open(source)
            try:
                session.sequence_render_frame(**{key: value for key, value in arguments.items() if key != "optical_flow"})
            except RuntimeError as error:
                assert "optical flow" in str(error).lower()
            else:
                raise AssertionError("optical-flow frame was accepted without an explicit policy")
            image = session.sequence_render_frame(**arguments)["pixels_argb"]
            assert len(image) == 35
            try:
                session.sequence_render_frame(**dict(arguments, optical_flow=dict(optical_flow, maximum_comparisons=1)))
            except RuntimeError as error:
                assert "budget" in str(error).lower()
            else:
                raise AssertionError("optical-flow comparison budget was ignored")
            try:
                session.sequence_render_frame(**dict(arguments, optical_flow=dict(optical_flow, search_radius=True)))
            except ValueError:
                pass
            else:
                raise AssertionError("a boolean optical-flow radius was accepted")
            session.sequence_cache("render", resource_directory=root, start_frame=1, end_frame=2)
            assert session.sequence_cache("frame", frame=1, maximum_pixels=35)["pixels_argb"] == image
            messages = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 2, "method": "tools/call", "params": {
                    "name": "sequence_render_frame", "arguments": arguments}},
            ]) + "\n")
            responses = io.StringIO()
            module.serve_mcp(session, messages, responses)
            result = json.loads(responses.getvalue().splitlines()[-1])["result"]
            assert not result["isError"]
            assert json.loads(result["content"][0]["text"])["pixels_argb"] == image
        assert source.read_bytes() == original
    print("SEQUENCE_OPTICAL_FLOW_AGENT_OK")


if __name__ == "__main__":
    main()
