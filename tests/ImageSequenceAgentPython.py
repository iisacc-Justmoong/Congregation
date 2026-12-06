"""Import owned image fixtures through independent Python and MCP sessions."""
import importlib.util,io,json,subprocess,sys,tempfile
from pathlib import Path

def main():
    worker,fixture,resources,module_path=map(Path,sys.argv[1:5])
    spec=importlib.util.spec_from_file_location('congregation_mask',module_path);module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module)
    with tempfile.TemporaryDirectory(dir=resources) as directory:
        root=Path(directory);source=root/'source.iisc'
        subprocess.run([str(fixture),'--fixture',directory,str(source)],check=True)
        images=[root/'frame10.PNG',root/'frame2.png',root/'frame1.png']
        originals={path:path.read_bytes() for path in [source,*images]}
        with module.MaskSession(command=[str(worker),'--serve',directory]) as session:
            session.open(source);state=session.state()
            for args in ({'expected_revision':state['revision']+1},{'expected_generation':state['history_generation']+1}):
                try:
                    session.import_image_sequence(images,frame=2,x=0,y=0,**args)
                    raise AssertionError('Stale image import was accepted')
                except RuntimeError:pass
                assert session.state()['revision']==state['revision']
            result=session.import_image_sequence(images,frame=2,x=0,y=0,
                expected_revision=state['revision'],expected_generation=state['history_generation'])
            assert result['revision']!=state['revision'] and isinstance(result['warnings'],list)
            saved=root/'result.iisc';session.save_copy(saved);subprocess.run([str(fixture),'--inspect',str(saved)],check=True)
            session.undo();session.redo();saved=root/'redo.iisc';session.save_copy(saved);subprocess.run([str(fixture),'--inspect',str(saved)],check=True)
            session.undo()
            requests=io.StringIO('\n'.join(json.dumps(value) for value in [
                {'jsonrpc':'2.0','id':1,'method':'initialize','params':{}},
                {'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'import_image_sequence','arguments':
                    {'paths':[str(path) for path in images],'frame':2,'x':0,'y':0}}}])+'\n')
            replies=io.StringIO();module.serve_mcp(session,requests,replies)
            assert not json.loads(replies.getvalue().splitlines()[-1])['result']['isError']
            saved=root/'mcp.iisc';session.save_copy(saved);subprocess.run([str(fixture),'--inspect',str(saved)],check=True)
        assert all(path.read_bytes()==data for path,data in originals.items())
    print('IMAGE_SEQUENCE_AGENT_INTEGRATION_OK')

if __name__=='__main__':main()
