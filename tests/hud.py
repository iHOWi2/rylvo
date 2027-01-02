"""HUD: layout, templates, themes, buttons and sticks, fonts, images, drawing over frames.

    python3 tests/hud.py build/rylvo [--gpu]
"""
import base64
import json
import shutil
import struct
import subprocess
import sys
import tempfile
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


def pixels(data):
    pos, idat, width, height = 8, b'', 0, 0
    while pos < len(data):
        length, kind = struct.unpack('>I4s', data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + length]
        if kind == b'IHDR':
            width, height = struct.unpack('>II', body[:8])
        elif kind == b'IDAT':
            idat += body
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


with tempfile.TemporaryDirectory() as tmp:
    tmp = Path(tmp)
    (tmp / 'logo.png').write_bytes(png(40, 20, lambda x, y: (255, 0, 0, 255)))

    class Session:
        def __init__(self, scene):
            (tmp / 'scene.json').write_text(json.dumps(scene), encoding='utf-8')
            self.proc = subprocess.Popen([exe, 'serve', 'scene.json'], cwd=tmp, text=True, encoding='utf-8',
                                         stdin=subprocess.PIPE, stdout=subprocess.PIPE)

        def __call__(self, op, ok=True, **args):
            print(json.dumps(dict(op=op, **args)), file=self.proc.stdin, flush=True)
            reply = json.loads(self.proc.stdout.readline())
            assert reply['ok'] == ok, (op, args, reply)
            return reply.get('result') if ok else reply

        def layout(self, width=1920, height=1080):
            return {e['name']: e for e in self('hud', width=width, height=height)['elements']}

        def __enter__(self):
            return self

        def __exit__(self, *exc):
            self.proc.stdin.close()
            code = self.proc.wait(timeout=60)
            assert exc[0] or code == 0, code

    floor = {'kind': 'model', 'asset': 'builtin:plane', 'position': [0, .2, 0], 'scale': 100}
    hero = {'kind': 'box', 'position': [0, .2, 0], 'scale': .5, 'character': {},
            'meta': {'hp': 40, 'coins': 7, 'stats': {'level': 3}}}
    hud = {'theme': 'scifi', 'safe_area': 30, 'elements': {
        'score': {'type': 'text', 'text': 'Монеты: {hero.meta.coins} · ур. {hero.meta.stats.level}', 'panel': True},
        'hp': {'type': 'bar', 'value': '{hero.meta.hp}', 'max': 80, 'offset': [0, 80], 'label': '{hero.meta.hp}'},
        'clock': {'type': 'text', 'text': '{time}', 'anchor': 'top', 'size': 48},
        'boss': {'type': 'text', 'text': 'BOSS', 'anchor': 'center', 'visible': '{hero.meta.boss}'},
        'missing': {'type': 'text', 'text': 'x{hero.meta.nothing|0}', 'anchor': 'right'},
        'logo': {'type': 'image', 'file': 'logo.png', 'anchor': 'top_right', 'width': 200},
        'jump': {'type': 'button', 'action': 'jump', 'label': 'A'},
        'stick': {'type': 'joystick'},
        'aim': {'type': 'crosshair', 'shape': 'circle'}}}
    scene = {'camera': [0, 5, 10], 'landscape': False, 'entities': {'floor': floor, 'hero': hero},
             'controls': {'scheme': 'third_person', 'player': 'hero'}, 'hud': hud}

    with Session(scene) as s:
        full = s.layout()
        assert full['score']['rect'][:2] == [30, 30] and full['score']['text'] == 'Монеты: 7 · ур. 3'
        assert full['hp']['rect'] == [30, 110, 320, 24] and full['hp']['fraction'] == .5 and full['hp']['text'] == '40'
        assert full['logo']['rect'] == [1920 - 30 - 200, 30, 200, 100]
        assert full['jump']['rect'] == [1920 - 30 - 120, 1080 - 30 - 120, 120, 120]
        assert full['stick']['rect'][:2] == [30, 1080 - 30 - 240]
        assert full['aim']['rect'] == [960 - 14, 540 - 14, 28, 28]
        assert full['clock']['text'] == '0:00' and full['missing']['text'] == 'x0' and 'boss' not in full
        half = s.layout(960, 540)
        assert half['hp']['rect'] == [15, 55, 160, 12]  # Same layout, half the pixels
        # Templates follow the world: time, meta changes from triggers or patches, visibility.
        s('step', frames=150)
        s('patch', data={'entities': {'hero': {'meta': {'hp': 80, 'boss': True}}}})
        again = s.layout()
        assert again['clock']['text'] == '0:02' and again['hp']['fraction'] == 1 and 'boss' in again
        # Buttons and sticks show what the controls hold.
        s('input', actions={'jump': True, 'move_x': 1, 'move_y': .5}, frames=1, hold=True)
        held = s.layout()
        assert held['jump']['pressed'] is True and held['stick']['deflection'] == [1, .5]
        s('input', actions={}, frames=0)
        assert s('inspect')['hud'] == hud
        # Buttons and joysticks are round: one given side sizes the other (never a zero area).
        sized = {'elements': {'j1': {'type': 'joystick', 'width': 220}, 'j2': {'type': 'joystick', 'height': 180},
                              'j3': {'type': 'joystick'}, 'b1': {'type': 'button', 'action': 'jump', 'height': 90},
                              'b2': {'type': 'button', 'action': 'jump', 'width': 100, 'height': 60}}}
        s('patch', data={'hud': None})  # Replace, do not merge
        s('patch', data={'hud': sized})
        rects = {name: e['rect'][2:] for name, e in s.layout().items()}
        assert rects == {'j1': [220, 220], 'j2': [180, 180], 'j3': [240, 240], 'b1': [90, 90], 'b2': [100, 60]}, rects
        s('patch', data={'hud': None})
        s('patch', data={'hud': hud})

        # Validation names the field.
        for bad, text in (({'elements': {'a': {'type': 'dial'}}}, 'hud.elements.a.type'),
                          ({'elements': {'a': {'type': 'text'}}}, 'hud.elements.a.text'),
                          ({'elements': {'a': {'type': 'text', 'text': 'x', 'anchor': 'middle'}}}, 'anchor'),
                          ({'elements': {'a': {'type': 'button'}}}, 'hud.elements.a.action'),
                          ({'elements': {'a': {'type': 'image', 'file': 'none.png'}}}, 'not_found'),
                          ({'theme': 'neon'}, 'hud.theme'),
                          ({'style': {'glow': 1}}, 'hud.style.glow'),
                          ({'style': {'font': 'none.ttf'}}, 'hud.style.font')):
            reply = s('patch', False, data={'hud': bad})
            assert text in reply['error'] or text == reply['code'], (bad, reply)

    # Your own font file works anywhere a font goes.
    fonts = [p for p in (Path(exe).parent / 'headers/fonts/RussoOne.ttf', Path(exe).parent.parent / 'headers/fonts/RussoOne.ttf') if p.exists()]
    if fonts:
        shutil.copy(fonts[0], tmp / 'my.ttf')
        with Session(dict(scene, hud={'style': {'font': 'my.ttf'}, 'elements': {'t': {'type': 'text', 'text': 'Hi'}}})) as s:
            assert s.layout()['t']['rect'][2] > 0

    if gpu:
        def render(s, **args):
            return pixels(base64.b64decode(s('render', inline=True, width=480, height=270, **args)['png']))
        with Session(dict(scene, hud={'elements': {}})) as s:
            empty = render(s)
            assert render(s, hud=False) == empty  # No elements: nothing drawn
        red = {'elements': {'tag': {'type': 'text', 'text': 'RED', 'size': 120, 'anchor': 'center',
                                    'text_color': [1, 0, 0]}}}
        with Session(dict(scene, hud=red, grade={'saturation': 0})) as s:
            drawn, clean = render(s), render(s, hud=False)
            assert drawn != clean
            reds = sum(1 for i in range(0, len(drawn), 4) if drawn[i] > 200 and drawn[i + 1] < 60 and drawn[i + 2] < 60)
            assert reds > 200, reds  # The HUD is drawn after the grade, so it keeps its colour
        for theme in ('clean', 'scifi', 'fantasy', 'cartoon', 'minimal'):
            with Session(dict(scene, hud=dict(hud, theme=theme))) as s:
                assert render(s) != render(s, hud=False), theme
        with Session(scene) as s:
            s('record', file='with', codec='png', frames=1, width=160, height=90)
            s('record', file='without', codec='png', frames=1, width=160, height=90, hud=False)
            assert (tmp / 'with/frame_000001.png').read_bytes() != (tmp / 'without/frame_000001.png').read_bytes()
    # Containers: a menu column with a title and wide buttons, a row, a grid; tapping menu buttons.
    menu = {'theme': 'clean', 'elements': {
        'menu': {'type': 'column', 'anchor': 'center', 'panel': True, 'gap': 20, 'align': 'stretch',
                 'visible': '{paused}'},
        'title': {'type': 'text', 'text': 'Пауза', 'size': 64, 'in': 'menu', 'order': 0, 'align': 'center'},
        'resume': {'type': 'button', 'action': 'resume', 'label': 'Продолжить', 'width': 360, 'height': 90,
                   'in': 'menu', 'order': 1},
        'quit': {'type': 'button', 'action': 'quit', 'label': 'Выход', 'width': 300, 'height': 90,
                 'in': 'menu', 'order': 2},
        'icons': {'type': 'row', 'anchor': 'top_right', 'gap': 8, 'align': 'center'},
        'i1': {'type': 'panel', 'width': 50, 'height': 50, 'in': 'icons', 'order': 2},
        'i2': {'type': 'panel', 'width': 50, 'height': 80, 'in': 'icons', 'order': 1},
        'gone': {'type': 'panel', 'width': 50, 'height': 50, 'in': 'icons', 'visible': False},
        'inv': {'type': 'grid', 'columns': 3, 'gap': 10, 'anchor': 'bottom_left'},
        **{'slot%d' % i: {'type': 'panel', 'width': 60, 'height': 60, 'in': 'inv'} for i in range(5)},
        'jump': {'type': 'button', 'action': 'jump', 'label': 'A'}}}
    scene = {'camera': [0, 5, 10], 'landscape': False, 'vars': {'paused': True, 'resumed': 0},
             'entities': {'floor': floor}, 'hud': menu,
             'triggers': {'go': {'when': 'pressed(resume)', 'actions': [{'set': {'resumed': 'resumed + 1', 'paused': False}}]}}}
    with Session(scene) as s:
        m = s.layout()
        title, resume, quit = m['title']['rect'], m['resume']['rect'], m['quit']['rect']
        # The column: centred on the screen, padded (16 with a panel), 20 apart, stretched to the widest.
        assert m['menu']['rect'] == [1920 / 2 - 196, 1080 / 2 - m['menu']['rect'][3] / 2, 392, m['menu']['rect'][3]], m['menu']
        assert resume[0] == quit[0] == title[0] == m['menu']['rect'][0] + 16 and resume[2] == quit[2] == 360
        assert resume[1] == title[1] + title[3] + 20 and quit[1] == resume[1] + 110 and m['quit']['in'] == 'menu'
        # The row: by order (i2 first), hidden elements take no room, centred across.
        assert m['i2']['rect'][0] < m['i1']['rect'][0] and 'gone' not in m
        assert m['icons']['rect'] == [1920 - 24 - 108, 24, 108, 80] and m['i1']['rect'][1] == 24 + 15
        # The grid: 3 columns, rows below, at the bottom left.
        assert [m['slot%d' % i]['rect'][:2] for i in range(5)] == [[24, 1080 - 24 - 130], [94, 926], [164, 926],
                                                                     [24, 996], [94, 996]], m['slot0']
        # Round buttons stay round; wide ones are hit by their rectangle, not a circle over the neighbours.
        assert s('tap', width=1920, height=1080, x=quit[0] + 150, y=quit[1] - 8)['hit'] is None  # The gap
        assert s('tap', width=1920, height=1080, x=quit[0] + 150, y=quit[1] + 45)['hit'] == {'quit': 1}
        assert s('tap', width=1920, height=1080, x=5, y=5)['hit'] is None
        tapped = s('tap', width=1920, height=1080, x=resume[0] + 5, y=resume[1] + 45)  # Near the end
        assert tapped['hit'] == {'resume': 1}, tapped
        # The tap pressed resume: the trigger ran; paused is false, so the menu and all in it hide.
        assert s('eval', expr='resumed')['value'] == 1 and s('eval', expr='paused')['value'] is False
        assert not {'menu', 'title', 'resume', 'quit'} & set(s.layout()), s.layout().keys()
        s('undo')  # A tap is undone like input
        assert s('eval', expr='paused')['value'] is True
        assert 'controls' not in s('inspect')  # Buttons work without controls; none are saved
    for element, path, words in [
            ({'x': {'type': 'panel', 'in': 'nowhere'}}, 'hud.elements.x.in', 'row, column or grid'),
            ({'p': {'type': 'panel'}, 'x': {'type': 'panel', 'in': 'p'}}, 'hud.elements.x.in', 'row, column or grid'),
            ({'c': {'type': 'column'}, 'x': {'type': 'panel', 'in': 'c', 'anchor': 'top'}}, 'hud.elements.x.anchor',
             'placed by it'),
            ({'a': {'type': 'row', 'in': 'b'}, 'b': {'type': 'row', 'in': 'a'}}, 'hud.elements.a.in', 'circle'),
            ({'x': {'type': 'panel', 'gap': 4}}, 'hud.elements.x.gap', 'only containers'),
            ({'x': {'type': 'row', 'columns': 4}}, 'hud.elements.x.columns', 'only a grid'),
            ({'x': {'type': 'column', 'align': 'middle'}}, 'hud.elements.x.align', 'stretch')]:
        (tmp / 'bad.json').write_text(json.dumps({'camera': [0, 5, 10], 'entities': {}, 'hud': {'elements': element}}),
                                      encoding='utf-8')
        out = json.loads(subprocess.run([exe, 'inspect', 'bad.json'], cwd=tmp, capture_output=True, text=True,
                                        encoding='utf-8').stdout)
        assert not out['ok'] and out['error'].startswith(path + ':') and words in out['error'], (path, out)
print('hud: ok')
