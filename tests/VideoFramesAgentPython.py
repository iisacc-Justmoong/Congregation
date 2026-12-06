"""Exercise all frame commands with an isolated native Python/MCP worker."""
import importlib.util,io,json,subprocess,sys,tempfile
from pathlib import Path
def main():
 worker,fixture,resources,module_path=map(Path,sys.argv[1:5])
 spec=importlib.util.spec_from_file_location('congregation_mask',module_path);module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module)
 with tempfile.TemporaryDirectory(dir=resources) as directory:
  root=Path(directory);source=root/'source.iisc';subprocess.run([str(fixture),'--fixture',directory,str(source)],check=True);original=source.read_bytes()
  with module.MaskSession(command=[str(worker),'--serve',directory]) as session:
   session.open(source);state=session.state();layer=state['layers'][-1]['id'];session.select_layers([layer],layer)
   for operation in ('insert','duplicate','delete'):
    state=session.state()
    try:session.edit_video_frame(operation,1,expected_revision=state['revision']+1);raise AssertionError('Stale frame edit accepted')
    except RuntimeError:pass
    if operation=='delete':
     requests=io.StringIO('\n'.join(json.dumps(item) for item in [
      {'jsonrpc':'2.0','id':1,'method':'initialize','params':{}},
      {'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'edit_video_frame','arguments':{'operation':operation,'frame':1}}}])+'\n')
     replies=io.StringIO();module.serve_mcp(session,requests,replies)
     assert not json.loads(replies.getvalue().splitlines()[-1])['result']['isError']
    else:session.edit_video_frame(operation,1,expected_revision=state['revision'],expected_generation=state['history_generation'])
    output=root/(operation+'.iisc');session.save_copy(output);subprocess.run([str(fixture),'--inspect',str(output),operation],check=True)
    session.undo();session.redo()
    output=root/(operation+'-redo.iisc');session.save_copy(output);subprocess.run([str(fixture),'--inspect',str(output),operation],check=True)
    session.undo()
  assert source.read_bytes()==original
 print('VIDEO_FRAMES_AGENT_INTEGRATION_OK')
if __name__=='__main__':main()
