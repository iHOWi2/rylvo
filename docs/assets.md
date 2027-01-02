# Assets · Rylvo 0.12

## Free asset libraries

```sh
rylvo assets search fern                                   # models: Poly Haven + Khronos samples
rylvo assets search "rock wall" --type material            # PBR materials: Poly Haven + ambientCG
rylvo assets search sunset --type hdri                     # HDRI skies: Poly Haven
rylvo assets search chair --source sketchfab               # CC0 / CC-BY / CC-BY-SA Sketchfab models
rylvo assets fetch polyhaven:fern_02 assets
rylvo assets fetch ambientcg:Ground111 assets --resolution 2k
rylvo assets fetch polyhaven:kloppenheim_06 assets
rylvo assets fetch khronos:Fox assets
rylvo assets credits assets
```

| Source | Gives | License | Account |
|---|---|---|---|
| `polyhaven` | models, PBR textures, HDRI skies | CC0 | none |
| `ambientcg` | PBR materials | CC0 | none |
| `khronos` | glTF sample models (Fox, Duck, ...) | per model (CC0, CC-BY 4.0, ...) | none |
| `freesound` | sounds | CC0 and CC-BY only | API key in `FREESOUND_TOKEN` |
| `sketchfab` | downloadable models | only CC0, CC-BY 4.0, CC-BY-SA 4.0 are fetched | API token in `SKETCHFAB_TOKEN` |

`search [query] [--type model|material|hdri] [--source S] [--limit N]` combines words with AND over names, tags and categories; without `--source` it asks every free source of that type (Sketchfab only when named). Results carry `id`, name, license, authors and the source page. Poly Haven and Khronos indexes are cached for 24 hours under `$XDG_CACHE_HOME/rylvo` (or `~/.cache/rylvo`); when refreshing fails an older copy is used and `stale` is true.

`fetch ID [folder] [--resolution 1k|2k|4k]` (folder `assets`, resolution `1k` by default; IDs without a source prefix mean Poly Haven, and the older `fetch ID folder 1k` form still works) writes one package per asset:

| Type | Folder | Use it as |
|---|---|---|
| model | `ID-1k/model.gltf`, `khronos-Name/model.glb`, `sketchfab-uid/model.glb` | an entity `asset` |
| material | `ID-1k/material.json`, `ambientcg-ID-1k/material.json` | an entity `material` |
| hdri | `ID-1k/sky.hdr` | the scene `sky.hdri` |
| sound | `freesound-ID/sound.mp3` | a kind `sound.file` (see [audio.md](audio.md)) |

The reply's `file` is the path to use and `use` shows a ready entity or sky. Every package has a `rylvo.json` manifest (source, license, authors, page, file sizes and hashes). Downloads are checked against the provider's size and MD5 (Poly Haven) or recorded with SHA-256, staged, and only then made visible; an existing package is verified and reused (`cached: true`), and a modified one is reported as corrupt instead of being overwritten. Only HTTPS hosts of these providers are contacted (redirects to other hosts are refused, and the Sketchfab token is sent only to the Sketchfab API). Packages are limited to 192–256 MiB. Nothing is downloaded while rendering.

**Credits.** After each fetch or import, `folder/CREDITS.md` is rebuilt from all manifests: asset, type, author, license and source link. Keep it with scenes, renders and videos you share; CC-BY and CC-BY-SA assets (some Khronos and Sketchfab models) require this attribution. `rylvo assets credits [folder]` rebuilds it and lists the assets.

**Kenney.** kenney.nl asks not to be accessed by automated tools, so Rylvo does not download from it. Download a pack (CC0) in a browser and add it with `rylvo assets import kenney_nature-kit.zip assets`: its glTF/GLB models (the `GLB format` folder when a pack ships several formats) go to `assets/pack-NAME/` and the pack is credited to Kenney. Other packs need `--license`, `--author` and `--page` unless they contain a CC0 license file.

`search`, `fetch`, `import`, `credits` and `convert` need Python 3.9+ on `PATH`; keep `rylvo-assets.py` beside the executable. The MCP server offers the same as the tools `asset_search`, `asset_fetch` (into a folder inside the root, answering scene-relative paths) and `asset_credits`.

## Built-in primitives and materials

`"asset": "builtin:cube"`, `"builtin:plane"`, `"builtin:sphere"` and `"builtin:cylinder"` are 1 m models with UVs, standing on y = 0 and centred on x and z; `scale` sizes them. They take materials, bodies, tracks and everything else models take.

An entity's `material` replaces all materials of its model:

```json
{"kind": "model", "asset": "builtin:plane", "position": [0, 0.2, 0], "scale": 8,
 "material": {"file": "assets/ambientcg-Ground111-1k/material.json", "tiling": [4, 4]}}
{"kind": "model", "asset": "builtin:sphere", "position": [1, 0.2, 0],
 "material": {"color": [0.9, 0.6, 0.2], "roughness": 0.25, "metallic": 1}}
```

A material is a `material.json` path or an object with: `file` (a material.json to start from), `albedo`, `normal` (OpenGL +Y tangent space), `arm` (packed occlusion/roughness/metalness) or `roughness_map` and `metallic_map`, `color` (multiplies albedo), `roughness` (default 1), `metallic` (default 1 with a metalness map, else 0), `normal_strength` (0–4) and `tiling` ([u, v] repeats). Image paths inside a material.json are relative to it; those of an inline object to the scene. Textures are PNG, JPEG or SVG (rasterized at 1024 pixels) up to 4096², 32 million pixels per material, and count toward the scene's 256 MiB model budget. Models without UVs get the material's colour but no texture detail. Saving the scene elsewhere rebases material paths.

