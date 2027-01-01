# Asset tooling · Rylvo 0.3

## Local catalog and online library

```sh
rylvo assets list
rylvo assets search "fern" 10
rylvo assets fetch fern_02 out/store 1k
rylvo assets inspect 'out/store/fern_02-1k/model.gltf#0'
```

`list` describes the seven built-in procedural kinds. `search` queries Poly Haven's CC0 model catalog by ID, name, tags and categories; separate words are combined with AND. The optional result limit is 1–100 (default 20). Search metadata is cached for 24 hours under `$XDG_CACHE_HOME/rylvo` or `~/.cache/rylvo`. If refreshing fails, a previous cache can be used with `stale:true`.

`fetch ID [folder [resolution]]` accepts `1k`, `2k` or `4k`, defaulting to `assets` and `1k`. It downloads a glTF package into `folder/ID-resolution/`, with `model.gltf`, dependencies and `rylvo.json`. Size and upstream MD5 checks detect incomplete or corrupt files; MD5 is an integrity check, not an authenticity guarantee. HTTPS is used for transport. Files are staged before the package becomes visible. Existing packages are verified and reused without contacting the service (`cached:true`); a modified or incomplete package is rejected, not overwritten. Choose another destination to download again.

Plant packages may contain `rylvo-alpha.png`, the provider's separate opacity map. The importer applies it to the package's masked base-color texture when unambiguous. This avoids opaque rectangular fern leaves when the glTF bundle uses JPEG diffuse maps. Packages are limited to 128 files and 192 MiB. No downloads occur during rendering. These are a free library and local catalog, not a checkout/payment store.

`search`, `fetch` and `convert` require Python 3.9+ on `PATH` (`python3` on Linux/Termux, `python` on Windows). Keep `rylvo-assets.py` beside the executable when copying a build. Other commands, including local model inspection and rendering, do not need Python.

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
