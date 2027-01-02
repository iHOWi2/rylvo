"""Builds: the files a scene uses, game settings, packaging a game folder and ZIP, launching it.

    python3 tests/build.py build/rylvo [--gpu]
"""
import base64
import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import wave
import zipfile
from pathlib import Path

exe = str(Path(sys.argv[1]).resolve())
gpu = '--gpu' in sys.argv
PNG = base64.b64decode('iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8DwHwAFBQIAX8jx0gAAAABJRU5ErkJggg==')


def run(*args, ok=True, cwd=None):
    result = subprocess.run([exe, *args], capture_output=True, text=True, encoding='utf-8', cwd=cwd, timeout=120)
    reply = json.loads(result.stdout.strip().splitlines()[-1])
    assert reply['ok'] == ok, (args, reply, result.stderr[-500:])
    return reply.get('result') if ok else reply


with tempfile.TemporaryDirectory() as tmp:
    tmp = Path(tmp)
    game = tmp / 'mygame'
    (game / 'models').mkdir(parents=True)
    (game / 'ui').mkdir()
    (game / 'audio').mkdir()
    (game / 'assets/crate-1k').mkdir(parents=True)
    # A glTF with an external buffer and texture, a fetched package with credits, a material.
    tri = struct.pack('<9f', 0, 0, 0, 1, 0, 0, 0, 1, 0) + struct.pack('<6f', 0, 0, 1, 0, 0, 1)
    (game / 'models/tri.bin').write_bytes(tri)
    (game / 'models/skin.png').write_bytes(PNG)
    (game / 'models/tri.gltf').write_text(json.dumps({
        'asset': {'version': '2.0'}, 'scene': 0, 'scenes': [{'nodes': [0]}], 'nodes': [{'mesh': 0}],
        'buffers': [{'uri': 'tri.bin', 'byteLength': len(tri)}],
        'bufferViews': [{'buffer': 0, 'byteLength': 36}, {'buffer': 0, 'byteOffset': 36, 'byteLength': 24}],
        'accessors': [{'bufferView': 0, 'componentType': 5126, 'count': 3, 'type': 'VEC3', 'min': [0, 0, 0], 'max': [1, 1, 0]},
                      {'bufferView': 1, 'componentType': 5126, 'count': 3, 'type': 'VEC2'}],
        'images': [{'uri': 'skin.png'}], 'textures': [{'source': 0}],
        'materials': [{'pbrMetallicRoughness': {'baseColorTexture': {'index': 0}}}],
        'meshes': [{'primitives': [{'attributes': {'POSITION': 0, 'TEXCOORD_0': 1}, 'material': 0}]}]}))
    shutil.copy(game / 'models/tri.gltf', game / 'assets/crate-1k/model.gltf')
    shutil.copy(game / 'models/tri.bin', game / 'assets/crate-1k/tri.bin')
    shutil.copy(game / 'models/skin.png', game / 'assets/crate-1k/skin.png')
    (game / 'assets/crate-1k/rylvo.json').write_text('{}')
    (game / 'assets/CREDITS.md').write_text('# Asset credits\n')
    (game / 'ui/wood.png').write_bytes(PNG)
    (game / 'ui/wood.json').write_text(json.dumps({'albedo': 'wood.png'}))
    (game / 'ui/icon.png').write_bytes(PNG)
    (game / 'ui/logo.svg').write_text('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 4 4"><rect width="4" height="4"/></svg>')
    with wave.open(str(game / 'audio/ding.wav'), 'wb') as w:
        w.setnchannels(1), w.setsampwidth(2), w.setframerate(8000), w.writeframes(b'\0\0' * 800)
    scene = {'camera': [0, 3, 8], 'landscape': False,
             'game': {'title': 'My Game: Demo', 'id': 'com.example.mygame', 'version': '1.2.0',
                      'window': [1024, 600], 'icon': 'ui/icon.png'},
             'entities': {
                 'tri': {'kind': 'model', 'asset': 'models/tri.gltf', 'position': [0, 0, 0]},
                 'crate': {'kind': 'model', 'asset': 'assets/crate-1k/model.gltf', 'position': [2, 0, 0]},
                 'box': {'kind': 'model', 'asset': 'builtin:cube', 'position': [4, 0, 0], 'material': 'ui/wood.json'},
                 'ding': {'kind': 'sound', 'position': [0, 0, 0], 'sound': {'file': 'audio/ding.wav', 'start': 1000}}},
             'hud': {'elements': {'logo': {'type': 'image', 'file': 'ui/logo.svg'}}},
             'triggers': {'t': {'zone': {'center': [0, 0, 0], 'radius': 1}, 'actions': [
                 {'spawn': {'id': 's$n', 'entity': {'kind': 'model', 'asset': 'models/tri.gltf', 'position': [0, 5, 0]}}}]}}}
    (game / 'scene.json').write_text(json.dumps(scene))
    (game / 'notes.txt').write_text('not used by the scene')

    # The files a scene uses, with what uses them.
    proc = subprocess.run([exe, 'serve', 'scene.json'], input='{"op":"files"}\n', capture_output=True, text=True, cwd=game)
    listed = json.loads(proc.stdout)['result']
    names = {f['file'] for f in listed['files']}
    assert names == {'models/tri.gltf', 'models/tri.bin', 'models/skin.png', 'assets/crate-1k/model.gltf',
                     'assets/crate-1k/tri.bin', 'assets/crate-1k/skin.png', 'assets/crate-1k/rylvo.json',
                     'assets/CREDITS.md', 'ui/wood.json', 'ui/wood.png', 'ui/icon.png', 'ui/logo.svg',
                     'audio/ding.wav'}, names
    assert listed['missing'] == [] and listed['bytes'] == sum(f['bytes'] for f in listed['files'])

    # Packaging: a folder named after the game, the runtime inside, everything the scene needs.
    result = run('build', str(game / 'scene.json'), str(tmp / 'dist/MyGame'), '--zip')
    out = Path(result['folder'])
    suffix = '.exe' if os.name == 'nt' else ''
    assert Path(result['executable']).name == 'My-Game-Demo' + suffix and os.access(result['executable'], os.X_OK)
    shipped = {p.relative_to(out / 'game').as_posix() for p in (out / 'game').rglob('*') if p.is_file()}
    assert shipped == names | {'scene.json'} and 'notes.txt' not in shipped
    assert (out / 'licenses/THIRD-PARTY.md').exists() and (out / 'licenses/fonts').is_dir()
    assert (out / 'README.txt').read_text().startswith('My Game: Demo 1.2.0')
    assert run('inspect', str(out / 'game/scene.json'))['game']['title'] == 'My Game: Demo'
    with zipfile.ZipFile(result['zip']) as z:
        assert z.testzip() is None
        inside = {n for n in z.namelist()}
        assert 'My-Game-Demo/game/models/tri.bin' in inside and 'My-Game-Demo/My-Game-Demo' + suffix in inside
        assert z.read('My-Game-Demo/game/models/tri.bin') == tri
    assert not [p for p in (tmp / 'dist').iterdir() if 'rylvo' in p.name]
    # The same input gives the same archive.
    first = Path(result['zip']).read_bytes()
    run('build', str(game / 'scene.json'), str(tmp / 'dist/MyGame'), '--zip', '--force')
    assert Path(result['zip']).read_bytes() == first
    # An existing folder is not replaced without --force; another runtime (a Windows one) can be shipped.
    assert run('build', str(game / 'scene.json'), str(tmp / 'dist/MyGame'), ok=False)['code'] == 'conflict'
    (tmp / 'rylvo.exe').write_bytes(b'MZ fake windows runtime')
    windows = run('build', str(game / 'scene.json'), str(tmp / 'dist/Win'), '--runtime', str(tmp / 'rylvo.exe'),
                  '--name', 'Demo')
    assert windows['platform'] == 'windows' and Path(windows['executable']).name == 'Demo.exe'
    assert 'android' in run('build', str(game / 'scene.json'), str(tmp / 'dist/A'), '--target', 'android', ok=False)['error']

    # Missing files and files outside the scene folder are refused before anything is written.
    broken = dict(scene, entities=dict(scene['entities'], gone={'kind': 'sound', 'position': [0, 0, 0],
                                                               'sound': {'file': 'audio/ding.wav'}}))
    (game / 'broken.json').write_text(json.dumps(dict(broken, hud={'elements': {'x': {'type': 'image', 'file': 'ui/logo.svg'}}},
                                                      triggers={'t': {'zone': {'center': [0, 0, 0], 'radius': 1}, 'actions': [
                                                          {'spawn': {'id': 'q', 'entity': {'kind': 'model', 'asset': 'models/none.glb',
                                                                                             'position': [0, 0, 0]}}}]}})))
    missing = run('build', str(game / 'broken.json'), str(tmp / 'dist/Broken'), ok=False)
    assert missing['code'] == 'not_found' and 'models/none.glb' in missing['error'], missing
    (tmp / 'outside.png').write_bytes(PNG)
    (game / 'escape.json').write_text(json.dumps(dict(scene, game=dict(scene['game'], icon='../outside.png'))))
    escaped = run('build', str(game / 'escape.json'), str(tmp / 'dist/Escape'), ok=False, cwd=tmp)
    assert 'outside the scene folder' in escaped['error'], escaped
    assert not (tmp / 'dist/Broken').exists() and not (tmp / 'dist/Escape').exists()

    # A scene file called game.json (no game settings) names the executable game-play, not game,
    # which is the data folder beside it (found while writing tests/dev.py).
    (game / 'game.json').write_text(json.dumps({'camera': [0, 3, 12], 'entities': {}}))
    named = run('build', str(game / 'game.json'), str(tmp / 'dist/Named'))
    assert Path(named['executable']).name in ('game-play', 'game.exe'), named  # game.exe cannot clash
    assert (tmp / 'dist/Named/game/scene.json').is_file()
    for clash in ('licenses', 'README.txt'):
        other = run('build', str(game / 'game.json'), str(tmp / ('dist/' + clash)), '--name', clash)
        assert Path(other['executable']).name.startswith(Path(clash).stem), other

    # The icon op shows the launcher and window icon: generated from the title, or your own.
    def icon(scene, size=64):
        (game / 'icon-test.json').write_text(json.dumps(scene), encoding='utf-8')
        out = subprocess.run([exe, 'serve', str(game / 'icon-test.json')], capture_output=True, text=True,
                             encoding='utf-8', input=json.dumps({'op': 'icon', 'size': size}) + '\n')
        reply = json.loads(out.stdout)
        assert reply['ok'], reply
        data = base64.b64decode(reply['result']['png'])
        return reply['result'], data
    base_scene = {'camera': [0, 3, 12], 'entities': {}}
    made, png1 = icon(dict(base_scene, game={'title': 'Harbour'}))
    assert made['generated'] and made['size'] == 64 and png1[:8] == b'\x89PNG\r\n\x1a\n'
    _, png2 = icon(dict(base_scene, game={'title': 'Harbour', 'icon_text': 'HB', 'icon_color': [0.1, 0.2, 0.3]}))
    _, png3 = icon(dict(base_scene, game={'title': 'Harbour'}))
    assert png2 != png1 and png3 == png1  # Changed by icon_text/icon_color; the same title gives the same icon
    (game / 'logo.svg').write_text('<svg xmlns="http://www.w3.org/2000/svg" width="20" height="10">'
                                   '<rect width="20" height="10" fill="#00ff00"/></svg>', encoding='utf-8')
    own, _ = icon(dict(base_scene, game={'title': 'Harbour', 'icon': 'logo.svg'}), size=32)
    assert not own['generated'] and own['size'] == 32
    for field, value, words in [('icon_text', '', '1 to 3'), ('icon_text', 'ABCD', '1 to 3'),
                                ('icon_color', [2, 0, 0], 'from 0 to 1')]:
        (game / 'bad-icon.json').write_text(json.dumps(dict(base_scene, game={'title': 'X', field: value})),
                                            encoding='utf-8')
        out = json.loads(subprocess.run([exe, 'inspect', str(game / 'bad-icon.json')], capture_output=True,
                                        text=True, encoding='utf-8').stdout)
        assert not out['ok'] and out['error'].startswith('game.' + field) and words in out['error'], out
    (game / 'bad-icon.json').write_text(json.dumps(dict(base_scene, game={'title': 'X', 'icon': 'logo.svg',
                                                                          'icon_text': 'A'})), encoding='utf-8')
    out = json.loads(subprocess.run([exe, 'inspect', str(game / 'bad-icon.json')], capture_output=True, text=True,
                                    encoding='utf-8').stdout)
    assert not out['ok'] and 'generated icon' in out['error'], out

    # Game settings are validated.
    for bad, text in (({'id': 'MyGame'}, 'game.id'), ({'version': 'one'}, 'game.version'),
                      ({'window': [100, 100]}, 'game.window'), ({'orientation': 'sideways'}, 'game.orientation'),
                      ({'colour': 1}, 'game.colour')):
        (game / 'bad.json').write_text(json.dumps(dict(scene, game=bad)))
        assert text in run('inspect', str(game / 'bad.json'), ok=False)['error'], bad

    # The built game starts without arguments, from any folder.
    if gpu and sys.platform.startswith('linux') and shutil.which('timeout'):
        started = subprocess.run(['timeout', '3', result['executable']], capture_output=True, cwd='/')
        assert started.returncode == 124, started.stderr[-300:]  # Still running: the game window was up
print('build: ok')
