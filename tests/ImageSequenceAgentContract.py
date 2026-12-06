"""Check explicit sequence paths, validation and the MCP dispatch boundary."""
import importlib.util,io,json,sys
from pathlib import Path
spec=importlib.util.spec_from_file_location('congregation_mask',Path(sys.argv[1]));module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module)
class Session:
 def __init__(self):self.calls=[]
 def call(self,method,**arguments):self.calls.append((method,arguments));return {'revision':4}
session=Session()
module.MaskSession.import_image_sequence(session,[Path('/fixture/frame2.png'),Path('/fixture/frame1.png')],frame=2,x=0,y=0,expected_revision=3,expected_generation=7)
assert session.calls==[('import_image_sequence',{'paths':['/fixture/frame2.png','/fixture/frame1.png'],'frame':2,'x':0,'y':0,'expected_revision':3,'expected_generation':7})]
for arguments in ({},{'paths':[],'frame':0,'x':0,'y':0},{'paths':['a','a'],'frame':0,'x':0,'y':0},
                  {'paths':['a'],'frame':True,'x':0,'y':0},{'paths':['a'],'frame':-1,'x':0,'y':0},
                  {'paths':['a'],'frame':0,'x':True,'y':0},{'paths':['a']*257,'frame':0,'x':0,'y':0}):
 try:module._validate_tool('import_image_sequence',arguments);raise AssertionError('Invalid image sequence request accepted')
 except ValueError:pass
requests=io.StringIO('\n'.join(json.dumps(value) for value in [
 {'jsonrpc':'2.0','id':1,'method':'initialize','params':{}},
 {'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'import_image_sequence','arguments':{'paths':['a.png','b.png'],'frame':2,'x':0,'y':0}}}])+'\n')
replies=io.StringIO();module.serve_mcp(session,requests,replies)
assert not json.loads(replies.getvalue().splitlines()[-1])['result']['isError']
assert session.calls[-1]==('import_image_sequence',{'paths':['a.png','b.png'],'frame':2,'x':0,'y':0})
print('IMAGE_SEQUENCE_AGENT_CONTRACT_OK')
