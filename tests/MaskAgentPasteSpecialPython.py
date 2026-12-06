"""Exercise actual PNG decoding, history and selection through Python and MCP."""
import importlib.util
import io
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import zlib

def png():
    def chunk(kind, data):
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))
    # A small deterministic red image; the bytes and destination are caller-owned.
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', 2, 2, 8, 6, 0, 0, 0)) +
            chunk(b'IDAT', zlib.compress((b'\x00' + b'\xff\x00\x00\xff' * 2) * 2)) + chunk(b'IEND', b''))

def main():
    worker, resources, module_path = map(Path, sys.argv[1:4])
    spec = importlib.util.spec_from_file_location('congregation_mask', module_path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    with tempfile.TemporaryDirectory(dir=resources) as directory:
        root = Path(directory)
        source = root / 'source.iisc'
        layer = subprocess.check_output([str(worker), '--fixture', directory, str(source)], text=True).strip()
        original = source.read_bytes()
        with module.MaskSession(command=[str(worker), '--serve', directory]) as session:
            session.open(source)
            session.select_layer(layer)
            initial = session.select_rectangle(1, 1, 4, 4)
            count = len(initial['layers'])
            for guard in ({'expected_revision': initial['revision'] + 1},
                          {'expected_generation': initial['history_generation'] + 1}):
                try:
                    session.paste_special_png(png(), mode='into_selection', x=1, y=1, **guard)
                    raise AssertionError('A stale paste was accepted')
                except RuntimeError:
                    pass
            changed = session.paste_special_png(png(), mode='into_selection', x=1, y=1,
                expected_revision=initial['revision'], expected_generation=initial['history_generation'])
            assert len(changed['layers']) == count + 1 and changed['has_mask']
            undone = session.undo()
            assert len(undone['layers']) == count
            redone = session.redo()
            assert len(redone['layers']) == count + 1 and redone['has_mask']
            session.undo()
            requests = io.StringIO('\n'.join(json.dumps(item) for item in [
                {'jsonrpc': '2.0', 'id': 1, 'method': 'initialize', 'params': {}},
                {'jsonrpc': '2.0', 'id': 2, 'method': 'tools/call', 'params': {
                    'name': 'paste_special_png', 'arguments': {'png': list(png()),
                    'mode': 'outside_selection', 'x': 2, 'y': 2}}},
            ]) + '\n')
            replies = io.StringIO()
            module.serve_mcp(session, requests, replies)
            response = json.loads(replies.getvalue().splitlines()[-1])['result']
            assert not response['isError']
            payload = json.loads(response['content'][0]['text'])
            assert len(payload['layers']) == count + 1 and payload['has_mask']
            state = session.state()
            for invalid in ([True] * 24, [0] * 24, list(png()[:-3])):
                try:
                    session.call('paste_special_png', png=invalid, mode='in_place', x=0, y=0)
                    raise AssertionError('An invalid PNG was accepted by the native agent')
                except RuntimeError:
                    pass
                assert session.state()['revision'] == state['revision']
        assert source.read_bytes() == original
    print('PASTE_SPECIAL_AGENT_INTEGRATION_OK')

if __name__ == '__main__':
    main()
