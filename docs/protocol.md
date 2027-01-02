# Rylvo · local agent protocol (protocol 2)

`rylvo serve SCENE` reads UTF-8 JSON objects from stdin until EOF. One line in, one line out, in order. The renderer is initialized on first capture. Output paths are relative to the process working directory; model paths are relative to the original scene directory. `save` and `render` write to the given path, replacing an existing file; use a dedicated output directory.

Success: `{"ok":true,"result":...}`. Failure: `{"ok":false,"error":"...","code":"..."}` (see [errors](#errors-tags-and-discovery)). A malformed request does not terminate the session. One-shot CLI errors also have a nonzero exit status.

| JSON `op` | Request fields | CLI equivalent | Result |
|---|---|---|---|
| `inspect` | optional `id` | `inspect SCENE [id]` | Normalized scene or one entity |
| `patch` | `data` | `patch SCENE PATCH_FILE OUT` | Tick and entity count |
| `step` | `frames` (0–36000) | `step SCENE FRAMES OUT` | Tick and entity count |
| `save` | `file` | session only | Tick and entity count |
| `render` | `file`, optional `width`, `height`, `inline`, `objects` | `render SCENE PNG [W H]` | File, renderer and frame statistics; base64 `png` with `inline`, visible `objects` on request |
| `bench` | `frames` (1–3600), optional `width`, `height`, `sweep` | `bench SCENE FRAMES [W H]` | Renderer and timing statistics |
| `assets` | none | `assets list` (built-ins only) | Built-in catalog and loaded model information |
| `model` | `file` (scene-relative, optional `#N`) | `assets inspect FILE` (working-directory-relative) | Model bounds, counts, bytes and node list |
| `place` | `id`, complete `entity` | `place SCENE ID KIND_OR_FILE X Y Z SCALE YAW OUT` | Tick and entity count |
| `reload` | none | session only | Reread models; tick and entity count |
| `version` | none | `version` | Engine and protocol versions, ops, kinds and limits |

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
- Without bodies, the simulation integrates constant velocity; entities with a body or character are simulated by the physics engine (collisions, gravity, buoyancy; see Physics below). A step that would take an entity outside the world bounds is rejected.

`kind:"model"` additionally requires `asset`, a scene-relative or absolute glTF/GLB reference, optionally suffixed with `#N` to select a node/subtree. It accepts `yaw` (−360° to 360°, default 0), as well as the common position/scale/color/velocity fields. Saving rebases relative references to the output scene directory. Repeated references share resources. `place` replaces an entire entity; `patch` merges fields. Both preserve cached models; use `reload` after editing asset files. Failed operations retain the old scene. See [asset tooling](assets.md) for download, Blender conversion and format limits. Network and conversion commands are one-shot CLI helpers, not JSONL operations.

## Measurements

Default output is 1280×720. Each dimension is 16–4096 pixels, up to 8,388,608 pixels total, subject to GPU limits.

- `triangles`: total scene geometry. `submitted_triangles`: main-pass triangles after horizontal and vertical frustum culling on the last frame. Both exclude the fullscreen triangle and extra passes for shadows and reflections.
- `samples`: main framebuffer sample count (up to 4). Foliage uses alpha-to-coverage with MSAA.
- `unique_models`: loaded asset references, including selected nodes. `visible_instances` and `model_draws`: main-pass imported-model instances and material draw calls on the last frame; procedural geometry and extra passes are excluded.
- `bench` steps a copy of the scene exactly as `step` does (bodies run in the physics engine, with a private engine), leaving the session unchanged; `physics` in the result says whether bodies were simulated. A scene that would leave the world fails the benchmark with `out_of_bounds`, like `step`. `mean_ms` is elapsed wall time per offscreen frame after one warm-up frame. The renderer waits for GPU completion after warm-up, every eight frames and at the end. It excludes readback, PNG encoding and presentation. `1000 / mean_ms` is offscreen throughput.
- The default camera is fixed. In `serve`, send `{"op":"bench","frames":300,"width":1280,"height":720,"sweep":true}` to move the camera through one sine cycle over the measured frames. X varies by ±2.5 world units and yaw by ±12° about the original pose. `sweep` in the result identifies the mode.
- Water animates every tick. With a fixed camera and static geometry, Tarn reuses its shadow map and planar reflection. Cove updates both as its boat moves. Camera and lighting patches reuse scene geometry.

## Errors, tags and discovery

Every failure has a stable `code` in addition to the human-readable `error`: `{"ok":false,"error":"entities.boat.scale: expected number in [0.01, 100]","code":"invalid_field"}`. Validation messages start with the path of the offending field.

| `code` | Meaning |
|---|---|
| `parse_error` | The line or file is not valid JSON |
| `invalid_request` | Not an object, missing or mistyped request field, or a field the op does not accept |
| `unknown_op` | Unknown `op` or CLI command |
| `invalid_field` | A scene or entity value is missing, mistyped, unknown or out of range |
| `not_found` | Unknown entity id |
| `conflict` | The id is taken, or a removed entity is still referenced |
| `limit` | Entity, island, tick, frame-size or model-memory limit exceeded |
| `out_of_bounds` | A step would move an entity outside the world; the step is not applied |
| `io_error` | A file could not be read or written |
| `asset_error` | A glTF/GLB file is missing, invalid or unsupported |
| `gpu_unavailable` | No OpenGL 3.3 / GLES 3 context could be created |
| `forbidden` | A path resolves outside the `--root` folder |
| `encoder_failed` | ffmpeg rejected the video settings or stopped; the message has its output |
| `unavailable` | The feature is not available on this platform or install |

Any request may carry a `tag` (any JSON value), which is copied into its reply. Requests with fields their op does not accept are rejected. Blank lines are ignored.

`{"op":"version"}` (or `rylvo version`) returns the engine `version`, the `protocol` number (currently 1, incremented on incompatible changes), `platform`, every op with its accepted fields, the entity `kinds` and numeric `limits`.

Files written by `save`, `render` and the one-shot commands are first written beside the target as `NAME.rylvo-tmp` and then renamed over it.

## Confining file access

Pass `--root DIR` to any scene command, for example `rylvo serve scene.json --root .`, when requests come from an agent you do not fully trust. Every file the protocol reads or writes must then resolve inside `DIR`: `save` and `render` outputs, `model` files, entity `asset` references and the files they depend on. Paths are resolved through symbolic links, so a link pointing outside the folder is rejected too. Violations fail with `code: "forbidden"` and leave the scene unchanged; `version` reports the active `root`. The scene named on the command line and one-shot `patch` files are chosen by the operator and are not restricted.

## Seeing and querying the world

Agents can ask what is where without a GPU. Queries run on a CPU copy of the rendered geometry (a bounding volume hierarchy per entity, rebuilt only for entities that moved), so answers match the image. Foliage cards face the camera as drawn and count as solid.

Conventions: +Y is up and the water surface is the plane y = 0. `yaw` 0 looks toward -Z, positive yaw turns right toward +X. The camera never pitches; its horizon sits 0.16 of the half-height above the image centre and `fov` is vertical. Image coordinates are pixels from the top-left corner.

| `op` | Fields | Result |
|---|---|---|
| `raycast` | `origin`, `direction`, optional `range` (10000), `water` (true), `ignore` (ids) | `hit`: `id` (null for terrain and water), `surface` (`entity`, `terrain`, `water`), `point`, `normal`, `distance`; or null |
| `pick` | `x`, `y`, optional `width`, `height` (1280x720) | The first `hit` under an image pixel and the `ray` used |
| `project` | `points` (up to 4096), optional `width`, `height` | `[u, v, depth]` per point, or null behind the camera |
| `look` | optional `width`, `height`, `columns` (128), `rows` | Visible `objects` with `kind`, `coverage` (share of the image), pixel `bbox` `[x0, y0, x1, y1]` and nearest `distance`, largest first, plus `background` shares of sky, water and terrain |
| `query` | `center`, `radius`, optional `kind`, `limit` | Entities whose position is within the radius, nearest first, with `bounds` |
| `ground` | `x`, `z` | Height `y` of the highest surface there, its `surface`, `id` and `normal` |
| `checkpoint` | `name` | Keeps a copy of the whole world in memory (up to 64) |
| `restore` | `name` | Returns the world to a checkpoint |
| `forget` | `name` | Drops a checkpoint |
| `checkpoints` | none | Checkpoint names with their tick and entity count |

`look` samples the image on a grid, so bounding boxes are accurate to one grid cell (5 px at the default 128 columns for 640 px); raise `columns` up to 512 for finer boxes. A `render` with `"objects":true` returns the same list for the rendered frame, and `"inline":true` returns the PNG as base64 in `png`, with `file` optional. Checkpoints live only as long as the `serve` session.

## Physics

Give an entity a `body` to make it a dynamic rigid body simulated by [Jolt Physics](https://github.com/jrouwe/JoltPhysics): gravity, collisions with friction and restitution, buoyancy and a seabed. `step` then updates its `position`, `rotation`, `velocity` and `angular_velocity` and reports new contacts.

```json
{"crate": {"kind": "box", "position": [0, 6, 0], "body": {"density": 600}},
 "anchor": {"kind": "rock", "position": [3, 0, 0], "scale": 2, "body": {"mass": 9000}},
 "ferry": {"kind": "boat", "position": [-10, 0, 0], "velocity": [2, 0, 0]}}
```

- **Roles.** Entities with a body are dynamic. Moving entities without one (non-zero `velocity`) are kinematic: they follow their velocity exactly as before and push bodies out of the way. Everything else, including islands and the distant landscape, is solid static scenery. Pines collide with a trunk-sized cylinder and foliage cards are not solid.
- **Mass.** `mass` in kg, or `density` in kg/m3 times the collision volume. Defaults: boat 300 (its hull encloses air), box 600, pine 550, model 700, tower 1800, island 2000, rock 2500.
- **Water.** Bodies float by their submerged volume (Archimedes): a 600 kg/m3 crate sits 60 % under. Water drag and wave damping settle bobbing within seconds. Boats float on their hull, with ballast low in the keel, so they right themselves. Denser bodies sink to a flat seabed.
- **Scene settings.** `"physics": {"gravity": 9.81, "water_density": 1000, "seabed": -30}`; `water_density` 0 removes water.
- **Contacts.** The `step` reply lists up to 256 new contacts as `{"a", "b", "tick", "point", "speed"}`, where `speed` is the impact speed along the contact normal in m/s, plus `contacts_total`. `a` and `b` are entity ids, `"seabed"` or `"terrain"`.
- **Rotation.** Any entity may have a `rotation` quaternion `[x, y, z, w]` about its base point. For simulated models, `yaw` is folded into `rotation`.
- **Determinism.** The simulation is single-threaded and built with Jolt's cross-platform determinism: the same scene and the same requests give bit-identical results, and `step 60` twice equals `step 120`. Any `patch`, `place` or `restore` rebuilds the bodies from the scene, which clears contact caches.
- **Integration.** 60 Hz semi-implicit Euler with continuous collision detection for bodies; there is no artificial air drag, so velocity after 1 s of free fall is exactly 9.81 m/s.

## Video

`record` renders the simulation to MP4, MKV, MOV, WebM or PNG frames at up to 8K and 240 fps. See [video.md](video.md).

## Camera and animation

The camera can tilt (`pitch`) and bank (`roll`), aim with `look_at`, chase an entity with `follow`, and everything from the camera to the sun can be keyframed under `animation`. See [animation.md](animation.md).

## Editing safely

| Op | Fields | Result |
|---|---|---|
| `undo` / `redo` | optional `steps` | Reverts or re-applies changes; returns their labels and what remains |
| `history` | none | `undo` and `redo` lists with each entry's op and tick |
| `batch` | `requests`, optional `dry_run` | All requests as one change; with `dry_run` a `changes` preview and nothing applied |
| `duplicate` | `id`, `as`, optional `offset` | Copy of an entity |
| `remove` | `ids` | Deletes entities; `conflict` if still referenced |
| `rename` | `id`, `to` | New id; `look_at`, `follow` and tracks follow |
| `diff` | optional `from` (checkpoint or `previous`) | JSON Patch (RFC 6902) from that state to now |

- Every change (`patch`, `place`, `step`, `record`, `batch`, `duplicate`, `remove`, `rename`, `restore`, `reload`) is one undo step; 200 are kept per session. A new change clears the redo list. A request that fails, at any point, leaves the world exactly as it was.
- Inside `batch`, failures are reported as `requests[i]: ...` with the inner code; scene edits and queries are allowed, side effects a batch cannot take back (save, render, record, bench, listen with save), history and checkpoint ops are not.
- `icon` returns the game's icon (launcher and window) as a PNG; see [build.md](build.md).
- `tap` touches the HUD at a point of a frame, like a finger (menus, on-screen controls); see [hud.md](hud.md).
- `prefabs` lists the ready-made prefabs and the scene's own; entities use them with `"prefab"` and get parts (`OWNER.PART`). See [prefabs.md](prefabs.md).
- `eval` works out a game-logic expression against the current scene (`{"op": "eval", "expr": "coins >= 3"}`); variables (`vars`), `when`/`every` triggers and the `set`, `if`, `after` and `log` actions are in [logic.md](logic.md).
- `files` lists what a scene uses; `rylvo build` packages it as a game. See [build.md](build.md).
- `hud` draws a themed heads-up display over frames; the `hud` op reads its layout. See [hud.md](hud.md).
- `controls` make a scene playable (schemes, bindings, player `character`); `input` holds actions for some ticks like a player would. See [controls.md](controls.md).
- Kind `sound` entities play files or synthesized sounds; `listen` describes sounds in words and `record` adds the sound track. See [audio.md](audio.md).
- Scenes may attach entities (`parent`) and define `triggers`; `step` and `record` then report fired triggers. See [behaviors.md](behaviors.md).
- Models can use built-in primitives (`builtin:cube`, `builtin:plane`, `builtin:sphere`, `builtin:cylinder`) and a PBR `material`; the scene `sky` can be an HDRI panorama. See [assets.md](assets.md).
- Procedural entities (rock, island, pine...) take their shape from a seed derived from the id; the optional integer `variant` pins it. `rename` and `duplicate` set `variant` so the shape is kept.
- `undo`, `restore` and failed changes restore the serialized world exactly; the physics engine is rebuilt from it, so contact caches and sleep state start fresh and later trajectories can differ by about 1e-6 m from an uninterrupted run.
- Entities may carry `tags` (filter with `query {"has_tag": ...}`; the request field `tag` is only the reply id) and `meta`, any JSON object up to 16 KiB.
- `rylvo serve scene.json --journal log.jsonl` appends every request and reply; `rylvo replay scene.json log.jsonl` runs the requests again and lists mismatches and compares whole replies except fields that legitimately vary: `gpu/mean_ms/png/triangles/submitted_triangles` of render and bench, `gpu/render_fps/bytes` of record and `platform/root` of version. A different engine version is a mismatch. Replays of deterministic sessions match exactly.

## Effects and weather

Entities of kind `effect` emit smoke, steam, fire, sparks, splashes, dust or fountains; `weather` adds rain, snow, fog, wind and wave strength. See [effects.md](effects.md).
