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
        assert request('inspect') == start
        request('step', False, frames=-1)
        request('step', False, frames=1.5)
        request('step', frames=60)
        final = request('inspect', id='skiff')['position']
        assert abs(final[0] + 2.22) < 0.0001
        request('save', file='next.json')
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
        proc.stdin.close()
        assert proc.wait(timeout=10) == 0
    output = subprocess.check_output([exe, 'inspect', 'next.json', 'skiff'], cwd=tmp)
    assert json.loads(output)['result']['position'] == final
    bad = subprocess.run([exe, 'step', scene, '-1', 'bad.json'], cwd=tmp, capture_output=True)
    assert bad.returncode and not json.loads(bad.stdout)['ok']
    assert not (Path(tmp) / 'bad.json').exists()
