"""Sound: files, the synthesizer, spatial mixing, listen, recording with a sound track.

    python3 tests/audio.py build/rylvo [--gpu]
"""
import json
import math
import shutil
import struct
import subprocess
import sys
import tempfile
import wave
from pathlib import Path

exe = str(Path(sys.argv[1]).resolve())
gpu = '--gpu' in sys.argv


def tone(path, hz, seconds, rate=44100, channels=1, volume=.5):
    with wave.open(str(path), 'wb') as w:
        w.setnchannels(channels)
        w.setsampwidth(2)
        w.setframerate(rate)
        frames = bytearray()
        for i in range(int(seconds * rate)):
            v = int(volume * 32767 * math.sin(2 * math.pi * hz * i / rate))
            frames += struct.pack('<h', v) * channels
        w.writeframes(bytes(frames))


with tempfile.TemporaryDirectory() as tmp:
    tmp = Path(tmp)
    tone(tmp / 'a440.wav', 440, 1.0)
    tone(tmp / 'stereo.wav', 330, .5, rate=22050, channels=2)
    (tmp / 'garbage.wav').write_bytes(b'not audio at all' * 10)

    class Session:
        def __init__(self, scene):
            (tmp / 'scene.json').write_text(json.dumps(dict({'camera': [0, 2, 10], 'landscape': False}, **scene)))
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
            assert self.proc.wait(timeout=60) == 0

    sound = lambda position, **s: {'kind': 'sound', 'position': position, 'sound': s}
    with Session({'entities': {'tone': sound([0, 0, 0], file='a440.wav'),
                               'wide': sound([0, 0, 0], file='stereo.wav', spatial=False)}}) as s:
        # Files decode at 48 kHz and are described in words and numbers.
        heard = s('listen', id='tone')
        assert abs(heard['duration'] - 1) < .02 and abs(heard['pitch_hz'] - 440) <= 3, heard
        assert heard['note'] == 'A4' and 'tone' in heard['category'], heard
        assert s('listen', id='wide')['channels'] == 2
        assert abs(s('listen', file='a440.wav')['pitch_hz'] - 440) <= 3

        # The synthesizer: presets, overrides and fully custom layers.
        def synth(spec):
            s('place', id='syn', entity=sound([0, 0, 0], synth=spec))  # place replaces; patch would merge
            return s('listen', id='syn', spectrogram=True)
        beep = synth({'preset': 'beep'})
        assert abs(beep['pitch_hz'] - 880) < 10 and beep['spectrogram'].startswith('iVBOR')
        assert abs(synth({'preset': 'beep', 'tune': 12})['pitch_hz'] - 1760) < 20
        custom = synth({'layers': [{'wave': 'triangle', 'frequency': 261.6, 'duration': .6, 'attack': .01,
                                    'release': .1}]})
        assert custom['note'] == 'C4' and custom['category'].startswith('tone'), custom
        layered = synth({'layers': [{'wave': 'triangle', 'frequency': 261.6, 'duration': .6},
                                    {'wave': 'noise', 'start': .7, 'duration': .2, 'volume': .3,
                                     'filter': {'type': 'highpass', 'cutoff': 4000}}],
                         'echo': {'delay': .2, 'feedback': .3, 'mix': .2}})
        assert layered['duration'] > custom['duration'] + .5, layered
        assert 'impact' in synth({'preset': 'hit'})['category']
        assert synth({'preset': 'explosion'})['category'] == 'explosion / rumble'
        assert synth({'preset': 'laser'})['pitch_movement'] == 'falling'
        assert synth({'preset': 'jump'})['pitch_movement'] == 'rising'
        assert 'noise' in synth({'preset': 'rain'})['category']
        assert synth({'preset': 'coin'}) == synth({'preset': 'coin'})  # Deterministic

        # Validation names the field.
        for entity, code, text in (
                (sound([0, 0, 0]), 'invalid_field', 'either file'),
                (sound([0, 0, 0], file='a440.wav', synth={'preset': 'beep'}), 'invalid_field', 'either file'),
                (sound([0, 0, 0], synth={'preset': 'kazoo'}), 'invalid_field', 'synth.preset'),
                (sound([0, 0, 0], synth={'layers': [{'wave': 'sine', 'shape': 1}]}), 'invalid_field', 'layers[0].shape'),
                (sound([0, 0, 0], synth={'layers': [{'wave': 'sine', 'duration': 30}] * 5}), 'limit', '120 seconds'),
                (sound([0, 0, 0], file='missing.wav'), 'not_found', 'missing'),
                (sound([0, 0, 0], file='garbage.wav'), 'asset_error', 'not a WAV'),
                (sound([0, 0, 0], file='a440.wav', volume=9), 'invalid_field', 'sound.volume'),
                ({'kind': 'box', 'position': [0, 0, 0], 'sound': {'file': 'a440.wav'}}, 'invalid_field', 'only entities'),
                (dict(sound([0, 0, 0], file='a440.wav'), body={}), 'invalid_field', 'not solid')):
            reply = s('place', False, id='bad', entity=entity)
            assert reply['code'] == code and text in reply['error'], (entity, reply)

        # Saved elsewhere, file paths are rebased.
        (tmp / 'out').mkdir()
        s('save', file='out/copy.json')
        assert json.loads((tmp / 'out/copy.json').read_text())['entities']['tone']['sound']['file'] == '../a440.wav'

    # Spatial hearing: a source on the right is heard on the right, far sources are quieter.
    with Session({'entities': {'right': sound([8, 2, 10], file='a440.wav', loop=True),
                               'far': sound([-40, 2, -20], file='a440.wav', loop=True, range=200),
                               'late': sound([0, 2, 0], synth={'preset': 'beep'}, start=30)}}) as s:
        heard = s('listen', seconds=1, save='mix.wav')
        sources = {x['id']: x for x in heard['sources']}
        assert sources['right']['side'] == 'right' and sources['far']['side'] == 'left'
        assert sources['right']['level_db'] > sources['far']['level_db'] + 10
        assert sources['late']['playing'] is False
        assert heard['balance_db'] > 3 and (tmp / 'mix.wav').read_bytes()[:4] == b'RIFF'
        assert s('inspect')['tick'] == 0  # Listening never moves the world
        # Behind the camera is reported as behind.
        s('patch', data={'entities': {'right': {'position': [0, 2, 20]}}})
        assert {x['id']: x for x in s('listen', seconds=.5)['sources']}['right']['behind'] is True

    # A trigger restarts a sound when something enters its zone.
    with Session({'entities': {'ball': {'kind': 'box', 'position': [0, 6, 0], 'scale': .3, 'body': {}},
                               'ding': sound([0, 0, 0], synth={'preset': 'coin'}, start=1000)},
                  'triggers': {'bell': {'zone': {'center': [0, 3, 0], 'radius': 1},
                                        'actions': [{'sound': {'id': 'ding'}}]}}}) as s:
        fired = s('step', frames=90)['triggers']
        assert fired and abs(s('inspect', id='ding')['sound']['start'] - fired[0]['tick'] / 60) < 1e-9

    # Silence is described as silence.
    with Session({'entities': {}}) as s:
        assert s('listen', seconds=.5)['category'] == 'silence'

    # The CLI inspects audio files.
    info = json.loads(subprocess.run([exe, 'assets', 'inspect', str(tmp / 'a440.wav')], capture_output=True,
                                     text=True).stdout)['result']
    assert info['note'] == 'A4' and info['channels'] == 1

    # Compressed formats decode too (files made with ffmpeg when it is installed).
    if shutil.which('ffmpeg'):
        for ext in ('mp3', 'flac', 'ogg'):
            codec = ['-c:a', 'libvorbis'] if ext == 'ogg' else []
            subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', str(tmp / 'a440.wav'), *codec, str(tmp / f'a440.{ext}')],
                           check=True)
            got = json.loads(subprocess.run([exe, 'assets', 'inspect', str(tmp / f'a440.{ext}')],
                                            capture_output=True, text=True).stdout)
            assert got['ok'] and abs(got['result']['pitch_hz'] - 440) <= 4, (ext, got)

    # Recording mixes the sound track into the video, or beside PNG frames.
    if gpu:
        with Session({'entities': {'boom': sound([2, 1, 0], synth={'preset': 'explosion'}, start=.2)}}) as s:
            result = s('record', file='take', codec='png', frames=30, fps=30, width=32, height=18)
            assert result['audio']['sources'] == ['boom'] and (tmp / 'take' / 'audio.wav').exists()
            result = s('record', file='quiet', codec='png', frames=5, fps=30, width=32, height=18, audio=False)
            assert result['audio'] is False and not (tmp / 'quiet' / 'audio.wav').exists()
            if shutil.which('ffmpeg') and shutil.which('ffprobe'):
                s('record', file='clip.mp4', frames=30, fps=30, width=64, height=36)
                streams = subprocess.run(['ffprobe', '-v', 'error', '-show_entries', 'stream=codec_type', '-of',
                                          'csv=p=0', str(tmp / 'clip.mp4')], capture_output=True, text=True).stdout
                assert streams.split() == ['video', 'audio'], streams
                assert not [p for p in tmp.iterdir() if 'rylvo-audio' in p.name or 'rylvo-mux' in p.name]
print('audio: ok')
