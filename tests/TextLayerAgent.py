"""Verify text-source editing and rasterization through Python and MCP."""
import importlib.util
import io
import json
from pathlib import Path
import sys
import tempfile

worker, scratch, module_path = map(Path, sys.argv[1:4])
spec = importlib.util.spec_from_file_location("congregation_mask", module_path)
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)
with tempfile.TemporaryDirectory(dir=scratch) as folder:
    root=Path(folder)
    with module.MaskSession(command=[str(worker),"--serve",str(root)]) as session:
        session.create_document(4,4)
        args=dict(text="Hello",font_family="Pretendard",font_size=12,color_argb=0xff112233,
                  width=2,height=2,pixels_argb=[0xff112233]*4,maximum_pixels=4)
        session.text_layer("create",x=0,y=0,**args)
        assert session.text_layer_info()["text"]=="Hello"
        args["text"]="Changed"
        session.text_layer("replace",**args)
        assert session.text_layer_info()["text"]=="Changed"
        session.undo()
        assert session.text_layer_info()["text"]=="Hello"
        requests=io.StringIO("\n".join(json.dumps(item) for item in [
            {"jsonrpc":"2.0","id":1,"method":"initialize","params":{}},
            {"jsonrpc":"2.0","id":2,"method":"tools/call","params":{
                "name":"rasterize_layer_content","arguments":{"mode":"type","frame":0}}},
        ])+"\n")
        replies=io.StringIO();module.serve_mcp(session,requests,replies)
        assert not json.loads(replies.getvalue().splitlines()[1])["result"]["isError"]
        try:
            session.text_layer_info()
            raise AssertionError("Rasterization retained editable text")
        except RuntimeError:
            pass
        session.undo()
        assert session.text_layer_info()["text"]=="Hello"
        destination=root/"text.iisc";session.save(destination)
    with module.MaskSession(command=[str(worker),"--serve",str(root)]) as session:
        session.open(destination)
        assert session.text_layer_info()["text"]=="Hello"
