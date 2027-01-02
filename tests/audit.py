"""Regressions for the 0.17 audit (AUDIT-0.17.0-671ff35): editor transactions, trigger
rendering, the recorded sound timeline, stepping with controls, references, saved paths,
world limits and PNG publishing. Each section fails on 0.17.0.

    python3 tests/audit.py build/rylvo [--gpu]
"""
import base64
import json
import os
import struct
import subprocess
import sys
import tempfile
import wave
from pathlib import Path

exe = str(Path(sys.argv[1]).resolve())
gpu = '--gpu' in sys.argv
only = os.environ.get('AUDIT_ONLY', '')  # Run one section, e.g. AUDIT_ONLY=A03


def section(name):
    return not only or only == name


with tempfile.TemporaryDirectory() as tmp:
    tmp = Path(tmp)

    class Session:
        def __init__(self, scene, file='scene.json'):
            (tmp / file).parent.mkdir(parents=True, exist_ok=True)
            (tmp / file).write_text(json.dumps(scene), encoding='utf-8')
            self.proc = subprocess.Popen([exe, 'serve', file], cwd=tmp, text=True, encoding='utf-8',
                                         stdin=subprocess.PIPE, stdout=subprocess.PIPE)

        def __call__(self, op, ok=True, **args):
            print(json.dumps(dict(op=op, **args)), file=self.proc.stdin, flush=True)
            reply = json.loads(self.proc.stdout.readline())
            assert reply['ok'] == ok, (op, args, reply)
            return reply.get('result') if ok else reply

        def __enter__(self):
            return self

        def __exit__(self, *exc):
            self.proc.stdin.close()
            code = self.proc.wait(timeout=60)
            assert exc[0] or code == 0, code

    base = {'camera': [0, 3, 10], 'landscape': False}

    # A01: listen's save writes a file, so it cannot run inside a batch (or a dry run).
    if section('A01'):
        keep = tmp / 'private-test.wav'
        keep.write_bytes(b'PREVIOUS')
        with Session(dict(base, entities={})) as s:
            for dry in (True, False):
                reply = s('batch', False, dry_run=dry, requests=[{'op': 'listen', 'seconds': .1, 'save': 'private-test.wav'}])
                assert 'batch' in reply['error'], reply
            assert keep.read_bytes() == b'PREVIOUS'
            s('listen', seconds=.1, save='private-test.wav')
            assert keep.read_bytes()[:4] == b'RIFF'
            assert not [p for p in tmp.iterdir() if 'rylvo' in p.name]

    # A02: what triggers change is drawn (spawned models, colours, removals).
    if section('A02') and gpu:
        scene = dict(base, entities={
            'ball': {'kind': 'box', 'position': [0, 4, 0], 'scale': .3, 'body': {}},
            'lamp': {'kind': 'box', 'position': [2, 0, 0], 'color': [.1, .1, .1]},
            'wall': {'kind': 'box', 'position': [-2, 0, 0]}},
            triggers={'t': {'zone': {'center': [0, 2, 0], 'radius': 1}, 'actions': [
                {'spawn': {'id': 'cube', 'entity': {'kind': 'model', 'asset': 'builtin:cube', 'position': [0, 0, -2]}}},
                {'color': {'id': 'lamp', 'color': [1, .2, .2]}}, {'remove': 'wall'}]}})
        with Session(scene) as s:
            s('render', inline=True, width=160, height=90)
            assert s('step', frames=40)['triggers']
            after = s('render', inline=True, width=160, height=90)
            s('save', file='a02.json')
        with Session(json.loads((tmp / 'a02.json').read_text()), file='a02b.json') as s:
            fresh = s('render', inline=True, width=160, height=90)
        assert after['unique_models'] == fresh['unique_models'] == 1, (after, fresh)
        assert after['png'] == fresh['png']

    # A03: short sounds started by triggers are in the recorded track at any frame rate.
    if section('A03') and gpu:
        blip = {'kind': 'sound', 'position': [0, 3, 10], 'sound': {'spatial': False, 'start': 1000,
                'synth': {'layers': [{'wave': 'sine', 'frequency': 880, 'duration': .01, 'attack': .001, 'release': .001}]}}}
        scene = dict(base, entities={'blip': blip, 'pad': {'kind': 'box', 'position': [0, 0, 0]}},
                     triggers={'go': {'zone': {'center': [0, 0, 0], 'radius': 1}, 'once': True,
                                      'actions': [{'sound': {'id': 'blip'}}]}})
        for fps in (10, 24, 30, 60):
            with Session(scene) as s:
                s('record', file=f'a03-{fps}', codec='png', frames=max(2, fps // 5), fps=fps, width=32, height=18)
            with wave.open(str(tmp / f'a03-{fps}' / 'audio.wav')) as w:
                data = w.readframes(w.getnframes())
            samples = struct.unpack('<%dh' % (len(data) // 2), data)
            first = next(i for i, v in enumerate(samples) if abs(v) > 100) // 2
            assert max(abs(v) for v in samples) > 5000, fps
            assert abs(first / 48000 - 1 / 60) < .003, (fps, first)  # Starts at tick 1 at every fps

    # A04: step moves a fly camera with held input, exactly like input does.
    if section('A04'):
        fly = dict(base, entities={}, controls={'scheme': 'fly', 'pitch': 0, 'smoothing': 0})
        with Session(fly) as s:
            s('input', actions={'move_y': 1}, frames=1, hold=True)
            s('step', frames=60)
            stepped = s('inspect')['camera']
        with Session(fly) as s:
            via = s('input', actions={'move_y': 1}, frames=61)['camera']
        assert abs(stepped[2] - via[2]) < 1e-4, (stepped, via)

    # A05: rename follows controls.player, trigger action targets and HUD templates.
    if section('A05'):
        scene = dict(base, entities={
            'floor': {'kind': 'model', 'asset': 'builtin:plane', 'position': [0, .2, 0], 'scale': 50},
            'hero': {'kind': 'box', 'position': [0, .2, 0], 'scale': .5, 'character': {}, 'meta': {'coins': 2}},
            'lamp': {'kind': 'box', 'position': [0, .2, -3]}},
            controls={'scheme': 'third_person', 'player': 'hero'},
            hud={'elements': {'c': {'type': 'text', 'text': 'Coins {hero.meta.coins}'}}},
            triggers={'t': {'zone': {'center': [0, .5, -3], 'radius': 1.5}, 'who': {'ids': ['hero']},
                            'actions': [{'color': {'id': 'lamp', 'color': [1, 0, 0]}},
                                        {'tag': {'id': '$entity', 'add': 'lit'}},
                                        {'spawn': {'id': 'spark$n', 'entity': {'kind': 'box', 'position': [0, 1, 0],
                                                                               'scale': .1, 'parent': 'lamp'}}}]}})
        with Session(scene) as s:
            s('rename', id='hero', to='player')
            s('rename', id='lamp', to='light')
            state = s('inspect')
            assert state['controls']['player'] == 'player'
            assert state['triggers']['t']['actions'][0]['color']['id'] == 'light'
            assert state['triggers']['t']['actions'][1]['tag']['id'] == '$entity'
            assert state['triggers']['t']['actions'][2]['spawn']['entity']['parent'] == 'light'
            assert state['triggers']['t']['who']['ids'] == ['player']
            assert s('hud', width=640, height=360)['elements'][0]['text'] == 'Coins 2'
            fired = s('input', actions={'move_y': 1}, frames=60)['triggers']
            assert fired and 'errors' not in fired[0], fired
            assert s('inspect', id='light')['color'] == [1, 0, 0]
            assert 'controls.player' in s('remove', False, ids=['player'])['error']

    # A06: saving elsewhere rebases HUD images and fonts (and spawned entities' files).
    if section('A06'):
        (tmp / 'logo.png').write_bytes(base64.b64decode(
            'iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8DwHwAFBQIAX8jx0gAAAABJRU5ErkJggg=='))
        scene = dict(base, entities={'a': {'kind': 'box', 'position': [0, 0, 0]}},
                     hud={'elements': {'logo': {'type': 'image', 'file': 'logo.png'}}},
                     triggers={'t': {'zone': {'center': [0, 0, 0], 'radius': 1}, 'actions': [
                         {'spawn': {'id': 'x$n', 'entity': {'kind': 'sound', 'position': [0, 0, 0],
                                                          'sound': {'file': 'beep.wav'}}}},
                         {'patch': {'sky': {'hdri': 'sky.hdr'}, 'grade': {'lut': 'look.cube'}}}]}})
        with Session(scene) as s:
            (tmp / 'export').mkdir(exist_ok=True)
            s('save', file='export/scene.json')
        saved = json.loads((tmp / 'export/scene.json').read_text())
        assert saved['hud']['elements']['logo']['file'] == '../logo.png'
        fonts = [p for p in (Path(exe).parent / 'headers/fonts/Rubik.ttf',
                             Path(exe).parent.parent / 'headers/fonts/Rubik.ttf') if p.exists()]
        if fonts:  # Custom fonts are files too
            (tmp / 'ui').mkdir(exist_ok=True)
            (tmp / 'ui/my.ttf').write_bytes(fonts[0].read_bytes())
            with Session(dict(scene, hud={'style': {'font': 'ui/my.ttf'},
                                          'elements': {'t': {'type': 'text', 'text': 'x', 'font': 'ui/my.ttf'}}})) as s:
                s('save', file='export/fonts.json')
            exported = json.loads((tmp / 'export/fonts.json').read_text())['hud']
            assert exported['style']['font'] == exported['elements']['t']['font'] == '../ui/my.ttf'
            with Session(json.loads((tmp / 'export/fonts.json').read_text()), file='export/fonts.json') as s:
                s('patch', data={})
        assert saved['triggers']['t']['actions'][0]['spawn']['entity']['sound']['file'] == '../beep.wav'
        assert saved['triggers']['t']['actions'][1]['patch'] == {'sky': {'hdri': '../sky.hdr'}, 'grade': {'lut': '../look.cube'}}
        with Session(saved, file='export/scene.json') as s:
            s('patch', data={})

    # A07: a camera following an attached entity stays inside the world; saves reload.
    if section('A07'):
        scene = dict(base, entities={'root': {'kind': 'box', 'position': [9999, 0, 0]},
                                     'child': {'kind': 'box', 'position': [2, 0, 0], 'parent': 'root'}},
                     follow={'id': 'child', 'offset': [0, 3, 8]})
        with Session(scene) as s:
            assert s('inspect')['camera'][0] <= 10000
            s('save', file='a07.json')
        with Session(json.loads((tmp / 'a07.json').read_text()), file='a07.json') as s:
            s('patch', data={})

    # A08: unrelated edits and save/reload keep the controls' momentum.
    if section('A08'):
        fly = dict(base, entities={}, controls={'scheme': 'fly', 'pitch': 0, 'smoothing': .9})
        def run(edit):
            with Session(fly) as s:
                start = s('input', actions={'move_y': 1}, frames=20)['camera'][2]
                if edit:
                    s('patch', data=edit)
                return start, s('input', actions={}, frames=10)['camera'][2]
        (_, plain), (_, patched) = run(None), run({'sun': .3})
        assert abs(plain - patched) < 1e-5, (plain, patched)
        # Editing the controls themselves: the same scheme keeps gliding, another one stops.
        start, tuned = run({'controls': {'speed': 12}})
        assert tuned < start - .1, (start, tuned)
        start, switched = run({'controls': {'scheme': 'none'}})
        assert abs(switched - start) < 1e-6, (start, switched)
        with Session(fly) as s:
            s('input', actions={'move_y': 1}, frames=20)
            s('save', file='a08.json')
        with Session(json.loads((tmp / 'a08.json').read_text()), file='a08.json') as s:
            reloaded = s('input', actions={}, frames=10)['camera'][2]
        assert abs(plain - reloaded) < 1e-3, (plain, reloaded)

    # A09: a PNG take that cannot be published leaves the previous take untouched.
    if section('A09') and gpu:
        with Session(dict(base, entities={})) as s:
            s('record', file='take', codec='png', frames=1, width=32, height=18)
            before = (tmp / 'take/frame_000001.png').read_bytes()
            (tmp / 'take/frame_000002.png').mkdir()
            (tmp / 'take/frame_000002.png/keep.txt').write_text('x')
            reply = s('record', False, file='take', codec='png', frames=2, width=32, height=18)
            assert (tmp / 'take/frame_000001.png').read_bytes() == before, reply
            assert (tmp / 'take/frame_000002.png/keep.txt').exists()
            assert not [p for p in tmp.iterdir() if p.name.startswith('.take')]

    # A10: a spline clipped to the world behaves the same with and without physics.
    if section('A10'):
        keys = [{'time': t, 'position': [x, 0, 0], 'path': 'spline'} for t, x in ((0, 9000), (1, 9999), (2, 9999), (3, 9000))]
        for extra in ({}, {'crate': {'kind': 'box', 'position': [0, 5, 0], 'body': {}}}):
            with Session(dict(base, entities=dict({'mover': {'kind': 'box', 'position': [9000, 0, 0]}}, **extra),
                              animation={'entities': {'mover': keys}})) as s:
                s('step', frames=90)
                assert s('inspect', id='mover')['position'][0] <= 10000
    # V01: renaming to a name that starts with the old one (a -> a.b) updates HUD templates once.
    if section('V01'):
        scene = dict(base, entities={'a': {'kind': 'box', 'position': [0, 0, 0], 'meta': {'hp': 5}}},
                     hud={'elements': {'t': {'type': 'text', 'text': '{a.meta.hp} / {a.meta.hp}'}}})
        with Session(scene) as s:
            s('rename', id='a', to='a.b')
            assert s('inspect')['hud']['elements']['t']['text'] == '{a.b.meta.hp} / {a.b.meta.hp}'
            s('rename', id='a.b', to='a')
            assert s('inspect')['hud']['elements']['t']['text'] == '{a.meta.hp} / {a.meta.hp}'
        # Trigger placeholders: an id containing a placeholder is inserted once, not expanded again.
        tricky = dict(base, entities={'x$entity$n': {'kind': 'box', 'position': [0, 5, 0], 'body': {}, 'scale': .3}},
                      triggers={'t$trigger': {'zone': {'center': [0, 2, 0], 'radius': 1}, 'once': True,
                                              'actions': [{'meta': {'id': '$entity', 'set': {'by': '$trigger/$n'}}}]}})
        with Session(tricky) as s:
            fired = s('step', frames=60)['triggers']
            assert fired and 'errors' not in fired[0], fired
            assert s('inspect', id='x$entity$n')['meta'] == {'by': 't$trigger/1'}

    # V02: an attached entity clipped at the world's edge steps the same with and without physics.
    if section('V02'):
        for extra in ({}, {'crate': {'kind': 'box', 'position': [0, 5, 0], 'body': {}}}):
            with Session(dict(base, entities=dict({'root': {'kind': 'box', 'position': [9999, 0, 0]},
                                                   'child': {'kind': 'box', 'position': [2, 0, 0], 'parent': 'root'}},
                                                  **extra))) as s:
                s('step', frames=1)
                child = next(e for e in s('query', center=[9999, 0, 0], radius=10)['entities'] if e['id'] == 'child')
                assert child['position'][0] == 10000, child

print('audit: ok')
