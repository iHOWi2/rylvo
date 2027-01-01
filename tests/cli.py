"""Exercise the public agent protocol with no Python packages."""
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import zlib

exe, scene = map(lambda p: str(Path(p).resolve()), sys.argv[1:3])
with tempfile.TemporaryDirectory() as tmp:
    with subprocess.Popen([exe, 'serve', scene], cwd=tmp, text=True,
                          stdin=subprocess.PIPE, stdout=subprocess.PIPE) as proc:
        def request(op, ok=True, **args):
            print(json.dumps(dict(op=op, **args)), file=proc.stdin, flush=True)
            result = json.loads(proc.stdout.readline())
            assert result['ok'] == ok, result
            return result.get('result')

        start = request('inspect')

        def raw(line):
            print(line, file=proc.stdin, flush=True)
            return json.loads(proc.stdout.readline())

        info = request('version')
        assert info['engine'] == 'rylvo' and info['protocol'] == 1 and 'render' in info['ops']
        # Blank lines are ignored; every other line gets exactly one reply.
        reply = raw('\n{"op":"inspect","id":"skiff","tag":{"n":1}}')
        assert reply['ok'] and reply['tag'] == {'n': 1}
        for line, code in (('5', 'invalid_request'), ('{bad', 'parse_error'),
                           ('{"op":"rendr"}', 'unknown_op'),
                           ('{"op":"step","frames":1,"extra":1}', 'invalid_request'),
                           ('{"op":"inspect","id":"nope","tag":"t"}', 'not_found'),
                           ('{"op":"step","frames":1e9}', 'invalid_field')):
            reply = raw(line)
            assert not reply['ok'] and reply['code'] == code, (line, reply)
            assert reply.get('tag') == ('t' if '"tag"' in line else None)
        for entity, path in (({'kind': 'box', 'position': [0, 0, 0], 'scale': 500}, 'scale'),
                             ({'kind': 'box', 'position': [0, 0, 0], 'velocty': [1, 0, 0]},
                              'velocty'),
                             ({'kind': 'oak', 'position': [0, 0, 0]}, 'kind'),
                             ({'kind': 'box'}, 'position'),
                             ({'kind': 'box', 'position': [0, 'x', 0]}, 'position[1]')):
            reply = raw(json.dumps({'op': 'patch', 'data': {'entities': {'x': entity}}}))
            assert reply['code'] == 'invalid_field', reply
            assert reply['error'].startswith('entities.x.' + path + ':'), reply
        assert request('inspect') == start
        request('patch', False, data={'seed': 88, 'entities': {'bad': {'kind': 'oak'}}})
        request('patch', False, data={'fov': 19})
        request('patch', False, data={'daylight': 1.1})
        assert request('inspect') == start
        request('patch', data={'daylight': 0.75, 'fov': 38})
        request('step', False, frames=-1)
        request('step', False, frames=1.5)
        request('step', frames=60)
        final = request('inspect', id='skiff')['position']
        assert abs(final[0] + 2.22) < 0.0001
        request('save', file='next.json')
        request('save', file='next.json')  # Replacing an existing file is atomic.
        assert not list(Path(tmp).glob('*.rylvo-tmp'))
        if '--gpu' in sys.argv:
            before = request('inspect')
            request('bench', frames=10, width=320, height=180)
            assert request('inspect') == before
        request('patch', data={'entities': {'skiff': None}})
        request('inspect', False, id='skiff')
        request('render', False, file='bad.png', width=100000)
        if '--gpu' in sys.argv:
            for seed in (1, 2):
                request('patch', data={'seed': seed})
                request('render', file=f'{seed}.png', width=320, height=180)
            a, b = [(Path(tmp) / f'{i}.png').read_bytes() for i in (1, 2)]
            assert a[:8] == b'\x89PNG\r\n\x1a\n' and a != b
            assert struct.unpack('>II', a[16:24]) == (320, 180)
            # A camera-only update must match a full rebuild, including the reflection.
            def capture():
                request('render', file='view.png', width=320, height=180)
                return (Path(tmp) / 'view.png').read_bytes()

            for change in ({'fov': 60}, {'yaw': 32}, {'sun': -0.4, 'daylight': 0}):
                request('patch', data=change)
                cached = capture()
                request('patch', data={'seed': 2})
                assert cached == capture()
            for width in (320, 512):
                stats = request('bench', frames=17, width=width, height=180)
                assert 0 < stats['submitted_triangles'] < stats['triangles']
                assert 1 <= stats['samples'] <= 4 and stats['mean_ms'] > 0
            assert cached == capture()
            before = request('inspect')
            stats = request('bench', frames=17, width=320, height=180, sweep=True)
            assert stats['sweep'] and request('inspect') == before and capture() == cached

            # A box straight ahead should disappear below the image when the eye rises.
            objects = {key: None for key in before['entities']}
            objects['marker'] = {'kind': 'box', 'position': [0, 0, -5]}
            request('patch', data={'entities': objects, 'landscape': False, 'yaw': 0,
                                   'camera': [0, 1, 0]})
            assert request('bench', frames=1, width=160, height=90)['submitted_triangles'] > 0
            request('patch', data={'camera': [0, 30, 0]})
            assert request('bench', frames=1, width=160, height=90)['submitted_triangles'] == 0
        proc.stdin.close()
        assert proc.wait(timeout=10) == 0
    output = subprocess.check_output([exe, 'inspect', 'next.json', 'skiff'], cwd=tmp)
    assert json.loads(output)['result']['position'] == final
    saved = json.loads((Path(tmp) / 'next.json').read_text())
    assert saved['daylight'] == 0.75 and saved['fov'] == 38
    version = subprocess.run([exe, '--version'], capture_output=True, text=True)
    assert version.returncode == 0 and version.stdout.startswith('rylvo ')
    for args, code in ((['assets'], 'invalid_request'), (['frobnicate', scene], 'unknown_op'),
                       (['inspect', 'missing.json'], 'io_error'),
                       (['step', scene, 'many', 'bad.json'], 'invalid_request')):
        run = subprocess.run([exe, *args], cwd=tmp, capture_output=True, text=True)
        assert run.returncode and json.loads(run.stdout)['code'] == code, (args, run.stdout)
    bad = subprocess.run([exe, 'step', scene, '-1', 'bad.json'], cwd=tmp, capture_output=True)
    assert bad.returncode and not json.loads(bad.stdout)['ok']
    assert not (Path(tmp) / 'bad.json').exists()

    def cli(*args, ok=True):
        run = subprocess.run([exe, *args], capture_output=True, cwd=tmp, text=True, timeout=30,
                             env=dict(os.environ, XDG_CACHE_HOME=tmp))
        reply = json.loads(run.stdout)
        assert (run.returncode == 0) == reply['ok'] == ok, (reply, run.stderr)
        return reply.get('result')

    # Exercise the optional helper offline, including paths/queries containing spaces.
    cache = Path(tmp) / 'rylvo'
    cache.mkdir()
    (cache / 'models.json').write_text(json.dumps({'pine': {'name': 'Pine tree'}}))
    assert cli('assets', 'search', 'pine tree')['total'] == 1
    assert 'pine' in cli('assets', 'list')

    # One triangle, translated by a parent, with no normals or indices.
    data = struct.pack('<9f', -0.6, 0, 0, 0.6, 0, 0, 0, 1.4, 0)
    gltf = {'asset': {'version': '2.0'}, 'scene': 0, 'scenes': [{'nodes': [0]}],
            'nodes': [{'children': [1], 'translation': [0, 1, 0]}, {'name': 'Flag', 'mesh': 0}],
            'buffers': [{'byteLength': len(data)}],
            'bufferViews': [{'buffer': 0, 'byteLength': len(data)}],
            'accessors': [{'bufferView': 0, 'componentType': 5126, 'count': 3, 'type': 'VEC3'}],
            'meshes': [{'primitives': [{'attributes': {'POSITION': 0}}]}]}
    header = json.dumps(gltf).encode()
    header += b' ' * (-len(header) % 4)
    binary = struct.pack('<4sIII4s', b'glTF', 2, 28+len(header)+len(data), len(header), b'JSON')
    binary += header + struct.pack('<I4s', len(data), b'BIN\0') + data
    (Path(tmp) / 'flag.glb').write_bytes(binary)
    info = cli('assets', 'inspect', 'flag.glb#1')
    assert info['triangles'] == 1 and info['min'][1] == 1 and info['nodes'][0]['name'] == 'Flag'
    cli('assets', 'inspect', 'flag.glb#3', ok=False)
    gltf['buffers'][0]['uri'] = 'flag%20mesh.bin'
    model = Path(tmp) / 'flag.gltf'
    model.write_text(json.dumps(gltf))
    cli('assets', 'inspect', 'flag.gltf', ok=False)
    # Misaligned accessors are invalid glTF and would be undefined behavior to read.
    misaligned = json.loads(json.dumps(gltf))
    misaligned['buffers'][0] = {'byteLength': len(data) + 4, 'uri': 'data:application/octet-stream;base64,' +
                                __import__('base64').b64encode(data + bytes(4)).decode()}
    misaligned['accessors'][0]['byteOffset'] = 2
    misaligned['bufferViews'][0]['byteLength'] = len(data) + 4
    (Path(tmp) / 'misaligned.gltf').write_text(json.dumps(misaligned))
    assert 'misaligned' in json.loads(subprocess.run([exe, 'assets', 'inspect', 'misaligned.gltf'],
                                      cwd=tmp, capture_output=True, text=True).stdout)['error']
    dependency = Path(tmp) / 'flag mesh.bin'
    dependency.write_bytes(data)
    assert cli('assets', 'inspect', 'flag.gltf') == info
    # A cutout texture and UVs exercise the native PNG/material rendering path.
    def chunk(kind, payload):
        return struct.pack('>I', len(payload)) + kind + payload + struct.pack(
            '>I', zlib.crc32(kind + payload) & 0xffffffff)

    pixels = bytes([255, 220, 150, 255, 80, 180, 90, 0])
    png = b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>2I5B', 2, 2, 8, 6, 0, 0, 0))
    png += chunk(b'IDAT', zlib.compress((b'\0' + pixels) * 2)) + chunk(b'IEND', b'')
    (Path(tmp) / 'flag-albedo.png').write_bytes(png)
    data += struct.pack('<6f', 0, 0, 1, 0, 0.5, 1)
    dependency.write_bytes(data)
    gltf['buffers'][0]['byteLength'] = len(data)
    gltf['bufferViews'].append({'buffer': 0, 'byteOffset': 36, 'byteLength': 24})
    gltf['accessors'].append({'bufferView': 1, 'componentType': 5126, 'count': 3, 'type': 'VEC2'})
    gltf['images'] = [{'uri': 'flag-albedo.png'}]
    gltf['textures'] = [{'source': 0}]
    gltf['materials'] = [{'alphaMode': 'MASK', 'doubleSided': True,
                          'pbrMetallicRoughness': {'baseColorTexture': {'index': 0}, 'metallicFactor': 0}}]
    primitive = gltf['meshes'][0]['primitives'][0]
    primitive['attributes']['TEXCOORD_0'] = 1
    primitive['material'] = 0
    model.write_text(json.dumps(gltf))
    assert cli('assets', 'inspect', 'flag.gltf')['textures'] == 1
    out = Path(tmp) / 'nested'
    out.mkdir()
    (Path(tmp) / 'empty.json').write_text('{"camera":[0,2,0],"landscape":false,"entities":{}}')
    cli('place', 'empty.json', 'flag', 'flag.gltf', '0', '0', '-4', '1', '0', 'nested/map.json')
    assert cli('inspect', 'nested/map.json', 'flag')['asset'] == '../flag.gltf'
    with subprocess.Popen([exe, 'serve', 'nested/map.json'], cwd=tmp, text=True,
                          stdin=subprocess.PIPE, stdout=subprocess.PIPE) as proc:
        original = request('inspect', id='flag')
        request('place', False, id='flag', entity=dict(original, asset='missing.glb'))
        assert request('inspect', id='flag') == original
        request('place', id='second', entity=dict(original, position=[1, 0, -4]))
        assert len(request('assets')['models']) == 1
        if '--gpu' in sys.argv:
            def draw():
                stats = request('render', file='flag.png', width=256, height=144)
                return stats, (Path(tmp) / 'flag.png').read_bytes()

            stats, start = draw()
            assert stats['visible_instances'] == 2 and stats['model_draws'] == 1
            request('patch', data={'entities': {'second': {'position': [1, 0, 4]}}})
            stats, single = draw()
            assert stats['submitted_triangles'] == 1 and single != start
            request('patch', data={'entities': {'flag': {'color': [1, 0, 0]}}})
            assert draw()[1] != single
        dependency.write_bytes(b'bad')
        request('reload', False)
        assert len(request('assets')['models']) == 1
        dependency.write_bytes(data)
        request('reload')
        request('place', id='flag', entity={'kind': 'pine', 'position': [0, 0, -2]})
        assert 'asset' not in request('inspect', id='flag')
        proc.stdin.close()
        assert proc.wait(timeout=10) == 0

    # --root confines protocol file access, including symbolic links and model assets.
    jail = Path(tmp) / 'jail'
    jail.mkdir()
    (jail / 'scene.json').write_text(Path(scene).read_text())
    with subprocess.Popen([exe, 'serve', 'scene.json', '--root', '.'], cwd=jail, text=True,
                          stdin=subprocess.PIPE, stdout=subprocess.PIPE) as proc:
        assert request('version')['root']
        request('save', file='inside.json')
        forbidden = [dict(op='save', file='../out.json'), dict(op='save', file=str(model)),
                     dict(op='render', file='../out.png', width=64, height=64),
                     dict(op='model', file='../flag.glb'),
                     dict(op='place', id='m', entity=dict(kind='model', asset='../flag.glb',
                                                          position=[0, 0, 0]))]
        if os.name != 'nt':
            (jail / 'escape').symlink_to(tmp)
            forbidden.append(dict(op='save', file='escape/out.json'))
        for item in forbidden:
            reply = raw(json.dumps(item))
            assert reply['code'] == 'forbidden', (item, reply)
        assert 'm' not in request('inspect')['entities']
        proc.stdin.close()
        assert proc.wait(timeout=10) == 0
    assert (jail / 'inside.json').exists() and not (Path(tmp) / 'out.json').exists()
    cli('inspect', scene, '--root', 'no-such-folder', ok=False)

    # Spatial queries see exactly the geometry the renderer draws.
    query_scene = Path(tmp) / 'query.json'
    query_scene.write_text(json.dumps({'camera': [0, 2, 8], 'landscape': False, 'entities': {
        'red': {'kind': 'box', 'position': [-3, 0, -2], 'scale': 2, 'color': [1, 0, 0]},
        'green': {'kind': 'box', 'position': [4, 0, -6], 'scale': 3},
        'boat': {'kind': 'boat', 'position': [0, 0, 1], 'velocity': [1, 0, 0]},
        'isle': {'kind': 'woodland', 'position': [0, 0, -60], 'scale': 12}}}))
    with subprocess.Popen([exe, 'serve', str(query_scene)], text=True,
                          stdin=subprocess.PIPE, stdout=subprocess.PIPE) as proc:
        down = dict(origin=[-3, 5, -2], direction=[0, -1, 0])
        hit = request('raycast', **down)['hit']
        assert hit['id'] == 'red' and hit['surface'] == 'entity', hit
        assert abs(hit['point'][1] - 2) < 1e-4 and abs(hit['distance'] - 3) < 1e-4
        assert abs(hit['normal'][1] - 1) < 1e-6
        assert request('raycast', ignore=['red'], **down)['hit']['surface'] == 'water'
        assert request('raycast', ignore=['red'], water=False, **down)['hit'] is None
        assert request('raycast', range=2, **down)['hit'] is None
        assert raw(json.dumps(dict(op='raycast', origin=[0, 1, 0], direction=[0, 0, 0])))['code'] \
            == 'invalid_request'
        ground = request('ground', x=4, z=-6)
        assert ground['id'] == 'green' and abs(ground['y'] - 3) < 1e-4
        assert request('ground', x=40, z=40)['surface'] == 'water'
        assert request('ground', x=0, z=-60)['id'] == 'isle'
        near = request('query', center=[0, 0, 0], radius=10)['entities']
        assert [e['id'] for e in near] == ['boat', 'red', 'green'], near
        assert near[1]['bounds'] == {'min': [-4, 0, -3], 'max': [-2, 2, -1]}
        assert [e['id'] for e in request('query', center=[0, 0, 0], radius=100, kind='box',
                                         limit=1)['entities']] == ['red']
        view = request('look', width=640, height=360)
        boxes = {o['id']: o for o in view['objects']}
        assert {'red', 'green', 'boat', 'isle'} <= set(boxes), view
        assert abs(sum(o['coverage'] for o in view['objects']) + sum(view['background'].values()) - 1) < 1e-4
        x0, y0, x1, y1 = boxes['red']['bbox']
        assert request('pick', x=(x0 + x1) / 2, y=(y0 + y1) / 2, width=640, height=360)['hit']['id'] == 'red'
        assert request('pick', x=320, y=2, width=640, height=360)['hit'] is None  # Sky
        u, v, depth = request('project', points=[[4, 1.5, -6]], width=640, height=360)['points'][0]
        gx0, gy0, gx1, gy1 = boxes['green']['bbox']
        assert gx0 <= u <= gx1 and gy0 <= v <= gy1 and abs(depth - 14) < 1e-3
        assert request('project', points=[[0, 0, 20]])['points'] == [None]  # Behind the camera
        # Checkpoints restore the whole world, including moving entities.
        request('checkpoint', name='start')
        request('step', frames=60)
        assert abs(request('inspect', id='boat')['position'][0] - 1) < 1e-3
        assert request('query', center=[1, 0, 1], radius=0.01)['entities'][0]['id'] == 'boat'
        assert request('restore', name='start')['tick'] == 0
        assert request('inspect', id='boat')['position'][0] == 0
        assert request('checkpoints') == {'start': {'tick': 0, 'entities': 4}}
        request('forget', name='start')
        assert raw('{"op":"restore","name":"start"}')['code'] == 'not_found'
        if '--gpu' in sys.argv:
            import base64
            still = request('render', inline=True, objects=True, width=160, height=90)
            assert base64.b64decode(still['png']).startswith(b'\x89PNG') and 'file' not in still
            assert {o['id'] for o in still['objects']} >= {'red', 'green'}
        proc.stdin.close()
        assert proc.wait(timeout=10) == 0
