"""Exercise explicit playhead and revision guards at the Python/MCP boundary."""
import importlib.util, io, json, sys
from pathlib import Path
spec = importlib.util.spec_from_file_location('congregation_mask', Path(sys.argv[1]))
module = importlib.util.module_from_spec(spec); spec.loader.exec_module(module)
class Session:
    def __init__(self): self.calls = []
    def call(self, method, **arguments): self.calls.append((method, arguments)); return {'revision': 4}
session = Session()
module.MaskSession.new_blank_video_layer(session, 23, expected_revision=3, expected_generation=7)
assert session.calls == [('new_blank_video_layer', {'frame': 23, 'expected_revision': 3, 'expected_generation': 7})]
for arguments in ({}, {'frame': True}, {'frame': -1}, {'frame': 4294967296}, {'frame': 1, 'expected_revision': -1}):
    try: module._validate_tool('new_blank_video_layer', arguments); raise AssertionError('Invalid frame accepted')
    except ValueError: pass
requests = io.StringIO('\n'.join(json.dumps(value) for value in [
    {'jsonrpc':'2.0', 'id':1, 'method':'initialize', 'params':{}},
    {'jsonrpc':'2.0', 'id':2, 'method':'tools/call', 'params':{'name':'new_blank_video_layer', 'arguments':{'frame':23}}}])+'\n')
replies = io.StringIO(); module.serve_mcp(session, requests, replies)
assert not json.loads(replies.getvalue().splitlines()[-1])['result']['isError']
assert session.calls[-1] == ('new_blank_video_layer', {'frame':23})
print('BLANK_VIDEO_AGENT_CONTRACT_OK')
