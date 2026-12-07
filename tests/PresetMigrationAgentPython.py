"""Exercise explicit preset migration through the Python and MCP boundaries."""

import importlib.util
import io
import json
from pathlib import Path
import sys
import tempfile


def main():
    worker, resources, module_path = map(Path, sys.argv[1:4])
    spec = importlib.util.spec_from_file_location("congregation_mask", module_path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    with tempfile.TemporaryDirectory(dir=resources) as directory:
        root = Path(directory)
        source = root / "previous"
        source.mkdir()
        old = {"version": 1, "entries": [{"id": "old-pattern", "name": "Old pattern",
                                          "width": 2, "height": 1, "pixels": "ffff0000800040ff"}]}
        (source / "pattern-presets.json").write_text(json.dumps(old), encoding="utf-8")
        with module.MaskSession(command=[str(worker), "--serve", str(root)]) as session:
            before = session.pattern_preset_catalog()
            result = session.migrate_presets(source, expected_pattern_generation=before["generation"])
            assert result["complete"] and result["catalogs"][1]["imported_entries"] == 1
            assert session.pattern_preset_catalog()["entries"][0]["id"] == "old-pattern"
            try:
                session.migrate_presets(source, expected_pattern_generation=before["generation"])
            except RuntimeError:
                pass
            else:
                raise AssertionError("stale catalog generation was accepted")
            messages = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 2, "method": "tools/call", "params": {
                    "name": "migrate_presets", "arguments": {"source_directory": str(source)}}},
            ]) + "\n")
            responses = io.StringIO()
            module.serve_mcp(session, messages, responses)
            reply = json.loads(responses.getvalue().splitlines()[1])
            assert not reply["result"]["isError"]
            report = json.loads(reply["result"]["content"][0]["text"])
            assert report["complete"] and report["catalogs"][1]["skipped_entries"] == 1
            assert json.loads((source / "pattern-presets.json").read_text(encoding="utf-8")) == old
    print("PRESET_MIGRATION_AGENT_OK")


if __name__ == "__main__":
    main()
