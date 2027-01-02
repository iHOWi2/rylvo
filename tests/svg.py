"""SVG: HUD images and button icons (sharp at any size, tinted), material textures, errors.

    python3 tests/svg.py build/rylvo [--gpu]
"""
import base64
import json
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

exe = str(Path(sys.argv[1]).resolve())
gpu = '--gpu' in sys.argv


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
    return b''.join(out), width


NS = 'xmlns="http://www.w3.org/2000/svg"'
with tempfile.TemporaryDirectory() as tmp:
    tmp = Path(tmp)
    (tmp / 'ui').mkdir()
    (tmp / 'ui/circle.svg').write_text(f'<svg {NS} width="64" height="64" viewBox="0 0 64 64">'
                                       '<circle cx="32" cy="32" r="30" fill="#ff0000"/></svg>')
    (tmp / 'ui/wide.svg').write_text(f'<svg {NS} viewBox="0 0 200 50"><rect width="200" height="50" fill="#0000ff"/></svg>')
    (tmp / 'ui/jump.svg').write_text(f'<svg {NS} viewBox="0 0 64 64"><path d="M8 56 L32 8 L56 56 Z" fill="#ffffff"/></svg>')
    (tmp / 'ui/stripes.svg').write_text(
        f'<svg {NS} viewBox="0 0 8 8"><defs><linearGradient id="g"><stop offset="0" stop-color="#ff0"/>'
        '<stop offset="1" stop-color="#f0f"/></linearGradient></defs><rect width="8" height="8" fill="url(#g)"/>'
        '<rect width="8" height="2" y="3" fill="#000"/></svg>')
    (tmp / 'ui/nosize.svg').write_text('<svg></svg>')
    (tmp / 'ui/empty.svg').write_text(f'<svg {NS} width="10" height="10"></svg>')

    class Session:
        def __init__(self, scene, file='scene.json'):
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

    base = {'camera': [0, 3, 10], 'landscape': False, 'sun': .4,
            'entities': {'floor': {'kind': 'model', 'asset': 'builtin:plane', 'position': [0, .2, 0], 'scale': 40}}}
    hud = {'elements': {
        'dot': {'type': 'image', 'file': 'ui/circle.svg', 'anchor': 'center', 'width': 400},
        'banner': {'type': 'image', 'file': 'ui/wide.svg', 'anchor': 'top', 'height': 50},
        'jump': {'type': 'button', 'action': 'jump', 'icon': 'ui/jump.svg', 'tint': [0, 1, 0]}}}
    with Session(dict(base, hud=hud)) as s:
        layout = {e['name']: e for e in s('hud', width=1920, height=1080)['elements']}
        assert layout['dot']['rect'][2:] == [400, 400] and layout['banner']['rect'][2:] == [200, 50], layout
        # Errors name the field.
        for element, text in (({'type': 'image', 'file': 'ui/nosize.svg'}, 'not an SVG'),
                              ({'type': 'image', 'file': 'ui/empty.svg'}, 'not an SVG'),
                              ({'type': 'text', 'text': 'x', 'icon': 'ui/jump.svg'}, 'icons go on buttons'),
                              ({'type': 'button', 'action': 'jump', 'icon': 'ui/none.svg'}, 'missing file')):
            reply = s('patch', False, data={'hud': {'elements': {'bad': element}}})
            assert text in reply['error'] and 'hud.elements.bad' in reply['error'], (element, reply)
        (tmp / 'out').mkdir()
        s('save', file='out/scene.json')
        saved = json.loads((tmp / 'out/scene.json').read_text())
        assert saved['hud']['elements']['jump']['icon'] == '../ui/jump.svg'
        # SVG material textures.
        s('place', id='crate', entity={'kind': 'model', 'asset': 'builtin:cube', 'position': [0, .2, 0],
                                       'material': {'albedo': 'ui/stripes.svg'}})
        assert 'not an SVG' in s('place', False, id='bad', entity={
            'kind': 'model', 'asset': 'builtin:cube', 'position': [2, .2, 0], 'material': {'albedo': 'ui/nosize.svg'}})['error']

    if gpu:
        def render(s, w=480, h=270, **args):
            return pixels(base64.b64decode(s('render', inline=True, width=w, height=h, **args)['png']))
        with Session(dict(base, hud=hud)) as s:
            (img, w) = render(s, 1920, 1080)
            at = lambda x, y: img[(y * w + x) * 4:(y * w + x) * 4 + 3]
            red = at(960, 540)
            assert red[0] > 200 and red[1] < 50 and red[2] < 50, red
            corner = at(960 - 195, 540 - 195)  # Inside the element, outside the circle
            assert not (corner[0] > 200 and corner[1] < 50), corner
            # Sharp edge: at most 3 partly red pixels across the circle's edge at 1080p.
            row = [at(x, 540) for x in range(960 - 200, 960 - 170)]
            partial = [p for p in row if 40 < p[0] - max(p[1], p[2]) < 200]
            assert len(partial) <= 3, partial
            greens = sum(1 for i in range(0, len(img), 4) if img[i + 1] > 180 and img[i] < 80 and img[i + 2] < 80)
            assert greens > 300, greens  # The white icon is tinted green
        with Session(dict(base, entities=dict(base['entities'], crate={
                'kind': 'model', 'asset': 'builtin:cube', 'position': [0, .2, 5], 'scale': 2,
                'material': {'albedo': 'ui/stripes.svg'}}))) as s:
            striped, _ = render(s)
            s('patch', data={'entities': {'crate': {'material': {'albedo': None, 'color': [1, 1, 1]}}}})
            plain, _ = render(s)
            assert striped != plain
print('svg: ok')
