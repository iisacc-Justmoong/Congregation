"""Check path, frame, placement and stale-state arguments at the MCP boundary."""
import importlib.util,io,json,sys
from pathlib import Path
spec=importlib.util.spec_from_file_location('congregation_mask',Path(sys.argv[1]));module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module)
class Session:
 def __init__(self):self.calls=[]
 def call(self,method,**arguments):self.calls.append((method,arguments));return {'revision':4}
session=Session();module.MaskSession.import_video(session,Path('/fixture/movie.mkv'),frame=2,x=0,y=0,expected_revision=3,expected_generation=7)
assert session.calls==[('import_video',{'path':'/fixture/movie.mkv','frame':2,'x':0,'y':0,'expected_revision':3,'expected_generation':7})]
for arguments in ({},{'path':'a','frame':True,'x':0,'y':0},{'path':'a','frame':-1,'x':0,'y':0},
                  {'path':'a','frame':1,'x':True,'y':0}):
 try:module._validate_tool('import_video',arguments);raise AssertionError('Invalid video import request accepted')
 except ValueError:pass
requests=io.StringIO('\n'.join(json.dumps(value) for value in [
 {'jsonrpc':'2.0','id':1,'method':'initialize','params':{}},
 {'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'import_video','arguments':{'path':'a.mkv','frame':2,'x':0,'y':0}}}])+'\n')
replies=io.StringIO();module.serve_mcp(session,requests,replies)
assert not json.loads(replies.getvalue().splitlines()[-1])['result']['isError']
assert session.calls[-1]==('import_video',{'path':'a.mkv','frame':2,'x':0,'y':0})
print('VIDEO_IMPORT_AGENT_CONTRACT_OK')
