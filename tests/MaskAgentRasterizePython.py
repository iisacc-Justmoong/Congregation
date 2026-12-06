"""Exercise shape rasterization through isolated Python and MCP sessions."""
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
    assert callable(getattr(module.MaskSession, 'rasterize_shape', None))
    with tempfile.TemporaryDirectory(dir=resources) as directory:
        source = Path(directory) / 'fixture.iisc'
        subprocess.run([str(fixture), '--fixture', str(source)], check=True)
        original = source.read_bytes()
        with module.MaskSession(command=[str(worker), '--serve', directory]) as session, \
             module.MaskSession(command=[str(worker), '--serve', directory]) as other:
            initial = session.open(source)
            other.open(source)
            assert not session.layer_svg()['rasterized']
            try:
                session.rasterize_shape(expected_revision=initial['revision'] + 1)
                raise AssertionError('A stale revision was accepted')
            except RuntimeError:
                pass
            assert not session.layer_svg()['rasterized']
            changed = session.rasterize_shape(expected_revision=initial['revision'])
            assert changed['revision'] > initial['revision']
            assert session.layer_svg()['rasterized'] and not other.layer_svg()['rasterized']
            session.undo()
            assert not session.layer_svg()['rasterized']
            requests = io.StringIO('\n'.join(json.dumps(item) for item in [
                {'jsonrpc': '2.0', 'id': 1, 'method': 'initialize', 'params': {}},
                {'jsonrpc': '2.0', 'id': 2, 'method': 'tools/list', 'params': {}},
                {'jsonrpc': '2.0', 'id': 3, 'method': 'tools/call', 'params': {
                    'name': 'rasterize_shape', 'arguments': {}}},
            ]) + '\n')
            replies = io.StringIO(); module.serve_mcp(session, requests, replies)
            values = [json.loads(line) for line in replies.getvalue().splitlines()]
            assert 'rasterize_shape' in {item['name'] for item in values[1]['result']['tools']}
            assert not values[2]['result']['isError'] and session.layer_svg()['rasterized']
        assert source.read_bytes() == original


if __name__ == '__main__':
    main()
