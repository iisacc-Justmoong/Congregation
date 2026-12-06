"""Verify independent layer-style methods and MCP schemas without a GUI."""
import importlib.util
import io
import json
from pathlib import Path
import sys

spec=importlib.util.spec_from_file_location('congregation_mask',Path(sys.argv[1]))
module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module)
class Session:
    def __init__(self): self.calls=[]
    def call(self,method,**arguments): self.calls.append((method,arguments));return {'revision':4}
session=Session()
module.MaskSession.copy_layer_style(session)
module.MaskSession.paste_layer_style(session,expected_revision=3,expected_generation=7)
module.MaskSession.clear_layer_style(session,expected_revision=4)
assert session.calls==[('copy_layer_style',{}),('paste_layer_style',{'expected_revision':3,'expected_generation':7}),
                       ('clear_layer_style',{'expected_revision':4})]
for name,args in [('copy_layer_style',{'unexpected':True}),('paste_layer_style',{'expected_revision':True}),
                  ('clear_layer_style',{'expected_generation':-1})]:
    try: module._validate_tool(name,args);raise AssertionError('Invalid style arguments accepted')
    except ValueError: pass
requests=io.StringIO('\n'.join(json.dumps(value) for value in [
    {'jsonrpc':'2.0','id':1,'method':'initialize','params':{}},
    {'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'paste_layer_style','arguments':{'expected_revision':3}}},
])+'\n');replies=io.StringIO();module.serve_mcp(session,requests,replies)
assert not json.loads(replies.getvalue().splitlines()[-1])['result']['isError']
assert session.calls[-1]==('paste_layer_style',{'expected_revision':3})
print('LAYER_STYLE_AGENT_CONTRACT_OK')
