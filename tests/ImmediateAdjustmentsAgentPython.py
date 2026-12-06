"""Exercise real image-adjustment edits through isolated Python and MCP sessions."""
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
            initial = session.select_layer('paint')
            for guard in ({'expected_revision': initial['revision'] + 1},
                          {'expected_generation': initial['history_generation'] + 1}):
                try:
                    session.adjust_image('invert', **guard)
                    raise AssertionError('A stale adjustment was accepted')
                except RuntimeError:
                    pass
            changed = session.adjust_image('invert', frame=0, expected_revision=initial['revision'],
                                           expected_generation=initial['history_generation'])
            assert changed['revision'] > initial['revision']
            inverted = root / 'inverted.iisc'
            session.save_copy(inverted)
            subprocess.run([str(fixture), '--inspect', str(inverted), 'invert'], check=True)
            session.undo()
            requests = io.StringIO('\n'.join(json.dumps(item) for item in [
                {'jsonrpc': '2.0', 'id': 1, 'method': 'initialize', 'params': {}},
                {'jsonrpc': '2.0', 'id': 2, 'method': 'tools/list', 'params': {}},
                {'jsonrpc': '2.0', 'id': 3, 'method': 'tools/call', 'params': {
                    'name': 'adjust_image', 'arguments': {'operation': 'desaturate', 'frame': 0}}},
            ]) + '\n')
            replies = io.StringIO()
            module.serve_mcp(session, requests, replies)
            values = [json.loads(line) for line in replies.getvalue().splitlines()]
            assert 'adjust_image' in {item['name'] for item in values[1]['result']['tools']}
            assert not values[2]['result']['isError']
            desaturated = root / 'desaturated.iisc'
            session.save_copy(desaturated)
            subprocess.run([str(fixture), '--inspect', str(desaturated), 'desaturate'], check=True)
            current = session.state()['revision']
            for arguments in ({'operation': 'unknown', 'frame': 0}, {'operation': 'invert', 'frame': 2},
                              {'operation': 'invert', 'frame': True}):
                try:
                    session.call('adjust_image', **arguments)
                    raise AssertionError('Invalid native adjustment arguments were accepted')
                except RuntimeError:
                    pass
                assert session.state()['revision'] == current
        assert source.read_bytes() == original
    print('IMMEDIATE_ADJUSTMENTS_AGENT_OK')

if __name__ == '__main__':
    main()
