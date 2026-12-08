"""Exercise panorama creation and rasterization through Python and MCP."""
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
        source, saved = root / "source.iisc", root / "saved.iisc"
        subprocess.run([str(fixture), "--fixture", str(source)], check=True)
        with module.MaskSession(command=[str(worker), "--serve", str(root)]) as session:
            opened = session.open(source)
            catalog = session.scene_3d("list_mesh_presets", resource_directory=resources)
            assert any(item["id"] == "spherical-panorama" for item in catalog["presets"])
            session.scene_3d("mesh_preset", resource_directory=resources, preset_id="spherical-panorama")
            inspection = session.scene_3d("inspect", resource_directory=resources)
            assert inspection["objects"][0]["label"] == "Spherical Panorama"
            session.undo()
            try:
                session.scene_3d("inspect", resource_directory=resources)
                raise AssertionError("Undo did not restore the raster")
            except RuntimeError:
                pass
            session.redo()
            assert session.scene_3d("inspect", resource_directory=resources)["objects"]
            try:
                session.rasterize_layer_content("selected", 0, expected_revision=opened["revision"])
                raise AssertionError("A stale rasterization revision was accepted")
            except RuntimeError:
                pass
            requests = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 2, "method": "tools/list", "params": {}},
                {"jsonrpc": "2.0", "id": 3, "method": "tools/call", "params": {
                    "name": "rasterize_layer_content", "arguments": {"mode": "selected", "frame": 0}}},
            ]) + "\n")
            replies = io.StringIO()
            module.serve_mcp(session, requests, replies)
            values = [json.loads(line)["result"] for line in replies.getvalue().splitlines()]
            assert "rasterize_layer_content" in {item["name"] for item in values[1]["tools"]}
            assert not values[2]["isError"]
            try:
                session.scene_3d("inspect", resource_directory=resources)
                raise AssertionError("Rasterization retained the editable 3D scene")
            except RuntimeError:
                pass
            session.undo()
            assert session.scene_3d("inspect", resource_directory=resources)["objects"]
            session.redo()
            session.save(saved)
        with module.MaskSession(command=[str(worker), "--serve", str(root)]) as reopened:
            reopened.open(saved)
            try:
                reopened.scene_3d("inspect", resource_directory=resources)
                raise AssertionError("The rasterized scene reappeared after reopening")
            except RuntimeError:
                pass
        reverse_source = root / "reverse.iisc"
        subprocess.run([str(fixture), "--reverse-fixture", str(reverse_source)], check=True)
        with module.MaskSession(command=[str(worker), "--serve", str(root)]) as session:
            session.open(reverse_source)
            session.select_layers(["fill", "linked"], "linked")
            initial = [item["id"] for item in session.state()["layers"]]
            changed = session.arrange_layer("reverse")
            assert [item["id"] for item in changed["layers"]] == ["linked", "shape", "fill", "bitmap"]
            session.undo()
            assert [item["id"] for item in session.state()["layers"]] == initial
            requests = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 2, "method": "tools/call", "params": {
                    "name": "arrange_layer", "arguments": {"direction": "reverse"}}},
            ]) + "\n")
            replies = io.StringIO()
            module.serve_mcp(session, requests, replies)
            result = json.loads(replies.getvalue().splitlines()[1])["result"]
            assert not result["isError"]
            assert [item["id"] for item in session.state()["layers"]] == ["linked", "shape", "fill", "bitmap"]
    print("LAYER_RASTERIZATION_AGENT_OK")


if __name__ == "__main__":
    main()
