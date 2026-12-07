"""Exercise independent-sequence navigation and atomic moves through Python and MCP."""
import importlib.util
import io
import json
from pathlib import Path
import subprocess
import sys
import tempfile


def main():
    worker, fixture, resources, module_path = map(Path, sys.argv[1:5])
    spec = importlib.util.spec_from_file_location("congregation_sequence_agent", module_path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    with tempfile.TemporaryDirectory(dir=resources) as directory:
        root = Path(directory)
        source = root / "sequence.iisc"
        subprocess.run([str(fixture), "--fixture", str(root), str(source)], check=True)
        original = source.read_bytes()
        with module.MaskSession(command=[str(worker), "--serve", str(root)]) as session:
            session.open(source)
            initial = session.sequence_state(maximum_items=4096)
            revision = initial["revision"]
            assert session.sequence_gap_neighbor(0, scope="sequence", direction="next", maximum_items=4096) == {
                "sequence_id": "sequence", "frame": 20, "revision": revision}
            assert session.sequence_gap_neighbor(50, scope="tracks", direction="previous", track_ids=["video"],
                                                 maximum_items=4096)["frame"] == 40
            session.set_timeline_snap(True)
            snap = session.sequence_snap_position(29.8, pixels_per_frame=10, tolerance=3, maximum_items=4096)
            assert snap == {"sequence_id": "sequence", "position": 30.0, "matched": True, "revision": revision}
            session.set_timeline_snap(False)
            assert not session.sequence_snap_position(29.8, pixels_per_frame=10, tolerance=3,
                                                      maximum_items=4096)["matched"]
            session.set_timeline_snap(True)
            result = session.sequence_move_clips(["a"], 9.8, pixels_per_frame=10, tolerance=3, playhead_frame=60,
                                                 maximum_items=4096, linked=True, expected_revision=revision)
            assert result["delta_ticks"] == 10 and result["snapped_frame"] == 30 and result["revision"] != revision
            moved = session.sequence_state(maximum_items=4096)
            positions = {clip["id"]: clip["start_ticks"] for track in moved["tracks"] for clip in track["clips"]}
            assert positions == {"a": 20, "b": 30, "c": 20}
            session.undo()
            restored = session.sequence_state(maximum_items=4096)
            positions = {clip["id"]: clip["start_ticks"] for track in restored["tracks"] for clip in track["clips"]}
            assert positions == {"a": 10, "b": 30, "c": 10}
            session.set_timeline_snap(False)
            overwritten = session.sequence_move_clips(["a"], 15, pixels_per_frame=10, tolerance=3,
                playhead_frame=60, maximum_items=4096, overwrite=True)
            overwritten_state = session.sequence_state(maximum_items=4096)
            positions = {clip["id"]: clip["start_ticks"] for track in overwritten_state["tracks"]
                         for clip in track["clips"]}
            assert positions == {"a": 25, "b": 35, "c": 10} and overwritten["delta_ticks"] == 15
            session.undo()
            session.set_timeline_snap(True)
            # Redo the original move after the overwrite transaction was undone.
            result = session.sequence_move_clips(["a"], 9.8, pixels_per_frame=10, tolerance=3, playhead_frame=60,
                                                 maximum_items=4096, linked=True)
            session.undo()
            session.redo()
            assert session.sequence_state(maximum_items=4096)["tracks"][0]["clips"][0]["start_ticks"] == 20
            previous_revision = session.sequence_state(maximum_items=4096)["revision"]
            vertical = session.sequence_move_clips(["a"], 0, pixels_per_frame=10, tolerance=3,
                playhead_frame=60, maximum_items=4096, linked=True, expected_revision=previous_revision,
                source_track_id="video", destination_track_id="video2")
            assert vertical["delta_ticks"] == 0 and vertical["revision"] != previous_revision
            assert vertical["track_destinations"] == [{"source_track_id": "video", "destination_track_id": "video2"}]
            by_track = {track["id"]: {clip["id"] for clip in track["clips"]}
                        for track in session.sequence_state(maximum_items=4096)["tracks"]}
            assert by_track == {"video": {"b"}, "video2": {"a"}, "audio": {"c"}}
            session.undo()
            assert {clip["id"] for clip in session.sequence_state(maximum_items=4096)["tracks"][0]["clips"]} == {"a", "b"}
            session.redo()
            for call in (
                lambda: session.sequence_gap_neighbor(0, scope="tracks", direction="next", track_ids=["missing"], maximum_items=4096),
                lambda: session.sequence_move_clips(["a"], 5, pixels_per_frame=10, tolerance=3, playhead_frame=60,
                                                    maximum_items=4096, expected_revision=revision),
                lambda: session.sequence_snap_position(1, pixels_per_frame=0, tolerance=3, maximum_items=4096),
                lambda: session.sequence_move_clips(["a"], 0, pixels_per_frame=10, tolerance=3, playhead_frame=60,
                    maximum_items=4096, source_track_id="video2", destination_track_id="audio"),
                lambda: session.sequence_move_clips(["a"], 0, pixels_per_frame=10, tolerance=3, playhead_frame=60,
                    maximum_items=4096, source_track_id="video2"),
            ):
                try:
                    call()
                except (RuntimeError, ValueError):
                    pass
                else:
                    raise AssertionError("an invalid or stale sequence request was accepted")
            requests = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 2, "method": "tools/list", "params": {}},
                {"jsonrpc": "2.0", "id": 3, "method": "tools/call", "params": {
                    "name": "sequence_gap_neighbor", "arguments": {"frame": 0, "scope": "sequence",
                        "direction": "next", "maximum_items": 4096}}},
                {"jsonrpc": "2.0", "id": 4, "method": "tools/call", "params": {
                    "name": "sequence_snap_position", "arguments": {"position": 39.8, "pixels_per_frame": 10,
                        "tolerance": 3, "maximum_items": 4096}}},
                {"jsonrpc": "2.0", "id": 5, "method": "tools/call", "params": {
                    "name": "sequence_move_clips", "arguments": {"clip_ids": ["a"], "delta_frames": 0,
                        "pixels_per_frame": 10, "tolerance": 0, "playhead_frame": 60,
                        "maximum_items": 4096, "linked": True}}},
                {"jsonrpc": "2.0", "id": 6, "method": "tools/call", "params": {
                    "name": "sequence_move_clips", "arguments": {"clip_ids": ["a"], "delta_frames": 0,
                        "pixels_per_frame": 10, "tolerance": 3, "playhead_frame": 60,
                        "maximum_items": 4096, "linked": True, "source_track_id": "video2",
                        "destination_track_id": "video"}}},
            ]) + "\n")
            replies = io.StringIO()
            module.serve_mcp(session, requests, replies)
            values = [json.loads(line) for line in replies.getvalue().splitlines()]
            names = {item["name"] for item in values[1]["result"]["tools"]}
            assert {"sequence_gap_neighbor", "sequence_snap_position", "sequence_move_clips"} <= names
            move_tool = next(item for item in values[1]["result"]["tools"] if item["name"] == "sequence_move_clips")
            assert {"source_track_id", "destination_track_id", "overwrite"} <= move_tool["inputSchema"]["properties"].keys()
            assert all(not reply["result"]["isError"] for reply in values[2:])
            assert json.loads(values[3]["result"]["content"][0]["text"])["position"] == 40
            assert json.loads(values[4]["result"]["content"][0]["text"])["delta_ticks"] == 0
            assert json.loads(values[5]["result"]["content"][0]["text"])["track_destinations"] == [
                {"source_track_id": "video2", "destination_track_id": "video"}]
        assert source.read_bytes() == original
    print("SEQUENCE_MOVE_NAVIGATION_AGENT_OK")


if __name__ == "__main__":
    main()
