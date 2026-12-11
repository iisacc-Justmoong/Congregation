"""Check generation command and MCP schema without launching a worker or model."""
import importlib.util
from pathlib import Path
import sys

source = Path(sys.argv[1])
spec = importlib.util.spec_from_file_location("congregation_mask", source)
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)

class Session:
    def __init__(self): self.calls = []
    def call(self, name, **kwargs):
        self.calls.append((name, kwargs))
        return {"revision": 4}

session = Session()
result = module.MaskSession.generate(session, operation="inpaint", model="/Society/Models/model.safetensors",
    prompt="a tree", width=512, height=512, steps=20, guidance=3, seed=1, frame=0)
assert result["revision"] == 4 and session.calls[0][0] == "generate"
assert session.calls[0][1]["operation"] == "inpaint"
assert "generate" in module._tool_catalog(object())
try:
    module.MaskSession.generate(session, operation="unknown", model="/model", prompt="x", width=512,
                                height=512, steps=20, guidance=3, seed=1, frame=0)
except ValueError:
    pass
else:
    raise AssertionError("Unsupported generation operation was forwarded")
try:
    module.MaskSession.generate(session, operation="image", model="/model", prompt="x" * 32001,
                                width=512, height=512, steps=20, guidance=3, seed=1, frame=0)
except ValueError:
    pass
else:
    raise AssertionError("An overlong prompt was forwarded")
