"""Check the independent Python and MCP print contract without a printer."""
import importlib.util
import io
import json
from pathlib import Path
import sys

spec = importlib.util.spec_from_file_location("congregation_mask", sys.argv[1])
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)


class FakeSession:
    def __init__(self):
        self.calls = []

    def call(self, name, **arguments):
        self.calls.append((name, arguments))
        return {"status": "uncertain", "job_id": 17}


fake = FakeSession()
value = module.MaskSession.print_one_copy(fake, printer="Office", resource_directory=Path("/resources"),
                                          allow_print=True, allow_system_defaults=True, frame=0)
assert value == {"status": "uncertain", "job_id": 17}
assert fake.calls == [("print_one_copy", {"printer": "Office", "resource_directory": "/resources",
                                         "allow_print": True, "allow_system_defaults": True, "frame": 0})]
valid = fake.calls[0][1]
module._validate_tool("print_one_copy", valid)
for invalid in ({**valid, "allow_print": False}, {**valid, "allow_system_defaults": False},
                {**valid, "frame": -1}, {key: value for key, value in valid.items() if key != "printer"}):
    try:
        module._validate_tool("print_one_copy", invalid)
    except ValueError:
        pass
    else:
        raise AssertionError("The MCP print schema accepted an invalid authorization or input")
requests = [
    {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {}},
    {"jsonrpc": "2.0", "id": 2, "method": "tools/list"},
    {"jsonrpc": "2.0", "id": 3, "method": "tools/call",
     "params": {"name": "print_one_copy", "arguments": valid}},
]
output = io.StringIO()
module.serve_mcp(fake, io.StringIO("\n".join(map(json.dumps, requests)) + "\n"), output)
responses = list(map(json.loads, output.getvalue().splitlines()))
assert "print_one_copy" in {tool["name"] for tool in responses[1]["result"]["tools"]}
assert json.loads(responses[2]["result"]["content"][0]["text"])["status"] == "uncertain"
print("MASK_AGENT_PRINT_PYTHON_OK")
