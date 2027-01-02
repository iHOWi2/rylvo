"""Developer channel: rylvo play --dev and rylvo device (status, eval, hud, events, pause, step,
input, patch, restart), and builds that open it. Needs a display (xvfb-run on CI).

    python3 tests/dev.py build/rylvo
"""
import json
import socket
import subprocess
import sys
import tempfile
import time
from pathlib import Path

exe = str(Path(sys.argv[1]).resolve())


def free_port():
    with socket.socket() as s:
        s.bind(('127.0.0.1', 0))
        return s.getsockname()[1]


with tempfile.TemporaryDirectory() as tmp:
    tmp = Path(tmp)
    scene = {'camera': [0, 3, 12], 'landscape': False, 'vars': {'n': 0, 'uses': 0},
             'entities': {'hero': {'kind': 'box', 'position': [0, 0, 0], 'character': {}}},
             'controls': {'scheme': 'third_person', 'player': 'hero', 'bindings': {'use': ['key:e']}},
             'triggers': {'count': {'every': .5, 'actions': [{'set': {'n': 'n + 1'}}, {'log': 'n={n}'}]},
                          'use': {'when': 'pressed(use)', 'actions': [{'set': {'uses': 'uses + 1'}}]}},
             'hud': {'elements': {'score': {'type': 'text', 'text': 'N {n}'},
                                  'use_btn': {'type': 'button', 'action': 'use', 'label': 'E', 'anchor': 'center'}}}}
    (tmp / 'game.json').write_text(json.dumps(scene), encoding='utf-8')
    port = free_port()

    def device(*args):
        r = subprocess.run([exe, 'device', '--local', '--port', str(port), *args], capture_output=True,
                           text=True, encoding='utf-8', timeout=30)
        return json.loads(r.stdout.strip().splitlines()[-1])

    def call(op, ok=True, **fields):
        reply = device(json.dumps(dict(op=op, **fields)))
        assert reply['ok'] == ok, (op, fields, reply)
        return reply.get('result') if ok else reply

    # Nothing listening yet: a clear error.
    reply = device('status')
    assert not reply['ok'] and reply['code'] == 'unavailable' and 'play --dev' in reply['error'], reply

    game = subprocess.Popen([exe, 'play', 'game.json', '--dev', str(port)], cwd=tmp, text=True, encoding='utf-8',
                            stderr=subprocess.PIPE)
    try:
        for _ in range(100):
            time.sleep(.2)
            if device('status')['ok']:
                break
        status = call('status')
        assert status['scene'] == 'game.json' and not status['paused'] and status['entities'] == 1, status
        time.sleep(1.2)
        assert call('eval', expr='n')['value'] >= 1

        # Paused: time stands still; step moves it exactly, with the events it fired.
        call('pause')
        tick = call('status')['tick']
        time.sleep(.5)
        assert call('status')['tick'] == tick
        n = call('eval', expr='n')['value']
        stepped = call('step', frames=30)
        assert stepped['tick'] == tick + 30 and call('eval', expr='n')['value'] == n + 1, stepped
        assert [e['trigger'] for e in stepped['triggers']] == ['count'] and stepped['triggers'][0]['log'], stepped
        hud = call('hud')
        score = [e for e in hud['elements'] if e['name'] == 'score'][0]
        assert score['text'] == 'N %d' % (n + 1) and hud['width'] == 1280, hud

        # Input held through the channel presses actions, as a player would.
        call('input', actions={'use': 1}, frames=2)
        call('step', frames=3)
        assert call('eval', expr='uses')['value'] == 1

        # A tap on this screen's HUD presses the button there.
        button = [e for e in call('hud')['elements'] if e['name'] == 'use_btn'][0]['rect']
        assert call('tap', x=button[0] + button[2] / 2, y=button[1] + button[3] / 2)['hit'] == {'use': 1}
        call('step', frames=2)
        assert call('eval', expr='uses')['value'] == 2
        assert call('tap', x=1, y=1)['hit'] is None

        # Events since a sequence number; everything the game logged is there.
        events = call('events', since=0)
        assert events['next'] == len(events['events']) or events['next'] > 0
        assert any(e.get('log') == ['n=%d' % (n + 1)] for e in events['events']), events
        later = call('events', since=events['next'])
        assert later['events'] == [], later

        # Live edits and restart.
        call('patch', data={'vars': {'n': 100}, 'entities': {'rock': {'kind': 'rock', 'position': [2, 0, 0]}}})
        assert call('eval', expr='n')['value'] == 100 and call('status')['entities'] == 2
        call('input', actions={'use': 1}, frames=600)  # Held for a long time...
        call('restart')  # ...but a new scene lets go of it
        assert call('eval', expr='n')['value'] == 0 and call('status')['tick'] == 0
        assert call('status')['entities'] == 1

        # Mistakes come back as errors and the channel stays open.
        call('resume')
        assert call('step', ok=False)['code'] == 'conflict'
        assert call('nope', ok=False)['code'] == 'unknown_op'
        assert call('eval', ok=False, expr='1 +')['code'] == 'invalid_expression'
        assert call('input', ok=False, actions={'use': 5})['code'] == 'invalid_field'
        relay = subprocess.run([exe, 'device', '--local', '--port', str(port)], capture_output=True, text=True,
                               encoding='utf-8', timeout=30,
                               input='not json\n{"op": "status", "tag": 7}\n\n{"op": "eval", "expr": "uses"}\n')
        lines = [json.loads(line) for line in relay.stdout.splitlines()]
        assert lines[0]['code'] == 'parse_error' and lines[1]['tag'] == 7 and lines[1]['ok'], lines
        assert lines[2]['result']['value'] == 0 and len(lines) == 3, lines
        assert game.poll() is None  # Still playing
    finally:
        game.terminate()
        game.wait(10)
    log = game.stderr.read()
    assert 'dev channel on 127.0.0.1:%d' % port in log, log[-500:]

    # Builds: --dev opens the channel in the built game; without it there is none.
    built = subprocess.run([exe, 'build', 'game.json', 'dev-build', '--dev'], cwd=tmp, capture_output=True, text=True)
    assert json.loads(built.stdout)['ok'], built.stdout
    subprocess.run([exe, 'build', 'game.json', 'release'], cwd=tmp, check=True, capture_output=True)
    assert (tmp / 'dev-build' / 'game' / 'dev.txt').is_file()
    assert not (tmp / 'release' / 'game' / 'dev.txt').exists()
    bad = subprocess.run([exe, 'play', 'game.json', '--dev', '70000'], cwd=tmp, capture_output=True, text=True)
    assert 'port' in bad.stdout, bad.stdout

print('dev ok')
