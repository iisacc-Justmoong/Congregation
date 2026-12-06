"""Validate explicit frame operation and revision arguments at the MCP boundary."""
import importlib.util,io,json,sys
from pathlib import Path
spec=importlib.util.spec_from_file_location('congregation_mask',Path(sys.argv[1]));module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module)
class Session:
 def __init__(self): self.calls=[]
 def call(self,method,**arguments): self.calls.append((method,arguments));return {'revision':4}
session=Session();module.MaskSession.edit_video_frame(session,'insert',1,expected_revision=3,expected_generation=7)
assert session.calls==[('edit_video_frame',{'operation':'insert','frame':1,'expected_revision':3,'expected_generation':7})]
for arguments in ({},{'operation':'invalid','frame':1},{'operation':'insert','frame':True},
                  {'operation':'delete','frame':-1},{'operation':'duplicate','frame':4294967296}):
 try:module._validate_tool('edit_video_frame',arguments);raise AssertionError('Invalid video frame request accepted')
 except ValueError:pass
requests=io.StringIO('\n'.join(json.dumps(value) for value in [
 {'jsonrpc':'2.0','id':1,'method':'initialize','params':{}},
 {'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'edit_video_frame','arguments':{'operation':'delete','frame':1}}}])+'\n')
replies=io.StringIO();module.serve_mcp(session,requests,replies)
assert not json.loads(replies.getvalue().splitlines()[-1])['result']['isError']
assert session.calls[-1]==('edit_video_frame',{'operation':'delete','frame':1})
print('VIDEO_FRAMES_AGENT_CONTRACT_OK')
