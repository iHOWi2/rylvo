---
name: rylvo-effects
description: Add smoke, steam, fire, sparks, splashes, dust, fountains, rain, snow, fog, wind and waves to Rylvo scenes. Use for atmosphere, weather, explosions, campfires, chimneys, storms or any particle effect.
---

# Effects and weather in Rylvo

## Particle effects
An effect is an entity of kind `effect`. Particles leave along the entity's up axis (turn it with `rotation`); `scale` multiplies sizes and distances; `color` tints.
```json
"campfire": {"kind": "effect", "position": [0, 0.2, 0], "effect": {"type": "fire"}},
"chimney":  {"kind": "effect", "position": [4, 6, -2], "effect": {"type": "smoke", "rate": 12}},
"impact":   {"kind": "effect", "position": [2, 0, 1], "effect": {"type": "splash", "start": 3.2}}
```
Presets: `smoke`, `steam`, `fire`, `sparks`, `splash` (one burst), `dust`, `fountain`. Override any of: `rate` (per second), `lifetime`, `size` (radius or [start, end]), `speed`, `spread` (cone degrees), `gravity` (m/s2, negative falls), `drag`, `color` (RGB or [start, end]), `opacity`, `glow` (1 adds light), `turbulence`, `wind` (how much weather wind pushes), `start`/`end` (scene seconds), `burst` (count released at once). Keep `rate x lifetime <= 4096`.

## Weather
```json
"weather": {"rain": 0.6, "snow": 0, "fog": 0.3, "waves": 2, "wind": [4, -1]}
```
`rain`/`snow` fall around the camera; `fog` 0 to 1 thickens and greys the distance; `waves` 0 (mirror calm) to 3 (storm); `wind` [x, z] m/s drifts rain, snow and particles. Key `rain`, `snow`, `fog` and `waves` in `animation.environment` for a storm that builds.

## How it behaves
- Particles are a pure function of time: deterministic, exact at every video frame, and unaffected by undo or checkpoints.
- Moving emitters leave trails: particles start where the emitter was when they were born (velocity or animation track).
- Effects are not solid: raycasts, physics and `ground` ignore them. Particles that fall below the water vanish.
- `look` lists each effect with its particle count, how many are on screen and their pixel box, plus the weather.
- Splashes for impacts: read `contacts` from `step` and place a `splash` effect with `start` at the contact time and point.

## Tips
- Fire looks best with a little smoke above it: a `fire` plus a `smoke` 0.5 m higher.
- Rain reads better with some `fog`, lower `daylight` and `waves` around 2.
- Check with `look` that the effect is visible, then `render inline` a frame before recording.
