"""Exercise independent data-point preferences through Python and MCP."""

import importlib.util
import io
import json
from pathlib import Path
import sys
import tempfile


def main():
    worker, scratch, module_path = map(Path, sys.argv[1:4])
    spec = importlib.util.spec_from_file_location("congregation_mask", module_path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    with tempfile.TemporaryDirectory(dir=scratch) as directory:
        root = Path(directory)
        with module.MaskSession(command=[str(worker), "--serve", str(root)]) as session:
            initial = session.measurement_data_point_catalog()
            assert initial["entries"] == [] and initial["selected_points"] is None
            saved = session.define_measurement_data_point_preset(
                "shape", "Shape", ["selection.area", "selection.perimeter"],
                expected_generation=initial["generation"])
            try:
                session.select_measurement_data_point_preset("shape", expected_generation=initial["generation"])
                raise AssertionError("A stale catalog generation was accepted")
            except RuntimeError:
                pass
            selected = session.select_measurement_data_point_preset("shape", expected_generation=saved["generation"])
            assert selected["selected_preset"] == "shape"
            assert selected["selected_points"] == ["selection.area", "selection.perimeter"]
            with module.MaskSession(command=[str(worker), "--serve", str(root)]) as independent:
                assert independent.measurement_data_point_catalog()["entries"] == []
            requests = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 2, "method": "tools/call", "params": {
                    "name": "measurement_data_point_catalog", "arguments": {}}},
                {"jsonrpc": "2.0", "id": 3, "method": "tools/call", "params": {
                    "name": "delete_measurement_data_point_preset", "arguments": {"id": "shape"}}},
                {"jsonrpc": "2.0", "id": 4, "method": "tools/call", "params": {
                    "name": "select_all_measurement_data_points", "arguments": {}}},
            ]) + "\n")
            replies = io.StringIO()
            module.serve_mcp(session, requests, replies)
            responses = [json.loads(line)["result"] for line in replies.getvalue().splitlines()][1:]
            assert all(not response["isError"] for response in responses)
            catalog, deleted, reset = [json.loads(response["content"][0]["text"]) for response in responses]
            assert catalog["selected_preset"] == "shape"
            assert deleted["selected_preset"] is None and deleted["selected_points"] == selected["selected_points"]
            assert reset["selected_points"] is None and reset["entries"] == []
    print("MEASUREMENT_DATA_POINTS_AGENT_OK")


if __name__ == "__main__":
    main()
