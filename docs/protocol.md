# Rylvo 0.2 · local agent protocol

`rylvo serve SCENE` reads UTF-8 JSON objects from stdin until EOF. One line in, one line out, in order. The renderer is initialized on first capture. Paths are relative to the process working directory. `save` and `render` write to the given path, replacing an existing file; use a dedicated output directory.

Success: `{"ok":true,"result":...}`. Failure: `{"ok":false,"error":"..."}`. A malformed request does not terminate the session. One-shot CLI errors also have a nonzero exit status.

| JSON `op` | Request fields | CLI equivalent | Result |
|---|---|---|---|
| `inspect` | optional `id` | `inspect SCENE [id]` | Normalized scene or one entity |
| `patch` | `data` | `patch SCENE PATCH_FILE OUT` | Tick and entity count |
| `step` | `frames` (0–36000) | `step SCENE FRAMES OUT` | Tick and entity count |
| `save` | `file` | session only | Tick and entity count |
| `render` | `file`, optional `width`, `height` | `render SCENE PNG [W H]` | File, renderer and frame statistics |
| `bench` | `frames` (1–3600), optional `width`, `height`, `sweep` | `bench SCENE FRAMES [W H]` | Renderer and timing statistics |

`patch` applies JSON Merge Patch to a copy of the current snapshot, then validates before committing. Arrays replace whole arrays. Use `null` to remove an entity. Example:

```json
{"op":"patch","data":{"entities":{"stone":null,"marker":{"kind":"box","position":[1,0,2],"color":[1,0.2,0.1]}}}}
```

## Scene format

```json
{"camera":[0,2,8],"landscape":false,"entities":{"pine":{"kind":"pine","position":[0,0,0],"scale":3}}}
```

- `camera`: required XYZ position (±10,000, Y ≥ 0.1). Y is up. Water is at Y=0. `yaw` defaults to 0° (toward −Z), positive toward +X, range ±360°.
- `fov`: vertical field of view in degrees, 20–85 (default 54.3). Smaller values zoom in. `daylight`: 0 for sunrise (default), 1 for daylight. Intermediate values blend the lighting, sky and water. `sun`: horizontal direction relative to −Z (−1 to 1).
- `seed`: integer 0–1,000,000. `landscape` toggles surrounding mountains and forest, default true.
- `tick`: integer 0–100,000,000. Each step advances 1/60 second. Loading a tick restores time; positions in a snapshot are already evaluated.
- `entities`: required object, up to 512 names of 1–64 bytes each. Each has a `kind` (`box`, `pine`, `rock`, `tower`, `boat`, `island`, `woodland`), required `position` (XYZ ±10,000), optional `scale` (0.01–100), `velocity` (XYZ units/s ±100 per axis) and `color` (RGB multipliers 0–1). Up to 48 `island` and `woodland` entities combined. A woodland generates a steep wooded hill with a rocky shoreline; `scale` approximates its radius.
- The simulation integrates constant velocity. A step outside the world bounds is rejected. There are no collisions yet.

## Measurements

Default output is 1280×720. Each dimension is 16–4096 pixels, up to 8,388,608 pixels total, subject to GPU limits.

- `triangles`: total scene geometry. `submitted_triangles`: main-pass triangles after horizontal and vertical frustum culling on the last frame. Both exclude the fullscreen triangle and extra passes for shadows and reflections.
- `samples`: main framebuffer sample count (up to 4). Foliage uses alpha-to-coverage with MSAA.
- `bench` steps a copy of the scene, leaving the session unchanged. `mean_ms` is elapsed wall time per offscreen frame after one warm-up frame. The renderer waits for GPU completion after warm-up, every eight frames and at the end. It excludes readback, PNG encoding and presentation. `1000 / mean_ms` is offscreen throughput.
- The default camera is fixed. In `serve`, send `{"op":"bench","frames":300,"width":1280,"height":720,"sweep":true}` to move the camera through one sine cycle over the measured frames. X varies by ±2.5 world units and yaw by ±12° about the original pose. `sweep` in the result identifies the mode.
- Water animates every tick. With a fixed camera and static geometry, Tarn reuses its shadow map and planar reflection. Cove updates both as its boat moves. Camera and lighting patches reuse scene geometry.
