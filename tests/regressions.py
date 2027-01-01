"""Regression tests for the 0.9.0 review (REVIEW-0.9.0-2752e7f): editor sequences that
must give the same answer as a fresh session, and failures that must leave nothing behind.

    python3 tests/regressions.py build/rylvo [--gpu]
"""
import base64
import json
import math
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

exe = str(Path(sys.argv[1]).resolve())
gpu = '--gpu' in sys.argv


class Session:
    def __init__(self, scene):
        self.proc = subprocess.Popen([exe, 'serve', str(scene)], text=True, cwd=str(Path(scene).parent),
                                     stdin=subprocess.PIPE, stdout=subprocess.PIPE)

    def raw(self, line):
        print(line, file=self.proc.stdin, flush=True)
        return json.loads(self.proc.stdout.readline())

    def __call__(self, op, ok=True, **args):
        reply = self.raw(json.dumps(dict(op=op, **args)))
        assert reply['ok'] == ok, (op, args, reply)
        return reply.get('result') if ok else reply

    def close(self):
        self.proc.stdin.close()
        assert self.proc.wait(timeout=30) == 0

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()


def scene(path, entities, **extra):
    data = {'camera': [0, 2, 8], 'landscape': False, 'entities': entities}
    data.update(extra)
    Path(path).write_text(json.dumps(data))
    return path


def write_gltf(path, chunks, accessors, **doc):
    blob, views = b'', []
    for c in chunks:
        views.append({'buffer': 0, 'byteOffset': len(blob), 'byteLength': len(c)})
        blob += c + b'\0' * (-len(c) % 4)
    doc.update({'asset': {'version': '2.0'}, 'scene': 0, 'accessors': accessors, 'bufferViews': views,
                'buffers': [{'byteLength': len(blob), 'uri': 'data:application/octet-stream;base64,' +
                             base64.b64encode(blob).decode()}]})
    Path(path).write_text(json.dumps(doc))


def box_gltf(path, height):
    """A static 2 x height x 2 box standing on y = 0."""
    pos = [(x, y, z) for y in (0, height) for z in (-1, 1) for x in (-1, 1)]
    idx = [0, 1, 3, 0, 3, 2, 4, 6, 7, 4, 7, 5, 0, 4, 5, 0, 5, 1, 2, 3, 7, 2, 7, 6, 0, 2, 6, 0, 6, 4, 1, 5, 7, 1, 7, 3]
    write_gltf(path, [struct.pack('<24f', *[c for p in pos for c in p]), struct.pack('<36H', *idx)],
               [dict(bufferView=0, componentType=5126, count=8, type='VEC3', min=[-1, 0, -1], max=[1, height, 1]),
                dict(bufferView=1, componentType=5123, count=36, type='SCALAR')],
               scenes=[{'nodes': [0]}], nodes=[{'mesh': 0}],
               meshes=[{'primitives': [{'attributes': {'POSITION': 0}, 'indices': 1}]}])


