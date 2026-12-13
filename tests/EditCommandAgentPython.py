"""Exercise one headless edit through both public command transports."""
import importlib.util
import io
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
from unittest.mock import patch


def main():
    executable, resources, module_path = map(Path, sys.argv[1:4])
    spec = importlib.util.spec_from_file_location("congregation_mask", module_path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    # The declared nested boolean and number types must be accepted and
    # invalid values must be rejected before native execution.
    group = {"id": "g", "name": "Count", "color_argb": 0xffffffff,
             "marker_size": 1, "label_size": 8, "visible": True,
             "markers": [{"id": "m", "x": 1.5, "y": 2.0}]}
    module._validate_tool("set_count_groups", {"groups": [group]})
    try:
        module._validate_tool("set_count_groups", {"groups": [{**group, "visible": "yes"}]})
    except ValueError:
        pass
    else:
        raise AssertionError("nested boolean validation accepted a string")

    class Limited:
        def capabilities(self):
            return {"desktop": False, "print": False, "semantic": False,
                    "slices": False, "text": False, "layer_search": False,
                    "script": False, "video_import": False, "brush_size_max": 1500}

    limited = module._tool_catalog(Limited())
    assert "find_layers" not in limited and "scene_3d" not in limited and "import_video" not in limited
    brush_schema = limited["paint_stroke"][1]["properties"]
    assert "use_selected_preset" not in brush_schema
    assert brush_schema["brush"]["properties"]["size"]["maximum"] == 1500

    class PartialExport:
        def call(self, method, **arguments):
            raise module.MaskAgentError({"ok": False, "error": "second output failed", "written": ["/first.jpg"]})

    requests = io.StringIO("\n".join(json.dumps(item) for item in [
        {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {}},
        {"jsonrpc": "2.0", "id": 2, "method": "tools/call",
         "params": {"name": "quick_export_jpg", "arguments": {"directory": "/output"}}},
    ]) + "\n")
    replies = io.StringIO()
    module.serve_mcp(PartialExport(), requests, replies)
    failure = json.loads(replies.getvalue().splitlines()[1])["result"]
    assert failure["isError"] and failure["structuredContent"]["written"] == ["/first.jpg"]
    command_input = io.StringIO(json.dumps({"method": "quick_export_jpg",
                                             "params": {"directory": "/output"}}) + "\n")
    command_output = io.StringIO()
    module.serve_json(PartialExport(), command_input, command_output)
    assert json.loads(command_output.getvalue())["written"] == ["/first.jpg"]

    with tempfile.TemporaryDirectory(dir=resources) as directory:
        root = Path(directory)
        installed_module = root / "prefix" / "share" / "Congregation" / "agent" / module_path.name
        installed_module.parent.mkdir(parents=True)
        shutil.copyfile(module_path, installed_module)
        installed_agent = root / "prefix" / "bin" / ("CongregationAgent.exe" if os.name == "nt" else "CongregationAgent")
        installed_agent.parent.mkdir(parents=True)
        installed_agent.touch()
        installed_spec = importlib.util.spec_from_file_location("installed_congregation_mask", installed_module)
        installed = importlib.util.module_from_spec(installed_spec)
        installed_spec.loader.exec_module(installed)
        with patch.dict(os.environ):
            os.environ.pop("CONGREGATION_AGENT_EXECUTABLE", None)
            assert installed._default_executable() == installed_agent
        common = [sys.executable, "-B", str(module_path), "--executable", str(executable),
                  "--temporary-root", str(root)]
        cli_png, mcp_png = root / "cli.png", root / "mcp.png"
        invalid_destination = root / "directory.png"
        invalid_destination.mkdir()
        samples = [{"x": 3.0, "y": 5.0, "time": 0.0, "pressure": 0.25},
                   {"x": 8.0, "y": 7.0, "time": 0.1, "pressure": 0.7},
                   {"x": 14.0, "y": 9.0, "time": 0.2, "pressure": 1.0}]
        stroke = {"layer_id": "paint-layer", "brush": {"size": 5, "argb": 0xff204080},
                  "samples": samples}
        invalid_stroke = {**stroke, "samples": [samples[1], samples[0]]}
        commands = [("create_document", {"width": 24, "height": 24}),
                    ("paint_stroke", invalid_stroke),
                    ("paint_stroke", stroke),
                    ("paint_stroke", {**stroke, "expected_revision": 18446744073709551615}),
                    ("undo", {}), ("redo", {}),
                    ("raster_filter", {"operation": "blur", "layer_id": "paint-layer"}),
                    ("save_copy", {"path": str(invalid_destination), "format": "png"}),
                    ("state", {}),
                    ("save_copy", {"path": str(cli_png), "format": "png"})]
        lines = "".join(json.dumps({"method": method, "params": params}) + "\n" for method, params in commands)
        cli = subprocess.run(common + ["--json-stdin"], input=lines, text=True, capture_output=True, check=True)
        cli_results = [json.loads(line) for line in cli.stdout.splitlines()]
        assert [result["ok"] for result in cli_results] == [True, False, True, False, True, True, True, False, True, True]
        assert "monotonic" in cli_results[1]["error"]
        assert cli_results[2]["result"]["committed"] is True
        assert cli_results[2]["result"]["changed"] is True
        assert cli_results[8]["result"]["revision"] == cli_results[6]["result"]["revision"]
        assert cli_results[8]["result"]["can_undo"] is True

        listed = subprocess.run(common + ["--list-tools"], text=True, capture_output=True, check=True)
        cli_tools = {tool["name"]: tool for tool in json.loads(listed.stdout)["tools"]}
        assert "inputSchema" in cli_tools["paint_stroke"] and "outputSchema" in cli_tools["paint_stroke"]
        mcp_commands = [(method, ({**params, "path": str(mcp_png)}
                                  if method == "save_copy" and params["path"] == str(cli_png) else params))
                        for method, params in commands]
        messages = [{"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {}},
                    {"jsonrpc": "2.0", "id": 2, "method": "tools/list"}]
        messages.extend({"jsonrpc": "2.0", "id": index + 3, "method": "tools/call",
                         "params": {"name": method, "arguments": params}}
                        for index, (method, params) in enumerate(mcp_commands))
        mcp = subprocess.run(common + ["--mcp"], input="".join(json.dumps(item) + "\n" for item in messages),
                             text=True, capture_output=True, check=True)
        replies = [json.loads(line) for line in mcp.stdout.splitlines()]
        mcp_tools = {tool["name"]: tool for tool in replies[1]["result"]["tools"]}
        assert mcp_tools == cli_tools
        results = [reply["result"] for reply in replies[2:]]
        assert [not result["isError"] for result in results] == [True, False, True, False, True, True, True, False, True, True]
        assert "monotonic" in results[1]["structuredContent"]["error"]
        assert results[2]["structuredContent"]["committed"] is True
        assert "revision" in results[3]["structuredContent"]["error"].lower()
        assert results[7]["structuredContent"]["error"] == cli_results[7]["error"]
        state_after_failure = json.loads(results[8]["content"][0]["text"])
        assert state_after_failure["revision"] == results[6]["structuredContent"]["revision"]
        assert state_after_failure["can_undo"] is True
        assert cli_png.read_bytes() == mcp_png.read_bytes()

        with module.MaskSession(command=[str(executable), "--mask-agent", "--mask-agent-root", str(root)]) as session:
            session.create_document(16, 16)
            vector = session.call("add_layer", type="vector")
            assert next(item["name"] for item in vector["layers"] if item["id"] == vector["layer_id"]) == "Vector layer"
            session.call("delete_layer", layer_id=vector["layer_id"])
            added = session.call("add_layer", name="Agent layer")
            layer = added["layer_id"]
            duplicate = session.call("duplicate_layer", layer_id=layer)["layer_id"]
            assert duplicate != layer
            deleted = session.call("delete_layer", layer_id=duplicate)
            assert deleted["changed"]
            assert session.undo()["can_redo"]

    print("edit command CLI/MCP parity passed")


if __name__ == "__main__":
    main()
