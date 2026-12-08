"""Check preset selection and explicit monitor profiles through agent APIs."""
import importlib.util
import io
import json
from pathlib import Path
import sys
import tempfile

worker,scratch,module_path,resources=map(Path,sys.argv[1:5])
spec=importlib.util.spec_from_file_location("congregation_mask",module_path)
module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module)
with tempfile.TemporaryDirectory(dir=scratch) as folder:
    with module.MaskSession(command=[str(worker),"--serve",folder]) as session:
        session.create_document(2,2)
        session.text_layer("create",text="sample",font_family="Pretendard",font_size=12,color_argb=0xff808080,
                           width=2,height=2,pixels_argb=[0xff808080]*4,maximum_pixels=4,x=0,y=0)
        info=session.text_layer_info()
        params=dict(resource_directory=resources,frame=0,maximum_pixels=4,proof_colors=True,gamut_warning=False)
        cyan=session.proof_preview(proof_type="cyan_plate",**params)
        black=session.proof_preview(proof_type="black_plate",**params)
        assert cyan["pixels_argb"]!=black["pixels_argb"] and cyan["revision"]==info["revision"]
        try:
            session.proof_preview(proof_type="monitor_rgb",**params)
            raise AssertionError("Monitor proof accepted no profile")
        except RuntimeError:
            pass
        monitor=session.proof_preview(proof_type="monitor_rgb",monitor_profile_path=resources/"color/print-srgb.icc",**params)
        assert monitor["proof_type"]=="monitor_rgb" and monitor["revision"]==info["revision"]
        requests=io.StringIO("\n".join(json.dumps(item) for item in [
            {"jsonrpc":"2.0","id":1,"method":"initialize","params":{}},
            {"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"proof_preview","arguments":{
                "resource_directory":str(resources),"frame":0,"maximum_pixels":4,"proof_colors":True,
                "gamut_warning":False,"proof_type":"legacy_mac_rgb"}}},
        ])+"\n")
        output=io.StringIO();module.serve_mcp(session,requests,output)
        assert not json.loads(output.getvalue().splitlines()[1])["result"]["isError"]
