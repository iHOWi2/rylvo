<p align="center"><img src="assets/rylvo.svg" width="88" alt="Rylvo logo"></p>
<h1 align="center">Rylvo</h1>
<p align="center">A small 3D game engine for scripts and AI agents · C++20 · MIT</p>

![Jetty, rendered on Android with Rylvo](assets/jetty.svg)

**[Быстрый старт на русском](docs/ru.md)** · [Agent protocol](docs/protocol.md) · [MCP server](docs/mcp.md) · [Video](docs/video.md) · [Animation](docs/animation.md) · [Effects](docs/effects.md) · [Grading](docs/grading.md) · [Behaviours](docs/behaviors.md) · [Game logic](docs/logic.md) · [Prefabs](docs/prefabs.md) · [Sound](docs/audio.md) · [Controls](docs/controls.md) · [HUD](docs/hud.md) · [Building games](docs/build.md) · [Developer channel](docs/dev.md) · [Assets](docs/assets.md) · [Agent skills](skills/README.md) · [Builds](https://github.com/iHOWi2/rylvo/actions)

Run a scene from the shell, change it with JSON, step time at 60 Hz and capture a PNG. `serve` keeps the scene and renderer alive across requests. No model, editor or network service is required at runtime.

Explore [Tarn](examples/tarn.json), a daylight alpine lake, [Cove](examples/cove.json), a sunrise scene with a moving sailboat, or [Jetty](examples/jetty.json), with imported CC0 models. Rylvo 0.4 lets agents see the world without a GPU (`look`, `raycast`, `pick`, `ground`), roll back with checkpoints, and connect through an MCP server or a Python client. Rylvo 0.3 added a Poly Haven asset catalog, static glTF/GLB loading and Blender-assisted conversion. The renderer combines textured terrain, atmospheric haze, local shadows, animated water and half-resolution planar reflections. It uses up to 4× MSAA with alpha-to-coverage for foliage, shared model resources and GPU instancing.

![Cove, rendered on Android with Rylvo](assets/cove.svg)

Rylvo 0.26 gives games their icon on Android and desktop; 0.25 HUD containers and menus; 0.24 prefabs (ready-made and your own, with parts); 0.23 a developer channel to running games (phones over adb too); 0.22 levels and saved games; 0.21 game logic (variables, expressions, condition and timer triggers, set/if/after/log actions, HUD expressions); 0.20 builds scenes into Android APKs too; 0.19 games for Windows and Linux (rylvo build); 0.18 SVG for HUD images, icons and material textures; 0.17 a themed HUD (text, bars, images, crosshairs, on-screen buttons and joysticks, custom fonts); 0.16 controls (third/first person, top down, vehicle and fly schemes, bindings, player characters, the input op); 0.15 sound (files, a synthesizer, spatial mixing, sound tracks in videos, and listen, which describes sounds to AI agents); 0.14 attached entities, trigger zones with actions and wind on bodies; 0.13 colour grading (presets, LUTs, bloom, grain, keyed grades); 0.12 free asset libraries, PBR materials and HDRI skies; 0.10 particle effects and weather; 0.9 undo/redo and batches; 0.8 plays skeletal and node animation from glTF files; 0.7 added a cinematic camera (pitch, roll, look-at, follow) and keyframe animation; 0.6 records videos up to 8K and 240 fps (see [Video](docs/video.md)). Rylvo 0.5 added deterministic rigid-body physics: bodies fall, collide, tumble and float by their submerged volume (see [Physics](docs/protocol.md#physics)). Scenes build into games for Windows, Linux and Android (APK); the asset catalog and everything else are driven from the command line, MCP or Python rather than a graphical editor.

## Build

The first configure downloads hash-pinned dependencies. Use CMake 3.20+ and a C++20 compiler.

- **Termux**: `git`, `clang`, `cmake`, `make`; native Android EGL and GLES 3 for offscreen rendering. No X server required.
- **Linux**: a C++ compiler, Make, X11 development headers (`xorg-dev` on Ubuntu) and an OpenGL 3.3 driver. Use `xvfb-run -a` for offscreen rendering without a desktop.
- **Windows**: Visual Studio 2022 with Desktop development with C++, CMake and an OpenGL 3.3 driver. Run `cmake -S . -B build` then `cmake --build build --config Release --parallel 2`. Use `build\Release\rylvo.exe` below.

```sh
git clone https://github.com/iHOWi2/rylvo.git
cd rylvo
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j2
./build/rylvo inspect examples/cove.json skiff
./build/rylvo render examples/cove.json frame.png 1280 720
./build/rylvo render examples/tarn.json tarn.png 1920 1080
./build/rylvo bench examples/cove.json 300 1280 720
```

On Windows and Linux, `rylvo play examples/cove.json` opens a live viewport. **WASD** moves, **← →** turn, **Esc** exits. Commands for inspecting, patching and stepping work without a GPU or display on all three targets.

## Agent loop

```sh
./build/rylvo serve examples/cove.json <<'JSONL'
{"op":"patch","data":{"entities":{"skiff":{"velocity":[0.6,0,0]}}}}
{"op":"step","frames":180}
{"op":"inspect","id":"skiff"}
{"op":"render","file":"frame.png","width":960,"height":540}
JSONL
```

Change the light and lens with `{"op":"patch","data":{"daylight":1,"fov":34}}`. Camera and lighting patches reuse the existing geometry. See the [protocol](docs/protocol.md) for ranges, entity types and benchmark methodology.

Test with `python3 tests/cli.py build/rylvo examples/cove.json`. `python3 tests/regressions.py build/rylvo [--gpu]` replays editor sequences that must match a fresh session and failures that must leave files untouched. Add `--gpu` to exercise scene changes, cached reflections, target resizing, imported models, instancing and PNG output. Previews are downsampled from 2560×1440 Android captures on a Mali-G57 MC2.

## Assets and Blender

Local glTF/GLB loading needs no Python or Blender. Online search/download and conversion use the optional **Python 3.9+** standard-library helper installed beside the executable; conversion also needs **Blender 4.3+** on `PATH` (or the `BLENDER` environment variable).

```sh
./build/rylvo assets list
./build/rylvo assets search "wooden pier" 5
./build/rylvo assets fetch polyhaven:modular_wooden_pier out/store
./build/rylvo assets fetch polyhaven:fern_02 out/store
./build/rylvo assets fetch ambientcg:Ground111 out/store   # PBR material
./build/rylvo assets fetch polyhaven:kloppenheim_06 out/store  # HDRI sky
./build/rylvo render examples/jetty.json out/jetty.png 1920 1080
./build/rylvo assets inspect 'out/store/modular_wooden_pier-1k/model.gltf#2'
```

The online library is [Poly Haven](https://polyhaven.com/), with CC0 models and verified, reusable offline packages. Downloads are opt-in and are not bundled with the repository. For `.blend`, FBX, OBJ, STL, PLY and USD-family files, use `rylvo assets convert source.blend new.glb`, then place the GLB in a scene. See [asset tooling](docs/assets.md) for placement, conversion requirements, Termux paths and format limitations.

## Android performance

Rylvo 0.3.0 on a TECNO KJ6 (Mali-G57 MC2), with 4× MSAA. Each cell is a separate 300-frame run. These are offscreen averages, excluding display, pixel readback and PNG encoding. Results vary with device temperature and camera position; cross-version comparisons require matched conditions. Targets are 60 fps at 720p and 30 fps at 1080p, not guarantees.

| Scene | Camera | 1280×720 | 1920×1080 |
| --- | --- | ---: | ---: |
| Jetty | Fixed | 18.34 ms (54.5 fps) | 33.83 ms (29.6 fps) |
| Jetty | Sweep | 20.61 ms (48.5 fps) | 35.30 ms (28.3 fps) |
| Tarn | Fixed | 13.39 ms (74.7 fps) | 26.18 ms (38.2 fps) |
| Tarn | Sweep | 17.05 ms (58.6 fps) | 30.52 ms (32.8 fps) |
| Cove | Fixed | 17.12 ms (58.4 fps) | 24.81 ms (40.3 fps) |
| Cove | Sweep | 16.84 ms (59.4 fps) | 24.73 ms (40.4 fps) |

Jetty has three imported instances, two unique models and three main-pass model draws; its full scene contains 178,554 triangles, with 94,438 submitted in the fixed view. It does not yet meet the phone's 60/30 fps targets. Water moves in every scene. With a fixed view, Tarn and Jetty reuse their reflection and shadow map; Cove updates both every frame as the boat moves. The sweep moves the camera ±2.5 units along X and pans ±12° in one cycle. To compare the modes, send these requests to `./build/rylvo serve examples/tarn.json`:

```jsonl
{"op":"bench","frames":300,"width":1280,"height":720}
{"op":"bench","frames":300,"width":1280,"height":720,"sweep":true}
```

## Credits

Rylvo code is [MIT licensed](LICENSE). Third-party sources are fetched into the build directory and retain their own licenses: [cgltf](https://github.com/jkuhlmann/cgltf) (MIT), [nlohmann/json](https://github.com/nlohmann/json) (MIT), [stb_image and stb_image_write](https://github.com/nothings/stb) (MIT or public domain), [GLFW](https://www.glfw.org/) (zlib), [glad](https://github.com/Dav1dde/glad) (MIT and Khronos notices), [EGL headers](https://github.com/KhronosGroup/EGL-Registry) (Khronos). See [dependency pins](cmake/dependencies.cmake).

Embedded JPEGs are adapted from [Poly Haven](https://polyhaven.com/license) (CC0): [Kloppenheim 06 Pure Sky](https://polyhaven.com/a/kloppenheim_06_puresky) by Greg Zaal and Jarod Guest, and [Mossy Rock](https://polyhaven.com/a/mossy_rock) and [Aerial Grass Rock](https://polyhaven.com/a/aerial_grass_rock) by Rob Tuytel. The engine generates the pine atlas at startup.

Jetty uses [Modular Wooden Pier](https://polyhaven.com/a/modular_wooden_pier) and [Fern 02](https://polyhaven.com/a/fern_02), downloaded separately from Poly Haven under CC0. Online access follows [Poly Haven's API guidelines](https://polyhaven.com/our-api).

The built-in HUD fonts Rubik and Russo One are licensed under the SIL Open Font License 1.1; see licenses/fonts. SVG support uses nanosvg (zlib license).
