"""Check matte removal through separate Python and MCP document owners."""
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
    assert callable(getattr(module.MaskSession, 'remove_matte', None)), 'Python matte API is missing'
    with tempfile.TemporaryDirectory(dir=resources) as directory:
        root = Path(directory); source = root / 'source.iisc'
        subprocess.run([str(fixture), '--fixture', str(source)], check=True); original = source.read_bytes()
        with module.MaskSession(command=[str(worker), '--serve', directory]) as one, \
             module.MaskSession(command=[str(worker), '--serve', directory]) as other:
            initial = one.open(source); other.open(source)
            try:
                one.remove_matte('black', expected_revision=initial['revision'] + 1)
                raise AssertionError('A stale matte request was accepted')
            except RuntimeError:
                pass
            changed = one.remove_matte('black', expected_revision=initial['revision'])
            assert changed['revision'] > initial['revision']
            output, untouched = root / 'black.iisc', root / 'other.iisc'
            one.save_copy(output); other.save_copy(untouched)
            subprocess.run([str(fixture), '--inspect', str(output), 'black'], check=True)
            subprocess.run([str(fixture), '--inspect', str(untouched), 'original'], check=True)
            one.undo()
            requests = io.StringIO('\n'.join(json.dumps(item) for item in [
                {'jsonrpc':'2.0','id':1,'method':'initialize','params':{}},
                {'jsonrpc':'2.0','id':2,'method':'tools/list','params':{}},
                {'jsonrpc':'2.0','id':3,'method':'tools/call',
                 'params':{'name':'remove_matte','arguments':{'matte':'white'}}},
            ]) + '\n')
            replies = io.StringIO(); module.serve_mcp(one, requests, replies)
            values = [json.loads(line) for line in replies.getvalue().splitlines()]
            assert 'remove_matte' in {item['name'] for item in values[1]['result']['tools']}
            assert not values[2]['result']['isError']
            output = root / 'white.iisc'; one.save_copy(output)
            subprocess.run([str(fixture), '--inspect', str(output), 'white'], check=True)
        assert source.read_bytes() == original

if __name__ == '__main__': main()
