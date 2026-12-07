"""Exercise group vector and painted raster masks via Python and MCP."""
import importlib.util
import io
import json
from pathlib import Path
import subprocess
import sys
import tempfile


def group(state):
    return next(row for row in state['groups'] if row['id'] == 'group')


def main():
    worker, resources, module_path = map(Path, sys.argv[1:4])
    spec = importlib.util.spec_from_file_location('congregation_mask', module_path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    with tempfile.TemporaryDirectory(dir=resources) as directory:
        root = Path(directory)
        source = root / 'source.iisc'
        child = subprocess.check_output([worker, '--fixture', root, source], text=True).strip()
        with module.MaskSession(command=[str(worker), '--serve', str(root)]) as session:
            session.open(source)
            session.select_layer(child)
            session.group_layers('group', 'Group')
            session.select_layer_nodes(['group'], 'group')
            created = session.create_layer_mask(mode='reveal_all')
            assert group(created)['has_mask'] and created['mask_selected']
            revision = created['revision']
            painted = session.paint_layer_mask(3, 3, 3, 3, size=4, argb=0xff000000)
            assert painted['revision'] > revision and painted['mask_selected']
            session.undo()
            session.redo()
            requests = io.StringIO('\n'.join(json.dumps(row) for row in [
                {'jsonrpc': '2.0', 'id': 1, 'method': 'initialize', 'params': {}},
                {'jsonrpc': '2.0', 'id': 2, 'method': 'tools/call', 'params': {
                    'name': 'paint_layer_mask', 'arguments': {'x1': 8, 'y1': 8, 'x2': 8, 'y2': 8,
                                                              'size': 4, 'argb': 0xff000000}}},
                {'jsonrpc': '2.0', 'id': 3, 'method': 'tools/call', 'params': {
                    'name': 'create_vector_mask', 'arguments': {'mode': 'reveal_all', 'asset_id': 'group-vector'}}},
            ]) + '\n')
            responses = io.StringIO()
            module.serve_mcp(session, requests, responses)
            replies = [json.loads(line) for line in responses.getvalue().splitlines()]
            assert [reply['id'] for reply in replies] == [1, 2, 3]
            assert all(not reply['result']['isError'] for reply in replies[1:])
            state = session.state()
            assert group(state)['has_mask'] and group(state)['has_vector_mask']
            assert not next(layer for layer in state['layers'] if layer['id'] == child)['has_vector_mask']
            session.set_vector_mask_enabled(False)
            assert not group(session.state())['vector_mask_enabled']
            session.save(root / 'both-masks.iisc')
        with module.MaskSession(command=[str(worker), '--serve', str(root)]) as reopened:
            state = reopened.open(root / 'both-masks.iisc')
            assert group(state)['has_mask'] and group(state)['has_vector_mask']
            assert not group(state)['vector_mask_enabled']
    print('GROUP_MASK_OPERATIONS_AGENT_OK')


if __name__ == '__main__':
    main()
