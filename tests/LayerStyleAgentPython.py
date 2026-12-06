"""Exercise style clipboard ownership through an isolated worker and MCP."""
import importlib.util
import io
import json
from pathlib import Path
import subprocess
import sys
import tempfile

def main():
    worker,fixture,resources,module_path=map(Path,sys.argv[1:5])
    spec=importlib.util.spec_from_file_location('congregation_mask',module_path)
    module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module)
    with tempfile.TemporaryDirectory(dir=resources) as directory:
        root=Path(directory);source=root/'source.iisc'
        subprocess.run([str(fixture),'--fixture',directory,str(source)],check=True)
        original=source.read_bytes()
        with module.MaskSession(command=[str(worker),'--serve',directory]) as session:
            session.open(source);session.select_layer('source')
            assert session.copy_layer_style()['has_copied_layer_style']
            selected=session.select_layers(['first','second'],'first')
            try:
                session.paste_layer_style(expected_revision=selected['revision']+1)
                raise AssertionError('Stale style paste was accepted')
            except RuntimeError: pass
            changed=session.paste_layer_style(expected_revision=selected['revision'],
                                              expected_generation=selected['history_generation'])
            assert changed['revision']>selected['revision']
            pasted=root/'pasted.iisc';session.save_copy(pasted)
            subprocess.run([str(fixture),'--inspect',str(pasted),'pasted'],check=True)
            session.undo();session.redo()
            requests=io.StringIO('\n'.join(json.dumps(item) for item in [
                {'jsonrpc':'2.0','id':1,'method':'initialize','params':{}},
                {'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'clear_layer_style','arguments':{}}},
            ])+'\n');replies=io.StringIO();module.serve_mcp(session,requests,replies)
            assert not json.loads(replies.getvalue().splitlines()[-1])['result']['isError']
            cleared=root/'cleared.iisc';session.save_copy(cleared)
            subprocess.run([str(fixture),'--inspect',str(cleared),'cleared'],check=True)
            session.call('purge_clipboard')
            assert not session.state()['has_copied_layer_style']
            try:session.paste_layer_style();raise AssertionError('Purged style remained available')
            except RuntimeError:pass
        assert source.read_bytes()==original
    print('LAYER_STYLE_AGENT_INTEGRATION_OK')
if __name__=='__main__':main()
