"""Exercise the public agent protocol with no Python packages."""
import json
import math
import shutil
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
        assert info['engine'] == 'rylvo' and info['protocol'] == 2 and 'render' in info['ops']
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
    (cache / 'polyhaven-model.json').write_text(json.dumps({'pine': {'name': 'Pine tree'}}))
    (cache / 'khronos-models.json').write_text('[]')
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

    # The embedded JSON Schema agrees with the engine's own validation.
    schema = json.loads(subprocess.run([exe, 'schema'], capture_output=True, text=True).stdout)
    with subprocess.Popen([exe, 'serve', scene], text=True, stdin=subprocess.PIPE,
                          stdout=subprocess.PIPE) as proc:
        accepted = request('version')['ops']
        assert request('schema') == schema
        proc.stdin.close()
        proc.wait(timeout=10)
    assert set(schema['ops']) == set(accepted), set(schema['ops']) ^ set(accepted)
    for op, spec in schema['ops'].items():
        assert set(spec['input']['properties']) == set(accepted[op]), op
        assert spec['description'] and isinstance(spec['readOnly'], bool)

    def valid(value, rule, defs):
        if '$ref' in rule:
            return valid(value, defs[rule['$ref'].split('/')[-1]], defs)
        kind = rule.get('type')
        types = {'object': dict, 'array': list, 'string': str, 'boolean': bool}
        if kind == 'number' and (isinstance(value, bool) or not isinstance(value, (int, float))):
            return False
        if kind == 'integer' and (isinstance(value, bool) or not isinstance(value, int)):
            return False
        if kind in types and not isinstance(value, types[kind]):
            return False
        if 'enum' in rule and value not in rule['enum'] or 'const' in rule and value != rule['const']:
            return False
        if 'minimum' in rule and value < rule['minimum'] or 'maximum' in rule and value > rule['maximum']:
            return False
        if isinstance(value, str) and not rule.get('minLength', 0) <= len(value) <= rule.get('maxLength', 1e9):
            return False
        if isinstance(value, list):
            if not rule.get('minItems', 0) <= len(value) <= rule.get('maxItems', 1e9):
                return False
            if 'items' in rule and not all(valid(v, rule['items'], defs) for v in value):
                return False
        if isinstance(value, dict):
            if any(k not in value for k in rule.get('required', [])) or len(value) > rule.get('maxProperties', 1e9):
                return False
            if 'propertyNames' in rule and not all(valid(k, rule['propertyNames'], defs) for k in value):
                return False
            for key, item in value.items():
                sub = rule.get('properties', {}).get(key, rule.get('additionalProperties', True))
                if sub is False or (isinstance(sub, dict) and not valid(item, sub, defs)):
                    return False
        if 'not' in rule and valid(value, rule['not'], defs):
            return False
        if isinstance(value, dict) and any(k in value and any(r not in value for r in need)
                                           for k, need in rule.get('dependentRequired', {}).items()):
            return False
        if 'anyOf' in rule and not any(valid(value, r, defs) for r in rule['anyOf']):
            return False
        if 'if' in rule:
            branch = rule.get('then' if valid(value, rule['if'], defs) else 'else')
            if branch and not valid(value, branch, defs):
                return False
        return True

    scene_schema = schema['scene']
    candidates = [json.loads(p.read_text()) for p in sorted(Path(scene).parent.glob('*.json'))]
    base = json.loads(Path(scene).read_text())
    for entity in ({'kind': 'box', 'position': [0, 0, 0], 'scale': 500},
                   {'kind': 'box', 'position': [0, 0, 0], 'yaw': 10},
                   {'kind': 'model', 'position': [0, 0, 0]},
                   {'kind': 'oak', 'position': [0, 0, 0]},
                   {'kind': 'box', 'position': [0, 0]},
                   {'kind': 'box', 'position': [0, 0, 0], 'velocity': [0, 0, 101]},
                   {'kind': 'box', 'position': [0, 0, 0], 'colour': [1, 1, 1]},
                   {'kind': 'pine', 'position': [1, 0, 2], 'color': [0.2, 0.5, 0.3], 'scale': 4},
                   {'kind': 'box', 'position': [0, 1, 0], 'body': {'density': 900, 'friction': 1}},
                   {'kind': 'box', 'position': [0, 1, 0], 'body': {'mass': 5, 'density': 900}},
                   {'kind': 'box', 'position': [0, 1, 0], 'body': {'bounce': 1}},
                   {'kind': 'box', 'position': [0, 1, 0], 'angular_velocity': [0, 1, 0]},
                   {'kind': 'box', 'position': [0, 1, 0], 'angular_velocity': [0, 1, 0], 'body': {}},
                   {'kind': 'boat', 'position': [0, 0, 0], 'rotation': [0, 0.6, 0, 0.8]},
                   {'kind': 'boat', 'position': [0, 0, 0], 'rotation': [0, 0, 1]}):
        candidates.append(dict(base, entities=dict(base['entities'], probe=entity)))
    candidates += [dict(base, physics={'gravity': 3.7, 'seabed': -12}), dict(base, physics={'seabed': 0}),
                   dict(base, physics={'wind': 1}),
                   dict(base, seed=1.5), dict(base, landscape='yes'), dict(base, fov=90),
                   dict(base, extra=1), {'camera': [0, 2, 0]}]
    checked = Path(tmp) / 'candidate.json'
    for candidate in candidates:
        checked.write_text(json.dumps(candidate))
        engine = subprocess.run([exe, 'inspect', str(checked)], capture_output=True, text=True)
        engine_ok = json.loads(engine.stdout)['ok'] or json.loads(engine.stdout)['code'] in ('asset_error', 'not_found')
        assert valid(candidate, scene_schema, scene_schema['$defs']) == engine_ok, candidate

    # MCP server over stdio, speaking raw JSON-RPC.
    with subprocess.Popen([exe, 'mcp', scene], text=True, stdin=subprocess.PIPE,
                          stdout=subprocess.PIPE) as proc:
        def rpc(method, ident=1, **params):
            print(json.dumps({'jsonrpc': '2.0', 'id': ident, 'method': method, 'params': params}),
                  file=proc.stdin, flush=True)
            return json.loads(proc.stdout.readline())
        hello = rpc('initialize', protocolVersion='2025-06-18', capabilities={},
                    clientInfo={'name': 'test', 'version': '1'})['result']
        assert hello['protocolVersion'] == '2025-06-18' and hello['serverInfo']['name'] == 'rylvo'
        print(json.dumps({'jsonrpc': '2.0', 'method': 'notifications/initialized'}),
              file=proc.stdin, flush=True)
        tools = {t['name']: t for t in rpc('tools/list', 2)['result']['tools']}
        assert set(tools) == set(schema['ops']) | {'asset_search', 'asset_fetch', 'asset_credits'} and tools['look']['annotations']['readOnlyHint']
        assert tools['raycast']['inputSchema'] == schema['ops']['raycast']['input']
        looked = rpc('tools/call', 3, name='look', arguments={'width': 320, 'height': 180})['result']
        assert not looked.get('isError') and 'objects' in looked['structuredContent']
        failed = rpc('tools/call', 4, name='inspect', arguments={'id': 'nope'})['result']
        assert failed['isError'] and failed['content'][0]['text'].startswith('not_found:')
        assert rpc('tools/call', 5, name='nope', arguments={})['error']['code'] == -32602
        assert rpc('nope/method', 6)['error']['code'] == -32601
        assert rpc('resources/read', 7, uri='rylvo://scene')['result']['contents'][0]['text']
        assert rpc('tools/call', 8, name='save', arguments={'file': '../x.json'})['result']['isError']
        if '--gpu' in sys.argv:
            shot = rpc('tools/call', 9, name='render', arguments={'width': 96, 'height': 54})['result']
            assert [c['type'] for c in shot['content']] == ['text', 'image'], shot
        proc.stdin.close()
        assert proc.wait(timeout=10) == 0

    # Python client and the example agent.
    sys.path.insert(0, str(Path(__file__).resolve().parent.parent / 'python'))
    import rylvo
    with rylvo.Engine(scene, exe=exe) as engine:
        assert engine.info['protocol'] == 2 and engine.look()['objects']
        try:
            engine.inspect(id='nope')
            raise AssertionError('expected RylvoError')
        except rylvo.RylvoError as error:
            assert error.code == 'not_found'
        env = rylvo.Env(engine, act=lambda e, a: None, observe=lambda e: e.inspect()['tick'],
                        reward=lambda e, tick: tick, done=lambda e, tick: tick >= 12, frames=6)
        assert env.reset() == (0, {'tick': 0})
        assert env.step(None)[:4] == (6, 6.0, False, False)
        assert env.step(None)[:4] == (12, 12.0, True, False)
        assert env.reset()[0] == 0
    agent = subprocess.run([sys.executable, str(Path(__file__).resolve().parent.parent / 'examples' / 'agent.py')],
                           env=dict(os.environ, RYLVO_EXE=str(Path(exe).resolve())), capture_output=True, text=True)
    assert agent.returncode == 0 and "'reached': True" in agent.stdout, agent.stdout + agent.stderr
    check = subprocess.run([sys.executable, str(Path(__file__).resolve().parent.parent / 'tools' / 'schema.py'), exe, '--check'],
                           capture_output=True, text=True)
    assert check.returncode == 0, check.stderr

    # Rigid-body physics: gravity, buoyancy, a seabed, contacts, kinematic pushing.
    physics_scene = Path(tmp) / 'physics.json'
    physics_scene.write_text(json.dumps({'camera': [0, 4, 20], 'landscape': False, 'entities': {
        'crate': {'kind': 'box', 'position': [0, 0.5, 0], 'body': {}},
        'stone': {'kind': 'rock', 'position': [8, 0, 0], 'scale': 1.5, 'body': {}},
        'drop': {'kind': 'box', 'position': [0, 60, -20], 'scale': 0.5, 'body': {'density': 7800}},
        'dock': {'kind': 'box', 'position': [20, 0, -20], 'scale': 3},
        'ball': {'kind': 'box', 'position': [20, 8, -20], 'scale': 0.6, 'body': {'restitution': 0}},
        'skiff': {'kind': 'boat', 'position': [-8, 0.5, 0], 'rotation': [0.2588, 0, 0, 0.9659], 'body': {}},
        'float': {'kind': 'box', 'position': [-20, -0.5, 10], 'body': {}},
        'pusher': {'kind': 'box', 'position': [-23, -0.5, 10], 'velocity': [2, 0, 0]}}}))
    with subprocess.Popen([exe, 'serve', str(physics_scene)], text=True,
                          stdin=subprocess.PIPE, stdout=subprocess.PIPE) as proc:
        first = request('step', frames=60)
        drop = request('inspect', id='drop')
        assert abs(drop['velocity'][1] + 9.81) < 0.01, drop  # No artificial air drag
        assert abs(60 - drop['position'][1] - 9.81 / 3600 * 60 * 61 / 2) < 0.01  # Semi-implicit Euler
        rest = request('step', frames=1200)
        pairs = {tuple(sorted((c['a'], c['b']))) for c in first['contacts'] + rest['contacts']}
        assert ('ball', 'dock') in pairs and ('seabed', 'stone') in pairs, pairs
        crate = request('inspect', id='crate')
        assert -0.66 < crate['position'][1] < -0.56, crate  # Archimedes: 600 / 1000 submerged
        assert max(map(abs, crate['velocity'])) < 0.02, crate  # Waves damp the bobbing
        assert abs(request('query', center=[8, -28, 0], radius=5)['entities'][0]['bounds']['min'][1] + 30) < 0.05
        assert abs(request('inspect', id='ball')['position'][1] - 3) < 0.01
        x, y, z, w = request('inspect', id='skiff')['rotation']
        assert 1 - 2 * (x * x + z * z) > 0.99, (x, y, z, w)  # The boat rights itself
        assert request('inspect', id='float')['position'][0] > 1  # Pushed by the kinematic box
        # Look and raycast see bodies where physics put them.
        assert request('ground', x=20, z=-20)['id'] == 'ball'
        proc.stdin.close()
        assert proc.wait(timeout=10) == 0
    def simulate(splits):
        global proc
        with subprocess.Popen([exe, 'serve', str(physics_scene)], text=True,
                              stdin=subprocess.PIPE, stdout=subprocess.PIPE) as proc:
            for frames in splits:
                request('step', frames=frames)
            state = request('inspect')
            proc.stdin.close()
            proc.wait(timeout=10)
            return state
    once = simulate([180])
    assert once == simulate([180]) and once == simulate([60, 120])  # Deterministic, split-invariant
    for entity, path in (({'kind': 'box', 'position': [0, 1, 0], 'body': {'mass': 1, 'density': 2}}, 'body'),
                         ({'kind': 'box', 'position': [0, 1, 0], 'angular_velocity': [1, 0, 0]}, 'angular_velocity'),
                         ({'kind': 'box', 'position': [0, 1, 0], 'rotation': [0, 0, 0, 2]}, 'rotation[3]'),
                         ({'kind': 'box', 'position': [0, 1, 0], 'rotation': [0, 0.5, 0, 0.5]}, 'rotation')):
        with subprocess.Popen([exe, 'serve', str(physics_scene)], text=True,
                              stdin=subprocess.PIPE, stdout=subprocess.PIPE) as proc:
            reply = raw(json.dumps({'op': 'place', 'id': 'x', 'entity': entity}))
            proc.stdin.close()
            proc.wait(timeout=10)
        assert reply['code'] == 'invalid_field' and reply['error'].startswith('entities.x.' + path), reply

    # Video: frames at exact times, interpolated between ticks, encoded by ffmpeg.
    if '--gpu' in sys.argv:
        video_dir = Path(tmp) / 'video'
        video_dir.mkdir()
        with subprocess.Popen([exe, 'serve', str(physics_scene)], cwd=video_dir, text=True,
                              stdin=subprocess.PIPE, stdout=subprocess.PIPE) as proc:
            frames = request('record', file='frames', frames=4, width=64, height=36)
            assert frames['codec'] == 'png' and frames['tick'] == 8  # 4 frames at 30 fps
            assert sorted(p.name for p in (video_dir / 'frames').iterdir()) == \
                ['frame_%06d.png' % i for i in range(1, 5)]
            for item in (dict(file='x.webm', seconds=1, codec='h264'), dict(file='x.mp4', seconds=1, width=65),
                         dict(file='x.mp4'), dict(file='x.avi', seconds=1), dict(file='x.mp4', seconds=1, quality=99)):
                assert raw(json.dumps(dict(op='record', **item)))['code'] == 'invalid_request', item
            assert raw(json.dumps(dict(op='record', file='x.mp4', seconds=1, width=8192,
                                       height=8192)))['code'] == 'limit'
            if shutil.which('ffmpeg') and shutil.which('ffprobe'):
                # A box crossing the view stays in frame and moves about 1 pixel per frame at 120 fps.
                request('place', id='racer', entity={'kind': 'box', 'position': [-8, 1, 5], 'scale': 2,
                                                     'velocity': [30, 0, 0], 'color': [1, 0, 0]})
                clip = request('record', file='clip.mp4', seconds=0.5, width=96, height=54, fps=120)
                assert clip['frames'] == 60 and clip['ticks'] == 30 and clip['codec'] == 'h264'
                probe = json.loads(subprocess.run(
                    ['ffprobe', '-v', 'error', '-count_frames', '-show_entries',
                     'stream=codec_name,width,height,r_frame_rate,nb_read_frames', '-of', 'json',
                     str(video_dir / 'clip.mp4')], capture_output=True, text=True).stdout)['streams'][0]
                assert probe == {'codec_name': 'h264', 'width': 96, 'height': 54,
                                 'r_frame_rate': '120/1', 'nb_read_frames': '60'}, probe
                hashes = [line.split(',')[-1] for line in subprocess.run(
                    ['ffmpeg', '-v', 'error', '-i', str(video_dir / 'clip.mp4'), '-f', 'framemd5', '-'],
                    capture_output=True, text=True).stdout.splitlines() if not line.startswith('#')]
                assert len(set(hashes)) == 60  # Interpolated, not repeated
                webm = request('record', file='clip.webm', frames=3, width=64, height=36, quality='draft',
                               supersample=2)
                assert webm['codec'] == 'vp9' and (video_dir / 'clip.webm').stat().st_size > 0
            else:
                print('ffmpeg not found: video encoding tests skipped')
            proc.stdin.close()
            assert proc.wait(timeout=30) == 0
        # Recording advances the world exactly like step, physics included.
        def after(requests):
            global proc
            with subprocess.Popen([exe, 'serve', str(physics_scene)], cwd=video_dir, text=True,
                                  stdin=subprocess.PIPE, stdout=subprocess.PIPE) as proc:
                for op, fields in requests:
                    request(op, **fields)
                state = request('inspect')
                proc.stdin.close()
                proc.wait(timeout=30)
                return state
        assert after([('record', dict(file='same', frames=10, fps=24, width=32, height=18))]) == \
            after([('step', dict(frames=25))])
        missing = subprocess.run([exe, 'record', str(physics_scene), str(video_dir / 'none.mp4'), '0.1',
                                  '64', '36'], capture_output=True, text=True,
                                 env=dict(os.environ, RYLVO_FFMPEG='/nonexistent/ffmpeg'))
        assert json.loads(missing.stdout)['code'] == 'unavailable', missing.stdout
        assert not (video_dir / 'none.mp4').exists()

    # Camera pitch/roll, look_at, follow and keyframe animation.
    anim_scene = Path(tmp) / 'anim.json'
    anim_scene.write_text(json.dumps({'camera': [0, 5, 10], 'landscape': False, 'look_at': [0, 0, 0], 'entities': {
        'boat': {'kind': 'boat', 'position': [0, 0, 0]},
        'buoy': {'kind': 'tower', 'position': [6, 0, -6], 'scale': 0.5},
        'crate': {'kind': 'box', 'position': [5, 0.5, 0.6], 'scale': 0.8, 'body': {}}},
        'animation': {
            'entities': {'boat': [{'time': 0, 'position': [0, 0, 0]}, {'time': 2, 'position': [10, 0, 0]},
                                  {'time': 4, 'position': [10, 0, -10], 'ease': 'in_out', 'path': 'spline'},
                                  {'time': 6, 'position': [0, 0, -10], 'path': 'spline'}],
                         'buoy': [{'time': 0, 'scale': 0.5}, {'time': 1, 'scale': 1.5, 'ease': 'step'}]},
            'environment': [{'time': 0, 'sun': -0.5}, {'time': 6, 'sun': 0.5}],
            'camera': [{'time': 0, 'fov': 50}, {'time': 6, 'fov': 70}]}}))
    with subprocess.Popen([exe, 'serve', str(anim_scene)], text=True,
                          stdin=subprocess.PIPE, stdout=subprocess.PIPE) as proc:
        state = request('inspect')
        assert abs(state['yaw']) < 1e-4 and abs(state['pitch'] + math.degrees(math.atan2(5, 10))) < 1e-3
        u, v, _ = request('project', points=[[0, 0, 0]], width=1280, height=720)['points'][0]
        assert abs(u - 640) < 0.01 and abs(v - 720 * 0.42) < 0.01  # look_at target at the principal point
        request('step', frames=30)
        assert abs(request('inspect', id='boat')['position'][0] - 2.5) < 1e-4  # Linear
        assert request('inspect', id='buoy')['scale'] == 0.5  # step holds until t = 1
        request('step', frames=30)
        assert request('inspect', id='buoy')['scale'] == 1.5
        request('step', frames=120)
        boat = request('inspect', id='boat')['position']
        assert abs(boat[0] - 11.25) < 1e-3 and abs(boat[2] + 5) < 1e-3, boat  # Catmull-Rom midpoint
        state = request('inspect')
        assert abs(state['sun']) < 1e-4 and abs(state['fov'] - 60) < 1e-3
        assert request('inspect', id='crate')['position'][0] > 5.5  # Pushed by the animated boat
        # Pitch and roll move pixels exactly like the renderer: project and pick agree.
        request('patch', data={'look_at': None, 'pitch': -35, 'roll': 20, 'yaw': 15})
        target = request('inspect', id='boat')['position']
        target = [target[0], 0.3, target[2]]
        u, v, _ = request('project', points=[target], width=640, height=360)['points'][0]
        hit = request('pick', x=u, y=v, width=640, height=360)['hit']
        assert hit['id'] == 'boat', hit
        proc.stdin.close()
        assert proc.wait(timeout=10) == 0
    chase = Path(tmp) / 'chase.json'
    chase.write_text(json.dumps({'camera': [0, 3, 8], 'landscape': False, 'look_at': 'boat',
                                 'follow': {'id': 'boat', 'offset': [0, 3, 8], 'frame': 'entity'},
                                 'entities': {'boat': {'kind': 'boat', 'position': [0, 0, 0],
                                                       'rotation': [0, 0.7071068, 0, 0.7071068]}}}))
    state = cli('inspect', str(chase))
    assert [round(c, 3) for c in state['camera']] == [8, 3, 0] and abs(state['yaw'] + 90) < 1e-3
    for extra, path in (({'animation': {'entities': {'boat': [{'time': 1}, {'time': 0.5}]}}},
                         'animation.entities.boat[1].time'),
                        ({'animation': {'entities': {'ghost': [{'time': 0}]}}}, 'animation.entities.ghost'),
                        ({'look_at': 'ghost'}, 'look_at'),
                        ({'pitch': 90}, 'pitch'),
                        ({'animation': {'camera': [{'time': 0, 'yaw': 3}]}, 'look_at': [0, 0, 0]}, 'animation.camera'),
                        ({'animation': {'entities': {'boat': [{'time': 0, 'sun': 1}]}}}, 'animation.entities.boat[0].sun')):
        bad = {'camera': [0, 3, 8], 'landscape': False,
               'entities': {'boat': {'kind': 'boat', 'position': [0, 0, 0]}}, **extra}
        (Path(tmp) / 'bad.json').write_text(json.dumps(bad))
        failure = json.loads(subprocess.run([exe, 'inspect', str(Path(tmp) / 'bad.json')],
                                            capture_output=True, text=True).stdout)
        assert failure['code'] == 'invalid_field' and failure['error'].startswith(path), failure
    if '--gpu' in sys.argv:
        def after(requests, scene_path):
            global proc
            with subprocess.Popen([exe, 'serve', str(scene_path)], cwd=tmp, text=True,
                                  stdin=subprocess.PIPE, stdout=subprocess.PIPE) as proc:
                for op, fields in requests:
                    request(op, **fields)
                state = request('inspect')
                proc.stdin.close()
                proc.wait(timeout=30)
                return state
        assert after([('record', dict(file='anim_frames', frames=9, fps=45, width=48, height=28))], anim_scene) == \
            after([('step', dict(frames=12))], anim_scene)

    # Agent skills: valid front matter, and served by the MCP server.
    skill_root = Path(__file__).resolve().parent.parent / 'skills'
    names = sorted(p.parent.name for p in skill_root.glob('*/SKILL.md'))
    assert len(names) >= 6, names
    for name in names:
        text = (skill_root / name / 'SKILL.md').read_text(encoding='utf-8')
        head = text.split('---')[1]
        fields = dict(line.split(':', 1) for line in head.strip().splitlines())
        assert fields['name'].strip() == name and 20 < len(fields['description'].strip()) <= 1024, name
        assert len(text) < 12000, name  # Skills stay short enough to load whole
    with subprocess.Popen([exe, 'mcp', scene], text=True, stdin=subprocess.PIPE,
                          stdout=subprocess.PIPE) as proc:
        def rpc(method, ident=1, **params):
            print(json.dumps({'jsonrpc': '2.0', 'id': ident, 'method': method, 'params': params}),
                  file=proc.stdin, flush=True)
            return json.loads(proc.stdout.readline())
        rpc('initialize', protocolVersion='2025-06-18', capabilities={}, clientInfo={'name': 't', 'version': '1'})
        listed = {r['uri'] for r in rpc('resources/list', 2)['result']['resources']}
        assert {f'rylvo://skills/{n}' for n in names} <= listed, listed
        body = rpc('resources/read', 3, uri='rylvo://skills/rylvo-physics')['result']['contents'][0]
        assert body['mimeType'] == 'text/markdown' and body['text'].startswith('---')
        proc.stdin.close()
        assert proc.wait(timeout=10) == 0

    # Skeletal animation: a generated two-joint rig checked against hand-computed poses.
    def make_rig(path):
        rings, pos, joints, weights, idx = [0, 1, 2], [], [], [], []
        for y in rings:
            for x, z in ((-.1, -.1), (.1, -.1), (.1, .1), (-.1, .1)):
                pos += [x, y, z]; joints += [0 if y < 2 else 1, 0, 0, 0]; weights += [1, 0, 0, 0]
        for r in range(2):
            for k in range(4):
                a, b = r * 4 + k, r * 4 + (k + 1) % 4
                idx += [a, b, b + 4, a, b + 4, a + 4]
        idx += [8, 9, 10, 8, 10, 11, 0, 2, 1, 0, 3, 2]
        h = math.sqrt(0.5)
        chunks = [struct.pack('<36f', *pos), struct.pack('<48H', *joints), struct.pack('<48f', *weights),
                  struct.pack('<%dH' % len(idx), *idx),
                  struct.pack('<32f', 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1, 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,-1,0,1),
                  struct.pack('<2f', 0, 1), struct.pack('<8f', 0, 0, 0, 1, 0, 0, h, h),
                  struct.pack('<6f', 0, 0, 0, 0, 1, 0), struct.pack('<2f', 0, 0.5),
                  struct.pack('<6f', 0, 0, 0, 12, 0, 0)]
        blob, views = b'', []
        for c in chunks:
            views.append({'buffer': 0, 'byteOffset': len(blob), 'byteLength': len(c)})
            blob += c + b'\0' * (-len(c) % 4)
        accessors = [dict(bufferView=0, componentType=5126, count=12, type='VEC3', min=[-.1, 0, -.1], max=[.1, 2, .1]),
                     dict(bufferView=1, componentType=5123, count=12, type='VEC4'),
                     dict(bufferView=2, componentType=5126, count=12, type='VEC4'),
                     dict(bufferView=3, componentType=5123, count=len(idx), type='SCALAR'),
                     dict(bufferView=4, componentType=5126, count=2, type='MAT4'),
                     dict(bufferView=5, componentType=5126, count=2, type='SCALAR', min=[0], max=[1]),
                     dict(bufferView=6, componentType=5126, count=2, type='VEC4'),
                     dict(bufferView=7, componentType=5126, count=2, type='VEC3'),
                     dict(bufferView=8, componentType=5126, count=2, type='SCALAR', min=[0], max=[0.5]),
                     dict(bufferView=9, componentType=5126, count=2, type='VEC3')]
        def clip(name, input, output, node, path, interpolation='LINEAR'):
            return {'name': name, 'samplers': [{'input': input, 'output': output, 'interpolation': interpolation}],
                    'channels': [{'sampler': 0, 'target': {'node': node, 'path': path}}]}
        Path(path).write_text(json.dumps({
            'asset': {'version': '2.0'}, 'scene': 0, 'scenes': [{'nodes': [0, 2]}],
            'nodes': [{'name': 'root', 'children': [1]}, {'name': 'tip', 'translation': [0, 1, 0]},
                      {'name': 'column', 'mesh': 0, 'skin': 0}],
            'skins': [{'joints': [0, 1], 'inverseBindMatrices': 4}],
            'meshes': [{'primitives': [{'attributes': {'POSITION': 0, 'JOINTS_0': 1, 'WEIGHTS_0': 2}, 'indices': 3}]}],
            'animations': [clip('Bend', 5, 6, 1, 'rotation'), clip('Lift', 5, 7, 0, 'translation'),
                           clip('Snap', 8, 6, 1, 'rotation', 'STEP'), clip('Fly', 5, 9, 0, 'translation')],
            'accessors': accessors, 'bufferViews': views,
            'buffers': [{'byteLength': len(blob), 'uri': 'data:application/octet-stream;base64,' +
                         __import__('base64').b64encode(blob).decode()}]}))
    make_rig(Path(tmp) / 'rig.gltf')
    info = cli('assets', 'inspect', str(Path(tmp) / 'rig.gltf'))
    assert info['animated'] and info['joints'] == 2
    assert [(c['name'], c['duration']) for c in info['clips']] == [('Bend', 1), ('Lift', 1), ('Snap', 0.5), ('Fly', 1)]
    def rig_bounds(clips, tick):
        rig_scene = Path(tmp) / 'rig.json'
        entity = {'kind': 'model', 'asset': 'rig.gltf', 'position': [0, 0, 0]}
        if clips:
            entity['clips'] = clips
        rig_scene.write_text(json.dumps({'camera': [0, 2, 8], 'landscape': False, 'tick': tick,
                                         'entities': {'rig': entity}}))
        global proc
        with subprocess.Popen([exe, 'serve', str(rig_scene)], text=True, stdin=subprocess.PIPE,
                              stdout=subprocess.PIPE) as proc:
            found = request('query', center=[0, 0, 0], radius=1)['entities'][0]['bounds']
            proc.stdin.close()
            proc.wait(timeout=10)
        return found['min'], found['max']
    def close(a, b):
        return all(abs(x - y) < 2e-3 for x, y in zip(a, b))
    low, high = rig_bounds(None, 0)
    assert close(low, [-0.1, 0, -0.1]) and close(high, [0.1, 2, 0.1])
    c45 = math.sqrt(0.5)
    low, high = rig_bounds([{'name': 'Bend'}], 30)  # 45 degrees about the tip joint
    assert close([low[0], high[1]], [-0.1 * c45 - c45, 1 + 0.1 * c45 + c45]), (low, high)
    low, high = rig_bounds([{'name': 'Bend', 'loop': False}], 60)  # 90 degrees, held
    assert close([low[0], high[1]], [-1, 1.1]), (low, high)
    low, _ = rig_bounds([{'name': 'Bend', 'speed': 2, 'loop': False}], 30)
    assert abs(low[0] + 1) < 2e-3
    assert close(rig_bounds([{'name': 'Bend'}], 60)[0], [-0.1, 0, -0.1])  # Loops back to the start
    low, _ = rig_bounds([{'name': 'Lift', 'weight': 0.5}], 30)  # Half blended with the rest pose
    assert abs(low[1] - 0.25) < 2e-3
    low, _ = rig_bounds([{'name': 'Lift', 'end': 1, 'fade_out': 1}], 30)
    assert abs(low[1] - 0.25) < 2e-3  # Weight 0.5 while fading out, clip at 0.5 s
    assert abs(rig_bounds([{'name': 'Snap', 'loop': False}], 15)[0][0] + 0.1) < 2e-3  # Step holds
    assert abs(rig_bounds([{'name': 'Snap', 'loop': False}], 30)[0][0] + 1) < 2e-3
    rig_scene = Path(tmp) / 'rig_bad.json'
    rig_scene.write_text(json.dumps({'camera': [0, 2, 8], 'landscape': False, 'entities': {
        'rig': {'kind': 'model', 'asset': 'rig.gltf', 'position': [0, 0, 0], 'clips': [{'name': 'Dance'}]}}}))
    failure = json.loads(subprocess.run([exe, 'inspect', str(rig_scene)], capture_output=True, text=True).stdout)
    assert failure['error'].startswith("entities.rig.clips[0].name: unknown clip 'Dance'"), failure
    if '--gpu' in sys.argv:
        frames_dir = Path(tmp) / 'rig_frames'
        rig_scene.write_text(json.dumps({'camera': [0, 2, 8], 'landscape': False, 'entities': {
            'rig': {'kind': 'model', 'asset': 'rig.gltf', 'position': [0, 0, 0], 'scale': 2, 'color': [1, 0, 0],
                    'clips': [{'name': 'Bend'}]}}}))
        run = subprocess.run([exe, 'record', str(rig_scene), str(frames_dir), '0.2', '64', '36'],
                             capture_output=True, text=True)
        assert json.loads(run.stdout)['ok'], run.stdout
        pngs = sorted(frames_dir.iterdir())
        assert len(pngs) == 6 and len({p.read_bytes() for p in pngs}) == 6  # The pose changes every frame
        if shutil.which('ffmpeg'):
            # A clip that carries the model 24 m away: culling must use the pose, not the rest box.
            rig_scene.write_text(json.dumps({'camera': [24, 3, 10], 'landscape': False, 'daylight': 1, 'tick': 60,
                                             'entities': {'rig': {'kind': 'model', 'asset': 'rig.gltf',
                                                                  'position': [0, 0, 0], 'scale': 2, 'color': [1, 0, 0],
                                                                  'clips': [{'name': 'Fly', 'loop': False}]}}}))
            flown = Path(tmp) / 'flown.png'
            assert cli('render', str(rig_scene), str(flown), '160', '90')['file']
            rgb = subprocess.run(['ffmpeg', '-v', 'error', '-i', str(flown), '-f', 'rawvideo', '-pix_fmt', 'rgb24', '-'],
                                 capture_output=True).stdout
            red = sum(1 for i in range(0, len(rgb), 3) if rgb[i] > rgb[i + 1] + 60 and rgb[i] > rgb[i + 2] + 60)
            assert red > 20, red

    # Editing: undo/redo, atomic batches, dry runs, entity helpers, tags, diff and journals.
    edit_scene = Path(tmp) / 'edit.json'
    edit_scene.write_text(json.dumps({
        'camera': [0, 3, 12], 'landscape': False, 'look_at': 'boat', 'follow': {'id': 'boat', 'offset': [0, 3, 10]},
        'entities': {'boat': {'kind': 'boat', 'position': [0, 0, 0], 'tags': ['vessel']},
                     'crate': {'kind': 'box', 'position': [2, 0.5, 0], 'body': {}, 'tags': ['cargo'],
                               'meta': {'value': 40}}},
        'animation': {'entities': {'boat': [{'time': 0, 'position': [0, 0, 0]}, {'time': 4, 'position': [8, 0, 0]}]}}}))
    with subprocess.Popen([exe, 'serve', str(edit_scene)], text=True, stdin=subprocess.PIPE,
                          stdout=subprocess.PIPE) as proc:
        start = request('inspect')
        request('patch', data={'sun': 0.4})
        request('place', id='rock', entity={'kind': 'rock', 'position': [-3, 0, -2]})
        request('step', frames=30)
        assert [h['op'] for h in request('history')['undo']] == ['patch sun', 'place "rock"', 'step 30']
        assert request('undo', steps=2)['undone'] == ['step 30', 'place "rock"']
        assert 'rock' not in request('inspect')['entities'] and request('inspect')['tick'] == 0
        request('redo')
        assert 'rock' in request('inspect')['entities']
        request('patch', data={'daylight': 0.5})
        assert request('history')['redo'] == []
        before = request('inspect')
        reply = raw(json.dumps({'op': 'batch', 'requests': [
            {'op': 'patch', 'data': {'fov': 40}},
            {'op': 'place', 'id': 'bad', 'entity': {'kind': 'box', 'position': [0, 0, 0], 'scale': 500}}]}))
        assert reply['code'] == 'invalid_field' and reply['error'].startswith('requests[1]: entities.bad.scale')
        assert request('inspect') == before
        assert raw(json.dumps({'op': 'batch', 'requests': [{'op': 'save', 'file': 'x.json'}]}))['code'] == 'invalid_request'
        preview = request('batch', dry_run=True, requests=[
            {'op': 'duplicate', 'id': 'crate', 'as': 'crate2', 'offset': [1, 0, 0]}, {'op': 'patch', 'data': {'fov': 40}}])
        assert not preview['applied'] and sorted(c['path'] for c in preview['changes']) == ['/entities/crate2', '/fov']
        assert request('inspect') == before and len(request('history')['undo']) == 3
        request('batch', requests=[{'op': 'duplicate', 'id': 'crate', 'as': 'crate2', 'offset': [1, 0, 0]},
                                   {'op': 'rename', 'id': 'boat', 'to': 'ferry'}])
        state = request('inspect')
        assert state['look_at'] == 'ferry' and state['follow']['id'] == 'ferry'
        assert list(state['animation']['entities']) == ['ferry'] and state['entities']['crate2']['position'] == [3, 0.5, 0]
        assert state['entities']['crate']['meta'] == {'value': 40}
        assert [e['id'] for e in request('query', center=[0, 0, 0], radius=50, has_tag='cargo')['entities']] == ['crate', 'crate2']
        assert len(request('history')['undo']) == 4  # The batch is one step
        request('checkpoint', name='a')
        request('remove', ids=['crate2'])
        assert request('diff', **{'from': 'a'})['changes'] == [{'op': 'remove', 'path': '/entities/crate2'}]
        conflict = raw(json.dumps({'op': 'remove', 'ids': ['ferry']}))
        assert conflict['code'] == 'conflict' and 'look_at' in conflict['error']
        assert raw(json.dumps({'op': 'duplicate', 'id': 'crate', 'as': 'ferry'}))['code'] == 'conflict'
        request('undo', steps=5)
        assert request('inspect') == start
        assert raw('{"op":"undo"}')['code'] == 'not_found'
        proc.stdin.close()
        assert proc.wait(timeout=10) == 0
    journal = Path(tmp) / 'session.jsonl'
    subprocess.run([exe, 'serve', str(edit_scene), '--journal', str(journal)], text=True, capture_output=True,
                   input='\n'.join(json.dumps(r) for r in [
                       {'op': 'step', 'frames': 60}, {'op': 'patch', 'data': {'entities': {'crate': {'velocity': [1, 0, 0]}}}},
                       {'op': 'step', 'frames': 90}, {'op': 'undo'}, {'op': 'inspect', 'id': 'crate'},
                       {'op': 'remove', 'ids': ['nope']}]) + '\n')
    assert len(journal.read_text().splitlines()) == 6
    replayed = subprocess.run([exe, 'replay', str(edit_scene), str(journal)], capture_output=True, text=True)
    result = json.loads(replayed.stdout)['result']
    assert replayed.returncode == 0 and result['requests'] == result['matched'] == 6, result
    lines = journal.read_text().splitlines()
    tampered = json.loads(lines[4])
    tampered['response']['result']['position'][0] += 1
    lines[4] = json.dumps(tampered)
    journal.write_text('\n'.join(lines) + '\n')
    replayed = subprocess.run([exe, 'replay', str(edit_scene), str(journal)], capture_output=True, text=True)
    assert replayed.returncode == 1 and json.loads(replayed.stdout)['result']['mismatches'][0]['line'] == 5

    # Effects and weather: stateless particles, not solid, reported by look, validated.
    fx_scene = Path(tmp) / 'fx.json'
    fx_scene.write_text(json.dumps({'camera': [0, 2.5, 12], 'landscape': False, 'daylight': 1,
        'weather': {'wind': [2, 0]},
        'entities': {'fire': {'kind': 'effect', 'position': [1, 0, 2], 'effect': {'type': 'fire'}},
                     'smoke': {'kind': 'effect', 'position': [-2, 0, 0], 'effect': {'type': 'smoke', 'rate': 10}},
                     'splash': {'kind': 'effect', 'position': [3, 0, 0], 'effect': {'type': 'splash', 'start': 0.5}},
                     'crate': {'kind': 'box', 'position': [1, 3, 2], 'body': {}}},
        'animation': {'environment': [{'time': 0, 'rain': 0, 'fog': 0}, {'time': 2, 'rain': 1, 'fog': 0.5}]}}))
    with subprocess.Popen([exe, 'serve', str(fx_scene)], text=True, stdin=subprocess.PIPE,
                          stdout=subprocess.PIPE) as proc:
        request('step', frames=60)
        view = request('look', width=640, height=360)
        effects = {e['id']: e for e in view['effects']}
        assert effects['fire']['visible'] > 10 and len(effects['fire']['bbox']) == 4, effects
        assert effects['splash']['particles'] == 120  # Burst released at 0.5 s
        assert view['weather'] == {'rain': 0.5, 'snow': 0, 'fog': 0.25}  # Keyed weather at t = 1
        # Particles are a function of time: undo and replay give the same frame.
        request('checkpoint', name='t1')
        request('step', frames=30)
        request('restore', name='t1')
        assert request('look', width=640, height=360)['effects'] == view['effects']
        # Effects are not solid: rays and bodies pass through them.
        assert request('raycast', origin=[1, 5, 2], direction=[0, -1, 0], ignore=['crate'])['hit']['surface'] == 'water'
        assert [c for c in request('step', frames=120)['contacts'] if 'fire' in (c['a'], c['b'])] == []
        proc.stdin.close()
        assert proc.wait(timeout=10) == 0
    fresh = json.loads(fx_scene.read_text())
    fresh['tick'] = 60
    (Path(tmp) / 'fx60.json').write_text(json.dumps(fresh))
    with subprocess.Popen([exe, 'serve', str(Path(tmp) / 'fx60.json')], text=True, stdin=subprocess.PIPE,
                          stdout=subprocess.PIPE) as proc:
        assert request('look', width=640, height=360)['effects'] == view['effects']  # No hidden state
        proc.stdin.close()
        proc.wait(timeout=10)
    for entity, path in (({'kind': 'effect', 'position': [0, 0, 0]}, 'entities.x.effect: required'),
                         ({'kind': 'effect', 'position': [0, 0, 0], 'effect': {'type': 'lava'}}, 'entities.x.effect.type'),
                         ({'kind': 'effect', 'position': [0, 0, 0], 'effect': {'type': 'smoke', 'rate': 1000}},
                          'entities.x.effect: rate x lifetime'),
                         ({'kind': 'effect', 'position': [0, 0, 0], 'effect': {'type': 'fire'}, 'body': {}}, 'entities.x.body'),
                         ({'kind': 'box', 'position': [0, 0, 0], 'effect': {'type': 'fire'}}, 'entities.x.effect: only')):
        bad = {'camera': [0, 3, 8], 'landscape': False, 'entities': {'x': entity}}
        (Path(tmp) / 'bad.json').write_text(json.dumps(bad))
        failure = json.loads(subprocess.run([exe, 'inspect', str(Path(tmp) / 'bad.json')], capture_output=True,
                                            text=True).stdout)
        assert failure['code'] == 'invalid_field' and failure['error'].startswith(path), failure
    if '--gpu' in sys.argv:
        plain = Path(tmp) / 'plain.png'
        lit = Path(tmp) / 'lit.png'
        calm = json.loads(fx_scene.read_text())
        calm['entities'] = {'crate': calm['entities']['crate']}
        calm.pop('animation')
        calm['tick'] = 60
        (Path(tmp) / 'calm.json').write_text(json.dumps(calm))
        cli('render', str(Path(tmp) / 'calm.json'), str(plain), '160', '90')
        cli('render', str(Path(tmp) / 'fx60.json'), str(lit), '160', '90')  # Effects one second in
        assert plain.read_bytes() != lit.read_bytes()
        frames_dir = Path(tmp) / 'fx_frames'
        run = subprocess.run([exe, 'record', str(fx_scene), str(frames_dir), '0.2', '64', '36'],
                             capture_output=True, text=True)
        assert json.loads(run.stdout)['ok'] and len({p.read_bytes() for p in frames_dir.iterdir()}) == 6