def rig_gltf(path, keys=2):
    """Column of two joints; clip Fly moves the root 12 m along x per second."""
    rings, pos, joints, weights, idx = [0, 1, 2], [], [], [], []
    for y in rings:
        for x, z in ((-.1, -.1), (.1, -.1), (.1, .1), (-.1, .1)):
            pos += [x, y, z]; joints += [0 if y < 2 else 1, 0, 0, 0]; weights += [1, 0, 0, 0]
    for r in range(2):
        for k in range(4):
            a, b = r * 4 + k, r * 4 + (k + 1) % 4
            idx += [a, b, b + 4, a, b + 4, a + 4]
    idx += [8, 9, 10, 8, 10, 11, 0, 2, 1, 0, 3, 2]
    times = [i / (keys - 1) for i in range(keys)]
    values = [c for t in times for c in (12 * t, 0, 0)]
    chunks = [struct.pack('<36f', *pos), struct.pack('<48H', *joints), struct.pack('<48f', *weights),
              struct.pack('<%dH' % len(idx), *idx),
              struct.pack('<32f', 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1, 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,-1,0,1),
              struct.pack('<%df' % keys, *times), struct.pack('<%df' % (3 * keys), *values)]
    accessors = [dict(bufferView=0, componentType=5126, count=12, type='VEC3', min=[-.1, 0, -.1], max=[.1, 2, .1]),
                 dict(bufferView=1, componentType=5123, count=12, type='VEC4'),
                 dict(bufferView=2, componentType=5126, count=12, type='VEC4'),
                 dict(bufferView=3, componentType=5123, count=len(idx), type='SCALAR'),
                 dict(bufferView=4, componentType=5126, count=2, type='MAT4'),
                 dict(bufferView=5, componentType=5126, count=keys, type='SCALAR', min=[0], max=[1]),
                 dict(bufferView=6, componentType=5126, count=keys, type='VEC3')]
    write_gltf(path, chunks, accessors, scenes=[{'nodes': [0, 2]}],
               nodes=[{'name': 'root', 'children': [1]}, {'name': 'tip', 'translation': [0, 1, 0]},
                      {'name': 'column', 'mesh': 0, 'skin': 0}],
               skins=[{'joints': [0, 1], 'inverseBindMatrices': 4}],
               meshes=[{'primitives': [{'attributes': {'POSITION': 0, 'JOINTS_0': 1, 'WEIGHTS_0': 2}, 'indices': 3}]}],
               animations=[{'name': 'Fly', 'samplers': [{'input': 5, 'output': 6, 'interpolation': 'LINEAR'}],
                            'channels': [{'sampler': 0, 'target': {'node': 0, 'path': 'translation'}}]}])


def plate_gltf(path, skinned):
    """A quad tilted 45 degrees, stretched 2x along y by its node (static) or joint (skinned)."""
    pos = [-1, 0, 0, 1, 0, 0, 1, 1, -1, -1, 1, -1]
    n = 1 / math.sqrt(1.09)
    normals = [.3 * n, .9 * n, .3 * n] * 4  # Oblique, so every transform error shows
    idx = [0, 1, 2, 0, 2, 3]
    chunks = [struct.pack('<12f', *pos), struct.pack('<12f', *normals), struct.pack('<6H', *idx)]
    accessors = [dict(bufferView=0, componentType=5126, count=4, type='VEC3', min=[-1, 0, -1], max=[1, 1, 0]),
                 dict(bufferView=1, componentType=5126, count=4, type='VEC3'),
                 dict(bufferView=2, componentType=5123, count=6, type='SCALAR')]
    attributes = {'POSITION': 0, 'NORMAL': 1}
    if not skinned:
        write_gltf(path, chunks, accessors, scenes=[{'nodes': [0]}], nodes=[{'mesh': 0, 'scale': [1, 2, 1]}],
                   meshes=[{'primitives': [{'attributes': attributes, 'indices': 2}]}])
        return
    chunks += [struct.pack('<16H', *[0] * 16), struct.pack('<16f', *[1, 0, 0, 0] * 4),
               struct.pack('<16f', 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1)]
    accessors += [dict(bufferView=3, componentType=5123, count=4, type='VEC4'),
                  dict(bufferView=4, componentType=5126, count=4, type='VEC4'),
                  dict(bufferView=5, componentType=5126, count=1, type='MAT4')]
    attributes.update({'JOINTS_0': 3, 'WEIGHTS_0': 4})
    write_gltf(path, chunks, accessors, scenes=[{'nodes': [0, 1]}],
               nodes=[{'name': 'bone', 'scale': [1, 2, 1]}, {'name': 'plate', 'mesh': 0, 'skin': 0}],
               skins=[{'joints': [0], 'inverseBindMatrices': 5}],
               meshes=[{'primitives': [{'attributes': attributes, 'indices': 2}]}])


