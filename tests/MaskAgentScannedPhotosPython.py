"""Exercise detached photo documents through the Python and MCP agent APIs."""
import importlib.util
import io
import json
from pathlib import Path
import struct
import sys
import tempfile
import zlib


def png_chunk(kind, payload):
    return struct.pack('>I', len(payload)) + kind + payload + struct.pack('>I', zlib.crc32(kind + payload))


def scan_png(path):
    rows = bytearray()
    for y in range(24):
        rows.append(0)
        for x in range(40):
            pixel = (255, 0, 0, 255) if 2 <= x < 10 and 3 <= y < 9 else (
                (0, 0, 255, 255) if 20 <= x < 31 and 11 <= y < 18 else (255, 255, 255, 255))
            rows.extend(pixel)
    header = struct.pack('>IIBBBBB', 40, 24, 8, 6, 0, 0, 0)
    path.write_bytes(b'\x89PNG\r\n\x1a\n' + png_chunk(b'IHDR', header) +
                     png_chunk(b'IDAT', zlib.compress(bytes(rows))) + png_chunk(b'IEND', b''))


def main():
    worker, resources, module_path = map(Path, sys.argv[1:4])
    spec = importlib.util.spec_from_file_location('congregation_mask', module_path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    budget = dict(background_tolerance=.08, minimum_rectangularity=.7, minimum_component_pixels=8,
                  maximum_pixels=16384, maximum_photos=8, maximum_boundary_points=16384,
                  maximum_geometry_comparisons=2000000, maximum_output_pixels=16384,
                  maximum_render_bytes=1048576)
    with tempfile.TemporaryDirectory(dir=resources) as directory:
        source = Path(directory) / 'scan.png'
        scan_png(source)
        with module.MaskSession(command=[str(worker), '--serve', directory]) as session:
            session.open(source)
            before = session.document_state()
            source_id = before['active']
            source_meta = next(item for item in before['documents'] if item['id'] == source_id)
            result = session.split_scanned_photos('Scan', document_id=source_id, frame=0,
                                                  expected_revision=source_meta['revision'], **budget)
            assert len(result['documents']) == 3 and result['recent'] == before['recent']
            assert [item['name'] for item in result['documents'][1:]] == ['Scan 1', 'Scan 2']
            assert all(not item['path'] and item['dirty'] for item in result['documents'][1:])
            assert session.state()['canvas_width'] == 11 and session.state()['canvas_height'] == 7
            session.activate_document(source_id)
            assert session.state()['canvas_width'] == 40 and session.state()['canvas_height'] == 24
            stable = session.document_state()
            try:
                session.split_scanned_photos('Stale', document_id=source_id, frame=0,
                                             expected_revision=source_meta['revision'] + 1, **budget)
            except RuntimeError:
                pass
            else:
                raise AssertionError('A stale source revision was accepted')
            assert session.document_state() == stable
            arguments = dict(name='MCP', document_id=source_id, frame=0, **budget)
            requests = io.StringIO('\n'.join(json.dumps(value) for value in [
                {'jsonrpc':'2.0','id':1,'method':'initialize','params':{}},
                {'jsonrpc':'2.0','id':2,'method':'tools/list','params':{}},
                {'jsonrpc':'2.0','id':3,'method':'tools/call','params':{
                    'name':'split_scanned_photos','arguments':arguments}},
            ])+'\n')
            replies = io.StringIO()
            module.serve_mcp(session, requests, replies)
            messages = [json.loads(line) for line in replies.getvalue().splitlines()]
            assert 'split_scanned_photos' in {tool['name'] for tool in messages[1]['result']['tools']}
            assert not messages[2]['result']['isError']
            assert len(session.document_state()['documents']) == 5
    print('MASK_AGENT_SCANNED_PHOTOS_OK')


if __name__ == '__main__':
    main()
