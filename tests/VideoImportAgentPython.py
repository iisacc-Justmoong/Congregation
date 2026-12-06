"""Import a generated local video through isolated Python and MCP sessions."""
import importlib.util,io,json,subprocess,sys,tempfile
from pathlib import Path
def main():
 worker,fixture,resources,module_path=map(Path,sys.argv[1:5])
 spec=importlib.util.spec_from_file_location('congregation_mask',module_path);module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module)
 with tempfile.TemporaryDirectory(dir=resources) as directory:
  root=Path(directory);source=root/'source.iisc';video=root/'movie.mkv'
  subprocess.run([str(fixture),'--fixture',directory,str(source),str(video)],check=True)
  original=source.read_bytes();video_bytes=video.read_bytes()
  with module.MaskSession(command=[str(worker),'--serve',directory]) as session:
   session.open(source);state=session.state()
   for arguments in ({'path':video,'frame':2,'x':0,'y':0,'expected_revision':state['revision']+1},
                     {'path':video,'frame':2,'x':0,'y':0,'expected_generation':state['history_generation']+1},
                     {'path':video,'frame':6,'x':0,'y':0}):
    try:session.import_video(**arguments);raise AssertionError('Invalid video import accepted')
    except RuntimeError:pass
    assert session.state()['revision']==state['revision']
   result=session.import_video(video,frame=2,x=0,y=0,expected_revision=state['revision'],expected_generation=state['history_generation'])
   assert result['revision']!=state['revision'] and isinstance(result['warnings'],list)
   output=root/'result.iisc';session.save_copy(output);subprocess.run([str(fixture),'--inspect',str(output)],check=True)
   session.undo();session.redo();after=root/'redo.iisc';session.save_copy(after);subprocess.run([str(fixture),'--inspect',str(after)],check=True)
   session.undo()
   requests=io.StringIO('\n'.join(json.dumps(value) for value in [
    {'jsonrpc':'2.0','id':1,'method':'initialize','params':{}},
    {'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'import_video','arguments':{'path':str(video),'frame':2,'x':0,'y':0}}}])+'\n')
   replies=io.StringIO();module.serve_mcp(session,requests,replies)
   assert not json.loads(replies.getvalue().splitlines()[-1])['result']['isError']
   mcp=root/'mcp.iisc';session.save_copy(mcp);subprocess.run([str(fixture),'--inspect',str(mcp)],check=True)
  assert source.read_bytes()==original and video.read_bytes()==video_bytes
 print('VIDEO_IMPORT_AGENT_INTEGRATION_OK')
if __name__=='__main__':main()
