# Effects and weather

## Particle effects

Effects are entities of kind `effect`:

```json
{"kind": "effect", "position": [0, 0.2, 0], "effect": {"type": "fire"}}
```

| Preset | Look |
|---|---|
| `smoke` | grey, rising, spreading, drifting with the wind |
| `steam` | white, quick, fading |
| `fire` | glowing yellow to red flames |
| `sparks` | glowing points thrown up and falling |
| `splash` | one burst of droplets (`burst: 120`) |
| `dust` | low brown puffs |
| `fountain` | a jet of water falling back |

Every preset value can be overridden: `rate`, `lifetime`, `size` (radius or `[start, end]`), `speed`, `spread`, `gravity`, `drag`, `color` (RGB or `[start, end]`), `opacity`, `glow`, `turbulence`, `wind`, `start`, `end` and `burst`. The emitter's `rotation` turns the launch direction (its up axis), `scale` multiplies sizes and distances and `color` tints the particles. At most 4096 particles live per effect (`rate x lifetime`, or `burst`).

**Stateless.** Each particle's position is computed from the scene, the emitter and the time, with a hash of the entity id for randomness. Effects are therefore deterministic, exact at every recorded frame, identical after undo or restore, and cost nothing between frames. Moving emitters (velocity or animation tracks) leave trails because each particle starts where the emitter was when it was born.

**Not solid.** Physics, raycasts, `pick` and `ground` ignore effects. `look` reports them separately: `{"id", "type", "particles", "visible", "bbox"}`.

**Rendering.** Particles are soft camera-facing sprites drawn after the water and sky, hidden by nearer geometry, reflected in the water and sorted back to front. Glowing particles (fire, sparks) add light; others cover.

## Weather

```json
"weather": {"rain": 0.6, "snow": 0, "fog": 0.3, "waves": 2, "wind": [4, -1]}
```

| Field | Range | Effect |
|---|---|---|
| `rain` | 0 to 1 | streaks falling around the camera |
| `snow` | 0 to 1 | drifting flakes around the camera |
| `fog` | 0 to 1 | thicker, greyer distance fog on land, water and sky |
| `waves` | 0 to 3 | wave strength: 0 is a mirror, 1 the default, 3 a storm |
| `wind` | [x, z] m/s | drifts rain, snow and effect particles |

`rain`, `snow`, `fog` and `waves` can be keyed in `animation.environment`. With the defaults (no rain, snow or fog, waves 1) frames are identical to earlier versions.

`examples/storm.json` builds a storm over a lighthouse with a beacon fire, chimney smoke and a splash:

```sh
rylvo record examples/storm.json storm.mp4 8 1920 1080 30
```
