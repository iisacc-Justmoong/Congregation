"""Exercise local object detection through independent Python and MCP sessions."""
import importlib.util
import io
import json
from pathlib import Path
import subprocess
import sys
import tempfile


def main():
    worker, fixture, resources, module_path, model, photo = map(Path, sys.argv[1:7])
    spec = importlib.util.spec_from_file_location('congregation_mask', module_path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    assert callable(getattr(module.MaskSession, 'mask_all_objects', None))
    with tempfile.TemporaryDirectory(dir=resources) as directory:
        root = Path(directory)
        source = root / 'source.iisc'
        subprocess.run([str(fixture), '--create', str(source), str(photo)], check=True)
        original = source.read_bytes()
        with module.MaskSession(command=[str(worker), '--serve', directory]) as one, \
             module.MaskSession(command=[str(worker), '--serve', directory]) as other:
            initial = one.open(source)
            other.open(source)
            for guard in ({'expected_revision': initial['revision'] + 1},
                          {'expected_generation': initial['history_generation'] + 1}):
                try:
                    one.mask_all_objects(model, frame=0, **guard)
                    raise AssertionError('A stale object detection request was accepted')
                except RuntimeError:
                    pass
            changed = one.mask_all_objects(model, frame=0, expected_revision=initial['revision'],
                                           expected_generation=initial['history_generation'])
            assert changed['revision'] > initial['revision']
            assert len(changed['groups']) >= 2 and all(group['has_mask'] for group in changed['groups'])
            output, untouched = root / 'masked.iisc', root / 'untouched.iisc'
            one.save_copy(output)
            other.save_copy(untouched)
            subprocess.run([str(fixture), '--inspect', str(output), 'masked'], check=True)
            subprocess.run([str(fixture), '--inspect', str(untouched), 'original'], check=True)
            assert not one.undo()['groups']
            assert len(one.redo()['groups']) >= 2
            one.undo()
            requests = io.StringIO('\n'.join(json.dumps(item) for item in [
                {'jsonrpc': '2.0', 'id': 1, 'method': 'initialize', 'params': {}},
                {'jsonrpc': '2.0', 'id': 2, 'method': 'tools/list', 'params': {}},
                {'jsonrpc': '2.0', 'id': 3, 'method': 'tools/call',
                 'params': {'name': 'mask_all_objects',
                            'arguments': {'model_directory': str(model), 'frame': 0}}},
            ]) + '\n')
            replies = io.StringIO()
            module.serve_mcp(one, requests, replies)
            values = [json.loads(line) for line in replies.getvalue().splitlines()]
            assert 'mask_all_objects' in {item['name'] for item in values[1]['result']['tools']}
            assert not values[2]['result']['isError']
            mcp_output = root / 'mcp.iisc'
            one.save_copy(mcp_output)
            subprocess.run([str(fixture), '--inspect', str(mcp_output), 'masked'], check=True)
        assert source.read_bytes() == original


if __name__ == '__main__':
    main()
