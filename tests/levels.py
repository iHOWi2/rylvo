"""Levels and saved games: restart, goto, save_game, load_game, delete_save, saved().

    python3 tests/levels.py build/rylvo
"""
import json
import subprocess
import sys
import tempfile
from pathlib import Path

exe = str(Path(sys.argv[1]).resolve())
base = {'camera': [0, 3, 12], 'landscape': False}

with tempfile.TemporaryDirectory() as tmp:
    tmp = Path(tmp)

    def write(name, scene):
        (tmp / name).write_text(json.dumps(dict(base, **scene)), encoding='utf-8')

    class Session:
        def __init__(self, name, *options):
            self.proc = subprocess.Popen([exe, 'serve', name, *options], cwd=tmp, text=True, encoding='utf-8',
                                         stdin=subprocess.PIPE, stdout=subprocess.PIPE)

        def __call__(self, op, ok=True, **args):
            print(json.dumps(dict(op=op, **args)), file=self.proc.stdin, flush=True)
            reply = json.loads(self.proc.stdout.readline())
            assert reply['ok'] == ok, (op, args, reply)
            return reply.get('result') if ok else reply

        def eval(self, expr):
            return self('eval', expr=expr)['value']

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

    # goto: the next level, with the score carried over; the rest of the old scene stops.
    (tmp / 'pic.svg').write_text('<svg xmlns="http://www.w3.org/2000/svg" width="8" height="8">'
                                 '<rect width="8" height="8" fill="red"/></svg>', encoding='utf-8')
    write('level1.json', {
        'vars': {'coins': 0, 'level': 1, 'late': 0}, 'entities': {'a': {'kind': 'box', 'position': [0, 0, 0]}},
        'triggers': {'count': {'every': .25, 'actions': [{'set': {'coins': 'coins + 1'}}]},
                     'next': {'when': 'coins >= 2', 'actions': [{'log': 'level done'},
                                                                 {'goto': {'scene': 'level2.json', 'keep': ['coins']}}]},
                     'zlate': {'when': 'coins >= 2', 'actions': [{'set': {'late': 1}}]}}})
    write('level2.json', {
        'vars': {'coins': 0, 'level': 2}, 'entities': {'b': {'kind': 'rock', 'position': [0, 0, 0]}},
        'hud': {'elements': {'pic': {'type': 'image', 'file': 'pic.svg'}}},
        'triggers': {'back': {'when': 'tick >= 600', 'actions': [{'goto': {'scene': 'level1.json'}}]}}})
    with Session('level1.json') as s:
        fired = s('step', frames=40)['triggers']
        scene = [e for e in fired if e['event'] == 'scene']
        assert scene == [{'trigger': 'next', 'event': 'scene', 'entity': '', 'tick': 0, 'kind': 'goto',
                          'scene': 'level2.json'}], fired
        assert not [e for e in fired if e['trigger'] == 'zlate'], fired  # Skipped: the scene changed
        assert (s.eval('level'), s.eval('coins')) == (2, 2)
        assert list(s('inspect')['entities']) == ['b'] and s('inspect')['tick'] == 10  # Changed at tick 30, then 10 ticks
        s('undo')  # A level change is undone like any step
        assert s.eval('level') == 1 and s.eval('coins') == 0
        files = {f['file']: f['used_by'] for f in s('files')['files']}
        assert files['level2.json'] == 'triggers.next.actions.goto', files
        assert files['pic.svg'] == 'level2.json: hud.elements.pic.file', files
        assert files['level1.json'] == 'level2.json: triggers.back.actions.goto', files  # Shipped by name

    # rylvo build ships every level a game can reach, and what they use.
    out = subprocess.run([exe, 'build', 'level1.json', 'dist'], cwd=tmp, capture_output=True, text=True,
                         encoding='utf-8')
    assert json.loads(out.stdout)['ok'], out.stdout
    for name in ['scene.json', 'level1.json', 'level2.json', 'pic.svg']:
        assert (tmp / 'dist' / 'game' / name).is_file(), name

    # restart: the scene from its file again, keeping the best score.
    write('run.json', {
        'vars': {'t': 0, 'best': 0, 'runs': 0}, 'entities': {},
        'triggers': {'tick': {'every': 1 / 60, 'actions': [{'set': {'t': 't + 1', 'best': 'max(best, t + 1)'}}]},
                     'over': {'when': 't >= 30', 'actions': [{'restart': {'keep': ['best']}}]},
                     'hard': {'when': 't >= 10', 'if': 'best >= 30', 'actions': [{'restart': True}]}}})
    with Session('run.json') as s:
        fired = s('step', frames=31)['triggers']
        assert fired[-1]['kind'] == 'restart' and fired[-1]['scene'] == 'run.json', fired
        assert (s.eval('t'), s.eval('best'), s('inspect')['tick']) == (0, 30, 0)
        fired = s('step', frames=11)['triggers']  # 'tick' runs after 'hard' (name order); a plain restart drops best
        assert fired[-1]['kind'] == 'restart' and s.eval('best') == 0, fired
        s('patch', data={'triggers': {'over': {'actions': [{'restart': True}, {'goto': {'scene': 'run.json'}}]}}})
        fired = s('step', frames=31)['triggers']
        over = [e for e in fired if e['trigger'] == 'over' and e['event'] == 'when'][0]
        assert over['errors'] == ['goto: another scene change is already on its way this tick'], over

    # Saved games: save, check, load (state and timers come back), delete; --saves picks the folder.
    write('save.json', {
        'vars': {'n': 0, 'loaded': 0}, 'entities': {'a': {'kind': 'box', 'position': [0, 0, 0]}},
        'triggers': {
            'count': {'every': .25, 'actions': [{'set': {'n': 'n + 1'}}]},
            'store': {'when': 'n == 2', 'actions': [{'after': 1, 'do': [{'set': {'a.meta.timer': 'tick'}}]},
                                                     {'save_game': 'slot1'}]},
            'back': {'when': 'n == 5', 'if': 'saved(slot1)', 'actions': [
                {'load_game': {'slot': 'slot1', 'keep': ['loaded']}}, {'set': {'loaded': 'loaded + 1'}}]}}})
    with Session('save.json', '--saves', str(tmp / 'mysaves')) as s:
        s('step', frames=30)
        doc = json.loads((tmp / 'mysaves' / 'slot1.json').read_text(encoding='utf-8'))
        assert doc['format'] == 'rylvo-save' and doc['scene'] == 'save.json' and doc['state']['vars']['n'] == 2
        assert s.eval('saved(slot1)') is True and s.eval("saved('nope')") is False
        fired = s('step', frames=46)['triggers']  # n is 5 at tick 75; 'back' runs before 'count'
        scene = [e for e in fired if e['event'] == 'scene']
        assert scene and scene[0]['kind'] == 'load_game' and scene[0]['slot'] == 'slot1', fired
        assert s('inspect')['tick'] == 30 and s.eval('n') == 2 and s.eval('loaded') == 1
        assert s('inspect')['timers'][0]['tick'] == 90  # The waiting timer came back with the save
        s('patch', data={'triggers': {'wipe': {'every': 1 / 60, 'actions': [{'delete_save': 'slot1'}]}}})
        s('step', frames=1)
        assert not (tmp / 'mysaves' / 'slot1.json').exists() and s.eval('saved(slot1)') is False
        s('patch', data={'triggers': {'wipe': None, 'again': {'every': 1 / 60, 'actions': [{'load_game': 'slot1'}]}}})
        fired = s('step', frames=1)['triggers']
        assert fired[-1]['errors'] == ['load_game: no saved game slot1'], fired
    with Session('save.json') as s:  # serve keeps saves in a folder beside the scene by default
        s('step', frames=30)
        assert (tmp / 'saves' / 'slot1.json').exists()

    # A scene change survives later actions that rebuild the scene (spawn, remove, patch...).
    write('keep.json', {'entities': {}, 'triggers': {'g': {'every': .5, 'once': True, 'actions': [
        {'restart': True}, {'spawn': {'id': 'r', 'entity': {'kind': 'rock', 'position': [0, 0, 0]}}}]}}})
    with Session('keep.json') as s:
        fired = s('step', frames=40)['triggers']
        assert [e['event'] for e in fired] == ['every', 'scene'] and s('inspect')['tick'] == 10, fired
        assert 'r' not in s('inspect')['entities']

    # Mistakes are refused with the field path.
    rejected({'entities': {}, 'triggers': {'g': {'every': 1, 'actions': [{'goto': {'scene': 'sub/level.json'}}]}}},
             'triggers.g.actions[0].goto.scene', 'no folders')
    rejected({'entities': {}, 'triggers': {'g': {'every': 1, 'actions': [{'goto': {'scene': 'x.txt'}}]}}},
             'triggers.g.actions[0].goto.scene')
    rejected({'entities': {}, 'triggers': {'g': {'every': 1, 'actions': [{'goto': {}}]}}},
             'triggers.g.actions[0].goto.scene')
    rejected({'entities': {}, 'triggers': {'g': {'every': 1, 'actions': [{'restart': {'keep': ['x']}}]}}},
             'triggers.g.actions[0].restart.keep', 'declared')
    rejected({'entities': {}, 'triggers': {'g': {'every': 1, 'actions': [{'save_game': '../evil'}]}}},
             'triggers.g.actions[0].save_game', 'slot name')
    rejected({'entities': {}, 'triggers': {'g': {'every': 1, 'actions': [{'load_game': {'slot': 'a', 'x': 1}}]}}},
             'triggers.g.actions[0].load_game.x', 'unknown field')
    rejected({'entities': {}, 'triggers': {'g': {'every': 1, 'actions': [{'restart': False}]}}},
             'triggers.g.actions[0].restart')
    write('lost.json', {'entities': {}, 'triggers': {'g': {'every': 1 / 60, 'actions': [{'goto': {'scene': 'nowhere.json'}}]}}})
    with Session('lost.json') as s:
        fired = s('step', frames=1)['triggers']
        assert fired[0]['errors'] == ['goto: no scene nowhere.json beside this one'], fired

print('levels ok')