## HDRI sky

```json
"sky": {"hdri": "assets/kloppenheim_06-1k/sky.hdr", "rotation": 40, "exposure": 0.5}
```

An equirectangular panorama (`.hdr`, PNG or JPEG, 2:1, up to 4096 wide; stored at most 2048 wide) replaces the built-in sky, also in water reflections. `rotation` turns it in degrees and `exposure` brightens it in stops. Lighting still comes from `sun` and `daylight`: pick values that match the picture (a low sun for a sunset HDRI). Fog and rain still apply over it.

## Place, edit and reload

```sh
rylvo place examples/cove.json crate path/to/crate.glb 0 0 -4 1 0 out.json
rylvo place out.json marker box 2 0 -4 1 0 marked.json
```

Arguments after the scene are `id kind-or-file x y z scale yaw output.json`. File paths on the CLI are relative to the working directory. Built-in kinds require yaw zero. Existing IDs are replaced only after the new scene validates successfully. The native loader accepts glTF 2.0 `.gltf` and `.glb`, including embedded buffers/images and external relative dependencies.

In `serve`, paths for `model` and `place.entity.asset` are relative to the original scene directory:

```jsonl
{"op":"assets"}
{"op":"model","file":"../out/store/fern_02-1k/model.gltf"}
{"op":"place","id":"fern","entity":{"kind":"model","asset":"../out/store/fern_02-1k/model.gltf#0","position":[0,0,-4],"scale":1.5,"yaw":45}}
{"op":"render","file":"fern.png"}
{"op":"reload"}
{"op":"save","file":"elsewhere/scene.json"}
```

`assets` returns the built-in catalog and loaded unique models. `model`/`assets inspect` return bounds, vertex/triangle/part/texture counts, decoded CPU bytes and a list of mesh node indices/names. Append `#N` to load one glTF node and its descendants, retaining ancestor/world transforms; the indices refer to the original file, not list positions. A modular pier or plant collection can thus supply individual pieces without editing its source.

Models support position, uniform positive scale, Y-axis yaw (degrees), RGB tint and constant velocity. Repeated references share decoded data and GPU resources; visible instances of each model are drawn together. Adjacent primitives with the same material are merged. Rotated bounds are culled in camera/reflection views and shadow space. `reload` rereads all model files and invalidates GPU resources after success. Failed placement, patching or reloading leaves the previous scene usable. Saving to another directory rebases relative asset paths but does not copy dependencies.

## Blender conversion

```sh
rylvo assets convert source.blend out/source.glb
rylvo assets convert source.fbx out/source-fbx.glb
```

Install Blender 4.3+ separately. Set `BLENDER` to its executable path if it is not on `PATH`. Supported Blender import routes: `.blend`, `.fbx`, `.obj`, `.stl`, `.ply`, `.usd`, `.usda`, `.usdc`, `.usdz`, `.gltf`, `.glb`. The Blender build must provide the relevant importer. Only a new `.glb` destination is accepted; existing files are never overwritten. Conversion runs in a separate background Blender process with automatic script execution disabled. Use trusted source files and keep their textures/dependencies available.

The active scene's visible meshes are exported with evaluated modifiers as a **static** model: the converter does not carry animation, skins or morph targets. For animated characters, export glTF/GLB from Blender yourself (with animation) and load it natively. OBJ/STL/PLY may carry less material data than glTF. The result is still subject to Rylvo's static-model limits; conversion does not guarantee identical Blender shaders. Tested with Blender 4.3.2: BLEND, FBX, OBJ, STL, PLY and a textured glTF→BLEND→GLB round-trip. USD-family routing is implemented but not yet validated with real files.

**Termux:** the installed Debian wrapper maps `~/Blender` to Blender's `/workspace`. Place the input and its dependencies under `~/Blender`; the helper maps these paths automatically. The final GLB can be written elsewhere. Other Termux Blender installations may require adapting the wrapper/path mapping.

## Rendering support and limits

- Static indexed or non-indexed triangle meshes, node transforms and generated missing normals.
- PNG/JPEG base color, tangent-space normal maps derived from UV gradients, metallic/roughness maps, material factors, local shadows, fog and water reflections.
- One UV set (`TEXCOORD_0`); repeat wrapping and linear mipmapped filtering. Custom samplers, vertex colors, emission and advanced material extensions are not implemented.
- Alpha masking and MSAA alpha-to-coverage. `BLEND` falls back to a 0.5 cutout, not sorted transparent glass.
- Skeletal and node animation import natively from glTF/GLB (see [animation.md](animation.md)); morph targets are not supported. No sparse accessors, Draco/meshopt compression, required glTF extensions or file-level GPU-instancing extension. Rylvo handles instancing between its own scene entities.
- Per model: at most 2 million vertices, 2 million triangles, 4096 parts, 128 MiB declared buffer data and 32 million decoded texture pixels; individual textures are at most 4096². Scene decoded model data is limited to 256 MiB. GPU limits can be lower.

Native glTF import is the preferred route for predictable materials. Blender conversion is an offline interchange aid, not a live Blender link or a full Blender renderer.
