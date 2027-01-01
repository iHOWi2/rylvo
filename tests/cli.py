"""Exercise the public agent protocol with no Python packages."""
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

exe, scene = map(lambda p: str(Path(p).resolve()), sys.argv[1:3])
with tempfile.TemporaryDirectory() as tmp:
    with subprocess.Popen([exe, 'serve', scene], cwd=tmp, text=True,
                          stdin=subprocess.PIPE, stdout=subprocess.PIPE) as proc:
        def request(op, ok=True, **args):
            print(json.dumps(dict(op=op, **args)), file=proc.stdin, flush=True)
            result = json.loads(proc.stdout.readline())
            assert result['ok'] == ok, result
            return result.get('result')

        start = request('inspect')
        request('patch', False, data={'seed': 88, 'entities': {'bad': {'kind': 'oak'}}})
        request('patch', False, data={'fov': 19})
        request('patch', False, data={'daylight': 1.1})
        assert request('inspect') == start
        request('patch', data={'daylight': 0.75, 'fov': 38})
        request('step', False, frames=-1)
        request('step', False, frames=1.5)
        request('step', frames=60)
        final = request('inspect', id='skiff')['position']
        assert abs(final[0] + 2.22) < 0.0001
        request('save', file='next.json')
        if '--gpu' in sys.argv:
            before = request('inspect')
            request('bench', frames=10, width=320, height=180)
            assert request('inspect') == before
        request('patch', data={'entities': {'skiff': None}})
        request('inspect', False, id='skiff')
        request('render', False, file='bad.png', width=100000)
        if '--gpu' in sys.argv:
            for seed in (1, 2):
                request('patch', data={'seed': seed})
                request('render', file=f'{seed}.png', width=320, height=180)
            a, b = [(Path(tmp) / f'{i}.png').read_bytes() for i in (1, 2)]
            assert a[:8] == b'\x89PNG\r\n\x1a\n' and a != b
            assert struct.unpack('>II', a[16:24]) == (320, 180)
            # A camera-only update must match a full rebuild, including the reflection.
            def capture():
                request('render', file='view.png', width=320, height=180)
                return (Path(tmp) / 'view.png').read_bytes()

            for change in ({'fov': 60}, {'yaw': 32}, {'sun': -0.4, 'daylight': 0}):
                request('patch', data=change)
                cached = capture()
                request('patch', data={'seed': 2})
                assert cached == capture()
            for width in (320, 512):
                stats = request('bench', frames=17, width=width, height=180)
                assert 0 < stats['submitted_triangles'] < stats['triangles']
                assert 1 <= stats['samples'] <= 4 and stats['mean_ms'] > 0
            assert cached == capture()
            before = request('inspect')
            stats = request('bench', frames=17, width=320, height=180, sweep=True)
            assert stats['sweep'] and request('inspect') == before and capture() == cached

            # A box straight ahead should disappear below the image when the eye rises.
            objects = {key: None for key in before['entities']}
            objects['marker'] = {'kind': 'box', 'position': [0, 0, -5]}
            request('patch', data={'entities': objects, 'landscape': False, 'yaw': 0,
                                   'camera': [0, 1, 0]})
            assert request('bench', frames=1, width=160, height=90)['submitted_triangles'] > 0
            request('patch', data={'camera': [0, 30, 0]})
            assert request('bench', frames=1, width=160, height=90)['submitted_triangles'] == 0
        proc.stdin.close()
        assert proc.wait(timeout=10) == 0
    output = subprocess.check_output([exe, 'inspect', 'next.json', 'skiff'], cwd=tmp)
    assert json.loads(output)['result']['position'] == final
    saved = json.loads((Path(tmp) / 'next.json').read_text())
    assert saved['daylight'] == 0.75 and saved['fov'] == 38
    bad = subprocess.run([exe, 'step', scene, '-1', 'bad.json'], cwd=tmp, capture_output=True)
    assert bad.returncode and not json.loads(bad.stdout)['ok']
    assert not (Path(tmp) / 'bad.json').exists()
