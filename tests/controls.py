"""Controls: schemes, bindings, the player character, input, input triggers, scripted takes.

    python3 tests/controls.py build/rylvo [--gpu]
"""
import json
import math
import os
import shutil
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
            (tmp / 'scene.json').write_text(json.dumps(scene))
            self.proc = subprocess.Popen([exe, 'serve', 'scene.json'], cwd=tmp, text=True,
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

    floor = {'kind': 'model', 'asset': 'builtin:plane', 'position': [0, .2, 0], 'scale': 100}
    hero = {'kind': 'box', 'position': [0, .2, 0], 'scale': .5, 'character': {}}

    def scene(scheme, **controls):
        return {'camera': [0, 5, 10], 'landscape': False, 'entities': {'floor': floor, 'hero': hero},
                'controls': dict({'scheme': scheme, 'player': 'hero'}, **controls)}

    # Third person: walk forward, turn toward travel, camera behind; run is faster; jump lands.
    with Session(scene('third_person')) as s:
        s('step', frames=20)
        walk = s('input', actions={'move_y': 1}, frames=60)
        p = walk['player']['position']
        assert -5 < p[2] < -3.5 and abs(p[0]) < .01 and abs(p[1] - .2) < .1, p
        assert walk['camera'][2] > p[2] + 3 and walk['camera'][1] > p[1] + 1, walk['camera']
        assert walk['held'] == {}  # Released after the request
        run = s('input', actions={'move_y': 1, 'run': True}, frames=60)['player']['position']
        assert p[2] - run[2] > 6, (p, run)
        right = s('input', actions={'move_x': 1}, frames=40)['player']
        assert right['heading'] > 60 and right['position'][0] > run[0] + 2, right
        up = s('input', actions={'jump': True}, frames=15)['player']['position']
        assert up[1] > 1, up
        landed = s('step', frames=90)
        assert abs(s('inspect', id='hero')['position'][1] - .2) < .1
        # Undo brings the player back; the same input gives the same result.
        s('undo', steps=2)
        again = s('input', actions={'jump': True}, frames=15)['player']['position']
        assert again == up
        # Saved state continues where it was.
        s('input', look={'yaw': 30}, frames=1)
        saved = s('inspect')['controls']
        assert abs(saved['state']['yaw'] - 30) < 1e-3 and 'body' not in s('inspect', id='hero')

    # Hold keeps actions between requests until released.
    with Session(scene('third_person')) as s:
        assert s('input', actions={'move_y': 1}, frames=1, hold=True)['held'] == {'move_y': 1}
        before = s('inspect', id='hero')['position'][2]
        s('step', frames=30)
        assert s('inspect', id='hero')['position'][2] < before - 1
        s('input', actions={}, frames=0)

    # First person: eye height camera; looking turns the player.
    with Session(scene('first_person')) as s:
        r = s('input', look={'yaw': 90}, actions={'move_y': 1}, frames=60)
        assert abs(r['camera'][1] - (r['player']['position'][1] + 1.8 * .92)) < .05
        assert abs(r['player']['heading'] - 90) < 1e-3 and r['player']['position'][0] > 3, r

    # Top down: camera high above, looking ignored.
    with Session(scene('top_down')) as s:
        r = s('input', look={'yaw': 90}, actions={'move_y': -1}, frames=30)
        assert r['yaw'] == 0 and r['camera'][1] > 10 and r['player']['position'][2] > 1

    # Vehicle: throttle along the heading, steering turns, reverse is slower.
    with Session(scene('vehicle')) as s:
        ahead = s('input', actions={'move_y': 1}, frames=90)['player']
        assert ahead['position'][2] < -8 and abs(ahead['heading']) < 1
        turned = s('input', actions={'move_y': 1, 'move_x': 1}, frames=60)['player']
        assert turned['heading'] > 30
        s('place', id='hero', entity=hero)
        back = s('input', actions={'move_y': -1}, frames=90)['player']['position']
        assert 0 < back[2] < 8, back

    # Fly: a free camera, no player.
    with Session({'camera': [0, 5, 10], 'landscape': False, 'entities': {}, 'controls': {'scheme': 'fly'}}) as s:
        r = s('input', actions={'up': True}, frames=60)
        assert r['camera'][1] > 10 and 'player' not in r

    # Your own actions and bindings; triggers on presses.
    door = {'kind': 'box', 'position': [0, .2, -3], 'color': [.5, .3, .1]}
    horn = {'kind': 'sound', 'position': [0, 0, 0], 'sound': {'synth': {'preset': 'alarm'}, 'start': 1000}}
    custom = dict(scene('third_person', bindings={'open': ['key:e', 'gamepad:y'], 'honk': ['key:h'],
                                                  'jump': ['key:j']}, speed=6, smoothing=0),
                  triggers={'door': {'zone': {'center': [0, 1, -3], 'radius': 2}, 'action': 'open', 'who': {'ids': ['hero']},
                                     'actions': [{'color': {'id': 'door', 'color': [0, 1, 0]}}]},
                            'horn': {'action': 'honk', 'actions': [{'sound': {'id': 'horn'}}]}})
    custom['entities'] = dict(custom['entities'], door=door, horn=horn)
    with Session(custom) as s:
        far = s('input', actions={'open': True}, frames=5)
        assert far['triggers'] == []  # Too far from the door
        s('input', actions={'move_y': 1}, frames=30)
        near = s('input', actions={'open': True}, frames=5)
        assert [(e['trigger'], e['event']) for e in near['triggers']] == [('door', 'press')]
        assert s('inspect', id='door')['color'] == [0, 1, 0]
        honk = s('input', sequence=[{'actions': {'honk': True}, 'frames': 2}, {'frames': 2},
                                    {'actions': {'honk': True}, 'frames': 2}])
        assert [e['trigger'] for e in honk['triggers']] == ['horn', 'horn']  # One per press
        assert 'not an action' in s('input', False, actions={'teleport': True})['error']

    # Validation names the field.
    with Session({'camera': [0, 5, 10], 'landscape': False, 'entities': {'floor': floor, 'hero': hero,
                                                                          'rock': {'kind': 'rock', 'position': [4, 0, 0]}}}) as s:
        assert 'no controls' in s('input', False, actions={})['error']
        for controls, text in (({'scheme': 'third_person'}, 'controls.player'),
                               ({'scheme': 'third_person', 'player': 'rock'}, 'character'),
                               ({'scheme': 'warp'}, 'controls.scheme'),
                               ({'scheme': 'fly', 'bindings': {'up': ['key:nope']}}, "unknown input 'key:nope'"),
                               ({'scheme': 'fly', 'speed': 500}, 'controls.speed'),
                               ({'scheme': 'fly', 'colour': 1}, 'controls.colour')):
            assert text in s('patch', False, data={'controls': controls})['error'], controls
        clash = s('patch', False, data={'controls': {'scheme': 'fly'}, 'follow': {'id': 'rock'}})
        assert 'moves the camera' in clash['error'], clash
        assert 'already a body' in s('place', False, id='x', entity=dict(hero, body={}))['error']

    # A scripted take: the player walks while recording; the desktop viewer starts and stops.
    if gpu:
        with Session(scene('third_person')) as s:
            r = s('record', file='walk', codec='png', frames=30, fps=30, width=32, height=18,
                  input=[{'actions': {'move_y': 1}, 'frames': 60}])
            assert s('inspect', id='hero')['position'][2] < -3 and s('inspect')['controls']
        # The desktop viewer starts and stops (only where there is a desktop to open it on).
        desktop = sys.platform.startswith('linux') and os.environ.get('DISPLAY') and not os.environ.get('ANDROID_ROOT')
        if desktop and shutil.which('timeout'):
            (tmp / 'play.json').write_text(json.dumps(scene('third_person')))
            viewer = subprocess.run(['timeout', '3', exe, 'play', str(tmp / 'play.json')], capture_output=True)
            assert viewer.returncode in (0, 124), viewer.stderr
print('controls: ok')
