# Sound · Rylvo 0.15

Sound sources are entities of kind `sound`. They play a file or a synthesized sound, are heard from the camera (quieter with distance, panned left and right), go into recorded videos, play in the desktop viewer, and can be described to an AI with `listen`.

```json
"boom":   {"kind": "sound", "position": [6, 0, -4], "sound": {"synth": {"preset": "explosion"}, "start": 2}},
"music":  {"kind": "sound", "position": [0, 0, 0], "sound": {"file": "audio/theme.ogg", "loop": true, "spatial": false, "volume": 0.4}},
"engine": {"kind": "sound", "position": [0, 0.5, 0], "parent": "boat", "sound": {"synth": {"preset": "engine"}, "loop": true}}
```

| Field | Meaning |
|---|---|
| `file` | WAV, MP3, FLAC or OGG Vorbis (up to 10 minutes, 64 MiB), relative to the scene |
| `synth` | A synthesized sound (below); give either `file` or `synth` |
| `volume` | 0–4 (1) |
| `pitch` | 0.25–4 (1): playback speed and pitch together |
| `loop` | Repeat forever (false) |
| `start`, `end` | Scene seconds when it starts and stops (0, none) |
| `spatial` | true: heard at the entity's position; false: everywhere at full volume (music, ambience) |
| `range` | Metres where it fades out (50); volume also falls as 2 m / distance |

Attach a sound to anything with `parent`; trigger it from a zone with the action `{"sound": {"id": "boom"}}` (restarts it now, optionally for `duration` seconds). Clips are decoded to 48 kHz and count toward the scene's 256 MiB budget.

## Synthesizer

Presets are ready starting points; every field of every layer can be changed, or you can write your own layers from scratch:

```json
"synth": {"preset": "laser", "tune": -5, "stretch": 1.5}
"synth": {"layers": [
  {"wave": "square", "frequency": 196, "frequency_end": 784, "duration": 0.25, "decay": 0.25, "sustain": 0, "duty": 0.3},
  {"wave": "noise", "start": 0.05, "duration": 0.3, "volume": 0.4, "filter": {"type": "bandpass", "cutoff": 3000, "cutoff_end": 800}}],
  "echo": {"delay": 0.12, "feedback": 0.35, "mix": 0.3}}
```

- **Presets:** alarm, beep, click, coin, engine, explosion, footstep, hit, jump, laser, powerup, rain, splash, thunder, wind. `layers` replaces the preset's layers; `volume`, `tune` (semitones), `stretch` (time scale), `seed` (noise) and `echo` apply to all.
- **Layer:** `wave` sine, square, saw, triangle or noise; `frequency` → `frequency_end` (a sweep, exponential or linear `curve`); `start`, `duration`; envelope `attack`, `decay`, `sustain`, `release`; `volume`; `duty` for square waves; `filter` {lowpass, highpass or bandpass, `cutoff` → `cutoff_end`, `resonance`}; `vibrato` {rate Hz, depth semitones}; `tremolo` {rate Hz, depth 0–1}.
- Up to 16 layers and 120 seconds of layer time; the result is at most 30 s. The same spec always gives the same samples.

## Listening (for AI agents)

```json
{"op": "listen", "id": "boom"}
{"op": "listen", "file": "audio/door.wav", "spectrogram": true}
{"op": "listen", "seconds": 3, "save": "mix.wav"}
```

`listen` turns sound into text a language model can use: `category` (impact, explosion / rumble, tone / beep, rising or falling sweep, wind- or rain-like noise, steady hum, rhythmic, speech-like, silence...), a one-line `description`, loudness (`peak_db`, `rms_db`), `attack_ms`, `decay_seconds`, `brightness_hz`, `noisiness` (0 tone – 1 noise), low/mid/high `bands`, `pitch_hz` and `note`, `pitch_movement`, `onsets` (times of hits), `tempo_bpm`, stereo `balance_db` and a 48-character `envelope` sketch. With `seconds` it listens from the camera over the coming seconds on a copy of the world (the session does not move) and lists the `sources` heard: level, side (left, right, centre), whether behind, distance, and whether playing. `spectrogram` adds a 256×96 PNG (time left to right, pitch bottom to top) for models that read images; `save` writes the mix as WAV. `rylvo assets inspect file.wav` does the same for a file.

The words come from signal measurements, not from a trained classifier: they are reliable for loudness, timing, pitch and noisiness, and approximate for categories. "speech-like" is never a transcription.

## Recording and playback

`record` mixes every sound heard from the camera, tick by tick (so a sound started between two video frames is still heard, at the same moment at any frame rate), into the video (AAC; Opus for WebM) or writes `audio.wav` beside PNG frames; `"audio": false` leaves it out. The reply's `audio` lists the sources and the mix's loudness. The desktop viewer (`rylvo play`) plays the scene live when an audio device exists.

## Sound libraries

`rylvo assets search door --type sound` and `rylvo assets fetch freesound:ID` use Freesound (CC0 and CC-BY only; a free API key in `FREESOUND_TOKEN`); credits go to CREDITS.md. Sound packs you download yourself (for example Kenney's CC0 audio packs) are added with `rylvo assets import pack.zip`. See [assets.md](assets.md).