def pixels(png):
    """RGBA rows of an 8-bit RGBA PNG."""
    pos, idat, width, height = 8, b'', 0, 0
    while pos < len(png):
        length, kind = struct.unpack('>I4s', png[pos:pos + 8])
        data = png[pos + 8:pos + 8 + length]
        if kind == b'IHDR':
            width, height, depth, color = struct.unpack('>IIBB', data[:10])
            assert depth == 8 and color == 6
        elif kind == b'IDAT':
            idat += data
        pos += 12 + length
    raw, stride, out, prev = zlib.decompress(idat), width * 4, [], bytearray(width * 4)
    for y in range(height):
        f, line = raw[y * (stride + 1)], bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for i in range(stride):
            a = line[i - 4] if i >= 4 else 0
            b, c = prev[i], prev[i - 4] if i >= 4 else 0
            if f == 1: line[i] = (line[i] + a) & 255
            elif f == 2: line[i] = (line[i] + b) & 255
            elif f == 3: line[i] = (line[i] + (a + b) // 2) & 255
            elif f == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        out.append(bytes(line))
        prev = line
    return b''.join(out)


def image(session, **args):
    return pixels(base64.b64decode(session('render', inline=True, width=160, height=90, **args)['png']))


def difference(a, b):
    return max(abs(x - y) for x, y in zip(a, b))


def close(a, b, tolerance=2e-3):
    return all(abs(x - y) < tolerance for x, y in zip(a, b))


with tempfile.TemporaryDirectory() as tmp:
    tmp = Path(tmp)
    rig_gltf(tmp / 'rig.gltf')

    # R03: the CPU spatial cache follows clip changes and reloaded geometry.
    rig = {'kind': 'model', 'asset': 'rig.gltf', 'position': [0, 0, 0]}
    fly = lambda speed: dict(rig, clips=[{'name': 'Fly', 'speed': speed}])
    with Session(scene(tmp / 'r03.json', {'rig': fly(0)}, tick=30)) as s:
        bounds = lambda: s('query', center=[0, 0, 0], radius=100)['entities'][0]['bounds']
        assert close([bounds()['min'][0], bounds()['max'][0]], [-0.1, 0.1])
        s('patch', data={'entities': {'rig': {'clips': [{'name': 'Fly', 'speed': 1}]}}})
        assert close([bounds()['min'][0], bounds()['max'][0]], [5.9, 6.1]), bounds()
        s('patch', data={'entities': {'rig': {'clips': None}}})
        assert close([bounds()['min'][0], bounds()['max'][0]], [-0.1, 0.1]), bounds()
    box_gltf(tmp / 'platform.gltf', 1)
    with Session(scene(tmp / 'r03b.json', {'floor': {'kind': 'model', 'asset': 'platform.gltf',
                                                     'position': [0, 0, 0]}})) as s:
        top = lambda: s('query', center=[0, 0, 0], radius=100)['entities'][0]['bounds']['max'][1]
        assert abs(top() - 1) < 1e-4
        box_gltf(tmp / 'platform.gltf', 5)
        s('reload')
        assert abs(s('assets')['models']['platform.gltf']['max'][1] - 5) < 1e-4
        assert abs(top() - 5) < 1e-4, top()
        s('undo')
        assert abs(top() - 1) < 1e-4, top()

    # R04: physics collides with the reloaded model, not the cached old shape.
    box_gltf(tmp / 'platform.gltf', 1)
    crate = {'kind': 'box', 'position': [0, 3, 0], 'body': {}, 'scale': 0.5}
    with Session(scene(tmp / 'r04.json', {'floor': {'kind': 'model', 'asset': 'platform.gltf', 'position': [0, 0, 0]},
                                          'crate': crate})) as s:
        s('step', frames=180)
        assert abs(s('inspect', id='crate')['position'][1] - 1) < 0.1
        box_gltf(tmp / 'platform.gltf', 5)
        s('reload')
        s('place', id='crate', entity=dict(crate, position=[0, 7, 0]))
        s('step', frames=180)
        y = s('inspect', id='crate')['position'][1]
        assert abs(y - 5) < 0.1, y

    # R09: "tag" is only the reply id; has_tag filters.
    with Session(scene(tmp / 'r09.json', {'red': {'kind': 'box', 'position': [0, 0, 0], 'tags': ['red']},
                                          'blue': {'kind': 'box', 'position': [1, 0, 0], 'tags': ['blue']}})) as s:
        reply = s.raw(json.dumps({'op': 'query', 'center': [0, 0, 0], 'radius': 10, 'tag': {'request': 17}}))
        assert reply['ok'] and reply['tag'] == {'request': 17} and len(reply['result']['entities']) == 2
        reply = s.raw(json.dumps({'op': 'query', 'center': [0, 0, 0], 'radius': 10, 'tag': 'request-17'}))
        assert len(reply['result']['entities']) == 2
        assert [e['id'] for e in s('query', center=[0, 0, 0], radius=10, has_tag='red')['entities']] == ['red']

    # R10: a spline that swings below its keys keeps the camera above water; the world stays valid.
    keys = [{'time': t, 'position': [0, y, 8], 'path': 'spline'} for t, y in ((0, 10), (1, .1), (2, .1), (3, 10))]
    with Session(scene(tmp / 'r10.json', {}, camera=[0, 10, 8], animation={'camera': keys})) as s:
        for _ in range(12):
            s('step', frames=10)
            assert s('inspect')['camera'][1] >= 0.1
        s('patch', data={})
        s('save', file=str(tmp / 'r10-saved.json'))

    # R11: rename and duplicate keep a procedural shape.
    with Session(scene(tmp / 'r11.json', {'rock': {'kind': 'rock', 'position': [0, 0, 0], 'scale': 3}})) as s:
        shape = lambda id: next(e['bounds'] for e in s('query', center=[0, 0, 0], radius=1)['entities'] if e['id'] == id)
        before = shape('rock')
        s('rename', id='rock', to='renamed')
        assert shape('renamed') == before, (shape('renamed'), before)
        s('duplicate', id='renamed', **{'as': 'copy'})
        assert shape('copy') == before
        assert 'variant' in s('inspect', id='renamed')
        s('undo'); s('undo')
        assert shape('rock') == before and 'variant' not in s('inspect', id='rock')

    # R15: animation data counts toward the model memory budget.
    rig_gltf(tmp / 'long.gltf', keys=10000)
    info = json.loads(subprocess.run([exe, 'assets', 'inspect', str(tmp / 'long.gltf')],
                                     capture_output=True, text=True).stdout)['result']
    assert info['bytes'] > 160000, info['bytes']

    # C02: replay compares versions and replies, not just ok.
    journal = tmp / 'journal.jsonl'
    with Session(scene(tmp / 'c02.json', {})) as s:
        pass
    subprocess.run([exe, 'serve', str(tmp / 'c02.json'), '--journal', str(journal)], input='{"op":"version"}\n',
                   capture_output=True, text=True, check=True)
    line = json.loads(journal.read_text().splitlines()[0])
    assert subprocess.run([exe, 'replay', str(tmp / 'c02.json'), str(journal)], capture_output=True).returncode == 0
    line['response']['result']['version'] = 'BROKEN-VERSION'
    journal.write_text(json.dumps(line) + '\n')
    assert subprocess.run([exe, 'replay', str(tmp / 'c02.json'), str(journal)], capture_output=True).returncode == 1

    # C01: codecs that cannot be lossless say so.
    with Session(scene(tmp / 'c01.json', {})) as s:
        for codec, file in (('av1', 'x.mkv'), ('prores', 'x.mov')):
            assert s('record', ok=False, file=file, codec=codec, quality='lossless', frames=1)['code'] == 'invalid_request'

    if gpu:
        # R02: the GPU pose follows a same-tick clip change (compared with a fresh session).
        view = {'camera': [3, 1, 10]}
        with Session(scene(tmp / 'r02.json', {'rig': fly(0)}, tick=30, **view)) as s:
            before = image(s)
            s('patch', data={'entities': {'rig': {'clips': [{'name': 'Fly', 'speed': 1}]}}})
            after = image(s)
        with Session(scene(tmp / 'r02b.json', {'rig': fly(1)}, tick=30, **view)) as s:
            fresh = image(s)
        assert after == fresh and after != before

        # R05: a patch of animation tracks alone redraws the entity where inspect puts it.
        cube = {'kind': 'box', 'position': [0, 0, 0]}
        track = {'box': [{'time': 0, 'position': [0, 0, 0]}, {'time': 1, 'position': [8, 0, 0]}]}
        with Session(scene(tmp / 'r05.json', {'box': cube}, tick=30, **view)) as s:
            before = image(s)
            s('patch', data={'animation': {'entities': track}})
            assert abs(s('inspect', id='box')['position'][0] - 4) < 1e-4
            after = image(s)
        with Session(scene(tmp / 'r05b.json', {'box': cube}, tick=30, animation={'entities': track}, **view)) as s:
            fresh = image(s)
        assert after == fresh and after != before

        # R13: consecutive late ticks still pose the model differently.
        with Session(scene(tmp / 'r13.json', {'rig': fly(0.01)}, tick=99999990, **view)) as s:
            first = image(s)
            s('step', frames=1)
            assert image(s) != first

        # R14: each skinned instance is its own draw call.
        with Session(scene(tmp / 'r14.json', {'a': rig, 'b': dict(rig, position=[1, 0, 0])}, **view)) as s:
            stats = s('render', inline=True, width=160, height=90)
            assert stats['visible_instances'] == 2 and stats['model_draws'] == 2, stats

        # R12: non-uniform scale shades a skinned model exactly like the static import.
        plate_gltf(tmp / 'plate.gltf', False)
        plate_gltf(tmp / 'plate-skinned.gltf', True)
        shots = []
        for asset in ('plate.gltf', 'plate-skinned.gltf'):
            with Session(scene(tmp / 'r12.json', {'plate': {'kind': 'model', 'asset': asset, 'position': [0, 1, 0]}},
                               camera=[0, 2, 5])) as s:
                shots.append(image(s))
        assert difference(*shots) <= 3, difference(*shots)

        # R06: bench steps bodies with physics on a private copy of the world.
        drop = {'kind': 'box', 'position': [0, 5, 0], 'body': {}}
        with Session(scene(tmp / 'r06.json', {'drop': drop})) as s:
            result = s('bench', frames=10, width=64, height=36)
            assert result['physics'] is True
            state = s('inspect')
            assert state['tick'] == 0 and state['entities']['drop']['position'] == [0, 5, 0]
        runaway = {'kind': 'box', 'position': [9999, 5, 0], 'velocity': [100, 0, 0], 'body': {}}
        with Session(scene(tmp / 'r06b.json', {'runaway': runaway}, physics={'gravity': 0})) as s:
            assert s('bench', ok=False, frames=1, width=64, height=36)['code'] == 'out_of_bounds'
            assert s('inspect', id='runaway')['position'][0] == 9999

        # R07: after recording, the reported ticks match the clock.
        with Session(scene(tmp / 'r07.json', {})) as s:
            result = s('record', file='clock-frames', codec='png', frames=5, fps=239, width=32, height=18)
            assert result['tick'] == s('inspect')['tick'] == result['ticks'], result

        # R08: a PNG take is published whole, replaces only the previous take, and a failed
        # take leaves nothing behind.
        with Session(scene(tmp / 'r08.json', {})) as s:
            s('record', file='take', codec='png', frames=5, width=32, height=18)
            (tmp / 'take' / 'notes.txt').write_text('mine')
            s('record', file='take', codec='png', frames=2, width=32, height=18)
            assert sorted(p.name for p in (tmp / 'take').iterdir()) == \
                ['frame_000001.png', 'frame_000002.png', 'notes.txt']
        leaving = {'kind': 'box', 'position': [9990, 0, 0], 'velocity': [100, 0, 0]}
        with Session(scene(tmp / 'r08b.json', {'leaving': leaving})) as s:
            before = sorted(p.name for p in tmp.iterdir())
            assert s('record', ok=False, file='failed', codec='png', frames=30, width=32, height=18)['code'] == \
                'out_of_bounds'
            assert sorted(p.name for p in tmp.iterdir()) == before

        # R01: a failed video recording never touches an existing file.
        leaving = {'kind': 'box', 'position': [9990, 0, 0], 'velocity': [100, 0, 0]}
        with Session(scene(tmp / 'r01.json', {'leaving': leaving})) as s:
            if shutil.which('ffmpeg'):
                keep = tmp / 'preserve.mp4'
                keep.write_bytes(b'PREEXISTING-USER-FILE')
                before = sorted(p.name for p in tmp.iterdir())
                assert s('record', ok=False, file='preserve.mp4', frames=30, width=32, height=18)['code'] == \
                    'out_of_bounds'
                assert keep.read_bytes() == b'PREEXISTING-USER-FILE'
                assert sorted(p.name for p in tmp.iterdir()) == before
            else:
                print('ffmpeg not found: R01 skipped')
print('regressions: ok')

