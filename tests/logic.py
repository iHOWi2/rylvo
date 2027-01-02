"""Game logic: variables, expressions, condition and timer triggers, set/if/after/log actions.

    python3 tests/logic.py build/rylvo
"""
import json
import subprocess
import sys
import tempfile
from pathlib import Path

exe = str(Path(sys.argv[1]).resolve())

with tempfile.TemporaryDirectory() as tmp:
    tmp = Path(tmp)

    class Session:
        def __init__(self, scene):
            (tmp / 'scene.json').write_text(json.dumps(dict({'camera': [0, 3, 12], 'landscape': False}, **scene)),
                                            encoding='utf-8')
            self.proc = subprocess.Popen([exe, 'serve', 'scene.json'], cwd=tmp, text=True, encoding='utf-8',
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
        """A scene that must not load: the error names the field path (and some words)."""
        (tmp / 'bad.json').write_text(json.dumps(dict({'camera': [0, 3, 12], 'entities': {}}, **scene)),
                                      encoding='utf-8')
        out = subprocess.run([exe, 'inspect', 'bad.json'], cwd=tmp, capture_output=True, text=True,
                             encoding='utf-8')
        reply = json.loads(out.stdout)
        assert not reply['ok'] and reply['error'].startswith(path + ':') and words in reply['error'], \
            (path, words, reply)

    # Expressions: precedence, operators, text, functions, errors.
    with Session({'entities': {'hero': {'kind': 'box', 'position': [3, 0, 4], 'tags': ['good'],
                                        'meta': {'hp': 7, 'bag': {'gold': 2}, 'name': 'Ann'}},
                               'coin': {'kind': 'rock', 'position': [0, 0, 0], 'tags': ['good']}},
                  'vars': {'coins': 2, 'label': 'x', 'on': True}}) as s:
        cases = {'1 + 2 * 3': 7, '(1 + 2) * 3': 9, '-2 * -3': 6, '7 % 3': 1, '-7 % 3': 2, '7 / 2': 3.5,
                 '2 < 3 && 3 <= 3': True, '!on || coins == 2': True, 'coins > 1 ? "many" : "few"': 'many',
                 "'a' + 1 + 2": 'a12', '1 + 2 + "a"': '3a', "'abc' < 'abd'": True, 'coins != 2.0': False,
                 'min(4, 2, 9)': 2, 'max(1, coins)': 2, 'abs(-3)': 3, 'floor(2.7)': 2, 'ceil(2.1)': 3,
                 'round(2.345, 2)': 2.35, 'sqrt(16)': 4, 'pow(2, 10)': 1024, 'clamp(12, 0, 10)': 10,
                 'sign(-4)': -1, 'distance(hero, coin)': 5, "distance('hero', 'coin')": 5,
                 'count(good)': 2, 'exists(coin)': True, 'exists(nothing)': False, 'has(hero, good)': True,
                 'hero.position.x': 3, 'hero.meta.hp - 2': 5, 'hero.meta.bag.gold': 2,
                 'hero.meta.missing': None, 'hero.kind': 'box', 'hero.speed': 0, 'ghost.meta.hp': None,
                 "str(2.5) + '!'": '2.5!', "num('41') + 1": 42, 'len(hero.meta.name)': 3,
                 "value('hero.meta.hp')": 7, 'value(coins)': 2, 'tick': 0, 'time': 0, 'null': None,
                 '1e3': 1000, "'it\\'s'": "it's", 'pressed(jump)': False, 'held(jump)': 0}
        for expr, want in cases.items():
            got = s.eval(expr)
            assert got == want and type(got) == type(want), (expr, got, want)
        for expr, words in {'1 +': 'ended early', '(1': "expected ')'", 'foo(1)': "unknown function 'foo'",
                            'min()': 'at least 1', 'nope + 1': "unknown variable 'nope'", '1 / 0': 'division',
                            "'a' * 2": 'expected a number', '2 $': 'unexpected', 'hero.wings': 'unknown field',
                            'sqrt(-1)': 'negative', "num('x')": 'not a number', 'random(0)': 'at least 1'}.items():
            reply = s('eval', ok=False, expr=expr)
            assert reply['code'] == 'invalid_expression' and words in reply['error'], (expr, reply)
        # random() is deterministic: the seed, the tick and the draws in that tick.
        draws = [s.eval('random(1, 6)') for _ in range(20)]
        assert all(1 <= d <= 6 and isinstance(d, int) for d in draws) and len(set(draws)) > 2, draws
        assert 0 <= s.eval('random()') < 1 and 0 <= s.eval('random(3)') <= 2

    # Three coins in any order: each one counts once, the third wins, the HUD shows the score.
    def coins(order):
        entities = {'c%d' % i: {'kind': 'rock', 'scale': .3, 'tags': ['coin'], 'meta': {'value': 1},
                                'position': [-10 - 4 * order.index(i), 0, 0], 'velocity': [12, 0, 0]}
                    for i in range(3)}
        scene = {'entities': entities, 'vars': {'coins': 0, 'won': False, 'status': 'playing'},
                 'triggers': {
                     'collect': {'zone': {'center': [0, 0, 0], 'radius': 1}, 'who': {'tags': ['coin']},
                                 'actions': [{'set': {'coins': 'coins + $entity.meta.value'}},
                                             {'remove': '$entity'}, {'log': 'got $entity, {coins} now'}]},
                     'win': {'when': 'coins >= 3', 'once': True,
                             'actions': [{'set': {'won': True, 'status': "'won with ' + coins"}},
                                         {'log': 'win at {tick}'}]}},
                 'hud': {'elements': {'score': {'type': 'text', 'text': 'Coins {coins} = {coins * 10} pts'},
                                      'banner': {'type': 'text', 'text': '{status}', 'visible': '{won}'}}}}
        with Session(scene) as s:
            hud = {e['name']: e for e in s('hud', width=640, height=360)['elements']}
            assert hud['score']['text'] == 'Coins 0 = 0 pts' and 'banner' not in hud, hud
            fired = s('step', frames=120)['triggers']
            collected = [e['entity'] for e in fired if e['trigger'] == 'collect']
            assert collected == ['c%d' % i for i in order], (order, fired)
            assert all('errors' not in e for e in fired), fired
            wins = [e for e in fired if e['trigger'] == 'win']
            assert len(wins) == 1 and wins[0]['event'] == 'when' and wins[0]['log'] == ['win at %d' % wins[0]['tick']]
            assert fired[0]['log'] == ['got c%d, 1 now' % order[0]], fired[0]
            state = s('inspect')
            assert state['vars'] == {'coins': 3, 'won': True, 'status': 'won with 3'}, state['vars']
            assert not [k for k in state['entities'] if k.startswith('c')]
            hud = {e['name']: e for e in s('hud', width=640, height=360)['elements']}
            assert hud['score']['text'] == 'Coins 3 = 30 pts' and hud['banner']['text'] == 'won with 3', hud
            s('undo')  # Variables come back with the scene
            assert s('inspect')['vars']['coins'] == 0 and s.eval('won') is False
    coins([0, 1, 2])
    coins([2, 0, 1])

    # every and after: exact ticks; waiting timers are saved, undone and reloaded.
    scene = {'entities': {'lamp': {'kind': 'box', 'position': [0, 0, 0]}}, 'vars': {'beats': 0, 'lit': 0},
             'triggers': {'beat': {'every': .5, 'actions': [
                 {'set': {'beats': 'beats + 1'}},
                 {'after': 'beats * 0.25', 'do': [{'set': {'lit': 'lit + 1', 'lamp.meta.last': 'tick'}},
                                                   {'color': {'id': 'lamp', 'color': [1, 1, 0]}}]}]}}}
    with Session(scene) as s:
        fired = s('step', frames=40)['triggers']
        assert [(e['event'], e['tick']) for e in fired] == [('every', 30)], fired
        state = s('inspect')
        assert state['timers'] == [{'tick': 45, 'trigger': 'beat', 'entity': '', 'n': 1,
                                    'do': scene['triggers']['beat']['actions'][1]['do']}], state['timers']
        s('checkpoint', name='mid')
        fired = s('step', frames=20)['triggers']
        assert [(e['event'], e['tick']) for e in fired] == [('timer', 45), ('every', 60)], fired
        assert s.eval('lit') == 1 and s.eval('lamp.meta.last') == 45 and 'timers' in s('inspect')
        s('undo')
        assert s('inspect')['timers'][0]['tick'] == 45 and s.eval('lit') == 0
        s('save', file='saved.json')
        s('restore', name='mid')
        assert s('inspect')['timers'][0]['tick'] == 45
    saved = json.loads((tmp / 'saved.json').read_text(encoding='utf-8'))
    with Session(saved) as s:  # A saved game resumes its timers
        fired = s('step', frames=20)['triggers']
        assert [(e['event'], e['tick']) for e in fired] == [('timer', 45), ('every', 60)], fired

    # Conditions: edges (enter, exit, inside), guards, nested if/else, pressed() from the controls.
    scene = {'entities': {'hero': {'kind': 'box', 'position': [0, 0, 0], 'meta': {'hp': 3}, 'character': {}}},
             'vars': {'t': 0, 'ups': 0, 'downs': 0, 'inside': 0, 'jumps': 0, 'big': 0, 'small': 0},
             'controls': {'scheme': 'third_person', 'player': 'hero', 'bindings': {'use': ['key:e']}},
             'triggers': {
                 'clock': {'every': 1 / 60, 'actions': [{'set': {'t': 't + 1'}}]},
                 'up': {'when': 't % 20 >= 10', 'actions': [{'set': {'ups': 'ups + 1'}}]},
                 'down': {'when': 't % 20 >= 10', 'on': 'exit', 'actions': [{'set': {'downs': 'downs + 1'}}]},
                 'in': {'when': 't % 20 >= 10', 'on': 'inside', 'if': 'hero.meta.hp > 0',
                        'actions': [{'set': {'inside': 'inside + 1'}}]},
                 'use': {'when': 'pressed(use)', 'actions': [
                     {'set': {'jumps': 'jumps + 1', '$entity.meta.hp': '$entity.meta.hp - 1'}},
                     {'if': 'jumps > 1', 'then': [{'set': {'big': 'big + 1'}}],
                      'else': [{'set': {'small': 'small + 1'}},
                               {'if': 'true', 'then': [{'log': 'first use by $entity'}]}]}]}}}
    with Session(scene) as s:
        s('step', frames=40)
        got = (s.eval('t'), s.eval('ups'), s.eval('downs'), s.eval('inside'))
        assert got == (40, 2, 2, 20), got  # Edges at t = 10 and 30 (up), 20 and 40 (down)
        fired = s('input', actions={'use': 1}, frames=2)['triggers']
        uses = [e for e in fired if e['trigger'] == 'use']
        assert len(uses) == 1 and uses[0]['entity'] == 'hero' and uses[0]['log'] == ['first use by hero'], fired
        s('input', actions={}, frames=1)
        s('input', actions={'use': 1}, frames=1)
        got = (s.eval('jumps'), s.eval('big'), s.eval('small'), s.eval('hero.meta.hp'))
        assert got == (2, 1, 1, 1), got
        s('patch', data={'entities': {'hero': {'meta': {'hp': 0}}}})  # The guard stops 'in'
        before = s.eval('inside')
        s('step', frames=40)
        assert s.eval('inside') == before

    # Runtime errors are reported with the action, once per condition failure; actions go on.
    scene = {'entities': {}, 'vars': {'n': 0, 'x': 0},
             'triggers': {'bad': {'every': .1, 'actions': [{'set': {'x': '1 / n'}}, {'set': {'n': 'n + 1'}},
                                                           {'set': {'ghost.meta.a': 1}},
                                                           {'set': {'x': 99, 'ghost.meta.b': 1}}]},
                          'cond': {'when': 'missing.meta.a > 1', 'actions': []},
                          'cond2': {'when': '1 / n > 0.3', 'on': 'exit', 'actions': []}}}
    with Session(scene) as s:
        fired = s('step', frames=13)['triggers']
        bad = [e for e in fired if e['trigger'] == 'bad']
        assert bad[0]['errors'][0].startswith('set: division by zero'), bad
        assert 'unknown entity ghost' in bad[0]['errors'][1], bad
        assert 'unknown entity ghost' in bad[0]['errors'][2], bad
        assert s.eval('n') == 2 and s.eval('x') == 1, (s.eval('n'), s.eval('x'))  # A failed set changes nothing
        errors = [e for e in fired if e['event'] == 'error']
        assert [e['trigger'] for e in errors] == ['cond', 'cond2'], errors  # cond: null > 1 fails once
        assert "expected a number" in errors[0]['errors'][0] and 'division' in errors[1]['errors'][0]

    # $entity, $trigger and $n are replaced in keys too (set targets, ids in patches).
    scene = {'entities': {}, 'vars': {'a': 0},
             'triggers': {'make': {'every': .5, 'actions': [
                 {'patch': {'entities': {'rock$n': {'kind': 'rock', 'position': [0, 0, 0],
                                                    'meta': {'by': '$trigger'}}}}},
                 {'set': {'rock$n.meta.n': '$n'}}]}}}
    with Session(scene) as s:
        fired = s('step', frames=60)['triggers']
        assert all('errors' not in e for e in fired), fired
        assert s.eval('rock2.meta.n') == 2 and s.eval('rock1.meta.by') == 'make'

    # Scenes with mistakes are refused with the path of the field.
    rejected({'vars': {'1x': 0}}, 'vars.1x', 'variable name')
    rejected({'vars': {'tick': 0}}, 'vars.tick')
    rejected({'vars': {'a': [1]}}, 'vars.a', 'number, text')
    rejected({'triggers': {'w': {'when': 'a >=', 'actions': []}}}, 'triggers.w.when', 'ended early')
    rejected({'triggers': {'w': {'when': 'score > 1', 'actions': []}}}, 'triggers.w.when', "unknown variable 'score'")
    rejected({'vars': {'a': 0}, 'triggers': {'w': {'when': 'a', 'zone': {'center': [0, 0, 0], 'radius': 1},
                                                   'actions': []}}}, 'triggers.w.zone', 'when triggers have no zone')
    rejected({'triggers': {'e': {'every': 0, 'actions': []}}}, 'triggers.e.every')
    rejected({'triggers': {'e': {'every': 1, 'on': 'exit', 'actions': []}}}, 'triggers.e.on')
    rejected({'triggers': {'e': {'every': 1, 'if': 'frob(1)', 'actions': []}}}, 'triggers.e.if', 'unknown function')
    rejected({'vars': {'a': 0}, 'triggers': {'e': {'every': 1, 'actions': [{'set': {'b': 1}}]}}},
             'triggers.e.actions[0].set.b', 'unknown variable')
    rejected({'vars': {'a': 0}, 'triggers': {'e': {'every': 1, 'actions': [{'set': {'a': [1]}}]}}},
             'triggers.e.actions[0].set.a', 'expression')
    rejected({'vars': {'a': 0}, 'triggers': {'e': {'every': 1, 'actions': [
        {'if': 'a > 0', 'then': [{'log': 'ok'}], 'else': [{'after': 1, 'do': [{'set': {'a': 'a +'}}]}]}]}}},
        'triggers.e.actions[0].else[0].do[0].set.a', 'ended early')
    rejected({'triggers': {'e': {'every': 1, 'actions': [{'if': 'true'}]}}}, 'triggers.e.actions[0].if', 'then')
    rejected({'triggers': {'e': {'every': 1, 'actions': [{'after': 1}]}}}, 'triggers.e.actions[0].do', 'required')
    rejected({'triggers': {'e': {'every': 1, 'actions': [{'after': 1, 'do': [], 'then': []}]}}},
             'triggers.e.actions[0].then', 'unknown field')
    rejected({'triggers': {'e': {'every': 1, 'actions': [{'log': ''}]}}}, 'triggers.e.actions[0].log')
    rejected({'triggers': {'e': {'every': 1, 'actions': [{'set': {'x': '$entity'}}]}}},
             'triggers.e.actions[0].set.x', 'unknown variable')
    rejected({'vars': {'x': 0}, 'triggers': {'e': {'every': 1, 'actions': [{'set': {'x': '$entity'}}]}}},
             'triggers.e.actions[0].set.x', "'$entity' (in quotes)")
    deep = [{'log': 'x'}]
    for _ in range(9):
        deep = [{'if': 'true', 'then': deep}]
    rejected({'triggers': {'e': {'every': 1, 'actions': deep}}}, 'triggers.e.actions[0]' + '.then[0]' * 8 + '.if',
             'at most 8')

    # Rename follows literal ids inside nested actions (expressions are left as written).
    scene = {'entities': {'lamp': {'kind': 'box', 'position': [0, 0, 0]}}, 'vars': {'a': 0},
             'triggers': {'e': {'every': 1, 'actions': [{'if': 'exists(lamp)', 'then': [
                 {'color': {'id': 'lamp', 'color': [1, 0, 0]}},
                 {'after': 1, 'do': [{'remove': 'lamp'}]}]}]}}}
    with Session(scene) as s:
        s('rename', id='lamp', to='light')
        then = s('inspect')['triggers']['e']['actions'][0]['then']
        assert then[0]['color']['id'] == 'light' and then[1]['do'][0]['remove'] == 'light', then
        assert s('inspect')['triggers']['e']['actions'][0]['if'] == 'exists(lamp)'

    # Same scene, same inputs: same random numbers; another seed gives others.
    def rolls(seed):
        scene = {'seed': seed, 'entities': {}, 'vars': {'r': 0, 'log': ''},
                 'triggers': {'roll': {'every': 1 / 60, 'actions': [
                     {'set': {'r': 'random(1, 100)'}}, {'set': {'log': "log + ',' + r + random(9)"}}]}}}
        with Session(scene) as s:
            s('step', frames=30)
            return s.eval('log')
    assert rolls(1) == rolls(1) and rolls(1) != rolls(2)

print('logic ok')
