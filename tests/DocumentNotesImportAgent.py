"""Verify PDF/FDF note import through the native Python and MCP surfaces."""
import importlib.util
import io
import json
from pathlib import Path
import subprocess
import sys
import tempfile


def main():
    worker, fixture, scratch, module_path = map(Path, sys.argv[1:5])
    spec = importlib.util.spec_from_file_location("congregation_mask", module_path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    with tempfile.TemporaryDirectory(dir=scratch) as directory:
        root = Path(directory)
        document, fdf, saved = root / "source.iisc", root / "notes.fdf", root / "saved.iisc"
        subprocess.run([str(fixture), "--fixture", str(root), str(document)], check=True)
        fdf.write_bytes(b"%FDF-1.2\n1 0 obj\n<< /FDF << /Annots [2 0 R] >> >>\nendobj\n"
                        b"2 0 obj\n<< /Subtype /Text /Page 0 /Rect [10 20 30 40] "
                        b"/Contents (Review) /T (Author) >>\nendobj\ntrailer\n<< /Root 1 0 R >>\n%%EOF\n")
        with module.MaskSession(command=[str(worker), "--serve", str(root)]) as session:
            session.open(document)
            before = session.document_notes()
            assert before["notes"] == []
            imported = session.import_document_notes(fdf, expected_revision=before["revision"],
                                                     expected_generation=before["history_generation"])
            assert imported["imported"] == 1
            note = session.document_notes()["notes"][0]
            assert (note["text"], note["author"], note["x"], note["y"]) == ("Review", "Author", 10, 40)
            try:
                session.import_document_notes(fdf, expected_revision=before["revision"])
                raise AssertionError("A stale revision was accepted")
            except RuntimeError:
                pass
            session.undo()
            assert session.document_notes()["notes"] == []
            session.redo()
            assert session.document_notes()["notes"] == [note]
            requests = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 2, "method": "tools/call", "params": {
                    "name": "document_notes", "arguments": {}}},
                {"jsonrpc": "2.0", "id": 3, "method": "tools/call", "params": {
                    "name": "import_document_notes", "arguments": {"path": str(fdf)}}},
            ]) + "\n")
            replies = io.StringIO()
            module.serve_mcp(session, requests, replies)
            responses = [json.loads(line)["result"] for line in replies.getvalue().splitlines()][1:]
            assert all(not response["isError"] for response in responses)
            assert json.loads(responses[0]["content"][0]["text"])["notes"] == [note]
            assert json.loads(responses[1]["content"][0]["text"])["imported"] == 1
            session.save(saved)
        with module.MaskSession(command=[str(worker), "--serve", str(root)]) as reopened:
            reopened.open(saved)
            assert len(reopened.document_notes()["notes"]) == 2
    print("DOCUMENT_NOTES_IMPORT_AGENT_OK")


if __name__ == "__main__":
    main()
