"""Exercise multi-document purge through independent Python and MCP owners."""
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
    assert callable(getattr(module.MaskSession, 'purge_all', None)), 'Python Purge All API is missing'
    with tempfile.TemporaryDirectory(dir=resources) as directory:
        with module.MaskSession(command=[str(worker), '--serve', directory]) as one, \
             module.MaskSession(command=[str(worker), '--serve', directory]) as other:
            assert one.purge_all() == {'documents': 0, 'released_bytes': 0, 'removed_tiles': 0}
            first = one.create_document(8, 8)['active']
            one.rename_layer('paint-layer', 'First edited')
            second = one.create_document(8, 8)['active']
            one.rename_layer('paint-layer', 'Second edited')
            other.create_document(8, 8)
            other.rename_layer('paint-layer', 'Other session')
            other_before = other.state()
            current = one.state()
            assert current['can_undo'] and other_before['can_undo']
            closing = one.close_document(second)
            assert closing['status'] == 'pending'
            try:
                one.purge_all()
                raise AssertionError('A pending document decision was ignored')
            except RuntimeError:
                pass
            assert one.state()['can_undo'] and other.state() == other_before
            one.decide_document_close(closing['effect']['token'], 'cancel')
            assert one.purge_all() == {'documents': 2, 'released_bytes': 0, 'removed_tiles': 0}
            after = one.state()
            assert not after['can_undo'] and after['revision'] == current['revision']
            one.activate_document(first)
            assert not one.state()['can_undo'] and other.state() == other_before
            one.rename_layer('paint-layer', 'After purge')
            requests = io.StringIO('\n'.join(json.dumps(item) for item in [
                {'jsonrpc':'2.0', 'id':1, 'method':'initialize', 'params':{}},
                {'jsonrpc':'2.0', 'id':2, 'method':'tools/list', 'params':{}},
                {'jsonrpc':'2.0', 'id':3, 'method':'tools/call',
                 'params':{'name':'purge_all', 'arguments':{}}},
            ]) + '\n')
            replies = io.StringIO(); module.serve_mcp(one, requests, replies)
            values = [json.loads(line) for line in replies.getvalue().splitlines()]
            assert 'purge_all' in {item['name'] for item in values[1]['result']['tools']}
            assert not values[2]['result']['isError']
            assert json.loads(values[2]['result']['content'][0]['text']) == {
                'documents': 2, 'released_bytes': 0, 'removed_tiles': 0}
            assert not one.state()['can_undo'] and other.state() == other_before

if __name__ == '__main__': main()
