"""Behaviours: parented entities, trigger zones with actions, wind on bodies.

    python3 tests/behaviors.py build/rylvo [--gpu]
"""
import json
import math
import subprocess
import sys
import tempfile
from pathlib import Path

exe = str(Path(sys.argv[1]).resolve())
gpu = '--gpu' in sys.argv

with tempfile.TemporaryDirectory() as tmp:
    tmp = Path(tmp)

    class Session:
        def __init__(self, scene):
            (tmp / 'scene.json').write_text(json.dumps(dict({'camera': [0, 3, 12], 'landscape': False}, **scene)))
            self.proc = subprocess.Popen([exe, 'serve', 'scene.json'], cwd=tmp, text=True,
                                         stdin=subprocess.PIPE, stdout=subprocess.PIPE)

        def __call__(self, op, ok=True, **args):
            print(json.dumps(dict(op=op, **args)), file=self.proc.stdin, flush=True)
            reply = json.loads(self.proc.stdout.readline())
            assert reply['ok'] == ok, (op, args, reply)
            return reply.get('result') if ok else reply

        def pos(self, id):  # World position (inspect shows attached entities' local offsets)
            return next(e['position'] for e in self('query', center=[0, 0, 0], radius=100000)['entities']
                        if e['id'] == id)

        def __enter__(self):
            return self

        def __exit__(self, *exc):
            self.proc.stdin.close()
            assert self.proc.wait(timeout=30) == 0

    def close(a, b, tol=1e-3):
        return all(abs(x - y) < tol for x, y in zip(a, b))

    # Parenting: a flag rides an animated boat; its position stays relative in the scene.
    h = math.sqrt(.5)
    boat = {'kind': 'boat', 'position': [0, 0, 0]}
    flag = {'kind': 'box', 'position': [0, 2, 0], 'scale': .3, 'parent': 'boat'}
    track = {'boat': [{'time': 0, 'position': [0, 0, 0]},
                      {'time': 1, 'position': [10, 0, 0], 'rotation': [0, h, 0, h]}]}
    with Session({'entities': {'boat': boat, 'flag': flag, 'bow': dict(flag, position=[0, 0, -2]),
                               'smoke': {'kind': 'effect', 'position': [0, 1, 0], 'parent': 'boat',
                                         'effect': {'type': 'smoke'}}},
                  'animation': {'entities': track}}) as s:
        s('step', frames=30)
        assert close(s.pos('flag'), [5, 2, 0]) and close(s.pos('smoke'), [5, 1, 0])
        s('step', frames=30)
        # The boat turned 90 degrees about +Y: its -Z bow offset now points along -X.
        bow = s.pos('bow')
        assert close(bow, [8, 0, 0]), bow
        assert s('inspect', id='flag')['position'] == [0, 2, 0]  # Snapshot keeps the local offset
        assert s('inspect', id='flag')['parent'] == 'boat'
        s('rename', id='boat', to='ship')
        assert s('inspect', id='flag')['parent'] == 'ship'
        assert s('remove', False, ids=['ship'])['code'] == 'conflict'
        for entity, text in (({'kind': 'box', 'position': [0, 0, 0], 'parent': 'nobody'}, 'unknown entity'),
                             ({'kind': 'box', 'position': [0, 0, 0], 'parent': 'ship', 'body': {}}, 'bodies'),
                             ({'kind': 'box', 'position': [0, 0, 0], 'parent': 'ship',
                               'velocity': [1, 0, 0]}, 'velocity')):
            assert text in s('place', False, id='bad', entity=entity)['error'], entity
        cycle = s('patch', False, data={'entities': {'flag': {'parent': 'bow'}, 'bow': {'parent': 'flag'}}})
        assert 'ancestor' in cycle['error'], cycle
        s('place', id='mast', entity={'kind': 'box', 'position': [5, 0, 5]})
        s('place', id='sail', entity={'kind': 'box', 'position': [0, 1, 0], 'parent': 'mast'})
        assert 'entities.sail.parent' in s('remove', False, ids=['mast'])['error']
        s('remove', ids=['mast', 'sail'])

    # Attached to a body: the marker rides the falling crate.
    with Session({'entities': {'crate': {'kind': 'box', 'position': [0, 6, 0], 'body': {}},
                               'marker': {'kind': 'box', 'position': [0, 1.5, 0], 'scale': .2,
                                          'parent': 'crate'}}}) as s:
        s('step', frames=40)
        crate, marker = s.pos('crate'), s.pos('marker')
        assert crate[1] < 5 and abs(math.dist(crate, marker) - 1.5) < 1e-3, (crate, marker)

    # Triggers: a ball falls through a gate zone and into a goal.
    scene = {'entities': {'ball': {'kind': 'box', 'position': [0, 8, 0], 'scale': .3, 'body': {},
                                   'tags': ['ball']},
                          'lamp': {'kind': 'box', 'position': [4, 0, 0], 'color': [.2, .2, .2]},
                          'wall': {'kind': 'box', 'position': [-4, 0, 0]},
                          'spark': {'kind': 'effect', 'position': [0, 1, 0],
                                    'effect': {'type': 'sparks', 'burst': 20, 'start': 1000}}},
             'triggers': {
                 'gate': {'zone': {'center': [0, 5, 0], 'size': [2, 1, 2]}, 'who': {'tags': ['ball']},
                          'actions': [{'color': {'id': 'lamp', 'color': [1, .8, .1]}},
                                      {'tag': {'id': '$entity', 'add': 'passed'}},
                                      {'meta': {'id': '$entity', 'set': {'gates': '$n'}}},
                                      {'effect': {'id': 'spark'}},
                                      {'spawn': {'id': 'coin_$n', 'entity': {'kind': 'rock', 'position': [2, 0, 0]}}},
                                      {'patch': {'weather': {'rain': .5}}},
                                      {'impulse': {'id': 'nobody', 'velocity': [0, 1, 0]}}]},
                 'leave': {'zone': {'center': [0, 5, 0], 'size': [2, 1, 2]}, 'on': 'exit', 'once': True,
                           'actions': [{'remove': 'wall'}]},
                 'floor': {'zone': {'center': [0, 0, 0], 'radius': 1.5}, 'on': 'inside', 'cooldown': .5,
                           'actions': []}}}
    with Session(scene) as s:
        result = s('step', frames=120)
        events = result['triggers']
        gate = [e for e in events if e['trigger'] == 'gate']
        assert len(gate) == 1 and gate[0]['entity'] == 'ball' and gate[0]['event'] == 'enter'
        assert 'impulse: unknown entity nobody' in gate[0]['errors'][0], gate
        state = s('inspect')
        assert state['entities']['lamp']['color'] == [1, .8, .1] or close(state['entities']['lamp']['color'], [1, .8, .1])
        assert 'passed' in state['entities']['ball']['tags'] and state['entities']['ball']['meta'] == {'gates': '1'}
        assert 'coin_1' in state['entities'] and state['weather']['rain'] == .5
        assert abs(state['entities']['spark']['effect']['start'] - gate[0]['tick'] / 60) < 1e-6
        assert [e['trigger'] for e in events if e['trigger'] == 'leave'] == ['leave'] and 'wall' not in state['entities']
        floor = [e['tick'] for e in events if e['trigger'] == 'floor']
        assert floor and all(b - a >= 30 for a, b in zip(floor, floor[1:])), floor
        assert state['triggers']['gate']['state']['fired'] == 1
        # Undo puts the world and the trigger state back.
        s('undo')
        assert s('inspect')['triggers'].get('gate', {}).get('state') is None and 'wall' in s('inspect')['entities']
        s('redo')
        # Saved and reloaded, an entity already inside does not enter again.
        s('save', file='saved.json')
    with subprocess.Popen([exe, 'serve', 'saved.json'], cwd=tmp, text=True, stdin=subprocess.PIPE,
                          stdout=subprocess.PIPE) as proc:
        print(json.dumps({'op': 'step', 'frames': 10}), file=proc.stdin, flush=True)
        reply = json.loads(proc.stdout.readline())
        assert reply['ok'] and not [e for e in reply['result']['triggers'] if e['event'] == 'enter'], reply
        proc.stdin.close()
        proc.wait(timeout=30)

    # An impulse launches a body; velocity sets it.
    with Session({'entities': {'ball': {'kind': 'box', 'position': [0, .2, 0], 'scale': .3, 'body': {}}},
                  'physics': {'water_density': 0, 'seabed': -1},
                  'triggers': {'pad': {'zone': {'center': [0, 0, 0], 'radius': 2}, 'once': True,
                                       'actions': [{'impulse': {'id': '$entity', 'velocity': [0, 12, 0]}}]}}}) as s:
        s('step', frames=30)
        assert s.pos('ball')[1] > 3

    # Validation names the field.
    with Session({'entities': {'a': {'kind': 'box', 'position': [0, 0, 0]}}}) as s:
        for trig, text in (({'zone': {'center': [0, 0, 0]}}, 'size or radius'),
                           ({'zone': {'center': [0, 0, 0], 'radius': 1}, 'on': 'touch'}, 'triggers.t.on'),
                           ({'zone': {'center': [0, 0, 0], 'radius': 1}, 'actions': [{'explode': {}}]}, 'unknown action'),
                           ({'zone': {'center': [0, 0, 0], 'radius': 1}, 'actions': [{'impulse': {'id': 'a'}}]}, 'velocity'),
                           ({'zone': {'center': [0, 0, 0], 'radius': 1}, 'who': {'ids': ['zz']}}, 'unknown entity'),
                           ({'zone': {'center': [0, 0, 0], 'radius': 1}, 'colour': 1}, 'unknown field')):
            assert text in s('patch', False, data={'triggers': {'t': trig}})['error'], trig

    # Wind pushes bodies only when physics.wind is set.
    def drift(wind):
        physics = {'water_density': 0, 'seabed': -1, 'gravity': 0}
        if wind:
            physics['wind'] = wind
        with Session({'entities': {'leaf': {'kind': 'box', 'position': [0, 5, 0], 'scale': .5,
                                            'body': {'density': 50}}},
                      'physics': physics, 'weather': {'wind': [10, 0]}}) as s:
            s('step', frames=60)
            return s.pos('leaf')[0]
    assert abs(drift(0)) < 1e-6 and drift(1) > .5

    # Recording reports the triggers that fired while recording.
    if gpu:
        with Session(scene) as s:
            result = s('record', file='frames', codec='png', frames=80, fps=30, width=32, height=18)
            assert any(e['trigger'] == 'gate' for e in result['triggers']), result
print('behaviors: ok')
