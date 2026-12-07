"""Exercise detached Python and MCP gap queries against a saved fixture."""
import importlib.util
import io
import json
from pathlib import Path
import subprocess
import sys
import tempfile


def main():
    worker, fixture, resources, module_path = map(Path, sys.argv[1:])
    spec = importlib.util.spec_from_file_location('congregation_gap_agent', module_path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    with tempfile.TemporaryDirectory(dir=resources) as directory:
        source = Path(directory) / 'source.iisc'
        subprocess.run([str(fixture), '--fixture', directory, str(source)], check=True)
        original = source.read_bytes()
        with module.MaskSession(command=[str(worker), '--serve', directory]) as session:
            session.open(source)
            before = session.state()
            assert session.call('find_timeline_gap', position=2, scope='tracks', direction='previous',
                                track_ids=['video']) == {'frame': 0}
            assert session.find_timeline_gap(0, scope='tracks', direction='next',
                                             track_ids=['video']) == {'frame': None}
            # The hidden observer spans the whole sequence and is still a clip.
            assert session.find_timeline_gap(2, scope='sequence', direction='previous') == {'frame': None}
            try:
                session.find_timeline_gap(2, scope='tracks', direction='next', track_ids=['missing'])
            except (RuntimeError, ValueError):
                pass
            else:
                raise AssertionError('An unknown timeline target was accepted')
            requests = io.StringIO('\n'.join(json.dumps(item) for item in [
                {'jsonrpc': '2.0', 'id': 1, 'method': 'initialize', 'params': {}},
                {'jsonrpc': '2.0', 'id': 2, 'method': 'tools/list', 'params': {}},
                {'jsonrpc': '2.0', 'id': 3, 'method': 'tools/call', 'params': {
                    'name': 'find_timeline_gap', 'arguments': {'position': 2, 'scope': 'tracks',
                                                               'direction': 'previous', 'track_ids': ['video']}}},
            ]) + '\n')
            replies = io.StringIO()
            module.serve_mcp(session, requests, replies)
            values = [json.loads(line) for line in replies.getvalue().splitlines()]
            assert 'find_timeline_gap' in {item['name'] for item in values[1]['result']['tools']}
            assert not values[2]['result']['isError']
            assert json.loads(values[2]['result']['content'][0]['text']) == {'frame': 0}
            assert session.state()['revision'] == before['revision']
        assert source.read_bytes() == original
    print('TIMELINE_GAP_AGENT_GREEN')


if __name__ == '__main__':
    main()
