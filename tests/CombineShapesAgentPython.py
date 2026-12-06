"""Exercise all Boolean operations through an isolated Python/MCP worker."""
import importlib.util,io,json,subprocess,sys,tempfile
from pathlib import Path

def main():
 worker,fixture,resources,module_path=map(Path,sys.argv[1:5])
 spec=importlib.util.spec_from_file_location('congregation_mask',module_path);module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module)
 with tempfile.TemporaryDirectory(dir=resources) as directory:
  root=Path(directory);source=root/'source.iisc';subprocess.run([str(fixture),'--fixture',directory,str(source)],check=True);original=source.read_bytes()
  with module.MaskSession(command=[str(worker),'--serve',directory]) as session:
   session.open(source)
   for operation in ('union','subtract','intersect','xor'):
    selected=session.select_layers(['left','right'],'right')
    try:session.combine_shapes(operation,expected_revision=selected['revision']+1);raise AssertionError('Stale Boolean request accepted')
    except RuntimeError:pass
    if operation=='intersect':
     requests=io.StringIO('\n'.join(json.dumps(item) for item in [
      {'jsonrpc':'2.0','id':1,'method':'initialize','params':{}},
      {'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'combine_shapes','arguments':{'operation':operation}}}])+'\n')
     replies=io.StringIO();module.serve_mcp(session,requests,replies)
     assert not json.loads(replies.getvalue().splitlines()[-1])['result']['isError']
    else:session.combine_shapes(operation,expected_revision=selected['revision'],expected_generation=selected['history_generation'])
    output=root/(operation+'.iisc');session.save_copy(output)
    subprocess.run([str(fixture),'--inspect',str(output),operation],check=True)
    session.undo()
  assert source.read_bytes()==original
 print('COMBINE_SHAPES_AGENT_INTEGRATION_OK')
if __name__=='__main__':main()
