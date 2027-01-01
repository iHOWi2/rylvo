"""Asset libraries, materials, built-in primitives and HDRI skies, against a local fake of
every source (no network).

    python3 tests/libraries.py build/rylvo [--gpu]
"""
import base64
import hashlib
import http.server
import io
import json
import os
import struct
import subprocess
import sys
import tempfile
import threading
import zipfile
import zlib
from pathlib import Path

exe = str(Path(sys.argv[1]).resolve())
gpu = '--gpu' in sys.argv


def png(width, height, rgba):
    def chunk(kind, payload):
        return struct.pack('>I', len(payload)) + kind + payload + struct.pack('>I', zlib.crc32(kind + payload))
    rows = b''.join(b'\0' + b''.join(bytes(rgba(x, y)) for x in range(width)) for y in range(height))
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>2I5B', width, height, 8, 6, 0, 0, 0)) +
            chunk(b'IDAT', zlib.compress(rows)) + chunk(b'IEND', b''))


def hdr(width, height, color):
    """A flat (not run-length encoded) Radiance RGBE image."""
    head = f'#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y {height} +X {width}\n'.encode()
    body = bytearray()
    for y in range(height):
        for x in range(width):
            r, g, b = color(x, y)
            top = max(r, g, b, 1e-9)
            e = 0
            while top >= 1:
                top /= 2; e += 1
            while top < .5:
                top *= 2; e -= 1
            scale = 256 / 2 ** e
            body += bytes([min(255, int(r * scale)), min(255, int(g * scale)), min(255, int(b * scale)), e + 128])
    return head + bytes(body)


def glb(height=1.0):
    pos = struct.pack('<9f', -.5, 0, 0, .5, 0, 0, 0, height, 0)
    doc = {'asset': {'version': '2.0'}, 'scene': 0, 'scenes': [{'nodes': [0]}], 'nodes': [{'mesh': 0}],
           'buffers': [{'byteLength': len(pos)}], 'bufferViews': [{'buffer': 0, 'byteLength': len(pos)}],
           'accessors': [{'bufferView': 0, 'componentType': 5126, 'count': 3, 'type': 'VEC3',
                          'min': [-.5, 0, 0], 'max': [.5, height, 0]}],
           'meshes': [{'primitives': [{'attributes': {'POSITION': 0}}]}]}
    head = json.dumps(doc).encode()
    head += b' ' * (-len(head) % 4)
    return (struct.pack('<4sIII4s', b'glTF', 2, 28 + len(head) + len(pos), len(head), b'JSON') + head +
            struct.pack('<I4s', len(pos), b'BIN\0') + pos)


def zipped(files):
    out = io.BytesIO()
    with zipfile.ZipFile(out, 'w') as archive:
        for name, data in files.items():
            archive.writestr(name, data)
    return out.getvalue()


def entry(data):
    return {'size': len(data), 'md5': hashlib.md5(data).hexdigest()}


checker = png(8, 8, lambda x, y: (230, 60, 40, 255) if (x + y) % 2 else (40, 60, 230, 255))
flat_normal = png(4, 4, lambda x, y: (128, 128, 255, 255))
grey = png(4, 4, lambda x, y: (200, 200, 200, 255))
sky_hdr = hdr(64, 32, lambda x, y: (4.0, 2.0, 1.0) if y < 16 else (.1, .2, .4))
routes, seen = {}, []


def serve_file(host, path, data, kind='application/octet-stream'):
    routes['/' + host + path] = (data, kind)


def serve_json(host, path, value):
    serve_file(host, path, json.dumps(value).encode(), 'application/json')


