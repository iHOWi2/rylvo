"""Android: packaging an APK (manifest, assets, libraries, signature) and, with --device, playing
it on a connected device or emulator (first frame, picture, a HUD button firing a trigger).

    python3 tests/android.py build/rylvo rylvo-android-runtime.zip [--device]
"""
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import time
import zipfile
import zlib
from pathlib import Path

exe = str(Path(sys.argv[1]).resolve())
runtime = str(Path(sys.argv[2]).resolve())
device = '--device' in sys.argv
root = Path(__file__).resolve().parent.parent


def tool(name):
    home = os.environ.get('ANDROID_HOME') or os.environ.get('ANDROID_SDK_ROOT')
    if home and (Path(home) / 'build-tools').is_dir():
        found = sorted(Path(home, 'build-tools').glob('*/' + name))
        if found:
            return str(found[-1])
    return shutil.which(name) or name


def run(*args, ok=True):
    result = subprocess.run([exe, *args], capture_output=True, text=True, encoding='utf-8', timeout=300)
    reply = json.loads(result.stdout.strip().splitlines()[-1])
    assert reply['ok'] == ok, (args, reply, result.stderr[-800:])
    return reply.get('result') if ok else reply


def pixels(png):
    pos, idat, width, height, kind = 8, b'', 0, 0, 6
    while pos < len(png):
        length, tag = struct.unpack('>I4s', png[pos:pos + 8])
        body = png[pos + 8:pos + 8 + length]
        if tag == b'IHDR':
            width, height, depth, kind = struct.unpack('>IIBB', body[:10])
        elif tag == b'IDAT':
            idat += body
        pos += 12 + length
    channels = 4 if kind == 6 else 3
    raw, stride, out, prev = zlib.decompress(idat), width * channels, [], bytearray(width * channels)
    for y in range(height):
        f, line = raw[y * (stride + 1)], bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for i in range(stride):
            a = line[i - channels] if i >= channels else 0
            b, c = prev[i], prev[i - channels] if i >= channels else 0
            if f == 1: line[i] = (line[i] + a) & 255
            elif f == 2: line[i] = (line[i] + b) & 255
            elif f == 3: line[i] = (line[i] + (a + b) // 2) & 255
            elif f == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        out.append(bytes(line))
        prev = line
    return width, height, channels, b''.join(out)


with tempfile.TemporaryDirectory() as tmp:
    tmp = Path(tmp)
    game = tmp / 'mobile'
    game.mkdir()
    shutil.copy(root / 'examples/mobile.json', game / 'scene.json')
    scene = json.loads((game / 'scene.json').read_text(encoding='utf-8'))

    # Packaging: manifest, assets, libraries (uncompressed, page aligned), signature.
    result = run('build', str(game / 'scene.json'), str(tmp / 'dist'), '--target', 'android', '--runtime', runtime,
                 '--dev')  # The developer channel, tested on the device below
    apk = Path(result['apk'])
    assert apk.name == 'Sky-Harbour.apk' and result['signed'] and result['package'] == scene['game']['id']
    badging = subprocess.run([tool('aapt2'), 'dump', 'badging', str(apk)], capture_output=True, text=True).stdout
    assert f"package: name='{scene['game']['id']}' versionCode='10100' versionName='1.1.0'" in badging, badging
    # aapt2 versions word the SDK line differently (sdkVersion / minSdkVersion).
    assert re.search(r"(min)?[sS]dkVersion:'26'", badging) and "targetSdkVersion:'34'" in badging, badging
    assert "application: label='Sky Harbour'" in badging and "launchable-activity: name='android.app.NativeActivity'" in badging
    assert "uses-gl-es: '0x30000'" in badging and 'native-code:' in badging
    # The launcher icon: generated from the title (no game.icon), in all five densities.
    sizes = {'mdpi': 48, 'hdpi': 72, 'xhdpi': 96, 'xxhdpi': 144, 'xxxhdpi': 192}
    dpi = {'mdpi': 160, 'hdpi': 240, 'xhdpi': 320, 'xxhdpi': 480, 'xxxhdpi': 640}
    for name in sizes:
        assert f"application-icon-{dpi[name]}:'res/mipmap-{name}-v4/ic_launcher.png'" in badging, badging
    table = subprocess.run([tool('aapt2'), 'dump', 'resources', str(apk)], capture_output=True, text=True).stdout
    assert 'resource 0x7f010000 mipmap/ic_launcher' in table and table.count('ic_launcher.png type=PNG') == 5, table
    with zipfile.ZipFile(apk) as z:
        arsc = z.getinfo('resources.arsc')
        with open(apk, 'rb') as f:  # Android 11+ maps it: stored and 4-byte aligned
            f.seek(arsc.header_offset + 26)
            name_len, extra_len = struct.unpack('<HH', f.read(4))
        assert arsc.compress_type == 0 and (arsc.header_offset + 30 + name_len + extra_len) % 4 == 0
        for name, size in sizes.items():
            w, h, _, _ = pixels(z.read(f'res/mipmap-{name}-v4/ic_launcher.png'))
            assert (w, h) == (size, size), (name, w, h)
    verify = subprocess.run([tool('apksigner'), 'verify', '--verbose', str(apk)], capture_output=True, text=True)
    assert verify.returncode == 0 and 'v2 scheme (APK Signature Scheme v2): true' in verify.stdout, verify.stdout + verify.stderr
    with zipfile.ZipFile(apk) as z:
        names = set(z.namelist())
        assert {'AndroidManifest.xml', 'resources.arsc', 'assets/game/scene.json', 'assets/game/files.txt',
                'assets/game/build.txt'} <= names
        assert any(n.startswith('assets/licenses/') for n in names)
        raw = apk.read_bytes()
        for info in z.infolist():
            if info.filename.endswith('librylvo.so'):  # Data offset from the local header (its extra pads)
                length, extra = struct.unpack('<HH', raw[info.header_offset + 26:info.header_offset + 30])
                offset = info.header_offset + 30 + length + extra
                assert info.compress_type == 0 and offset % 16384 == 0, (info.filename, offset)
        shipped = json.loads(z.read('assets/game/scene.json'))
        assert shipped['game']['title'] == 'Sky Harbour'
        assert 'assets/game/dev.txt' in names  # Built with --dev
        listed = z.read('assets/game/files.txt').decode().split()
        assert listed[0] == 'scene.json' and all('assets/game/' + f in names for f in listed)
    # Unsigned packages, and the errors that name what is missing.
    unsigned = run('build', str(game / 'scene.json'), str(tmp / 'plain.apk'), '--target', 'android', '--runtime', runtime,
                   '--unsigned')
    assert not unsigned['signed'] and Path(unsigned['apk']).name == 'plain.apk'
    # Your own icon (here an SVG circle) is fitted into the square: red middle, clear corners.
    (game / 'icon.svg').write_text('<svg xmlns="http://www.w3.org/2000/svg" width="10" height="10">'
                                   '<circle cx="5" cy="5" r="5" fill="#ff0000"/></svg>', encoding='utf-8')
    custom = dict(scene, game=dict(scene['game'], icon='icon.svg'))
    (game / 'custom.json').write_text(json.dumps(custom), encoding='utf-8')
    own = run('build', str(game / 'custom.json'), str(tmp / 'dist' / 'own.apk'), '--target', 'android', '--runtime',
              runtime, '--unsigned')
    with zipfile.ZipFile(own['apk']) as z:
        w, h, channels, data = pixels(z.read('res/mipmap-xxxhdpi-v4/ic_launcher.png'))
        middle, corner = data[(96 * w + 96) * 4:(96 * w + 96) * 4 + 4], data[0:4]
        assert middle[0] > 240 and middle[1] < 20 and middle[3] == 255 and corner[3] == 0, (middle, corner)
    with zipfile.ZipFile(unsigned['apk']) as z:
        assert 'assets/game/dev.txt' not in z.namelist()  # No channel without --dev
    assert 'exists' in run('build', str(game / 'scene.json'), str(tmp / 'plain.apk'), '--target', 'android', '--runtime',
                           runtime, '--unsigned', ok=False)['error']
    assert '--runtime' in run('build', str(game / 'scene.json'), str(tmp / 'x.apk'), '--target', 'android', ok=False)['error']
    no_id = dict(scene, game={'title': 'X'})
    (game / 'noid.json').write_text(json.dumps(no_id))
    assert 'game.id' in run('build', str(game / 'noid.json'), str(tmp / 'y.apk'), '--target', 'android', '--runtime',
                            runtime, ok=False)['error']
    squeezed = tmp / 'squeezed.zip'
    with zipfile.ZipFile(runtime) as src, zipfile.ZipFile(squeezed, 'w', zipfile.ZIP_DEFLATED) as dst:
        for info in src.infolist():
            dst.writestr(info.filename, src.read(info.filename))
    assert 'uncompressed' in run('build', str(game / 'scene.json'), str(tmp / 'z.apk'), '--target', 'android', '--runtime',
                                 str(squeezed), ok=False)['error']

    # On a device: install, play, check the first frame, the picture, and a tap on a HUD button.
    if device:
        adb = tool('adb') if not shutil.which('adb') else 'adb'
        package = scene['game']['id']

        def shell(*args, check=True):
            r = subprocess.run([adb, *args], capture_output=True, timeout=120)
            assert not check or r.returncode == 0, (args, r.stderr[-500:])
            return r.stdout

        shell('install', '-r', str(apk))
        shell('logcat', '-c')
        shell('shell', 'am', 'start', '-n', package + '/android.app.NativeActivity')
        log = ''
        for _ in range(60):
            time.sleep(2)
            log = shell('logcat', '-d', '-s', 'rylvo:*', 'AndroidRuntime:E', 'DEBUG:*').decode(errors='replace')
            if 'first frame' in log or 'Fatal signal' in log or 'cannot' in log:
                break
        print(log[-2000:])
        assert 'first frame' in log and 'Fatal signal' not in log, log[-2000:]
        time.sleep(3)
        width, height, channels, rgb = pixels(shell('exec-out', 'screencap', '-p'))
        colours = {rgb[i:i + 3] for i in range(0, len(rgb), channels * 97)}
        assert len(colours) > 20, len(colours)  # A picture, not a black or blank screen
        # Tap the horn button where the HUD puts it at this screen size; its trigger logs.
        proc = subprocess.run([exe, 'serve', str(game / 'scene.json')], input=json.dumps(
            {'op': 'hud', 'width': width, 'height': height}) + '\n', capture_output=True, text=True)
        layout = {e['name']: e for e in json.loads(proc.stdout)['result']['elements']}
        x, y, w, h = layout['horn']['rect']
        shell('logcat', '-c')
        shell('shell', 'input', 'tap', str(int(x + w / 2)), str(int(y + h / 2)))
        time.sleep(3)
        log = shell('logcat', '-d', '-s', 'rylvo:*').decode(errors='replace')
        print(log[-1000:])
        assert re.search(r'trigger horn press', log), log[-1000:]
        # Still running after input.
        assert shell('shell', 'pidof', package, check=False).strip()

        # The developer channel, through adb forward: status, logic, pause and step, HUD, events.
        def dev(request):
            r = subprocess.run([exe, 'device', '--adb', adb, json.dumps(request)], capture_output=True, text=True,
                               encoding='utf-8', timeout=60)
            reply = json.loads(r.stdout.strip().splitlines()[-1])
            assert reply['ok'], (request, reply, r.stderr[-500:])
            return reply['result']
        status = dev({'op': 'status'})
        assert status['title'] == 'Sky Harbour' and status['width'] == width and status['scene'] == 'scene.json', status
        dev({'op': 'pause'})
        tick = dev({'op': 'status'})['tick']
        time.sleep(1)
        assert dev({'op': 'status'})['tick'] == tick  # Paused on the phone
        assert dev({'op': 'step', 'frames': 30})['tick'] == tick + 30
        assert dev({'op': 'eval', 'expr': 'tick'})['value'] == tick + 30
        assert 'horn' in {e['name'] for e in dev({'op': 'hud'})['elements']}
        assert any(e['trigger'] == 'horn' for e in dev({'op': 'events', 'since': 0})['events'])
        dev({'op': 'resume'})
        time.sleep(1)
        assert dev({'op': 'status'})['tick'] > tick + 30
print('android: ok')
