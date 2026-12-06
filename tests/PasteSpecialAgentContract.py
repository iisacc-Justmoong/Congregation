"""Exercise Python and MCP argument contracts without launching an application."""
import importlib.util
import io
import json
from pathlib import Path
import sys

spec = importlib.util.spec_from_file_location('congregation_mask', Path(sys.argv[1]))
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)

class Session:
    def __init__(self):
        self.calls = []
    def call(self, name, **arguments):
        self.calls.append((name, arguments))
        return {'revision': 4}

session = Session()
reply = module.MaskSession.paste_special_png(session, b'\x89PNG', mode='into_selection', x=3, y=-2,
                                              expected_revision=3, expected_generation=2)
assert reply == {'revision': 4}
assert session.calls == [('paste_special_png', {'png': [137, 80, 78, 71], 'mode': 'into_selection',
                          'x': 3, 'y': -2, 'expected_revision': 3, 'expected_generation': 2})]
for arguments in (
    {'png': [], 'mode': 'in_place', 'x': 0, 'y': 0},
    {'png': [True], 'mode': 'in_place', 'x': 0, 'y': 0},
    {'png': [256], 'mode': 'in_place', 'x': 0, 'y': 0},
    {'png': [3.5], 'mode': 'in_place', 'x': 0, 'y': 0},
    {'png': [0] * 131073, 'mode': 'in_place', 'x': 0, 'y': 0},
    {'png': [1], 'mode': 'other', 'x': 0, 'y': 0},
    {'png': [1], 'mode': 'in_place', 'x': float('nan'), 'y': 0},
):
    try:
        module._validate_tool('paste_special_png', arguments)
        raise AssertionError('Invalid agent paste arguments were accepted')
    except ValueError:
        pass

requests = io.StringIO('\n'.join(json.dumps(item) for item in [
    {'jsonrpc': '2.0', 'id': 1, 'method': 'initialize', 'params': {}},
    {'jsonrpc': '2.0', 'id': 2, 'method': 'tools/list', 'params': {}},
    {'jsonrpc': '2.0', 'id': 3, 'method': 'tools/call', 'params': {
        'name': 'paste_special_png', 'arguments': {'png': [137, 80, 78, 71],
        'mode': 'outside_selection', 'x': 5, 'y': 6}}},
]) + '\n')
replies = io.StringIO()
module.serve_mcp(session, requests, replies)
values = [json.loads(line) for line in replies.getvalue().splitlines()]
assert 'paste_special_png' in {item['name'] for item in values[1]['result']['tools']}
assert not values[2]['result']['isError']
assert session.calls[-1] == ('paste_special_png', {'png': [137, 80, 78, 71],
                                                   'mode': 'outside_selection', 'x': 5, 'y': 6})
print('PASTE_SPECIAL_AGENT_CONTRACT_OK')
