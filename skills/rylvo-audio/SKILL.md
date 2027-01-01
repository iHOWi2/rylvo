---
name: rylvo-audio
description: Add and check sound in Rylvo - sound entities from files (WAV, MP3, FLAC, OGG) or the built-in synthesizer (presets or fully custom layers), spatial mixing, trigger-played sounds, sound tracks in recorded videos, Freesound downloads, and listen to describe any sound in words. Use whenever a scene or video needs sound or you need to know what something sounds like.
---

# Sound in Rylvo

## Place a sound
```json
{"op": "place", "id": "boom", "entity": {"kind": "sound", "position": [5, 0, -3],
  "sound": {"synth": {"preset": "explosion"}, "start": 1.5}}}
```
- Files: `"sound": {"file": "audio/door.ogg"}`. Music/ambience: `"spatial": false, "loop": true`.
- `volume`, `pitch`, `start`/`end` (scene seconds), `range` (fade-out metres).
- Attach to a mover with `parent`; play from a trigger: `{"sound": {"id": "boom"}}`.

## Make your own sound
Presets: alarm, beep, click, coin, engine, explosion, footstep, hit, jump, laser, powerup, rain, splash, thunder, wind. Tweak with `tune`, `stretch`, `volume`, `echo`, or write `layers`:
```json
{"layers": [{"wave": "saw", "frequency": 880, "frequency_end": 110, "duration": 0.4, "decay": 0.4, "sustain": 0,
             "filter": {"type": "lowpass", "cutoff": 6000, "cutoff_end": 500}}]}
```
Waves: sine, square, saw, triangle, noise. Envelope: attack, decay, sustain, release. Filter: lowpass/highpass/bandpass with sweep. Vibrato, tremolo.

## Hear it
- `{"op": "listen", "id": "boom"}`: category, description, loudness, pitch/note, attack/decay, onsets, tempo.
- `{"op": "listen", "seconds": 3}`: what the camera hears next (sources with level, side, distance); the world does not move.
- `"spectrogram": true` adds an image; `"save": "mix.wav"` writes the mix.
Check before recording: is the important sound the loudest source? Is it on the expected side? Peak below -1 dBFS?

## Record
`record` puts the mix into the video automatically (`"audio": false` to skip); PNG takes get `audio.wav`.

## Libraries
`rylvo assets search "door slam" --type sound` then `rylvo assets fetch freesound:ID` (needs FREESOUND_TOKEN; CC0/CC-BY; credits in CREDITS.md). Over MCP: asset_search with type sound, asset_fetch.
