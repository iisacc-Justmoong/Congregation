"""A headless session owns no GUI clipboard and cannot purge another owner."""
import importlib.util
import io
import json
from pathlib import Path
import sys
import tempfile

def main():
    worker, resources, module_path = map(Path, sys.argv[1:4])
    spec = importlib.util.spec_from_file_location('congregation_mask', module_path)
    module = importlib.util.module_from_spec(spec); spec.loader.exec_module(module)
    with tempfile.TemporaryDirectory(dir=resources) as directory:
        with module.MaskSession(command=[str(worker), '--serve', directory]) as one, \
             module.MaskSession(command=[str(worker), '--serve', directory]) as other:
            one.create_document(8, 8); other.create_document(8, 8)
            first, second = one.state(), other.state()
            assert one.purge_clipboard() == {'released_bytes': 0}
            assert one.state() == first and other.state() == second
            requests = io.StringIO('\n'.join(json.dumps(item) for item in [
                {'jsonrpc': '2.0', 'id': 1, 'method': 'initialize', 'params': {}},
                {'jsonrpc': '2.0', 'id': 2, 'method': 'tools/list', 'params': {}},
                {'jsonrpc': '2.0', 'id': 3, 'method': 'tools/call',
                 'params': {'name': 'purge_clipboard', 'arguments': {}}},
            ]) + '\n')
            replies = io.StringIO(); module.serve_mcp(one, requests, replies)
            values = [json.loads(line) for line in replies.getvalue().splitlines()]
            assert 'purge_clipboard' in {item['name'] for item in values[1]['result']['tools']}
            assert not values[2]['result']['isError']
            assert json.loads(values[2]['result']['content'][0]['text']) == {'released_bytes': 0}
            assert other.state() == second

if __name__ == '__main__': main()
