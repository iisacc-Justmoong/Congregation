"""Test independent slice transactions and inspection through Python and MCP."""
import importlib.util
import io
import json
from pathlib import Path
import sys
import tempfile


def main():
    worker,resources,module_path=map(Path,sys.argv[1:4])
    spec=importlib.util.spec_from_file_location("congregation_mask",module_path)
    module=importlib.util.module_from_spec(spec); spec.loader.exec_module(module)
    budget=dict(maximum_frames=8,maximum_pixels=4096,maximum_slices=16,maximum_layout_work=10000)
    with tempfile.TemporaryDirectory(dir=resources) as directory:
        with module.MaskSession(command=[str(worker),"--serve",directory]) as session:
            session.create_document(8,8)
            session.render_clouds("clouds",0xff000000,0xffffffff,1)
            original=session.state(); layer=original["layer_id"]
            added=session.new_layer_based_slice("slice-python",**budget)
            assert added["slices"]==[{"id":"slice-python","layer_id":layer}]
            layout=session.layer_slice_layout(**budget)
            assert layout["layers"]==[{"id":"slice-python","layer_id":layer,
                                       "bounds":{"x":0,"y":0,"width":8,"height":8}}]
            assert layout["automatic"]==[]
            preferences=session.set_snap_settings(enabled=True,grid=False,document_bounds=False,slices=True)
            assert preferences["snap_slices"] and not preferences["snap_layers"]
            snapped=session.snap_position(7,4,scale_x=1,scale_y=1,grid_visible=False,tolerance=2)
            assert snapped=={"x":8.0,"y":4.0,"matched_x":True,"matched_y":False}
            assert session.snap_to_all(grid_visible=False)["snap_slices"]
            try:
                session.new_layer_based_slice("duplicate",**budget)
            except RuntimeError:
                pass
            else:
                raise AssertionError("a duplicate target was accepted")
            assert session.state()["slices"]==added["slices"]
            session.clear_layer_slices(); assert session.state()["slices"]==[]
            session.undo(); assert session.state()["slices"]==added["slices"]
            requests=io.StringIO("\n".join(json.dumps(value) for value in [
                {"jsonrpc":"2.0","id":1,"method":"initialize","params":{}},
                {"jsonrpc":"2.0","id":2,"method":"tools/list","params":{}},
                {"jsonrpc":"2.0","id":3,"method":"tools/call","params":{
                    "name":"layer_slice_layout","arguments":budget}},
                {"jsonrpc":"2.0","id":4,"method":"tools/call","params":{
                    "name":"clear_layer_slices","arguments":{}}},
            ])+"\n")
            replies=io.StringIO(); module.serve_mcp(session,requests,replies)
            results=[json.loads(line) for line in replies.getvalue().splitlines()]
            assert {"new_layer_based_slice","clear_layer_slices","layer_slice_layout"} <= {
                item["name"] for item in results[1]["result"]["tools"]}
            assert not results[2]["result"]["isError"] and not results[3]["result"]["isError"]
            assert json.loads(results[2]["result"]["content"][0]["text"])==layout
            assert session.state()["slices"]==[]
    print("MASK_AGENT_LAYER_SLICES_OK")


if __name__=="__main__":
    main()
