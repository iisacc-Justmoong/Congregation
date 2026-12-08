"""Verify count groups and view preferences via the native Python/MCP agent."""
import importlib.util
import io
import json
from pathlib import Path
import subprocess
import sys
import tempfile

worker, fixture, scratch, module_path = map(Path,sys.argv[1:5])
spec=importlib.util.spec_from_file_location("congregation_mask",module_path)
module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module)
group={"id":"g1","name":"Cells","color_argb":0xff336699,"marker_size":4,"label_size":12,
       "visible":True,"markers":[{"id":"m1","x":10.0,"y":20.0}]}
with tempfile.TemporaryDirectory(dir=scratch) as directory:
    root=Path(directory);document=root/"source.iisc";saved=root/"saved.iisc"
    subprocess.run([str(fixture),"--fixture",str(root),str(document)],check=True)
    with module.MaskSession(command=[str(worker),"--serve",str(root)]) as session:
        session.open(document);initial=session.count_groups();assert initial["groups"]==[]
        session.set_count_groups([group],expected_revision=initial["revision"],expected_generation=initial["history_generation"])
        assert session.count_groups()["groups"]==[group]
        try:
            session.set_count_groups([],expected_revision=initial["revision"])
            raise AssertionError("Stale count edit accepted")
        except RuntimeError:
            pass
        session.undo();assert session.count_groups()["groups"]==[]
        session.redo();assert session.count_groups()["groups"]==[group]
        for name in ("notes","artboard_names","smart_guides","count"):
            state=session.set_extra_visibility(name,False)
            assert state[("document_notes_visible" if name=="notes" else name+"_visible")] is False
        session.set_all_extras(True)
        requests=io.StringIO("\n".join(json.dumps(item) for item in [
            {"jsonrpc":"2.0","id":1,"method":"initialize","params":{}},
            {"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"count_groups","arguments":{}}},
            {"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"set_count_groups","arguments":{"groups":[]}}},
        ])+"\n");replies=io.StringIO();module.serve_mcp(session,requests,replies)
        responses=[json.loads(line)["result"] for line in replies.getvalue().splitlines()][1:]
        assert all(not response["isError"] for response in responses)
        assert json.loads(responses[0]["content"][0]["text"])["groups"]==[group]
        session.undo();assert session.count_groups()["groups"]==[group]
        session.save(saved)
    with module.MaskSession(command=[str(worker),"--serve",str(root)]) as reopened:
        reopened.open(saved);assert reopened.count_groups()["groups"]==[group]
print("VIEW_EXTRAS_AGENT_OK")
