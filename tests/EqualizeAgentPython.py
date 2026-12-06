"""Exercise both Equalize targets through real isolated Python and MCP sessions."""
import importlib.util
import io
import json
from pathlib import Path
import subprocess
import sys
import tempfile

def main():
    worker, fixture, resources, module_path = map(Path, sys.argv[1:5])
    spec = importlib.util.spec_from_file_location('congregation_mask', module_path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    with tempfile.TemporaryDirectory(dir=resources) as directory:
        root = Path(directory)
        source = root / 'source.iisc'
        subprocess.run([str(fixture), '--fixture', directory, str(source)], check=True)
        original = source.read_bytes()
        with module.MaskSession(command=[str(worker), '--serve', directory]) as session:
            session.open(source)
            session.select_layer('paint')
            initial = session.select_rectangle(0, 0, 3, 1)
            for guard in ({'expected_revision': initial['revision'] + 1},
                          {'expected_generation': initial['history_generation'] + 1}):
                try:
                    session.equalize_image('selected_area', **guard)
                    raise AssertionError('A stale Equalize request was accepted')
                except RuntimeError:
                    pass
            changed = session.equalize_image('selected_area', frame=0,
                expected_revision=initial['revision'], expected_generation=initial['history_generation'])
            assert changed['revision'] > initial['revision']
            selected = root / 'selected.iisc'
            session.save_copy(selected)
            subprocess.run([str(fixture), '--inspect', str(selected), 'selected_area'], check=True)
            session.undo()
            requests = io.StringIO('\n'.join(json.dumps(item) for item in [
                {'jsonrpc':'2.0','id':1,'method':'initialize','params':{}},
                {'jsonrpc':'2.0','id':2,'method':'tools/call','params':{
                    'name':'equalize_image','arguments':{'target':'entire_layer','frame':0}}},
            ]) + '\n')
            replies = io.StringIO()
            module.serve_mcp(session, requests, replies)
            assert not json.loads(replies.getvalue().splitlines()[-1])['result']['isError']
            entire = root / 'entire.iisc'
            session.save_copy(entire)
            subprocess.run([str(fixture), '--inspect', str(entire), 'entire_layer'], check=True)
            current = session.state()['revision']
            for args in ({'target':'invalid'}, {'target':'selected_area','frame':2},
                         {'target':'entire_layer','frame':True}):
                try:
                    session.call('equalize_image', **args)
                    raise AssertionError('Invalid Equalize arguments were accepted')
                except RuntimeError:
                    pass
                assert session.state()['revision'] == current
        assert source.read_bytes() == original
    print('EQUALIZE_AGENT_INTEGRATION_OK')

if __name__ == '__main__':
    main()
