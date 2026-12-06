"""Verify explicit Boolean operation and revision guards at the MCP boundary."""
import importlib.util,io,json,sys
from pathlib import Path
spec=importlib.util.spec_from_file_location('congregation_mask',Path(sys.argv[1]));module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module)
class Session:
 def __init__(self):self.calls=[]
 def call(self,method,**arguments):self.calls.append((method,arguments));return {'revision':4}
session=Session();module.MaskSession.combine_shapes(session,'union',expected_revision=3,expected_generation=7)
assert session.calls==[('combine_shapes',{'operation':'union','expected_revision':3,'expected_generation':7})]
for arguments in ({'operation':'invalid'},{'operation':'union','expected_revision':True},{'operation':'xor','expected_generation':-1}):
 try:module._validate_tool('combine_shapes',arguments);raise AssertionError('Invalid Boolean request accepted')
 except ValueError:pass
requests=io.StringIO('\n'.join(json.dumps(value) for value in [
 {'jsonrpc':'2.0','id':1,'method':'initialize','params':{}},
 {'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'combine_shapes','arguments':{'operation':'intersect'}}}])+'\n')
replies=io.StringIO();module.serve_mcp(session,requests,replies)
assert not json.loads(replies.getvalue().splitlines()[-1])['result']['isError']
assert session.calls[-1]==('combine_shapes',{'operation':'intersect'})
print('COMBINE_SHAPES_AGENT_CONTRACT_OK')
