"""Verify isolated Python and MCP calls without launching the application."""
import importlib.util, io, json, subprocess, sys, tempfile
from pathlib import Path

def main():
    worker, fixture, resources, module_path = map(Path, sys.argv[1:5])
    spec = importlib.util.spec_from_file_location('congregation_mask', module_path)
    module = importlib.util.module_from_spec(spec); spec.loader.exec_module(module)
    with tempfile.TemporaryDirectory(dir=resources) as directory:
        root = Path(directory); source = root/'source.iisc'
        subprocess.run([str(fixture), '--fixture', directory, str(source)], check=True)
        original = source.read_bytes()
        with module.MaskSession(command=[str(worker), '--serve', directory]) as session:
            session.open(source); state = session.state()
            for arguments in ({'frame':23, 'expected_revision':state['revision']+1},
                              {'frame':23, 'expected_generation':state['history_generation']+1},
                              {'frame':40, 'expected_revision':state['revision']}):
                try: session.new_blank_video_layer(**arguments); raise AssertionError('Invalid request accepted')
                except RuntimeError: pass
                assert session.state()['revision'] == state['revision']
            result = session.new_blank_video_layer(23, expected_revision=state['revision'],
                                                   expected_generation=state['history_generation'])
            assert result['revision'] != state['revision']
            output = root/'result.iisc'; session.save_copy(output)
            subprocess.run([str(fixture), '--inspect', str(output)], check=True)
            session.undo(); session.redo()
            after = root/'redo.iisc'; session.save_copy(after)
            subprocess.run([str(fixture), '--inspect', str(after)], check=True)
            session.undo()
            requests = io.StringIO('\n'.join(json.dumps(value) for value in [
                {'jsonrpc':'2.0', 'id':1, 'method':'initialize', 'params':{}},
                {'jsonrpc':'2.0', 'id':2, 'method':'tools/call',
                 'params':{'name':'new_blank_video_layer', 'arguments':{'frame':23}}}])+'\n')
            replies = io.StringIO(); module.serve_mcp(session, requests, replies)
            assert not json.loads(replies.getvalue().splitlines()[-1])['result']['isError']
            mcp_output = root/'mcp.iisc'; session.save_copy(mcp_output)
            subprocess.run([str(fixture), '--inspect', str(mcp_output)], check=True)
        assert source.read_bytes() == original
    print('BLANK_VIDEO_AGENT_INTEGRATION_OK')
if __name__ == '__main__': main()
