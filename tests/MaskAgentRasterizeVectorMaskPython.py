"""Exercise vector-mask rasterization in isolated Python and MCP sessions."""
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
    module = importlib.util.module_from_spec(spec); spec.loader.exec_module(module)
    assert callable(getattr(module.MaskSession, 'rasterize_vector_mask', None))
    with tempfile.TemporaryDirectory(dir=resources) as directory:
        root = Path(directory); source = root / 'source.iisc'
        subprocess.run([str(fixture), '--fixture', str(source)], check=True); original = source.read_bytes()
        with module.MaskSession(command=[str(worker), '--serve', directory]) as one, \
             module.MaskSession(command=[str(worker), '--serve', directory]) as other:
            initial = one.open(source); other.open(source)
            try:
                one.rasterize_vector_mask(expected_revision=initial['revision'] + 1)
                raise AssertionError('A stale revision was accepted')
            except RuntimeError:
                pass
            changed = one.rasterize_vector_mask(expected_revision=initial['revision'])
            assert changed['revision'] > initial['revision']
            converted, untouched = root / 'converted.iisc', root / 'other.iisc'
            one.save_copy(converted); other.save_copy(untouched)
            subprocess.run([str(fixture), '--inspect', str(converted), 'raster'], check=True)
            subprocess.run([str(fixture), '--inspect', str(untouched), 'vector'], check=True)
            one.undo()
            requests = io.StringIO('\n'.join(json.dumps(item) for item in [
                {'jsonrpc': '2.0', 'id': 1, 'method': 'initialize', 'params': {}},
                {'jsonrpc': '2.0', 'id': 2, 'method': 'tools/list', 'params': {}},
                {'jsonrpc': '2.0', 'id': 3, 'method': 'tools/call',
                 'params': {'name': 'rasterize_vector_mask', 'arguments': {}}},
            ]) + '\n')
            replies = io.StringIO(); module.serve_mcp(one, requests, replies)
            values = [json.loads(line) for line in replies.getvalue().splitlines()]
            assert 'rasterize_vector_mask' in {item['name'] for item in values[1]['result']['tools']}
            assert not values[2]['result']['isError']
            result = root / 'mcp.iisc'; one.save_copy(result)
            subprocess.run([str(fixture), '--inspect', str(result), 'raster'], check=True)
            try:
                module._validate_tool('rasterize_vector_mask', {'frame': 1})
                raise AssertionError('An unexpected argument was accepted')
            except ValueError:
                pass
        assert source.read_bytes() == original

if __name__ == '__main__': main()
