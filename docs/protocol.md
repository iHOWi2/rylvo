# Rylvo 0.1 · local agent protocol

`rylvo serve SCENE` reads UTF-8 JSON objects from stdin until EOF. One line in, one line out, in order. The renderer is initialized on first capture. Paths are relative to the process working directory. `save` and `render` write to the given path, replacing an existing file; use a dedicated output directory.

Success: `{"ok":true,"result":...}`. Failure: `{"ok":false,"error":"..."}`. A malformed request does not terminate the session. One-shot CLI errors also have a nonzero exit status.

| JSON `op` | Request fields | CLI equivalent | Result |
|---|---|---|---|
| `inspect` | optional `id` | `inspect SCENE [id]` | Normalized scene or one entity |
| `patch` | `data` | `patch SCENE PATCH_FILE OUT` | Tick and entity count |
| `step` | `frames` (0–36000) | `step SCENE FRAMES OUT` | Tick and entity count |
| `save` | `file` | session only | Tick and entity count |
| `render` | `file`, optional `width`, `height` | `render SCENE PNG [W H]` | File, renderer and frame statistics |
| `bench` | `frames` (1–3600), optional `width`, `height` | `bench SCENE FRAMES [W H]` | Renderer and timing statistics |

`patch` applies JSON Merge Patch to a copy of the current snapshot, then validates before committing. Arrays replace whole arrays. Use `null` to remove an entity. Example:

```json
{"op":"patch","data":{"entities":{"stone":null,"marker":{"kind":"box","position":[1,0,2],"color":[1,0.2,0.1]}}}}
```

## Scene format

```json
{"camera":[0,2,8],"landscape":false,"entities":{"pine":{"kind":"pine","position":[0,0,0],"scale":3}}}
```

- `camera`: required XYZ position (±10,000, Y ≥ 0.1). Y is up. Water is at Y=0. `yaw` defaults to 0° (toward −Z), positive toward +X, range ±360°.
- `sun`: horizontal direction relative to −Z (−1 to 1). `seed`: integer 0–1,000,000. `landscape` toggles surrounding mountains and forest, default true.
- `tick`: integer 0–100,000,000. Each step advances 1/60 second. Loading a tick restores time; positions in a snapshot are already evaluated.
- `entities`: required object, up to 512 names of 1–64 bytes each. Each has a `kind` (`box`, `pine`, `rock`, `tower`, `boat`, `island`), required `position` (XYZ ±10,000), optional `scale` (0.01–100), `velocity` (XYZ units/s ±100 per axis) and `color` (RGB multipliers 0–1). Maximum 48 islands.
- The simulation integrates constant velocity. A step outside the world bounds is rejected. There are no collisions yet.

## Measurements

Default output is 1280×720. Each dimension is 16–4096 pixels, up to 8,388,608 pixels total. `triangles` counts submitted scene geometry once, excluding the second reflection pass. `bench` steps a copy of the scene and leaves the session unchanged. `mean_ms` measures wall time per offscreen frame after one warm-up frame, with GPU synchronization at the boundaries of the batch. It excludes readback, PNG encoding and presentation.