class Fake(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        seen.append((self.path, self.headers.get('Authorization')))
        route = routes.get(self.path)
        if route is None:
            self.send_response(404)
            self.end_headers()
            return
        data, kind = route
        if kind == 'redirect':
            self.send_response(302)
            self.send_header('Location', data)
            self.end_headers()
            return
        self.send_response(200)
        self.send_header('Content-Type', kind)
        self.send_header('Content-Length', str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def log_message(self, *args):
        pass


server = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Fake)
threading.Thread(target=server.serve_forever, daemon=True).start()
base = f'http://127.0.0.1:{server.server_port}'
PH, DL = 'api.polyhaven.com', 'dl.polyhaven.org'

# Poly Haven: a texture set, an HDRI and a model.
serve_json(PH, '/assets', {})
routes['/api.polyhaven.com/assets?type=textures'] = (json.dumps({
    'red_bricks': {'name': 'Red Bricks', 'tags': ['brick', 'wall'], 'categories': ['man made'],
                   'authors': {'Rob Tuytel': 'All'}}}).encode(), 'application/json')
routes['/api.polyhaven.com/assets?type=hdris'] = (json.dumps({
    'dusk_field': {'name': 'Dusk Field', 'tags': ['sunset'], 'categories': ['outdoor'],
                   'authors': {'Greg Zaal': 'All'}}}).encode(), 'application/json')
routes['/api.polyhaven.com/assets?type=models'] = (json.dumps({
    'wooden_crate': {'name': 'Wooden Crate', 'tags': ['box'], 'polycount': 12}}).encode(), 'application/json')
serve_json(PH, '/info/red_bricks', {'name': 'Red Bricks', 'type': 1, 'authors': {'Rob Tuytel': 'All'}})
serve_json(PH, '/files/red_bricks', {
    'Diffuse': {'1k': {'jpg': dict(entry(checker), url=f'https://{DL}/t/red_bricks_diff_1k.jpg')}},
    'nor_gl': {'1k': {'jpg': dict(entry(flat_normal), url=f'https://{DL}/t/red_bricks_nor_gl_1k.jpg')}},
    'arm': {'1k': {'jpg': dict(entry(grey), url=f'https://{DL}/t/red_bricks_arm_1k.jpg')}}})
serve_file(DL, '/t/red_bricks_diff_1k.jpg', checker)
serve_file(DL, '/t/red_bricks_nor_gl_1k.jpg', flat_normal)
serve_file(DL, '/t/red_bricks_arm_1k.jpg', grey)
serve_json(PH, '/info/dusk_field', {'name': 'Dusk Field', 'type': 0, 'authors': {'Greg Zaal': 'All'}})
serve_json(PH, '/files/dusk_field', {'hdri': {'1k': {'hdr': dict(entry(sky_hdr), url=f'https://{DL}/h/dusk_field_1k.hdr')}}})
serve_file(DL, '/h/dusk_field_1k.hdr', sky_hdr)

# ambientCG: search, metadata and a redirected zip download.
acg_zip = zipped({'Tiles001_1K-JPG_Color.jpg': checker, 'Tiles001_1K-JPG_NormalGL.jpg': flat_normal,
                  'Tiles001_1K-JPG_Roughness.jpg': grey, 'Tiles001_1K-JPG_NormalDX.jpg': flat_normal,
                  'Tiles001_1K-JPG.usdc': b'usd', 'Tiles001.png': checker})
routes['/ambientcg.com/api/v2/full_json?type=Material&limit=100&include=tagData&sort=Popular&q=tiles'] = (
    json.dumps({'foundAssets': [{'assetId': 'Tiles001', 'displayName': 'Tiles 001'}]}).encode(), 'application/json')
routes['/ambientcg.com/api/v2/full_json?type=Material&include=downloadData&id=Tiles001'] = (json.dumps({
    'foundAssets': [{'assetId': 'Tiles001', 'displayName': 'Tiles 001', 'downloadFolders': {'default': {
        'downloadFiletypeCategories': {'zip': {'downloads': [
            {'attribute': '1K-JPG', 'downloadLink': 'https://ambientcg.com/get?file=Tiles001_1K-JPG.zip',
             'size': len(acg_zip)}]}}}}}]}).encode(), 'application/json')
routes['/ambientcg.com/get?file=Tiles001_1K-JPG.zip'] = (
    base + '/acg-download.struffelproductions.com/file/Tiles001_1K-JPG.zip', 'redirect')
serve_file('acg-download.struffelproductions.com', '/file/Tiles001_1K-JPG.zip', acg_zip)

# Khronos sample assets.
KH = 'raw.githubusercontent.com'
KP = '/KhronosGroup/glTF-Sample-Assets/main/Models/'
serve_json(KH, KP + 'model-index.json', [{'name': 'Duck', 'label': 'Duck', 'tags': ['core'],
                                           'variants': {'glTF-Binary': 'Duck.glb'}}])
serve_file(KH, KP + 'Duck/glTF-Binary/Duck.glb', glb(2))
serve_json(KH, KP + 'Duck/metadata.json', {'legal': [{'spdx': 'CC-BY-4.0', 'artist': 'Sony'}]})

# Sketchfab: one open and one non-commercial model.
SF = 'api.sketchfab.com'
open_uid, closed_uid = 'a' * 32, 'b' * 32
for slug in ('cc0', 'by', 'by-sa'):
    routes[f'/{SF}/v3/search?type=models&downloadable=true&count=24&license={slug}&q=chair'] = (json.dumps({
        'results': [{'uid': open_uid, 'name': 'Chair', 'user': {'displayName': 'Maker'}, 'faceCount': 100,
                     'viewerUrl': 'https://sketchfab.com/3d-models/chair'}] if slug == 'by' else []}).encode(),
        'application/json')
serve_json(SF, f'/v3/models/{open_uid}', {'name': 'Chair', 'license': {'slug': 'by', 'label': 'CC Attribution'},
                                          'user': {'displayName': 'Maker'}, 'viewerUrl': 'https://sketchfab.com/c'})
serve_json(SF, f'/v3/models/{closed_uid}', {'name': 'Secret', 'license': {'slug': 'by-nc', 'label': 'CC BY-NC'}})
serve_json(SF, f'/v3/models/{open_uid}/download', {'glb': {
    'url': 'https://sketchfab-prod-media.s3.amazonaws.com/archives/chair.glb', 'size': 10}})
serve_file('sketchfab-prod-media.s3.amazonaws.com', '/archives/chair.glb', glb(1.5))

# Freesound: search filtered to open licenses, and MP3 previews on the CDN.
from urllib.parse import quote
FREESOUND_FILTER = quote('license:("Creative Commons 0" OR "Attribution")')
routes['/freesound.org/apiv2/search/text/?page_size=50&fields=id,name,username,license,duration,tags&filter=' +
       FREESOUND_FILTER + '&query=door&token=fs-key'] = (json.dumps({'results': [
           {'id': 123, 'name': 'Door slam', 'username': 'bob', 'duration': 1.2, 'tags': ['door'],
            'license': 'http://creativecommons.org/publicdomain/zero/1.0/'},
           {'id': 124, 'name': 'Door creak', 'username': 'eve', 'duration': 2.0, 'tags': [],
            'license': 'http://creativecommons.org/licenses/by-nc/3.0/'}]}).encode(), 'application/json')
for sound_id, license_url in ((123, 'http://creativecommons.org/publicdomain/zero/1.0/'),
                              (125, 'http://creativecommons.org/licenses/by-nc/4.0/')):
    routes[f'/freesound.org/apiv2/sounds/{sound_id}/?fields=id,name,username,license,previews&token=fs-key'] = (
        json.dumps({'id': sound_id, 'name': 'Door slam', 'username': 'bob', 'license': license_url,
                    'previews': {'preview-hq-mp3': f'https://cdn.freesound.org/previews/0/{sound_id}_hq.mp3'}}).encode(),
        'application/json')
serve_file('cdn.freesound.org', '/previews/0/123_hq.mp3', b'ID3 fake mp3 bytes')

with tempfile.TemporaryDirectory() as tmp:
    tmp = Path(tmp)
    env = dict(os.environ, RYLVO_ASSETS_SERVER=base, XDG_CACHE_HOME=str(tmp / 'cache'))
    env.pop('SKETCHFAB_TOKEN', None)

    def cli(*args, ok=True, extra=None):
        run = subprocess.run([exe, 'assets', *args], capture_output=True, text=True, cwd=tmp, timeout=60,
                             env=dict(env, **(extra or {})))
        reply = json.loads(run.stdout)
        assert reply['ok'] == ok and (run.returncode == 0) == ok, (args, reply, run.stderr)
        return reply.get('result') if ok else reply['error']

    # Search every source; results carry license and author.
    found = cli('search', 'brick', '--type', 'material', '--source', 'polyhaven')
    assert found['items'][0]['id'] == 'polyhaven:red_bricks' and found['items'][0]['license'] == 'CC0'
    assert cli('search', 'tiles', '--type', 'material', '--source', 'ambientcg')['items'][0]['id'] == 'ambientcg:Tiles001'
    assert cli('search', 'sunset', '--type', 'hdri')['items'][0]['authors'] == ['Greg Zaal']
    models = cli('search', '', '--limit', '10')
    assert {i['id'] for i in models['items']} == {'polyhaven:wooden_crate', 'khronos:Duck'}
    chairs = cli('search', 'chair', '--source', 'sketchfab')['items']
    assert [(c['id'], c['license']) for c in chairs] == [('sketchfab:' + open_uid, 'CC-BY-4.0')]
    assert 'sources' in cli('search', 'x', '--type', 'hdri', '--source', 'ambientcg', ok=False)
    assert 'type' in cli('search', 'x', '--type', 'video', ok=False)

    # Sounds come from Freesound with an API key; only CC0 and CC-BY sounds are offered and fetched.
    assert 'FREESOUND_TOKEN' in cli('search', 'door', '--type', 'sound', ok=False)
    key = {'FREESOUND_TOKEN': 'fs-key'}
    doors = cli('search', 'door', '--type', 'sound', extra=key)['items']
    assert [(d['id'], d['license'], d['authors']) for d in doors] == [('freesound:123', 'CC0', ['bob'])]
    slam = cli('fetch', 'freesound:123', 'assets', extra=key)
    assert slam['type'] == 'sound' and slam['file'] == 'assets/freesound-123/sound.mp3'
    assert slam['use']['entity']['sound']['file'] == slam['file']
    assert 'not allowed' in cli('fetch', 'freesound:125', 'assets', ok=False, extra=key)
    assert all('token' not in path for path, auth in seen if path.startswith('/cdn.freesound.org'))

    # Fetch: materials, skies and models, each with a manifest and credits.
    bricks = cli('fetch', 'polyhaven:red_bricks', 'assets')
    assert bricks['type'] == 'material' and bricks['file'] == 'assets/red_bricks-1k/material.json'
    assert json.loads((tmp / bricks['file']).read_text()) == {'albedo': 'albedo.jpg', 'normal': 'normal.jpg',
                                                              'arm': 'arm.jpg'}
    assert bricks['use']['entity']['material'] == bricks['file'] and not bricks['cached']
    assert cli('fetch', 'polyhaven:red_bricks', 'assets')['cached']
    tiles = cli('fetch', 'ambientcg:Tiles001', 'assets', '--resolution', '1k')
    assert json.loads((tmp / tiles['file']).read_text()) == {'albedo': 'albedo.jpg', 'normal': 'normal.jpg',
                                                             'roughness_map': 'roughness.jpg'}
    assert sorted(p.name for p in (tmp / tiles['folder']).iterdir()) == \
        ['albedo.jpg', 'material.json', 'normal.jpg', 'roughness.jpg', 'rylvo.json']
    sky = cli('fetch', 'polyhaven:dusk_field', 'assets')
    assert sky['type'] == 'hdri' and sky['use'] == {'sky': {'hdri': 'assets/dusk_field-1k/sky.hdr'}}
    duck = cli('fetch', 'khronos:Duck', 'assets')
    assert duck['license'] == 'CC-BY-4.0' and duck['authors'] == ['Sony'] and duck['file'].endswith('model.glb')
    assert 'SKETCHFAB_TOKEN' in cli('fetch', 'sketchfab:' + open_uid, 'assets', ok=False)
    token = {'SKETCHFAB_TOKEN': 'secret-token'}
    assert 'not allowed' in cli('fetch', 'sketchfab:' + closed_uid, 'assets', ok=False, extra=token)
    chair = cli('fetch', 'sketchfab:' + open_uid, 'assets', extra=token)
    assert chair['license'] == 'CC-BY-4.0' and chair['authors'] == ['Maker']
    # The token goes only to the Sketchfab API, never to the file host.
    assert all((auth is None) == ('/api.sketchfab.com/' not in path or '/download' not in path)
               for path, auth in seen if 'sketchfab' in path)
    # Corrupted packages are detected instead of silently reused.
    (tmp / 'assets/red_bricks-1k/albedo.jpg').write_bytes(b'broken')
    assert 'corrupt' in cli('fetch', 'polyhaven:red_bricks', 'assets', ok=False)
    (tmp / 'assets/red_bricks-1k/albedo.jpg').write_bytes(checker)

    # A hand-downloaded Kenney pack becomes one CC0 package.
    pack = tmp / 'kenney_nature-kit.zip'
    pack.write_bytes(zipped({'License.txt': b'Nature Kit by Kenney (www.kenney.nl)\nLicense: (Creative Commons Zero, CC0)',
                             'Models/GLB format/tree.glb': glb(3), 'Models/GLB format/rock.glb': glb(.5),
                             'Models/OBJ format/tree.obj': b'o tree', 'Audio/click.ogg': b'OggS fake'}))
    imported = cli('import', str(pack), 'assets')
    assert imported['license'] == 'CC0' and imported['authors'] == ['Kenney']
    assert [Path(m).name for m in imported['models']] == ['rock.glb', 'tree.glb']
    assert [Path(m).name for m in imported['sounds']] == ['click.ogg']
    unlicensed = tmp / 'mystery.zip'
    unlicensed.write_bytes(zipped({'thing.glb': glb()}))
    assert '--license' in cli('import', str(unlicensed), 'assets', ok=False)

    credits = (tmp / 'assets/CREDITS.md').read_text()
    for text in ('Red Bricks', 'Rob Tuytel', 'Tiles 001', 'ambientCG', 'Dusk Field', 'Duck', 'Sony', 'CC-BY-4.0',
                 'Chair', 'Maker', 'Kenney', 'CC0'):
        assert text in credits, text
    assert len(cli('credits', 'assets')['assets']) == 7 and 'Door slam' in credits

    # Engine: built-in primitives, materials and the HDRI sky.
    scene = {'camera': [0, 2, 6], 'landscape': False, 'sun': .3, 'daylight': .8,
             'entities': {
                 'floor': {'kind': 'model', 'asset': 'builtin:plane', 'position': [0, .2, 0], 'scale': 6,
                           'material': {'file': tiles['file'], 'tiling': [3, 3]}},
                 'crate': {'kind': 'model', 'asset': 'builtin:cube', 'position': [-1, .2, 0],
                           'material': bricks['file']},
                 'ball': {'kind': 'model', 'asset': 'builtin:sphere', 'position': [1, .2, 0],
                          'material': {'color': [.9, .6, .2], 'roughness': .3, 'metallic': 1}},
                 'post': {'kind': 'model', 'asset': 'builtin:cylinder', 'position': [0, .2, -2]},
                 'duck': {'kind': 'model', 'asset': duck['file'], 'position': [0, .2, 1]}}}
    (tmp / 'scene.json').write_text(json.dumps(scene))
    with subprocess.Popen([exe, 'serve', 'scene.json'], cwd=tmp, text=True, stdin=subprocess.PIPE,
                          stdout=subprocess.PIPE) as proc:
        def request(op, ok=True, **args):
            print(json.dumps(dict(op=op, **args)), file=proc.stdin, flush=True)
            reply = json.loads(proc.stdout.readline())
            assert reply['ok'] == ok, (op, args, reply)
            return reply.get('result') if ok else reply

        def bounds(id):
            hit = [e for e in request('query', center=[0, 0, 0], radius=50)['entities'] if e['id'] == id]
            return hit[0]['bounds']
        box = bounds('crate')
        near = lambda a, b: all(abs(x - y) < 1e-5 for x, y in zip(a, b))
        assert near(box['min'], [-1.5, .2, -.5]) and near(box['max'], [-.5, 1.2, .5]), box
        assert abs(bounds('floor')['max'][0] - 3) < 1e-5 and abs(bounds('ball')['max'][1] - 1.2) < 1e-3
        assert abs(bounds('post')['max'][1] - 1.2) < 1e-6
        assert set(request('assets')['models']) == {'builtin:plane', 'builtin:cube', 'builtin:sphere',
                                                    'builtin:cylinder', duck['file']}
        # Materials persist in snapshots and saves elsewhere keep their files reachable.
        assert request('inspect', id='crate')['material'] == bricks['file']
        (tmp / 'nested').mkdir()
        request('save', file='nested/copy.json')
        saved = json.loads((tmp / 'nested/copy.json').read_text())
        assert saved['entities']['floor']['material']['file'] == '../' + tiles['file']
        assert saved['entities']['crate']['material'] == '../' + bricks['file']
        assert saved['entities']['post']['asset'] == 'builtin:cylinder'
        # Validation.
        for entity, code in (({'kind': 'box', 'position': [0, 0, 0], 'material': bricks['file']}, 'invalid_field'),
                             ({'kind': 'model', 'asset': 'builtin:cone', 'position': [0, 0, 0]}, 'invalid_field'),
                             ({'kind': 'model', 'asset': 'builtin:cube', 'position': [0, 0, 0],
                               'material': {'shine': 1}}, 'invalid_field'),
                             ({'kind': 'model', 'asset': 'builtin:cube', 'position': [0, 0, 0],
                               'material': {'albedo': 'missing.png'}}, 'not_found'),
                             ({'kind': 'model', 'asset': 'builtin:cube', 'position': [0, 0, 0],
                               'material': {'tiling': [0, 1]}}, 'invalid_field')):
            assert request('place', False, id='bad', entity=entity)['code'] == code, entity
        # A body falls onto a built-in plane.
        request('place', id='drop', entity={'kind': 'box', 'position': [0, 3, 0], 'body': {}, 'scale': .4})
        request('step', frames=150)
        assert abs(request('inspect', id='drop')['position'][1] - .2) < .05
        plain = render_sky = None
        if gpu:
            plain = request('render', inline=True, width=160, height=90)['png']
        request('patch', data={'sky': {'hdri': sky['use']['sky']['hdri'], 'rotation': 30, 'exposure': 1}})
        assert request('inspect')['sky']['rotation'] == 30
        request('save', file='nested/sky.json')
        assert json.loads((tmp / 'nested/sky.json').read_text())['sky']['hdri'] == '../assets/dusk_field-1k/sky.hdr'
        if gpu:
            render_sky = request('render', inline=True, width=160, height=90)['png']
            assert render_sky != plain
            request('patch', data={'entities': {'crate': {'material': None}}})
            assert request('render', inline=True, width=160, height=90)['png'] != render_sky
        (tmp / 'square.png').write_bytes(checker)
        assert 'twice as wide' in request('patch', False, data={'sky': {'hdri': 'square.png'}})['error']
        assert request('patch', False, data={'sky': {'hdri': 'none.hdr'}})['code'] == 'not_found'
        proc.stdin.close()
        assert proc.wait(timeout=30) == 0

    # MCP: asset tools download under the scene folder and answer scene-relative paths.
    mcp = [sys.executable, str(Path(exe).with_name('rylvo-mcp.py')), str(tmp / 'scene.json'), '--exe', exe]
    with subprocess.Popen(mcp, text=True, stdin=subprocess.PIPE, stdout=subprocess.PIPE, env=env) as proc:
        def rpc(method, ident, **params):
            print(json.dumps({'jsonrpc': '2.0', 'id': ident, 'method': method, 'params': params}),
                  file=proc.stdin, flush=True)
            return json.loads(proc.stdout.readline())
        rpc('initialize', 1, protocolVersion='2025-06-18', capabilities={}, clientInfo={'name': 't', 'version': '1'})
        names = {t['name'] for t in rpc('tools/list', 2)['result']['tools']}
        assert {'asset_search', 'asset_fetch', 'asset_credits'} <= names
        reply = rpc('tools/call', 3, name='asset_fetch', arguments={'id': 'ambientcg:Tiles001', 'folder': 'mcp-assets'})
        result = reply['result']['structuredContent']
        assert result['file'] == 'mcp-assets/ambientcg-Tiles001-1k/material.json', result
        outside = rpc('tools/call', 4, name='asset_fetch', arguments={'id': 'ambientcg:Tiles001', 'folder': '../x'})
        assert outside['result']['isError']
        found = rpc('tools/call', 5, name='asset_search', arguments={'query': 'brick', 'type': 'material', 'source': 'polyhaven'})
        assert 'structuredContent' in found['result'], found
        assert found['result']['structuredContent']['items'][0]['id'] == 'polyhaven:red_bricks'
        proc.stdin.close()
        assert proc.wait(timeout=30) == 0
server.shutdown()
print('libraries: ok')
