"""Prefabs: ready-made (builtin:) and the scene's own (inline or files), inheritance, overrides,
parts (OWNER.PART), minimal saving, edits that follow the prefab, spawns, files and builds.

    python3 tests/prefabs.py build/rylvo
"""
import json
import struct
import subprocess
import sys
import tempfile
import wave
from pathlib import Path

exe = str(Path(sys.argv[1]).resolve())
base = {'camera': [0, 3, 12], 'landscape': False}

with tempfile.TemporaryDirectory() as tmp:
    tmp = Path(tmp)

    def write(name, scene):
        (tmp / name).write_text(json.dumps(dict(base, **scene)), encoding='utf-8')

    class Session:
        def __init__(self, name):
            self.proc = subprocess.Popen([exe, 'serve', name], cwd=tmp, text=True, encoding='utf-8',
                                         stdin=subprocess.PIPE, stdout=subprocess.PIPE)

        def __call__(self, op, ok=True, **args):
            print(json.dumps(dict(op=op, **args)), file=self.proc.stdin, flush=True)
            reply = json.loads(self.proc.stdout.readline())
            assert reply['ok'] == ok, (op, args, reply)
            return reply.get('result') if ok else reply

        def eval(self, expr):
            return self('eval', expr=expr)['value']

        def ids(self):
            return sorted(e['id'] for e in self('query', center=[0, 0, 0], radius=100000)['entities'])

        def __enter__(self):
            return self

        def __exit__(self, *exc):
            self.proc.stdin.close()
            assert self.proc.wait(timeout=30) == 0

    def rejected(scene, path, words=''):
        write('bad.json', scene)
        out = subprocess.run([exe, 'inspect', 'bad.json'], cwd=tmp, capture_output=True, text=True, encoding='utf-8')
        reply = json.loads(out.stdout)
        assert not reply['ok'] and reply['error'].startswith(path + ':') and words in reply['error'], \
            (path, words, reply)

    torch = {'kind': 'box', 'scale': .2, 'color': [.4, .3, .2],
             'parts': {'flame': {'kind': 'effect', 'position': [0, 1, 0], 'effect': {'type': 'fire'}}}}
    scene = {'prefabs': {'bigcrate': {'prefab': 'builtin:crate', 'scale': 2, 'color': [.2, .4, .9]}, 'torch': torch},
             'vars': {'n': 0},
             'entities': {'c1': {'prefab': 'builtin:crate', 'position': [0, 5, 0]},
                          'c2': {'prefab': 'bigcrate', 'position': [4, 5, 0]},
                          't1': {'prefab': 'torch', 'position': [-3, 0, 0]},
                          't2': {'prefab': 'torch', 'position': [-6, 0, 0], 'scale': .5,
                                 'parts': {'flame': {'position': [0, 2, 0]}, 'glow': {'kind': 'rock', 'position': [0, 3, 0],
                                                                                      'scale': .1}}},
                          'fire': {'prefab': 'builtin:campfire', 'position': [0, .5, -4], 'parts': {'smoke': None}}},
             'hud': {'elements': {'h': {'type': 'text', 'text': 'Flame {t2.flame.position.y}'}}}}
    write('scene.json', scene)
    with Session('scene.json') as s:
        # Instances: the prefab's fields, the entity's own on top, parts as OWNER.PART.
        assert s.ids() == ['c1', 'c2', 'fire', 'fire.stones', 't1', 't1.flame', 't2', 't2.flame', 't2.glow'], s.ids()
        c2 = s('inspect', id='c2')
        assert c2 == {'prefab': 'bigcrate', 'position': [4, 5, 0]}, c2  # Saved: only what differs
        assert s.eval('c2.scale') == 2 and s.eval('has(c2, crate)') and s.eval('c1.scale') == 1
        assert s.eval('t2.flame.position.y') == 2 and s.eval('t1.flame.position.y') == 1
        assert s.eval('exists(fire.smoke)') is False and s.eval('exists(fire.stones)')
        part = s('inspect', id='t1.flame')
        assert part['part_of'] == 't1' and part['effect'] == {'type': 'fire'}, part
        t2 = s('inspect', id='t2')
        assert t2['scale'] == .5 and t2['parts']['flame'] == {'position': [0, 2, 0]}, t2
        assert t2['parts']['glow']['kind'] == 'rock', t2
        assert s('inspect', id='fire')['parts'] == {'smoke': None}
        assert s('hud', width=640, height=360)['elements'][0]['text'] == 'Flame 2'
        assert set(s('prefabs')['builtin']) >= {'crate', 'coin', 'campfire', 'lookout'}

        # Physics works on instances: the crate falls.
        s('step', frames=30)
        assert s.eval('c1.position.y') < 5

        # Editing a prefab changes every instance that does not override that field.
        s('patch', data={'prefabs': {'torch': {'scale': .3}}})
        assert abs(s.eval('t1.scale') - .3) < 1e-6 and s.eval('t2.scale') == .5

        # Changes to parts at run time are saved inside the owner and survive a rebuild of the scene.
        s('patch', data={'triggers': {'mark': {'every': 1 / 60, 'once': True, 'actions': [
            {'set': {'t1.flame.meta.lit': True}}, {'remove': 't2.glow'}]}}})
        s('step', frames=1)
        assert s('inspect', id='t1')['parts'] == {'flame': {'meta': {'lit': True}}}, s('inspect', id='t1')
        assert 'glow' not in s('inspect', id='t2')['parts'] and not s.eval('exists(t2.glow)')
        s('patch', data={'vars': {'n': 1}})  # Any edit rebuilds the world from the saved form
        assert s.eval('t1.flame.meta.lit') is True and not s.eval('exists(t2.glow)')

        # remove, rename and duplicate understand parts.
        s('remove', ids=['t1.flame'])
        assert s('inspect', id='t1')['parts'] == {'flame': None} and 't1.flame' not in s.ids()
        assert s('rename', ok=False, id='t2.flame', to='x')['code'] == 'conflict'
        s('patch', data={'triggers': {'seen': {'zone': {'center': [0, 0, 0], 'radius': 1}, 'who': {'ids': ['t2.flame']},
                                               'actions': [{'color': {'id': 't2.flame', 'color': [1, 0, 0]}}]}}})
        s('rename', id='t2', to='lamp')
        state = s('inspect')
        assert state['triggers']['seen']['who']['ids'] == ['lamp.flame'], state['triggers']['seen']
        assert state['triggers']['seen']['actions'][0]['color']['id'] == 'lamp.flame'
        assert 'lamp.flame' in s.ids() and s('hud', width=640, height=360)['elements'][0]['text'] == 'Flame 2'
        s('duplicate', id='lamp', **{'as': 'lamp2'}, offset=[0, 0, 5])
        assert 'lamp2.flame' in s.ids() and s.eval('lamp2.flame.position.y') == 2
        s('remove', ids=['c2'])  # Removing an unrelated entity is fine though triggers point at parts

        # A whole saved scene loads back to the same world.
        s('save', file='saved.json')
        before = s('query', center=[0, 0, 0], radius=100000)['entities']
    with Session('saved.json') as s:
        after = s('query', center=[0, 0, 0], radius=100000)['entities']
        assert before == after, (before, after)

    # Spawning an instance makes its parts too.
    write('spawn.json', {'prefabs': {'torch': torch}, 'entities': {},
                         'triggers': {'make': {'every': .5, 'actions': [
                             {'spawn': {'id': 'coin$n', 'entity': {'prefab': 'builtin:coin', 'position': [0, 1, 0]}}},
                             {'spawn': {'id': 'torch$n', 'entity': {'prefab': 'torch', 'position': [2, 0, 0]}}}]}}})
    with Session('spawn.json') as s:
        fired = s('step', frames=60)['triggers']
        assert all('errors' not in e for e in fired), fired
        assert {'coin1', 'coin2', 'torch1', 'torch1.flame', 'torch2.flame'} <= set(s.ids()), s.ids()
        assert s.eval('coin2.meta.value') == 1

    # Prefab files, shared by levels: their paths are relative to the file; files and builds ship them.
    (tmp / 'kit').mkdir()
    with wave.open(str(tmp / 'kit' / 'ding.wav'), 'wb') as w:
        w.setnchannels(1), w.setsampwidth(2), w.setframerate(22050)
        w.writeframes(b''.join(struct.pack('<h', int(8000 * ((i // 20) % 2 * 2 - 1))) for i in range(2205)))
    (tmp / 'kit' / 'bell.json').write_text(json.dumps({'kind': 'box', 'scale': .4, 'parts': {
        'ring': {'kind': 'sound', 'position': [0, .5, 0], 'sound': {'file': 'ding.wav'}}}}), encoding='utf-8')
    write('level.json', {'prefabs': {'bell': 'kit/bell.json'}, 'entities': {'b1': {'prefab': 'bell', 'position': [0, 1, 0]}}})
    with Session('level.json') as s:
        assert s('inspect', id='b1.ring')['sound']['file'] == 'kit/ding.wav'
        files = {f['file']: f['used_by'] for f in s('files')['files']}
        assert files['kit/bell.json'] == 'prefabs.bell' and 'kit/ding.wav' in files, files
        (tmp / 'out').mkdir()
        s('save', file='out/moved.json')
    moved = json.loads((tmp / 'out' / 'moved.json').read_text(encoding='utf-8'))
    assert moved['prefabs']['bell'] == '../kit/bell.json', moved['prefabs']
    with Session('out/moved.json') as s:
        assert s('inspect', id='b1.ring')['sound']['file'] == '../kit/ding.wav'  # From out/, via the file
    built = subprocess.run([exe, 'build', 'level.json', 'dist'], cwd=tmp, capture_output=True, text=True, encoding='utf-8')
    assert json.loads(built.stdout)['ok'], built.stdout
    assert (tmp / 'dist/game/kit/bell.json').is_file() and (tmp / 'dist/game/kit/ding.wav').is_file()

    # Mistakes, named by path.
    rejected({'entities': {'a': {'prefab': 'nope', 'position': [0, 0, 0]}}}, 'entities.a.prefab', 'unknown prefab nope')
    rejected({'entities': {'a': {'prefab': 'builtin:dragon', 'position': [0, 0, 0]}}}, 'entities.a.prefab',
             'builtin:crate')
    rejected({'prefabs': {'x': {'prefab': 'y'}, 'y': {'prefab': 'x'}},
              'entities': {'a': {'prefab': 'x', 'position': [0, 0, 0]}}}, 'prefabs.x.prefab', 'circle')
    rejected({'prefabs': {'builtin:mine': {'kind': 'box'}}, 'entities': {}}, 'prefabs.builtin:mine')
    rejected({'prefabs': {'t': torch}, 'entities': {'t1': {'prefab': 't', 'position': [0, 0, 0]},
                                                    't1.flame': {'kind': 'box', 'position': [0, 0, 0]}}},
             'entities.t1.flame', 'a part of t1 (entities.t1.parts.flame)')
    rejected({'entities': {'a': {'kind': 'box', 'position': [0, 0, 0], 'parts': {'bad name': {'kind': 'box'}}}}},
             'entities.a.parts.bad name', 'part names')
    rejected({'prefabs': {'f': 'missing.json'}, 'entities': {}}, 'prefabs.f', 'cannot read')
    many = {'kind': 'box', 'parts': {'p%d' % i: {'kind': 'box', 'position': [0, i, 0]} for i in range(30)}}
    rejected({'prefabs': {'m': many}, 'entities': {'e%d' % i: {'prefab': 'm', 'position': [i, 0, 0]} for i in range(20)}},
             'entities', 'parts included')

print('prefabs ok')
