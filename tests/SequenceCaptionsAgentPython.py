"""Exercise caption commands through the isolated Python and MCP sessions."""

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
            initial = session.sequence_state(maximum_items=1024)
            revision = initial["revision"]
            assert session.sequence_caption_neighbor(15, "next", maximum_items=1024)["frame"] == 30
            assert session.sequence_caption_neighbor(35, "previous", maximum_items=1024)["frame"] == 10
            assert session.sequence_caption_neighbor(60, "next", maximum_items=1024)["frame"] is None
            inserted = session.sequence_add_caption("captions", "new-caption", 20, "Draft",
                                                    duration_milliseconds=3000, maximum_items=1024,
                                                    expected_revision=revision)
            assert inserted["start_ticks"] == 20 and inserted["duration_ticks"] == 10
            try:
                session.sequence_add_caption("captions", "stale", 20, "Draft", duration_milliseconds=3000,
                                             maximum_items=1024, expected_revision=revision)
            except RuntimeError:
                pass
            else:
                raise AssertionError("stale caption edit succeeded")
            split = session.sequence_split_caption("captions", 25, "split", maximum_items=1024)
            assert split["left_clip_id"] == "new-caption" and split["right_clip_id"] == "split-clip-1"
            tracks = session.sequence_state(maximum_items=1024)["tracks"]
            clips = next(track for track in tracks if track["id"] == "captions")["clips"]
            assert [clip["display_label"] for clip in clips if clip["id"] in {"new-caption", "split-clip-1"}] == ["Draft", "Draft"]
            session.undo()
            session.undo()
            session.redo()
            session.undo()
            tracks = session.sequence_state(maximum_items=1024)["tracks"]
            assert [clip["id"] for clip in next(track for track in tracks if track["id"] == "captions")["clips"]] == ["first", "second", "third"]
            shown = session.sequence_caption_visibility("targeted", maximum_items=1024, track_ids=["captions"])
            assert shown["visible_track_ids"] == ["captions"]
            try:
                session.call("sequence_caption_visibility", mode="targeted", maximum_items=1024,
                             track_ids=["captions", "hidden"])
            except RuntimeError:
                pass
            else:
                raise AssertionError("multiple active caption tracks were accepted")
            tracks = session.sequence_state(maximum_items=1024)["tracks"]
            assert {item["id"] for item in tracks if item["timeline_visible"]} == {"captions"}

            messages = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 2, "method": "tools/call", "params": {
                    "name": "sequence_caption_neighbor", "arguments": {"frame": 15, "direction": "next", "maximum_items": 1024}}},
                {"jsonrpc": "2.0", "id": 3, "method": "tools/call", "params": {
                    "name": "sequence_caption_visibility", "arguments": {"mode": "hidden", "maximum_items": 1024}}},
                {"jsonrpc": "2.0", "id": 4, "method": "tools/call", "params": {
                    "name": "sequence_merge_captions", "arguments": {"clip_ids": ["first", "second"],
                        "maximum_items": 1024, "maximum_text_bytes": 1024}}},
            ]) + "\n")
            responses = io.StringIO()
            module.serve_mcp(session, messages, responses)
            replies = [json.loads(line) for line in responses.getvalue().splitlines()]
            assert [row["id"] for row in replies] == [1, 2, 3, 4]
            assert all(not row["result"]["isError"] for row in replies[1:])
            assert json.loads(replies[1]["result"]["content"][0]["text"])["frame"] == 30
            assert json.loads(replies[2]["result"]["content"][0]["text"])["visible_track_ids"] == []
            assert json.loads(replies[3]["result"]["content"][0]["text"])["clip_id"] == "first"
            session.undo()
            merged = session.sequence_merge_captions(["first", "second"], maximum_items=1024, maximum_text_bytes=1024)
            assert merged["clip_id"] == "first"
            def caption_clips():
                tracks = session.sequence_state(maximum_items=1024)["tracks"]
                return next(track["clips"] for track in tracks if track["id"] == "captions")
            assert [clip["id"] for clip in caption_clips()] == ["first", "third"]
            session.undo()
            assert [clip["id"] for clip in caption_clips()] == ["first", "second", "third"]
            session.redo()
            assert [clip["id"] for clip in caption_clips()] == ["first", "third"]
        with module.MaskSession(command=[str(worker), "--serve", str(root)]) as session:
            session.open(source)
            messages = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 2, "method": "tools/call", "params": {
                    "name": "sequence_add_caption", "arguments": {"track_id": "captions", "clip_id": "mcp-caption",
                        "frame": 75, "text": "Draft", "duration_milliseconds": 3000, "maximum_items": 1024}}},
                {"jsonrpc": "2.0", "id": 3, "method": "tools/call", "params": {
                    "name": "sequence_split_caption", "arguments": {"track_id": "captions", "frame": 80,
                        "id_prefix": "mcp-split", "maximum_items": 1024}}},
            ]) + "\n")
            responses = io.StringIO()
            module.serve_mcp(session, messages, responses)
            replies = [json.loads(line) for line in responses.getvalue().splitlines()]
            reply = replies[1]
            assert not reply["result"]["isError"]
            assert json.loads(reply["result"]["content"][0]["text"])["duration_ticks"] == 25
            assert not replies[2]["result"]["isError"]
            assert json.loads(replies[2]["result"]["content"][0]["text"])["left_clip_id"] == "mcp-caption"
    print("SEQUENCE_CAPTIONS_AGENT_OK")


if __name__ == "__main__":
    main()
