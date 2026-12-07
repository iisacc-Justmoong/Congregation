"""Exercise the Python session and MCP adapter against the native test server."""

import importlib.util
import base64
import io
import json
from pathlib import Path
import subprocess
import sys
import tempfile


def main():
    """Create an isolated document and call both agent-facing interfaces."""
    worker, resources, module_path = map(Path, sys.argv[1:4])
    assert len(sys.argv) == 5 and sys.argv[4] in ("0", "1")
    expect_search = sys.argv[4] == "1"
    spec = importlib.util.spec_from_file_location("congregation_mask", module_path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    assert callable(getattr(module.MaskSession, "reveal_all", None)), "Python agent must expose Reveal All"
    assert callable(getattr(module.MaskSession, "set_pixel_aspect_ratio", None)), "Python agent must expose exact pixel ratios"
    assert callable(getattr(module.MaskSession, "set_pixel_aspect_correction", None)), "Python agent must expose view correction"
    assert callable(getattr(module.MaskSession, "link_layers", None)), "Python agent must expose layer links"
    assert callable(getattr(module.MaskSession, "select_linked_layers", None)), "Python agent must expose linked selection"
    assert callable(getattr(module.MaskSession, "save_copy", None)), "Python agent must expose save-copy"
    assert callable(getattr(module.MaskSession, "quick_export_jpg", None)), "Python agent must expose quick export"
    assert callable(getattr(module.MaskSession, "layout_layers", None)), "Python agent must expose layer layout"
    assert callable(getattr(module.MaskSession, "group_layers", None)), "Python agent must expose grouping"
    assert callable(getattr(module.MaskSession, "ungroup_layers", None)), "Python agent must expose ungrouping"
    assert callable(getattr(module.MaskSession, "set_group_visible", None)), "Python agent must expose group visibility"
    assert callable(getattr(module.MaskSession, "rotate_canvas", None)), "Python agent must expose arbitrary rotation"
    assert callable(getattr(module.MaskSession, "feather_selection", None)), "Python agent must expose selection feather"
    assert callable(getattr(module.MaskSession, "resize_selection", None)), "Python agent must expose selection resize"
    assert callable(getattr(module.MaskSession, "border_selection", None)), "Python agent must expose selection border"
    assert callable(getattr(module.MaskSession, "smooth_selection", None)), "Python agent must expose selection smoothing"
    for name, arguments in (("border_selection", {"width":True}), ("border_selection", {"width":201}),
                            ("smooth_selection", {"radius":1.5}), ("smooth_selection", {"radius":101})):
        try:
            module._validate_tool(name, arguments)
        except ValueError:
            pass
        else:
            raise AssertionError("MCP accepted an invalid selection refinement")
    for arguments in ({"operation":"expand", "radius":True}, {"operation":"expand", "radius":1.5},
                      {"operation":"contract", "radius":101}, {"operation":"other", "radius":1}):
        try:
            module._validate_tool("resize_selection", arguments)
        except ValueError:
            pass
        else:
            raise AssertionError("MCP accepted an invalid selection resize")
    for bad in (True, -1, 257):
        try:
            module._validate_tool("feather_selection", {"radius":bad})
        except ValueError:
            pass
        else:
            raise AssertionError("MCP accepted an invalid feather radius")
    try:
        module._validate_tool("arrange_layer", {"direction": "sideways"})
    except ValueError:
        pass
    else:
        raise AssertionError("MCP accepted a direction outside its published enum")
    try:
        module._validate_tool("orient_canvas", {"operation": "arbitrary"})
    except ValueError:
        pass
    else:
        raise AssertionError("MCP accepted an unsupported orientation")
    with tempfile.TemporaryDirectory(dir=resources) as directory:
        root = Path(directory)
        original, output = root / "original.iisc", root / "python.iisc"
        layer = subprocess.check_output([worker, "--fixture", root, original], text=True).strip()
        with module.MaskSession(command=[str(worker), "--serve", str(root)]) as quick_session:
            opened = quick_session.open(original)
            quick_session.select_layer(layer)
            py_folder = root / "python-quick-export"; py_folder.mkdir()
            exported = quick_session.quick_export_jpg(py_folder, frame=0, quality=90)
            assert len(exported["paths"]) == 1 and exported["revision"] == opened["revision"]
            assert Path(exported["paths"][0]).read_bytes().startswith(b"\xff\xd8") and exported["warnings"]
            mcp_folder = root / "mcp-quick-export"; mcp_folder.mkdir()
            requests = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 601, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 602, "method": "tools/call", "params": {
                    "name": "quick_export_jpg", "arguments": {"directory": str(mcp_folder), "quality": 85}}},
            ]) + "\n")
            replies = io.StringIO(); module.serve_mcp(quick_session, requests, replies)
            response = json.loads(replies.getvalue().splitlines()[-1])["result"]
            assert not response["isError"]
            payload = json.loads(response["content"][0]["text"])
            assert Path(payload["paths"][0]).read_bytes().startswith(b"\xff\xd8")
            for bad in (True, -2, 101):
                try:
                    module._validate_tool("quick_export_jpg", {"directory": str(root), "quality": bad})
                except ValueError:
                    pass
                else:
                    raise AssertionError("MCP accepted an invalid JPEG quality")
        with module.MaskSession(command=[str(worker), "--serve", str(root)]) as feather_session:
            opened = feather_session.open(original)
            feather_session.select_rectangle(4,4,16,16)
            feathered=feather_session.feather_selection(2.0)
            assert feathered["has_selection"] and feathered["revision"] == opened["revision"]
            assert feather_session.undo()["has_selection"]
            assert feather_session.resize_selection("expand", 2)["has_selection"]
            assert feather_session.undo()["has_selection"]
            assert feather_session.border_selection(2)["has_selection"]
            assert feather_session.undo()["has_selection"]
            refinement_messages=io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc":"2.0", "id":701, "method":"initialize", "params":{}},
                {"jsonrpc":"2.0", "id":702, "method":"tools/call", "params":{
                    "name":"smooth_selection", "arguments":{"radius":1}}},
                {"jsonrpc":"2.0", "id":703, "method":"tools/call", "params":{"name":"undo", "arguments":{}}},
            ])+"\n")
            refinement_responses=io.StringIO();module.serve_mcp(feather_session,refinement_messages,refinement_responses)
            refinement_replies=[json.loads(line) for line in refinement_responses.getvalue().splitlines()]
            assert [row["id"] for row in refinement_replies]==[701,702,703]
            assert all(not row["result"]["isError"] for row in refinement_replies[1:])
            resize_messages=io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc":"2.0", "id":601, "method":"initialize", "params":{}},
                {"jsonrpc":"2.0", "id":602, "method":"tools/call", "params":{
                    "name":"resize_selection", "arguments":{"operation":"contract", "radius":1}}},
                {"jsonrpc":"2.0", "id":603, "method":"tools/call", "params":{"name":"undo", "arguments":{}}},
            ])+"\n")
            resize_responses=io.StringIO();module.serve_mcp(feather_session,resize_messages,resize_responses)
            resize_replies=[json.loads(line) for line in resize_responses.getvalue().splitlines()]
            assert [row["id"] for row in resize_replies]==[601,602,603]
            assert all(not row["result"]["isError"] for row in resize_replies[1:])
            feather_messages=io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc":"2.0", "id":501, "method":"initialize", "params":{}},
                {"jsonrpc":"2.0", "id":502, "method":"tools/call", "params":{
                    "name":"feather_selection", "arguments":{"radius":1.5}}},
                {"jsonrpc":"2.0", "id":503, "method":"tools/call", "params":{"name":"undo", "arguments":{}}},
            ])+"\n")
            feather_responses=io.StringIO();module.serve_mcp(feather_session,feather_messages,feather_responses)
            feather_replies=[json.loads(line) for line in feather_responses.getvalue().splitlines()]
            assert [row["id"] for row in feather_replies]==[501,502,503]
            assert all(not row["result"]["isError"] for row in feather_replies[1:])
        with module.MaskSession(command=[str(worker), "--serve", str(root)]) as group_session:
            group_state = group_session.open(original)
            ids = [row["id"] for row in group_state["layers"]]
            group_session.select_layers(ids, ids[0])
            grouped = group_session.group_layers("python-group", "Python Group")
            assert group_session.set_group_visible("python-group", False)["groups"][0]["visible"] is False
            assert group_session.undo()["groups"][0]["visible"] is True
            assert grouped["groups"][0]["id"] == "python-group"
            assert all(row["group_id"] == "python-group" for row in grouped["layers"])
            group_session.select_rectangle(0, 0, 20, 20)
            group_session.layout_layers("align_right", group_id="python-group")
            group_session.undo()
            assert not group_session.ungroup_layers("python-group")["groups"]
            assert group_session.undo()["groups"][0]["id"] == "python-group"
            messages = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc":"2.0", "id":401, "method":"initialize", "params":{}},
                {"jsonrpc":"2.0", "id":402, "method":"tools/call", "params":{
                    "name":"ungroup_layers", "arguments":{"group_id":"python-group"}}},
                {"jsonrpc":"2.0", "id":403, "method":"tools/call", "params":{
                    "name":"group_layers", "arguments":{"group_id":"mcp-group", "name":"MCP Group"}}},
                {"jsonrpc":"2.0", "id":405, "method":"tools/call", "params":{
                    "name":"layout_layers", "arguments":{"operation":"align_right", "group_id":"mcp-group"}}},
                {"jsonrpc":"2.0", "id":404, "method":"tools/call", "params":{
                    "name":"set_group_visible", "arguments":{"group_id":"mcp-group", "visible":False}}},
            ]) + "\n")
            responses=io.StringIO();module.serve_mcp(group_session,messages,responses)
            replies=[json.loads(line) for line in responses.getvalue().splitlines()]
            assert [row["id"] for row in replies] == [401,402,403,405,404]
            assert all(not row["result"]["isError"] for row in replies[1:])
        with module.MaskSession(command=[str(worker), "--serve", str(root)]) as group_rows:
            state=group_rows.open(original)
            ids=[row["id"] for row in state["layers"]]
            group_rows.select_layer(ids[0]);group_rows.group_layers("rows-one","One")
            group_rows.select_layer(ids[1]);group_rows.group_layers("rows-two","Two")
            group_rows.select_layer_nodes(["rows-one","rows-two"],"rows-one")
            grouped=group_rows.group_layers("rows-outer","Outer")
            assert {g["parent_id"] for g in grouped["groups"] if g["id"] in ("rows-one","rows-two")} == {"rows-outer"}
            group_rows.undo()
            group_rows.select_layer_nodes(["rows-one","rows-two"],"rows-one")
            assert not group_rows.ungroup_selected_groups()["groups"]
            assert len(group_rows.undo()["groups"]) == 2
            group_rows.select_layer_nodes(["rows-one","rows-two"],"rows-one")
            calls=io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc":"2.0","id":931,"method":"initialize","params":{}},
                {"jsonrpc":"2.0","id":932,"method":"tools/call","params":{
                    "name":"ungroup_selected_groups","arguments":{}}},
            ])+"\n")
            replies=io.StringIO();module.serve_mcp(group_rows,calls,replies)
            result=[json.loads(line) for line in replies.getvalue().splitlines()]
            assert not result[-1]["result"]["isError"] and not group_rows.state()["groups"]
        with module.MaskSession(command=[str(worker), "--serve", str(root)]) as copy_session:
            opened = copy_session.open(original)
            original_bytes = original.read_bytes()
            changed = copy_session.set_pixel_aspect_ratio(10, 11)
            destination = root / "agent-copy.iisc"
            copied = copy_session.save_copy(destination)
            assert destination.exists() and original.read_bytes() == original_bytes
            assert isinstance(copied["warnings"], list)
            assert copied["revision"] == changed["revision"]
            assert copied["pixel_aspect_numerator"] == 10 and opened["pixel_aspect_numerator"] == 1
            png_destination = root / "python-copy.png"
            assert copy_session.save_copy(png_destination, format="png")["revision"] == changed["revision"]
            assert png_destination.read_bytes().startswith(b"\x89PNG\r\n\x1a\n")
            try:
                module._validate_tool("save_copy", {"path":str(root / "bad.png"),"format":"invalid"})
            except ValueError:
                pass
            else:
                raise AssertionError("MCP accepted an unsupported copy format")
            try:
                copy_session.save_copy(original)
            except RuntimeError:
                pass
            else:
                raise AssertionError("save-copy overwrote the agent's open source")
            requests = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 96, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 97, "method": "tools/call", "params": {
                    "name": "save_copy", "arguments": {"path": str(root / "mcp-copy.iisc")}}},
                {"jsonrpc": "2.0", "id": 98, "method": "tools/call", "params": {
                    "name": "save_copy", "arguments": {"path": str(root / "mcp-copy.jpg"), "format": "jpeg"}}},
            ]) + "\n")
            replies = io.StringIO(); module.serve_mcp(copy_session, requests, replies)
            assert not json.loads(replies.getvalue().splitlines()[-1])["result"]["isError"]
            assert not json.loads(replies.getvalue().splitlines()[-2])["result"]["isError"]
            assert (root / "mcp-copy.jpg").read_bytes().startswith(b"\xff\xd8")
            assert original.read_bytes() == original_bytes
        with module.MaskSession(command=[str(worker), "--serve", str(root)]) as view_session:
            opened_view = view_session.open(original)
            revision = opened_view["revision"]
            assert not opened_view["view_flipped"]
            mirrored = view_session.set_view_flipped(True)
            assert mirrored["view_flipped"] and mirrored["revision"] == revision
            mirror_requests = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 83, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 84, "method": "tools/call",
                 "params": {"name": "set_view_flipped", "arguments": {"flipped": False}}},
            ]) + "\n")
            mirror_replies = io.StringIO()
            module.serve_mcp(view_session, mirror_requests, mirror_replies)
            assert json.loads(mirror_replies.getvalue().splitlines()[-1])["result"]["isError"] is False
            assert not view_session.state()["view_flipped"]
            assert not view_session.set_selection_edges_visible(False)["selection_edges_visible"]
            assert not view_session.select_layer(layer)["selection_edges_visible"]
            selected_view = view_session.select_rectangle(1, 1, 7, 8)
            assert selected_view["selection_edges_visible"] and selected_view["revision"] == revision
            view_session.set_selection_edges_visible(False)
            assert view_session.select_rectangle(1, 1, 7, 8)["selection_edges_visible"]
            requests = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 81, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 82, "method": "tools/call",
                 "params": {"name": "set_selection_edges_visible", "arguments": {"visible": False}}},
            ]) + "\n")
            replies = io.StringIO()
            module.serve_mcp(view_session, requests, replies)
            assert json.loads(replies.getvalue().splitlines()[-1])["result"]["isError"] is False
            assert not view_session.state()["selection_edges_visible"]
            assert view_session.select_rectangle(2, 2, 9, 10)["selection_edges_visible"]
        with module.MaskSession(command=[str(worker), "--serve", str(root)]) as aspect_session:
            opened = aspect_session.open(original)
            revision = opened["revision"]
            assert (opened["pixel_aspect_numerator"], opened["pixel_aspect_denominator"]) == (1, 1)
            assert opened["pixel_aspect_correction"]
            corrected = aspect_session.set_pixel_aspect_correction(False)
            assert not corrected["pixel_aspect_correction"] and corrected["revision"] == revision
            changed = aspect_session.set_pixel_aspect_ratio(768, 702)
            assert (changed["pixel_aspect_numerator"], changed["pixel_aspect_denominator"]) == (768, 702)
            assert changed["revision"] != revision
            undone = aspect_session.undo()
            assert (undone["pixel_aspect_numerator"], undone["pixel_aspect_denominator"]) == (1, 1)
            aspect_requests = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 86, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 87, "method": "tools/call", "params": {
                    "name": "set_pixel_aspect_ratio", "arguments": {"numerator": 40, "denominator": 33}}},
                {"jsonrpc": "2.0", "id": 88, "method": "tools/call", "params": {
                    "name": "set_pixel_aspect_correction", "arguments": {"enabled": True}}},
            ]) + "\n")
            aspect_replies = io.StringIO()
            module.serve_mcp(aspect_session, aspect_requests, aspect_replies)
            replies = [json.loads(line) for line in aspect_replies.getvalue().splitlines()]
            assert all(not reply["result"]["isError"] for reply in replies[1:])
            assert aspect_session.state()["pixel_aspect_numerator"] == 40
            assert aspect_session.state()["pixel_aspect_correction"]
            for invalid in ({"numerator": 0, "denominator": 1}, {"numerator": 1.5, "denominator": 1},
                            {"numerator": 4294967296, "denominator": 1}):
                try:
                    module._validate_tool("set_pixel_aspect_ratio", invalid)
                except ValueError:
                    pass
                else:
                    raise AssertionError("MCP accepted an invalid exact aspect ratio")
        with module.MaskSession(command=[str(worker), "--serve", str(root)]) as link_session:
            opened = link_session.open(original)
            ids = [item["id"] for item in opened["layers"]]
            assert len(ids) == 2
            linked = link_session.select_layers(ids, ids[0])
            assert set(linked["selected_layer_ids"]) == set(ids)
            linked = link_session.link_layers(True)
            linked_revision = linked["revision"]
            link_session.select_layer(ids[0])
            selected = link_session.select_linked_layers()
            assert set(selected["selected_layer_ids"]) == set(ids) and selected["revision"] == linked_revision
            calls = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 91, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 92, "method": "tools/call", "params": {
                    "name": "link_layers", "arguments": {"linked": False}}},
            ]) + "\n")
            replies = io.StringIO(); module.serve_mcp(link_session, calls, replies)
            assert not json.loads(replies.getvalue().splitlines()[-1])["result"]["isError"]
            for invalid in ({"layer_ids": [ids[0], ids[0]], "active": ids[0]},
                            {"layer_ids": [""], "active": ""}):
                try:
                    module._validate_tool("select_layers", invalid)
                except ValueError:
                    pass
                else:
                    raise AssertionError("MCP accepted invalid layer selection IDs")
        with module.MaskSession(command=[str(worker), "--serve", str(root)]) as group_link_session:
            opened = group_link_session.open(original)
            ids = [item["id"] for item in opened["layers"]]
            group_link_session.select_layers([ids[0]], ids[0])
            group_link_session.group_layers("linked-group", "Linked Group")
            selected = group_link_session.select_layer_nodes(["linked-group", ids[1]], "linked-group")
            assert set(selected["selected_layer_node_ids"]) == {"linked-group", ids[1]}
            assert selected["active_layer_node"] == "linked-group"
            linked = group_link_session.link_layers(True)
            group_link_session.select_layer_nodes(["linked-group"], "linked-group")
            selected = group_link_session.select_linked_layers()
            assert set(selected["selected_layer_node_ids"]) == {"linked-group", ids[1]}
            assert selected["revision"] == linked["revision"]
            moved = group_link_session.translate_layers(2, 1)
            assert moved["revision"] != linked["revision"]
            group_link_session.undo()
            calls = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc":"2.0", "id":920, "method":"initialize", "params":{}},
                {"jsonrpc":"2.0", "id":921, "method":"tools/call", "params":{
                    "name":"select_layer_nodes", "arguments":{"node_ids":["linked-group",ids[1]],"active":"linked-group"}}},
                {"jsonrpc":"2.0", "id":922, "method":"tools/call", "params":{
                    "name":"set_layer_nodes_visible", "arguments":{"visible":False}}},
                {"jsonrpc":"2.0", "id":923, "method":"tools/call", "params":{"name":"undo", "arguments":{}}},
            ])+"\n")
            replies=io.StringIO();module.serve_mcp(group_link_session,calls,replies)
            results=[json.loads(line) for line in replies.getvalue().splitlines()]
            assert all(not result["result"]["isError"] for result in results[1:])
            assert group_link_session.state()["groups"][0]["visible"] is True
        with module.MaskSession(command=[str(worker), "--serve", str(root)]) as layout_session:
            opened = layout_session.open(original)
            layout_session.select_layer(layer)
            layout_session.select_rectangle(0, 0, 20, 20)
            changed = layout_session.layout_layers("align_right", frame=0)
            assert changed["revision"] != opened["revision"]
            assert layout_session.undo()["revision"] != changed["revision"]
            calls = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 94, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 95, "method": "tools/call", "params": {
                    "name": "layout_layers", "arguments": {"operation": "align_left", "frame": 0}}},
            ]) + "\n")
            replies = io.StringIO(); module.serve_mcp(layout_session, calls, replies)
            assert not json.loads(replies.getvalue().splitlines()[-1])["result"]["isError"]
            try:
                module._validate_tool("layout_layers", {"operation": "unknown", "frame": 0})
            except ValueError:
                pass
            else:
                raise AssertionError("MCP accepted an unknown layer layout")
        with module.MaskSession(command=[str(worker), "--serve", str(root)]) as move_session:
            initial = move_session.open(original)
            assert len(move_session.select_all_layers()["selected_layer_ids"]) == 2
            moved = move_session.translate_layers(2, -1)
            assert len(moved["selected_layer_ids"]) == 2 and moved["revision"] != initial["revision"]
            move_requests = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 61, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 62, "method": "tools/call",
                 "params": {"name": "translate_layers", "arguments": {"dx": -2, "dy": 1}}},
            ]) + "\n")
            move_replies = io.StringIO()
            module.serve_mcp(move_session, move_requests, move_replies)
            assert json.loads(move_replies.getvalue().splitlines()[-1])["result"]["isError"] is False
            transform_requests = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 63, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 64, "method": "tools/call",
                 "params": {"name": "transform_layers", "arguments": {"operation": "flip_horizontal", "frame": 0}}},
            ]) + "\n")
            transform_replies = io.StringIO()
            module.serve_mcp(move_session, transform_requests, transform_replies)
            assert json.loads(transform_replies.getvalue().splitlines()[-1])["result"]["isError"] is False
            assert len(move_session.transform_layers("flip_horizontal", frame=0)["selected_layer_ids"]) == 2
            assert len(move_session.merge_layers()["layers"]) == 1
        with module.MaskSession(command=[str(worker), "--serve", str(root)]) as session:
            opened = session.open(original)
            assert any(item["id"] == layer for item in opened["layers"])
            original_name = next(item["name"] for item in opened["layers"] if item["id"] == layer)
            bottom = next(item["id"] for item in opened["layers"] if item["id"] != layer)
            session.select_layer(bottom)
            prior_revision = session.state()["revision"]
            filtered = session.set_layer_isolation(True)
            assert filtered["layer_isolation"] and filtered["visible_layers"] == [bottom]
            assert filtered["revision"] == prior_revision
            assert session.select_layer(layer)["visible_layers"] == [layer]
            assert session.select_layer(bottom)["visible_layers"] == [bottom]
            selected_all = session.select_all_layers()
            assert set(selected_all["selected_layer_ids"]) == {layer, bottom}
            assert set(selected_all["visible_layers"]) == {layer, bottom}
            assert selected_all["layer_id"] == bottom and selected_all["revision"] == prior_revision
            all_requests = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 55, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 56, "method": "tools/call",
                 "params": {"name": "select_all_layers", "arguments": {}}},
            ]) + "\n")
            all_responses = io.StringIO()
            module.serve_mcp(session, all_requests, all_responses)
            assert json.loads(all_responses.getvalue().splitlines()[-1])["result"]["isError"] is False
            assert set(session.state()["selected_layer_ids"]) == {layer, bottom}
            session.select_layer(bottom)
            assert not session.set_layer_isolation(False)["layer_isolation"]
            isolation_input = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 51, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 52, "method": "tools/call",
                 "params": {"name": "set_layer_isolation", "arguments": {"enabled": True}}},
            ]) + "\n")
            isolation_output = io.StringIO()
            module.serve_mcp(session, isolation_input, isolation_output)
            isolation_replies = [json.loads(line) for line in isolation_output.getvalue().splitlines()]
            assert [response["id"] for response in isolation_replies] == [51, 52]
            assert isolation_replies[1]["result"]["isError"] is False
            assert session.state()["visible_layers"] == [bottom]
            deselected = session.deselect_layers()
            assert deselected["layer_id"] == "" and deselected["visible_layers"] == []
            assert deselected["revision"] == prior_revision
            deselect_input = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 53, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 54, "method": "tools/call",
                 "params": {"name": "deselect_layers", "arguments": {}}},
            ]) + "\n")
            deselect_output = io.StringIO()
            module.serve_mcp(session, deselect_input, deselect_output)
            assert json.loads(deselect_output.getvalue().splitlines()[-1])["result"]["isError"] is False
            session.select_layer(bottom)
            session.set_layer_isolation(False)
            if expect_search:
                search = session.find_layers("unmatched-layer-query")
                assert search["layer_name_search_active"] and not search["visible_layers"]
                assert search["revision"] == prior_revision and search["layer_id"] == bottom
                assert len(session.find_layers("")["visible_layers"]) == 2
                search_input = io.StringIO("\n".join(json.dumps(item) for item in [
                    {"jsonrpc": "2.0", "id": 53, "method": "initialize", "params": {}},
                    {"jsonrpc": "2.0", "id": 54, "method": "tools/call",
                     "params": {"name": "find_layers", "arguments": {"query": original_name}}},
                ]) + "\n")
                search_output = io.StringIO()
                module.serve_mcp(session, search_input, search_output)
                search_replies = [json.loads(line) for line in search_output.getvalue().splitlines()]
                assert search_replies[-1]["result"]["isError"] is False
                assert layer in session.state()["visible_layers"]
                assert not session.clear_layer_filter()["layer_name_search_active"]
            else:
                try:
                    session.find_layers("unmatched-layer-query")
                except RuntimeError:
                    pass
                else:
                    raise AssertionError("A disabled native search unexpectedly accepted a query")
            for operation in ("tone", "contrast", "color"):
                assert len(session.auto_adjust(operation, frame=0)["layers"]) == 2
            for operation in ("sharpen", "more", "edges"):
                assert len(session.sharpen(operation, frame=0)["layers"]) == 2
            sharpen_requests = io.StringIO(json.dumps({"jsonrpc": "2.0", "id": 0, "method": "initialize", "params": {}}) + "\n" +
                "\n".join(json.dumps({"jsonrpc": "2.0", "id": index, "method": "tools/call",
                    "params": {"name": "sharpen", "arguments": {"operation": operation, "frame": 0}}})
                    for index, operation in enumerate(("sharpen", "more", "edges"), 1)) + "\n")
            sharpen_replies = io.StringIO()
            module.serve_mcp(session, sharpen_requests, sharpen_replies)
            sharpen_responses = [json.loads(line) for line in sharpen_replies.getvalue().splitlines()]
            assert [response["id"] for response in sharpen_responses] == [0, 1, 2, 3]
            assert all(not response["result"]["isError"] for response in sharpen_responses[1:])
            filter_operations = ("average", "blur", "blur_more", "despeckle", "facet", "fragment", "find_edges", "solarize", "ntsc_colors")
            for operation in filter_operations:
                assert len(session.raster_filter(operation, frame=0)["layers"]) == 2
            filter_requests = io.StringIO(json.dumps({"jsonrpc": "2.0", "id": 0, "method": "initialize", "params": {}}) + "\n" +
                "\n".join(json.dumps({"jsonrpc": "2.0", "id": index, "method": "tools/call",
                    "params": {"name": "raster_filter", "arguments": {"operation": operation, "frame": 0}}})
                    for index, operation in enumerate(filter_operations, 1)) + "\n")
            filter_replies = io.StringIO()
            module.serve_mcp(session, filter_requests, filter_replies)
            filter_responses = [json.loads(line) for line in filter_replies.getvalue().splitlines()]
            assert [response["id"] for response in filter_responses] == list(range(10))
            assert all(not response["result"]["isError"] for response in filter_responses[1:])
            for operation in ("clouds", "difference_clouds"):
                assert len(session.render_clouds(operation, 0xff1280e0, 0xffe0b020, 42, frame=0)["layers"]) == 2
            cloud_requests = io.StringIO(json.dumps({"jsonrpc": "2.0", "id": 0, "method": "initialize", "params": {}}) + "\n" +
                "\n".join(json.dumps({"jsonrpc": "2.0", "id": index, "method": "tools/call",
                    "params": {"name": "render_clouds", "arguments": {"operation": operation, "foreground": 0xff1280e0,
                                                                 "background": 0xffe0b020, "seed": 42, "frame": 0}}})
                    for index, operation in enumerate(("clouds", "difference_clouds"), 1)) + "\n" +
                json.dumps({"jsonrpc": "2.0", "id": 3, "method": "tools/call",
                    "params": {"name": "render_clouds", "arguments": {"operation": "clouds", "foreground": 0xff1280e0,
                                                                 "background": 0xffe0b020, "seed": 1 << 32}}}) + "\n")
            cloud_replies = io.StringIO()
            module.serve_mcp(session, cloud_requests, cloud_replies)
            cloud_responses = [json.loads(line) for line in cloud_replies.getvalue().splitlines()]
            assert [response["id"] for response in cloud_responses] == [0, 1, 2, 3]
            assert all(not response["result"]["isError"] for response in cloud_responses[1:3])
            assert cloud_responses[3]["result"]["isError"]
            assert session.reveal_all()["canvas_width"] == 32
            auto_initialize = {"jsonrpc": "2.0", "id": 0, "method": "initialize", "params": {}}
            auto_requests = io.StringIO(json.dumps(auto_initialize) + "\n" + "\n".join(json.dumps({"jsonrpc": "2.0", "id": index,
                "method": "tools/call", "params": {"name": "auto_adjust",
                "arguments": {"operation": operation, "frame": 0}}})
                for index, operation in enumerate(("tone", "contrast", "color"), 1)) + "\n" + json.dumps({
                    "jsonrpc": "2.0", "id": 4, "method": "tools/call",
                    "params": {"name": "reveal_all", "arguments": {}}}) + "\n")
            auto_replies = io.StringIO()
            module.serve_mcp(session, auto_requests, auto_replies)
            auto_responses = [json.loads(line) for line in auto_replies.getvalue().splitlines()]
            assert [response["id"] for response in auto_responses] == [0, 1, 2, 3, 4]
            assert all(not response["result"]["isError"] for response in auto_responses[1:])
            vector_commands = [
                {"name": "create_vector_mask", "arguments": {"mode": "hide_all", "asset_id": "mcp-vector-mask"}},
                {"name": "set_vector_mask_enabled", "arguments": {"enabled": False}},
                {"name": "remove_vector_mask", "arguments": {}},
            ]
            vector_requests = io.StringIO(json.dumps(auto_initialize) + "\n" + "\n".join(json.dumps({
                "jsonrpc": "2.0", "id": index, "method": "tools/call", "params": command})
                for index, command in enumerate(vector_commands, 1)) + "\n")
            vector_replies = io.StringIO()
            module.serve_mcp(session, vector_requests, vector_replies)
            vector_responses = [json.loads(line) for line in vector_replies.getvalue().splitlines()]
            assert [response["id"] for response in vector_responses] == [0, 1, 2, 3]
            assert all(not response["result"]["isError"] for response in vector_responses[1:])
            session.select_layer(layer)
            created_vector = session.create_vector_mask("hide_all", "python-vector-mask")
            assert created_vector["has_vector_mask"] and created_vector["vector_mask_enabled"]
            assert not session.set_vector_mask_enabled(False)["vector_mask_enabled"]
            assert not session.remove_vector_mask()["has_vector_mask"]
            css = session.layer_css(frame=0)
            assert "width:" in css["declarations"] and css["losses"]
            svg = session.layer_svg(frame=0)
            assert "<svg" in svg["svg"] and svg["rasterized"]
            renamed = session.rename_layer(layer, "Python name")
            assert any(item["id"] == layer and item["name"] == "Python name" for item in renamed["layers"])
            reverted = session.revert()
            assert any(item["id"] == layer and item["name"] == original_name for item in reverted["layers"])
            session.undo()
            assert any(item["id"] == layer and item["name"] == "Python name" for item in session.state()["layers"])
            session.undo()
            assert len(session.flatten_image()["layers"]) == 1
            session.undo()
            assert len(session.merge_down()["layers"]) == 1
            session.undo()
            assert len(session.merge_visible()["layers"]) == 1
            session.undo()
            moved = session.arrange_layer("backward")
            assert moved["layers"][0]["id"] == layer
            session.undo()
            session.select_rectangle(2, 1, 13, 8)
            session.grow_selection(frame=0, tolerance=0, current_layer=True, antialias=False)
            session.undo()
            session.similar_selection(frame=0, tolerance=0, current_layer=True, antialias=False)
            session.undo()
            cropped = session.crop_to_selection()
            assert (cropped["canvas_width"], cropped["canvas_height"]) == (11, 7)
            session.undo()
            arbitrary = session.rotate_canvas(30)
            assert (arbitrary["canvas_width"], arbitrary["canvas_height"]) == (44, 44)
            session.undo()
            rotated = session.orient_canvas("rotate_clockwise")
            assert (rotated["canvas_width"], rotated["canvas_height"]) == (32, 32)
            session.undo()
            cut = session.cut_pixels(frame=0)
            assert cut["clipboard_png"].startswith(b"\x89PNG\r\n\x1a\n")
            session.undo()
            session.clear_pixels(frame=0)
            session.undo()
            session.create_layer_mask(mode="hide_all")
            assert not session.apply_layer_mask()["has_mask"]
            session.undo()
            session.set_layer_mask_enabled(False)
            session.undo()
            session.undo()
            assert session.create_mask_from_transparency()["has_mask"]
            session.undo()
            session.create_layer_mask()
            session.paint_layer_mask(4, 4, 10, 4, size=6, argb=0xFF000000)
            session.undo()
            session.redo()
            session.set_clipping_mask(True)
            assert session.state()["has_mask"] and session.state()["clipped"]
            session.save(output)
            assert output.is_file() and original.is_file()
            session.set_clipping_mask(False)
            session.save(output)
            assert not session.state()["clipped"]
            session.select_layer(layer)
            rotation_requests = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 301, "method": "initialize", "params": {}},
                {"jsonrpc": "2.0", "id": 302, "method": "tools/call", "params": {"name": "rotate_canvas", "arguments": {"degrees": -30}}},
                {"jsonrpc": "2.0", "id": 303, "method": "tools/call", "params": {"name": "undo", "arguments": {}}},
            ]) + "\n")
            rotation_out = io.StringIO(); module.serve_mcp(session, rotation_requests, rotation_out)
            rotation_replies = [json.loads(line) for line in rotation_out.getvalue().splitlines()]
            assert [item["id"] for item in rotation_replies] == [301, 302, 303]
            assert not rotation_replies[1]["result"]["isError"] and not rotation_replies[2]["result"]["isError"]
            assert json.loads(rotation_replies[1]["result"]["content"][0]["text"])["canvas_width"] == 44
            incoming = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {"protocolVersion": "2025-11-25", "capabilities": {}, "clientInfo": {"name": "test", "version": "1"}}},
                {"jsonrpc": "2.0", "method": "notifications/initialized"},
                {"jsonrpc": "2.0", "id": 2, "method": "tools/list"},
                {"jsonrpc": "2.0", "id": 3, "method": "tools/call", "params": {"name": "state", "arguments": {}}},
                {"jsonrpc": "2.0", "id": 4, "method": "tools/call", "params": {"name": "create_layer_mask", "arguments": {"frame": -1}}},
                {"jsonrpc": "2.0", "id": 5, "method": "tools/call", "params": {"name": "cut_pixels", "arguments": {"frame": 0}}},
                {"jsonrpc": "2.0", "id": 6, "method": "tools/call", "params": {"name": "grow_selection", "arguments": {"frame": 0, "tolerance": 0, "current_layer": True}}},
                {"jsonrpc": "2.0", "id": 7, "method": "tools/call", "params": {"name": "orient_canvas", "arguments": {"operation": "flip_horizontal"}}},
                {"jsonrpc": "2.0", "id": 8, "method": "tools/call", "params": {"name": "revert", "arguments": {}}},
                {"jsonrpc": "2.0", "id": 9, "method": "tools/call", "params": {"name": "rename_layer", "arguments": {"layer_id": layer, "name": "MCP name"}}},
                {"jsonrpc": "2.0", "id": 15, "method": "tools/call", "params": {"name": "remove_layer_mask", "arguments": {}}},
                {"jsonrpc": "2.0", "id": 13, "method": "tools/call", "params": {"name": "merge_down", "arguments": {}}},
                {"jsonrpc": "2.0", "id": 14, "method": "tools/call", "params": {"name": "undo", "arguments": {}}},
                {"jsonrpc": "2.0", "id": 17, "method": "tools/call", "params": {"name": "merge_visible", "arguments": {}}},
                {"jsonrpc": "2.0", "id": 18, "method": "tools/call", "params": {"name": "undo", "arguments": {}}},
                {"jsonrpc": "2.0", "id": 16, "method": "tools/call", "params": {"name": "undo", "arguments": {}}},
                {"jsonrpc": "2.0", "id": 10, "method": "tools/call", "params": {"name": "flatten_image", "arguments": {}}},
                {"jsonrpc": "2.0", "id": 11, "method": "tools/call", "params": {"name": "layer_css", "arguments": {"frame": 0}}},
                {"jsonrpc": "2.0", "id": 12, "method": "tools/call", "params": {"name": "layer_svg", "arguments": {"frame": 0}}},
                {"jsonrpc": "2.0", "id": 19, "method": "tools/call", "params": {"name": "create_layer_mask", "arguments": {"mode": "hide_all"}}},
                {"jsonrpc": "2.0", "id": 20, "method": "tools/call", "params": {"name": "apply_layer_mask", "arguments": {}}},
            ]) + "\n")
            outgoing = io.StringIO()
            module.serve_mcp(session, incoming, outgoing)
            replies = [json.loads(line) for line in outgoing.getvalue().splitlines()]
            assert [reply["id"] for reply in replies] == [1, 2, 3, 4, 5, 6, 7, 8, 9, 15, 13, 14, 17, 18, 16, 10, 11, 12, 19, 20]
            assert any(tool["name"] == "create_layer_mask" for tool in replies[1]["result"]["tools"])
            assert any(tool["name"] == "cut_pixels" for tool in replies[1]["result"]["tools"])
            assert any(tool["name"] == "clear_pixels" for tool in replies[1]["result"]["tools"])
            assert any(tool["name"] == "grow_selection" for tool in replies[1]["result"]["tools"])
            assert any(tool["name"] == "similar_selection" for tool in replies[1]["result"]["tools"])
            assert any(tool["name"] == "arrange_layer" for tool in replies[1]["result"]["tools"])
            assert any(tool["name"] == "set_layer_mask_enabled" for tool in replies[1]["result"]["tools"])
            assert any(tool["name"] == "create_mask_from_transparency" for tool in replies[1]["result"]["tools"])
            assert any(tool["name"] == "apply_layer_mask" for tool in replies[1]["result"]["tools"])
            assert any(tool["name"] == "crop_to_selection" for tool in replies[1]["result"]["tools"])
            assert any(tool["name"] == "orient_canvas" for tool in replies[1]["result"]["tools"])
            assert any(tool["name"] == "rotate_canvas" for tool in replies[1]["result"]["tools"])
            assert any(tool["name"] == "rename_layer" for tool in replies[1]["result"]["tools"])
            assert any(tool["name"] == "revert" for tool in replies[1]["result"]["tools"])
            assert any(tool["name"] == "flatten_image" for tool in replies[1]["result"]["tools"])
            assert any(tool["name"] == "merge_down" for tool in replies[1]["result"]["tools"])
            assert any(tool["name"] == "merge_visible" for tool in replies[1]["result"]["tools"])
            assert any(tool["name"] == "layer_css" for tool in replies[1]["result"]["tools"])
            assert any(tool["name"] == "layer_svg" for tool in replies[1]["result"]["tools"])
            assert replies[2]["result"]["isError"] is False
            assert replies[3]["result"]["isError"] is True
            image = next(item for item in replies[4]["result"]["content"] if item["type"] == "image")
            assert image["mimeType"] == "image/png" and base64.b64decode(image["data"]).startswith(b"\x89PNG\r\n\x1a\n")
            assert replies[5]["result"]["isError"] is False
            assert replies[6]["result"]["isError"] is False
            assert replies[7]["result"]["isError"] is False
            assert replies[8]["result"]["isError"] is False
            assert replies[9]["result"]["isError"] is False
            assert replies[10]["result"]["isError"] is False
            assert replies[11]["result"]["isError"] is False
            assert replies[12]["result"]["isError"] is False
            assert replies[13]["result"]["isError"] is False
            assert replies[14]["result"]["isError"] is False
            assert replies[15]["result"]["isError"] is False
            assert replies[16]["result"]["isError"] is False
            assert replies[17]["result"]["isError"] is False
            assert replies[18]["result"]["isError"] is False
            assert replies[19]["result"]["isError"] is False
            assert not session.state()["has_mask"]
            transparency_input = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 30, "method": "initialize",
                 "params": {"protocolVersion": "2025-11-25", "capabilities": {}, "clientInfo": {"name": "test", "version": "1"}}},
                {"jsonrpc": "2.0", "id": 31, "method": "tools/call",
                 "params": {"name": "create_mask_from_transparency", "arguments": {}}},
            ]) + "\n")
            transparency_output = io.StringIO()
            module.serve_mcp(session, transparency_input, transparency_output)
            transparency_replies = [json.loads(line) for line in transparency_output.getvalue().splitlines()]
            assert [reply["id"] for reply in transparency_replies] == [30, 31]
            assert transparency_replies[1]["result"]["isError"] is False and session.state()["has_mask"]
            session.undo()
            before_purge = session.state()
            purged = session.purge_histories()
            assert not purged["can_undo"] and not purged["can_redo"]
            assert purged["revision"] == before_purge["revision"]
            session.rename_layer(purged["layer_id"], "After purge")
            revision = session.state()["revision"]
            purge_input = io.StringIO("\n".join(json.dumps(item) for item in [
                {"jsonrpc": "2.0", "id": 40, "method": "initialize",
                 "params": {"protocolVersion": "2025-11-25", "capabilities": {}, "clientInfo": {"name": "test", "version": "1"}}},
                {"jsonrpc": "2.0", "id": 41, "method": "tools/call",
                 "params": {"name": "purge_histories", "arguments": {}}},
            ]) + "\n")
            purge_output = io.StringIO()
            module.serve_mcp(session, purge_input, purge_output)
            purge_replies = [json.loads(line) for line in purge_output.getvalue().splitlines()]
            assert [reply["id"] for reply in purge_replies] == [40, 41]
            assert purge_replies[1]["result"]["isError"] is False
            assert not session.state()["can_undo"] and session.state()["revision"] == revision


if __name__ == "__main__":
    main()
