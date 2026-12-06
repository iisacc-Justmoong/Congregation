"""Exercise local semantic selection in isolated Python and MCP sessions."""
import importlib.util
import io
import json
from pathlib import Path
import struct
import sys
import tempfile
import zlib


def write_scene(path):
    """Write an owned synthetic RGBA image without using user files."""
    rows = []
    for y in range(320):
        row = bytearray([0])
        for x in range(320):
            dx, dy = x - 160, y - 177
            rgb = (210, 48, 25) if dx * dx + dy * dy < 54 * 54 else ((35 + x % 11, 120 + y // 8, 210) if y < 160 else (35, 120, 45))
            row.extend((*rgb, 0 if x < 4 else 255))
        rows.append(row)

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xffffffff)

    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 320, 320, 8, 6, 0, 0, 0)) +
                     chunk(b"IDAT", zlib.compress(b"".join(rows))) + chunk(b"IEND", b""))


def main():
    worker, resources, module_path, model_directory = map(Path, sys.argv[1:5])
    spec = importlib.util.spec_from_file_location("congregation_mask", module_path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    assert callable(getattr(module.MaskSession, "select_subject", None))
    assert callable(getattr(module.MaskSession, "select_sky", None))
    with tempfile.TemporaryDirectory(dir=resources) as directory:
        root = Path(directory)
        scene = root / "scene.png"
        write_scene(scene)
        original = scene.read_bytes()
        with module.MaskSession(command=[str(worker), "--serve", directory]) as session, \
             module.MaskSession(command=[str(worker), "--serve", directory]) as other:
            initial = session.open(scene)
            other.open(scene)
            assert not initial["has_selection"] and not other.state()["has_selection"]
            selected = session.select_sky(model_directory, frame=0, expected_revision=initial["revision"])
            assert selected["has_selection"] and selected["revision"] == initial["revision"]
            assert not other.state()["has_selection"]
            assert not session.undo()["has_selection"]
            assert session.redo()["has_selection"]
            for model_path, revision in ((root / "missing", initial["revision"]),
                                         (model_directory, initial["revision"] + 1)):
                try:
                    session.select_sky(model_path, frame=0, expected_revision=revision)
                except RuntimeError:
                    pass
                else:
                    raise AssertionError("A missing model or stale document was accepted")
                assert session.state()["has_selection"]
            requests = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 2, "method": "tools/list", "params": {}},
                {"jsonrpc": "2.0", "id": 3, "method": "tools/call", "params": {
                    "name": "select_subject", "arguments": {"model_directory": str(model_directory), "frame": 0}}},
            ]) + "\n")
            replies = io.StringIO()
            module.serve_mcp(session, requests, replies)
            values = [json.loads(line) for line in replies.getvalue().splitlines()]
            names = {item["name"] for item in values[1]["result"]["tools"]}
            assert {"select_subject", "select_sky"} <= names
            assert not values[2]["result"]["isError"]
            assert json.loads(values[2]["result"]["content"][0]["text"])["has_selection"]
        assert scene.read_bytes() == original


if __name__ == "__main__":
    main()
