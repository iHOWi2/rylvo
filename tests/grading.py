"""Colour grading and lens effects: validation, keyframes, LUTs and the rendered result.

    python3 tests/grading.py build/rylvo [--gpu]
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
cove = json.loads((Path(__file__).resolve().parent.parent / 'examples' / 'cove.json').read_text())


def pixels(png):
    pos, idat, width, height = 8, b'', 0, 0
    while pos < len(png):
        length, kind = struct.unpack('>I4s', png[pos:pos + 8])
        data = png[pos + 8:pos + 8 + length]
        if kind == b'IHDR':
            width, height = struct.unpack('>II', data[:8])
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


def stats(px):
    n = len(px) // 4
    mean = sum(px[i] + px[i + 1] + px[i + 2] for i in range(0, len(px), 4)) / (3 * n)
    chroma = sum(max(px[i:i + 3]) - min(px[i:i + 3]) for i in range(0, len(px), 4)) / n
    return mean, chroma


def difference(a, b):
    return max(abs(x - y) for x, y in zip(a, b))


def cube(path, size, f):
    lines = [f'LUT_3D_SIZE {size}']
    for b in range(size):
        for g in range(size):
            for r in range(size):
                lines.append('%f %f %f' % f(r / (size - 1), g / (size - 1), b / (size - 1)))
    Path(path).write_text('TITLE "test"\n' + '\n'.join(lines) + '\n')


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

        def image(self):
            return pixels(base64.b64decode(self('render', inline=True, width=160, height=90)['png']))

        def __enter__(self):
            return self

        def __exit__(self, *exc):
            self.proc.stdin.close()
            assert self.proc.wait(timeout=30) == 0

    cube(tmp / 'identity.cube', 2, lambda r, g, b: (r, g, b))
    cube(tmp / 'invert.cube', 17, lambda r, g, b: (1 - r, 1 - g, 1 - b))
    (tmp / 'broken.cube').write_text('LUT_3D_SIZE 2\n0 0 0\n')
    (tmp / 'flat.cube').write_text('LUT_1D_SIZE 4\n')

    with Session(cove) as s:
        # Validation: every field has a range and the errors name the field.
        for grade, code, text in (({'saturation': 5}, 'invalid_field', 'grade.saturation'),
                                  ({'sparkle': 1}, 'invalid_field', 'grade.sparkle'),
                                  ({'preset': 'teal'}, 'invalid_field', 'grade.preset'),
                                  ({'shadow_tint': [1, 1]}, 'invalid_field', 'grade.shadow_tint'),
                                  ({'lut': 'missing.cube'}, 'not_found', 'grade.lut'),
                                  ({'lut': 'broken.cube'}, 'asset_error', 'size^3'),
                                  ({'lut': 'flat.cube'}, 'asset_error', '1D')):
            reply = s('patch', False, data={'grade': grade})
            assert reply['code'] == code and text in reply['error'], (grade, reply)
        bad_key = s('patch', False, data={'animation': {'environment': [{'time': 0, 'grade': {'lut': 1}}]}})
        assert 'animation.environment[0].grade.lut' in bad_key['error'], bad_key
        s('patch', data={'grade': {'preset': 'cinematic', 'exposure': .3, 'lut': 'identity.cube'}})
        assert s('inspect')['grade'] == {'preset': 'cinematic', 'exposure': .3, 'lut': 'identity.cube'}
        (tmp / 'out').mkdir()
        s('save', file='out/graded.json')
        assert json.loads((tmp / 'out/graded.json').read_text())['grade']['lut'] == '../identity.cube'
        s('undo')
        assert 'grade' not in s('inspect')

    if gpu:
        with Session(cove) as s:
            plain = s.image()
            s('patch', data={'grade': {}})
            assert s.image() == plain  # A neutral grade changes nothing
            s('patch', data={'grade': {'lut': 'identity.cube'}})
            assert difference(s.image(), plain) <= 2
            s('patch', data={'grade': {'lut': 'invert.cube'}})
            inverted = s.image()
            assert all(abs(inverted[i] + plain[i] - 255) <= 6 for i in range(0, len(plain), 4)), 'LUT inverts'
            s('patch', data={'grade': {'lut': 'invert.cube', 'lut_strength': 0}})
            assert difference(s.image(), plain) <= 2
            base_mean, base_chroma = stats(plain)
            checks = [({'saturation': 0}, lambda m, c: c == 0),
                      ({'saturation': 1.8}, lambda m, c: c > base_chroma * 1.4),
                      ({'exposure': 1}, lambda m, c: m > base_mean + 15),
                      ({'exposure': -1}, lambda m, c: m < base_mean - 15),
                      ({'contrast': 1.6}, lambda m, c: True),
                      ({'bloom': 1.5, 'bloom_threshold': .3}, lambda m, c: m > base_mean + 3),
                      ({'vignette': 1}, lambda m, c: m < base_mean - 10),
                      ({'preset': 'noir'}, lambda m, c: c == 0),
                      ({'fade': 1}, lambda m, c: True)]
            for grade, ok in checks:
                s('patch', data={'grade': None})
                s('patch', data={'grade': grade})
                image = s.image()
                assert image != plain and ok(*stats(image)), (grade, stats(image), base_mean, base_chroma)
            # Warm is redder than cool.
            def red_minus_blue(grade):
                s('patch', data={'grade': None})
                s('patch', data={'grade': grade})
                px = s.image()
                return sum(px[i] - px[i + 2] for i in range(0, len(px), 4))
            assert red_minus_blue({'temperature': .8}) > red_minus_blue({'temperature': -.8})
            # Grain changes from frame to frame; the rest of the grade does not.
            s('patch', data={'grade': None})
            s('patch', data={'grade': {'grain': .5}})
            first = s.image()
            s('step', frames=1)
            assert s.image() != first

        # Keyframed grade: saturation falls from 1 to 0 over one second.
        keyed = dict(cove, animation={'environment': [{'time': 0, 'grade': {'saturation': 1}},
                                                      {'time': 1, 'grade': {'saturation': 0}}]})
        with Session(keyed) as s:
            assert stats(s.image())[1] > 5
            s('step', frames=60)
            assert stats(s.image())[1] == 0
            # Recorded frames are graded the same way.
            s('record', file='frames', codec='png', frames=1, width=64, height=36)
            frame = pixels((tmp / 'frames' / 'frame_000001.png').read_bytes())
            assert stats(frame)[1] == 0
print('grading: ok')
