"""Exercise one bounded Defringe edit through independent Python and MCP sessions."""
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
    assert callable(module.MaskSession.defringe_layer)
    with tempfile.TemporaryDirectory(dir=resources) as directory:
        root = Path(directory)
        source = root / 'source.iisc'
        subprocess.run([str(fixture), '--fixture', str(source)], check=True)
        original = source.read_bytes()
        with module.MaskSession(command=[str(worker), '--serve', directory]) as one, \
             module.MaskSession(command=[str(worker), '--serve', directory]) as other:
            one.open(source)
            other.open(source)
            initial = one.select_layer('paint')
            other.select_layer('paint')
            for guard in ({'expected_revision': initial['revision'] + 1},
                          {'expected_generation': initial['history_generation'] + 1}):
                try:
                    one.defringe_layer(2, **guard)
                    raise AssertionError('A stale defringe request was accepted')
                except RuntimeError:
                    pass
            changed = one.defringe_layer(2, frame=0, expected_revision=initial['revision'],
                                         expected_generation=initial['history_generation'])
            assert changed['revision'] > initial['revision']
            output, untouched = root / 'changed.iisc', root / 'untouched.iisc'
            one.save_copy(output)
            other.save_copy(untouched)
            subprocess.run([str(fixture), '--inspect', str(output), 'changed'], check=True)
            subprocess.run([str(fixture), '--inspect', str(untouched), 'original'], check=True)
            one.undo()
            undone = root / 'undone.iisc'
            one.save_copy(undone)
            subprocess.run([str(fixture), '--inspect', str(undone), 'original'], check=True)
            one.redo()
            one.undo()
            requests = io.StringIO('\n'.join(json.dumps(item) for item in [
                {'jsonrpc': '2.0', 'id': 1, 'method': 'initialize', 'params': {}},
                {'jsonrpc': '2.0', 'id': 2, 'method': 'tools/list', 'params': {}},
                {'jsonrpc': '2.0', 'id': 3, 'method': 'tools/call',
                 'params': {'name': 'defringe_layer', 'arguments': {'width': 2, 'frame': 0}}},
            ]) + '\n')
            replies = io.StringIO()
            module.serve_mcp(one, requests, replies)
            values = [json.loads(line) for line in replies.getvalue().splitlines()]
            assert 'defringe_layer' in {item['name'] for item in values[1]['result']['tools']}
            assert not values[2]['result']['isError']
            output = root / 'mcp.iisc'
            one.save_copy(output)
            subprocess.run([str(fixture), '--inspect', str(output), 'changed'], check=True)
        assert source.read_bytes() == original


if __name__ == '__main__':
    main()
