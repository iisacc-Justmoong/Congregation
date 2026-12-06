"""Check adjustment argument validation and MCP routing without a process."""
import importlib.util
import io
import json
from pathlib import Path
import sys

spec = importlib.util.spec_from_file_location('congregation_mask', Path(sys.argv[1]))
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)

class Session:
    def __init__(self): self.calls = []
    def call(self, method, **arguments):
        self.calls.append((method, arguments))
        return {'revision': 2}

session = Session()
assert module.MaskSession.adjust_image(session, 'invert', frame=0, expected_revision=1,
                                        expected_generation=3) == {'revision': 2}
assert session.calls == [('adjust_image', {'operation': 'invert', 'frame': 0,
                                          'expected_revision': 1, 'expected_generation': 3})]
for arguments in ({'operation': 'invalid'}, {'operation': 'invert', 'frame': True},
                  {'operation': 'desaturate', 'frame': -1}, {'operation': 'invert', 'expected_revision': True}):
    try:
        module._validate_tool('adjust_image', arguments)
        raise AssertionError('Invalid adjustment input was accepted')
    except ValueError:
        pass
requests = io.StringIO('\n'.join(json.dumps(value) for value in [
    {'jsonrpc':'2.0', 'id':1, 'method':'initialize', 'params':{}},
    {'jsonrpc':'2.0', 'id':2, 'method':'tools/call', 'params': {
        'name':'adjust_image', 'arguments':{'operation':'desaturate', 'frame':0}}},
]) + '\n')
replies = io.StringIO(); module.serve_mcp(session, requests, replies)
assert not json.loads(replies.getvalue().splitlines()[-1])['result']['isError']
assert session.calls[-1] == ('adjust_image', {'operation':'desaturate', 'frame':0})
print('IMMEDIATE_ADJUSTMENTS_AGENT_CONTRACT_OK')
