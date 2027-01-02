# Changelog

All notable changes to Rylvo are documented here. The project follows [Semantic Versioning](https://semver.org/); the JSONL protocol has its own `protocol` number, reported by the `version` op.

## 0.26.0 · unreleased

### Added
- Android launcher icon: `game.icon` (PNG, JPEG or SVG) fitted into a square in all five screen densities (48 to 192 pixels), named by a resource table (`@mipmap/ic_launcher`, also the round icon). Checked with aapt2 in the Android test.
- A generated icon when the scene has none: the title's first letter on a coloured tile, changed with `game.icon_text` and `game.icon_color`; also the desktop window icon.
- `icon` op: the icon as a PNG at any size, to look before building.

## 0.25.0

### Added
- HUD containers: `row`, `column` and `grid` place the elements that name them in `in` (by `order`), with `gap`, `padding`, `align` (start, center, end, stretch), `columns` and `panel`; they nest, fit what they hold, and hiding one hides all in it (menus, screens, inventories).
- Rectangular buttons: a button with a `height` different from its width is a menu button with the theme's corners; its label is sized by the shorter side.
- `tap` op (serve and the developer channel): touches the HUD at a point like a finger and holds what is there, to test menus and on-screen controls.

### Fixed
- Wide buttons took touches in a circle as wide as the button, reaching over their neighbours; they now take touches within their rectangle (round buttons keep their circle).
- HUD buttons did nothing in scenes without `controls` (a title screen): such scenes now act as if they had `{"scheme": "none"}` (not saved), and `input` accepts actions of HUD buttons and joysticks without a binding.
- The built-in schema had grown past 64 KiB in one string literal, which MSVC refuses (Windows builds would have failed); it is now kept in pieces, and GCC/Clang builds fail on such literals too (`-Werror=overlength-strings`).

## 0.24.0

### Added
- Prefabs: entities made from templates with `"prefab"` and their own fields on top. Ready-made ones (`builtin:crate`, `buoy`, `coin`, `rock_pile`, `campfire`, `fountain`, `lookout`), the scene's own in `prefabs` (inline, built on another prefab, or a `.json` file shared by levels with paths relative to it), and in spawn actions.
- Parts: entities attached to their owner, named `OWNER.PART`, changed, added or dropped (`null`) per instance. They work in expressions, HUD text, triggers and `inspect`; `remove` drops a part; `rename` and `duplicate` of the owner carry parts and references to them.
- Saved scenes keep an instance's prefab and only what differs (parts too), so editing a prefab updates its instances; run-time changes to parts survive saving and undo.
- `prefabs` op; `files` and `rylvo build` ship prefab files and what prefabs use; saving elsewhere moves prefab paths along.
- docs/prefabs.md, skill rylvo-prefabs, tests/prefabs.py (in CI), a fuzz seed with prefabs.

### Changed
- Dotted names in expressions and HUD text pick the longest existing id, so `torch.flame.position.y` reads the part.

## 0.23.0

### Added
- Developer channel of a running game: `rylvo play --dev [PORT]` (127.0.0.1), games built with `--dev` (desktop), and APKs built with `--dev` (the abstract local socket `@rylvo-dev`, reached with adb; no permission needed). JSON lines like `serve`: `status`, `inspect`, `eval`, `hud` (this screen's layout), `events` (trigger events with logs and errors, numbered), `pause`/`resume`, `step`, `input`, `patch`, `restart`.
- `rylvo device`: connects to it (running `adb forward` for phones) and relays JSON lines, or sends one request.
- docs/dev.md, skill rylvo-dev, tests/dev.py; the Android emulator test talks to the game through the channel.

### Fixed
- A scene file called `game.json` without game settings could not be built: the executable took the name of the `game/` data folder. Such executables are now named `game-play` (likewise for `licenses` and `README.txt`). Found while writing tests/dev.py, reproduced first.

## 0.22.0

### Added
- Levels: `restart` (the scene again from its file) and `goto` (another scene file in the same folder), both with `keep` to carry variables over. They happen at the end of the tick, one per tick, reported as `scene` events and undone with the step.
- Saved games: `save_game`, `load_game` (with `keep`), `delete_save` and `saved(slot)` in expressions. Saves go to the user's data folder in `rylvo play` and built games, to the app's private storage on Android (kept across updates), to `saves/` beside the scene in `serve`; `--saves DIR` picks another folder. Written whole or not at all.
- `files` and `rylvo build` follow `goto`: every reachable level ships with what it uses (the first scene also under its own name when a level goes back to it).
- tests/levels.py (in CI).

## 0.21.0

Game logic, the next step after the game-creation report (REPORT-GAME-CREATION-0.20.0-5facccc): rules that needed workarounds with meta and patches are now written directly.

### Added
- Scene variables: `vars` (numbers, text, true/false), saved, undone and restored with the scene; setting an undeclared variable is a load error.
- Expressions: operators, comparisons, `&& || !`, `?:`, variables, `tick`, `time`, entity fields (`id.position.x`, `id.speed`, `id.meta.key`...) and functions (`min max abs floor ceil round sqrt pow sign clamp random distance count exists has pressed held str num len value`). Checked when the scene loads, with the field path in errors; compiled once. `random` is deterministic.
- Triggers: `when` (fires on a condition's edges: enter, exit, inside), `every` (a period in seconds) and an `if` guard for any trigger.
- Actions: `set` (variables and `id.meta.key`; all values are computed before any is assigned, and nothing changes if one fails), `if`/`then`/`else`, `after`/`do` (timers saved in the scene as `timers`) and `log` (template messages in events, printed by `rylvo play`, logcat on Android).
- HUD templates take variables and expressions: `{coins}`, `{coins * 10}`.
- `eval` op: an expression's value against the current scene.
- docs/logic.md, skill rylvo-logic, tests/logic.py (in CI).

### Changed
- `$entity`, `$trigger` and `$n` are also replaced in the keys of actions (set targets, ids in patches).
- `rename`, `files`, `save` and `rylvo build` follow actions nested in `if` and `after`.

## 0.20.1

Fixes from building and playing a real game with 0.20.0 (REPORT-GAME-CREATION-0.20.0-5facccc); both bugs reproduced first.

### Fixed
- The Termux command line did not link (`undefined symbol: ANativeWindow_setBuffersGeometry`): window-surface code meant for the Android app was compiled into it. It is now app-only. CI missed it because the NDK drops unused code by default; the Termux build in CI now links like Termux does.
- A joystick (or button) given only a width or only a height had no height or width, so it could not be touched. One given side now sizes the other.
- The Android runtime logs failed trigger actions (`trigger NAME action failed: ...`), not only the trigger.
- README and docs/protocol.md no longer say there is no Android app or no collisions.

## 0.20.0

### Added
- Android games: `rylvo build scene.json dist --target android --runtime rylvo-android-runtime.zip` writes a signed APK (debug key, or `--keystore`/`--alias` with `RYLVO_KEYSTORE_PASSWORD`; `--unsigned`). The binary AndroidManifest.xml is written by Rylvo from `game` (id, version, title, orientation); libraries are stored 16 KB aligned.
- The Android runtime (`librylvo.so`, NativeActivity, arm64-v8a and x86_64): full-screen OpenGL ES 3, multi-touch on HUD buttons and joysticks with look-by-drag, game controllers and keyboards through the scene's bindings, sound, back to quit, window loss and return.
- CI builds the runtime, the Termux command line (API 28) and an APK, checks it with aapt2 and apksigner, and plays it on an Android 14 emulator (first frame, picture, a HUD tap firing a trigger). Tagged releases publish rylvo-android-runtime.zip.
- examples/mobile.json (touch HUD), tests/android.py.

### Changed
- Time advancing (`advanceWorld`) moved into the core library so the desktop, the server and the Android runtime share it.

## 0.19.0

### Added
- `rylvo build scene.json out [--zip] [--force] [--name] [--runtime]`: packages a scene as a game folder (and a deterministic ZIP) with the runtime named after the game, the scene, every file it uses, the licenses and asset credits. Assembled beside the destination and moved in when complete; missing files or files outside the scene folder stop it first.
- A built runtime started without arguments plays `game/scene.json` beside it.
- Scene field `game`: title, id, version, window size, fullscreen, icon (PNG/JPEG/SVG), orientation. `rylvo play` uses the title, size, icon and fullscreen; F11 toggles fullscreen.
- `files` op: every file the scene uses, with sizes, what uses it, and missing files.
- licenses/THIRD-PARTY.md; licenses are copied into the build tree and installs.
- Release workflow: tagged versions publish Linux and Windows runtimes.
- docs/build.md, skill rylvo-build, tests/build.py.

## 0.18.1

Fixes from the re-check of 0.17.1 (VERIFY-0.17.1-0e10e6c); both findings reproduced first, plus one more of the same kind.

### Fixed
- `rename` to a name that starts with the old one and a dot (`a` → `a.b`) hung the session when a HUD template used the entity: the replacement searched the text it had just inserted. It is now one pass.
- The same mistake in trigger placeholders: an entity or trigger id containing `$entity`, `$trigger` or `$n` made the action expand forever. Placeholders are now replaced once, left to right.
- An attached entity clipped at the world's edge failed with out_of_bounds as soon as any body was in the scene: the physics engine placed it unclipped. Animated poses, attached entities and the physics engine now share one clipping rule.

## 0.18.0

### Added
- SVG wherever the engine takes pictures: HUD images, button icons (new `icon`) and material textures. HUD SVGs are rasterized at twice their drawn size, so they stay sharp up to 2160p; material SVGs at 1024 pixels. `tint` recolours HUD images and icons (for example white icon sets). Saving elsewhere rebases icon paths. SVG support comes from nanosvg (zlib license): paths, shapes, fills, strokes, gradients and opacity; no text, filters, masks or CSS.
- tests/svg.py.

## 0.17.1

Fixes from an audit of 0.17.0 (all ten findings were reproduced first; tests/audit.py covers each one and fails on 0.17.0).

### Fixed
- `listen` with `save` inside a batch (even a dry run) overwrote the file although the batch was undone; it is now refused inside batches, and the WAV is written beside the target and renamed over it.
- Trigger actions (spawn, color, remove, patch...) changed the world without the renderer noticing, so later frames showed the old scene. Worlds now carry a revision that every edit bumps; renderers rebuild when it changes (render, record, bench and the viewer).
- Recorded sound tracks were built from the video frames, so a short sound started by a trigger between two frames was silent. The track now follows every simulation tick: the same sound starts at the same moment at any frame rate.
- `step` ignored held controls in scenes without bodies or triggers (a fly camera did not move); every way time moves now goes through the same stepping.
- `rename` failed for the controlled player and left trigger action targets, spawned children's parents and HUD templates pointing at the old id; all of them follow now (`$entity` and other placeholders stay as they are). `remove` refuses to remove the player.
- Saving a scene to another folder broke HUD image and font paths and files named by trigger spawns and patches (assets, materials, sounds, skies, LUTs); they are rebased like the rest.
- A camera following an attached entity could end up outside the world, making a saved scene unloadable; attached entities and the camera are clipped to the world's limits like splines.
- Unrelated edits (and save/reload) dropped the controls' momentum and held inputs; they carry over now, and momentum is saved in `controls.state`. Changing the scheme or player resets momentum.
- A PNG take that could not be published (for example a folder named like a frame) had already removed the previous take; publishing is now reversible and checks for conflicts first.
- A spline clipped to the world's limits failed with out_of_bounds as soon as any body was in the scene; poses are clipped where they are computed, so physics and kinematics agree.
- tests/controls.py only starts the desktop viewer where a desktop exists (not in Termux).

## 0.17.0

### Added
- HUD: the scene field `hud` with text, bar, image, panel, crosshair, button and joystick elements, anchors, offsets, safe area, layers, opacity and template-driven text, values and visibility (`{id.meta.key}`, `{time}`, `{id.position.x}`, fallbacks). Drawn after grading on render, record and the viewer; `"hud": false` hides it.
- Themes clean, scifi, fantasy, cartoon and minimal, restyled globally or per element (colours, borders, radius, shadow, text outline and weight, fonts). Built-in SDF fonts Rubik and Russo One (OFL, Latin and Cyrillic) and custom .ttf/.otf fonts.
- On-screen buttons and joysticks driven by the controls, clickable in the viewer.
- `hud` op: the laid-out HUD with rectangles, text, values and states.
- docs/hud.md, skill rylvo-hud, tests/hud.py.

## 0.16.0

### Added
- Controls: schemes third_person, first_person, top_down, vehicle, fly and none, with default keyboard, mouse and gamepad bindings, your own bindings and actions (key:, mouse:, gamepad:, with + and - for axes), and settings (sensitivity, invert_y, dead_zone, smoothing, speeds, jump, turn_speed, camera distance, height, pitch, yaw, facing).
- Player characters: `character` makes an entity an upright physics capsule moved by the controls (walk, run, jump, steer; pushes and is pushed; floats).
- `input` op: hold actions or play a sequence of steps, with look deltas, advancing the world like step; deterministic and undoable. `record` takes an `input` script for gameplay videos.
- The desktop viewer reads the bindings from keyboard, mouse (captured) and gamepad.
- Triggers fire on presses with `action` (inside a zone, or anywhere for the player).
- docs/controls.md, skill rylvo-controls, examples/playground.json, tests/controls.py.

## 0.15.0

### Added
- Sound: entity kind `sound` with a file (WAV, MP3, FLAC, OGG Vorbis via miniaudio and stb_vorbis) or a synthesized sound; volume, pitch, loop, start/end, spatial or global, range. Sources are mixed at 48 kHz from the camera with distance attenuation and equal-power panning.
- Synthesizer: 15 presets and fully custom layers (sine, square, saw, triangle, noise; sweeps; ADSR; lowpass/highpass/bandpass filters with sweeps; vibrato; tremolo) with tune, stretch, seed and echo. Deterministic.
- `listen`: describes a file, a sound entity or what the camera hears over the next seconds in words and numbers (category, description, loudness, attack, decay, brightness, noisiness, pitch and note, pitch movement, onsets, tempo, balance, sources with side and distance), optional spectrogram PNG and WAV export. `rylvo assets inspect` describes audio files.
- `record` mixes the sound track into videos (AAC, Opus for WebM) or writes audio.wav beside PNG frames; `"audio": false` to skip.
- The desktop viewer plays the scene's sounds.
- Trigger action `sound`.
- Freesound (CC0/CC-BY, FREESOUND_TOKEN) in `rylvo assets search/fetch` and MCP; `import` picks up sounds from packs.
- docs/audio.md, skill rylvo-audio, tests/audio.py.

## 0.14.0

### Added
- Attached entities: `parent` makes position and rotation relative to another entity, which carries the child along (static, moving, animated or simulated parents; up to 16 levels).
- Triggers: zones (box or sphere) with `who` filters that fire on enter, exit or inside, with `once` and `cooldown`, running actions: impulse, velocity, color, tag, meta, remove, spawn, effect, clip and any scene patch, with `$entity`, `$trigger` and `$n` placeholders. step and record report what fired; trigger state is saved and undoable.
- `physics.wind`: air drag that lets `weather.wind` push bodies.
- docs/behaviors.md, skill rylvo-behaviors, examples/raft.json, tests/behaviors.py.

## 0.13.0

### Added
- Colour grading: the scene field `grade` with exposure, brightness, contrast, gamma, saturation, vibrance, temperature, tint, shadows, highlights, split toning (`shadow_tint`, `highlight_tint`), fade, bloom, sharpening, chromatic aberration, vignette, film grain and 3D .cube LUTs, plus presets (cinematic, vivid, warm, cold, noir, vintage, dreamy). Applied to render, record, bench and the viewer; a neutral grade leaves frames bit-identical.
- Grade values can be keyed in `animation.environment` under `grade`.
- docs/grading.md, skill rylvo-grading, tests/grading.py.

## 0.12.0

### Added
- Free asset libraries: `rylvo assets search` and `fetch` cover Poly Haven models, PBR textures and HDRI skies, ambientCG materials, Khronos glTF sample models and (with `SKETCHFAB_TOKEN`) CC0/CC-BY/CC-BY-SA Sketchfab models, with `--type`, `--source`, `--limit` and `--resolution`. `import` adds a hand-downloaded pack such as a Kenney kit.
- Credits: every package has a manifest with license and authors, and the folder's CREDITS.md is rebuilt after each fetch (`rylvo assets credits`).
- MCP tools `asset_search`, `asset_fetch` and `asset_credits`.
- Built-in UV primitives `builtin:cube`, `builtin:plane`, `builtin:sphere`, `builtin:cylinder`.
- Entity `material`: PBR overrides for models from a fetched material.json or inline maps, colour, roughness, metalness, normal strength and tiling.
- Scene `sky`: an HDRI (or PNG/JPEG) panorama as the sky and in water reflections, with rotation and exposure.
- Skill rylvo-assets rewritten; docs/assets.md covers libraries, materials and skies; tests/libraries.py checks every source against a local fake server.

### Notes
- kenney.nl opts out of automated access, so Kenney packs are imported from a downloaded zip instead of fetched.
- The Poly Haven package layout (`ID-RES/model.gltf`) and the old `fetch ID folder 1k` form are unchanged.

## 0.11.0

Fixes from an external review of 0.9.0 (every finding was reproduced on 0.10.0 first; tests/regressions.py covers each one and fails on 0.10.0).

### Changed (protocol 2)
- query filters by entity tag with `has_tag`. `tag` on any request is only the reply correlation id (any JSON), as documented; before, query also read it as a filter, so a correlation tag hid entities and the MCP bridge silently dropped the filter.
- AV1 and ProRes refuse `quality: lossless` (AV1 used to encode at CRF 1 while claiming lossless).

### Fixed
- A failed video recording deleted an existing file at the target path. The encoder now commits only on success; aborting stops ffmpeg and removes only its own temporary file.
- PNG recordings were not transactional: a shorter take left frames of the previous one, and a failed take left partial frames. Takes are now staged and published whole.
- Editor changes left stale caches, so the running session disagreed with a fresh one: the GPU pose after a same-tick clip change, CPU queries (look, pick, raycast, ground, query bounds) after clip changes or reload, Jolt collision shapes after reloading a model, and the drawing of entities whose animation tracks alone were patched. Caches now key on the model object and clip playback, and every patch invalidates the renderer.
- bench and the desktop viewer stepped bodies without physics; they now advance time exactly like step and record (bench on a private copy with its own engine). Earlier bench figures for scenes with bodies measured rendering only.
- record reported `ticks` one lower than the clock advanced when the last frame needed a lookahead tick (for example 5 frames at 239 fps).
- A spline could carry the camera below the water or an entity outside the world, leaving a world that no longer loaded; positions are now clipped to the world's limits.
- Rename and duplicate changed the shape of procedural entities (seeded by id). Entities take an optional `variant` seed; rename and duplicate set it so the shape is kept.
- Normals of skinned and rigidly animated meshes under non-uniform scale were transformed by the matrix instead of its inverse transpose, so they shaded differently from the same mesh imported statically.
- GPU animation froze at late ticks because the frame clock was a float; it is now double.
- `model_draws` counted one draw for all instances of a skinned model; each instance is drawn separately.
- Model memory accounting ignored animation and skeleton data, so the 256 MiB scene budget could be exceeded.
- replay compared only success for version, render, bench and record; it now compares whole replies except timing and machine-specific fields.

### Docs
- docs/assets.md no longer says skeletal animation is unsupported, and says plainly that Blender conversion is static.

## 0.10.0

### Added
- Particle effects: entities of kind `effect` with presets smoke, steam, fire, sparks, splash, dust and fountain, every parameter overridable. Particles are a pure function of time (deterministic, exact at every frame, unaffected by undo), leave trails behind moving emitters, are reflected in the water, and are reported by `look`.
- Scene `weather`: rain and snow around the camera, fog, wind and wave strength; rain, snow, fog and waves can be keyed in `animation.environment`. Default weather renders exactly as before.
- Skill `rylvo-effects`, docs/effects.md and `examples/storm.json`.

## 0.9.0

### Added
- Undo and redo with a session history of 200 changes (`undo`, `redo`, `history`); a failed change now always leaves the world as it was.
- `batch`: several requests as one all-or-nothing change and one undo step, with `dry_run` previews as JSON Patch.
- `duplicate`, `remove` (with clear `conflict` errors for referenced entities) and `rename` (updates look_at, follow and tracks).
- Entity `tags` (filter with `query`) and free `meta` JSON.
- `diff` against a checkpoint or the previous step.
- `serve --journal FILE` and `rylvo replay` to record sessions and check that they replay identically.

### Fixed
- Animated models were culled with their rest bounds enlarged by half, so clips that moved geometry farther (a jump, a long swing, a flight) could make a visible model or its shadow disappear. Culling now uses a box that provably holds the current pose: each joint's bind-space vertex box moved by its matrix. The fuzzer checks that every posed vertex lies inside it.

## 0.8.0

### Added
- Skeletal and node animation from glTF: skins (up to 1024 joints, four weights per vertex) and animated nodes, clips with linear, step and cubic-spline channels, GPU skinning through a joint palette texture, and the entity field `clips` with speed, offset, weight, start/end, fade_in/fade_out and looping layers that blend (below a total weight of 1 the rest pose fills in). Spatial queries see the current pose; `model` reports joints and clips. Tested on a generated rig against hand-computed poses and on the Khronos Fox.

## 0.7.1

### Added
- Agent skills in `skills/` (Agent Skills format): scenes, perception, physics, camera and animation, video and assets. The MCP server serves them as `rylvo://skills/NAME` resources; they install to `share/rylvo/skills` and are checked in CI.

## 0.7.0

### Added
- Camera `pitch` and `roll` in the renderer, sky, water reflections, culling and spatial queries; level views are unchanged pixel for pixel.
- `look_at` (an entity or a point) and `follow` (world or entity-relative offset) camera rigs.
- Keyframe `animation` for the camera (position, yaw, pitch, roll, fov), environment (sun, daylight) and entities (position, rotation, scale, color), with linear, in, out, in_out and step easing and Catmull-Rom spline paths. Animated entities push bodies; tracks are evaluated at exact frame times when recording. See docs/animation.md.
- `record` and `rylvo record`: video of the simulation through ffmpeg, H.264, H.265, AV1, VP9 or ProRes in MP4, MKV, MOV or WebM, up to 8192x4320 and 240 fps, quality presets or CRF, 10-bit, linear-light supersampling, or numbered PNG frames without ffmpeg. Frames are taken at exact times with motion interpolated between ticks, and the world advances exactly as with `step`. See docs/video.md.
- Rigid-body physics with Jolt Physics 5.3 (cross-platform deterministic, single-threaded): entities with a `body` fall, collide, tumble and float. Buoyancy by submerged volume, water drag and wave damping, a seabed, kinematic pushers, per-kind densities, and contacts with impact speeds in the `step` reply. Scene-wide `physics` settings.
- `rotation` quaternions for every entity, drawn by the renderer (models via a quaternion instance attribute), seen by spatial queries and simulated by physics; `angular_velocity` for bodies.
- `rylvo mcp`: a Model Context Protocol server (stdio, standard-library Python) exposing every op as a tool with its JSON Schema, renders as images, and the scene and its schema as resources. File access is confined to the scene folder by default. See docs/mcp.md.
- `rylvo schema` and the `schema` op: JSON Schema for scenes and for every op's input, with agent-oriented descriptions. Generated copies in docs/schema/, checked in CI.
- Python client (`python/rylvo.py`, `pip install ./python`) with a Gymnasium-style `Env`, and `examples/agent.py`, an agent that steers a boat around a reef to a buoy.
- Spatial queries on a CPU copy of the rendered geometry: `raycast`, `pick` (what is under a pixel), `project` (world to image), `look` (visible entities with coverage, bounding boxes and distance), `query` (entities in a radius) and `ground` (surface height). Results match GPU renders to within a few pixels.
- In-memory `checkpoint`, `restore`, `forget` and `checkpoints` for trying alternatives and rolling back.
- `render` can return the PNG inline as base64 (`inline`) and the visible objects of the frame (`objects`).
- `--root DIR` confines every file the protocol reads or writes to one folder, following symbolic links. Violations fail with the new `forbidden` code.
- libFuzzer targets for scene parsing (with snapshot round-trip and mesh-generation checks) and glTF/GLB import, a seed corpus, and a 4-minute CI fuzzing job.
- CONTRIBUTING.md with build, test, sanitizer, fuzzing and formatting instructions.
- `rylvo --version`, `-h`, and the `version` op / `rylvo version` command. It reports the engine and protocol versions, platform, every op with its accepted fields, entity kinds and limits, so agents can discover capabilities at runtime.
- Every failure reply has a stable machine-readable `code`: `invalid_request`, `invalid_field`, `unknown_op`, `parse_error`, `not_found`, `limit`, `out_of_bounds`, `io_error`, `asset_error`, `gpu_unavailable`, `unavailable`.
- Optional request `tag` (any JSON value), echoed in the reply to correlate requests.
- A missing Poly Haven package now tells you which `rylvo assets fetch` command downloads it.
- CI checks formatting with clang-format and runs the test suite under AddressSanitizer and UndefinedBehaviorSanitizer.

### Changed
- Validation errors name the field that failed, such as `entities.boat.scale: expected number in [0.01, 100]` and `entities.boat.velocty: unknown field; expected one of ...`. Internal JSON library prefixes are gone from messages.
- Requests with unknown fields for their op are rejected, so typos fail instead of being silently ignored.
- Blank lines in `serve` are ignored instead of producing an error reply.
- Unknown one-shot commands fail before the scene is loaded.

### Fixed
- Kinematic movers with triangle-mesh shapes (boats, islands, models moved by velocity or tracks) had no mass properties, which tripped Jolt assertions in debug builds; they now get explicit ones.
- glTF accessors with offsets or strides that are not multiples of their component size caused misaligned reads (undefined behavior, found by fuzzing). They are now rejected as the glTF specification requires, and GLB binary chunks are copied to aligned memory.
- `save`, `render` and the one-shot `patch`/`step`/`place` outputs are written to a temporary file and renamed into place, so an interrupted write never leaves a truncated scene or PNG.
- `rylvo assets` without a subcommand reported "missing scene path".
- Non-numeric one-shot arguments reported a raw JSON parser error.

## 0.3.0

Static glTF/GLB models, Poly Haven catalog, Blender conversion and the instanced Jetty demo.

## 0.2.1

Vertical culling of main and reflected views, reduced foliage overdraw and camera-sweep benchmarks.

## 0.2.0

Alpine forests, textured shores and water with cached lighting and up to 4x MSAA.
