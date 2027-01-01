<p align="center"><img src="assets/rylvo.svg" width="88" alt="Rylvo logo"></p>
<h1 align="center">Rylvo</h1>
<p align="center">A small 3D game engine for scripts and AI agents · C++20 · MIT</p>

![Tarn, rendered on Android with Rylvo](assets/tarn.svg)

**[Быстрый старт на русском](docs/ru.md)** · [Agent protocol](docs/protocol.md) · [Builds](https://github.com/iHOWi2/rylvo/actions)

Run a scene from the shell, change it with JSON, step time at 60 Hz and capture a PNG. `serve` keeps the scene and renderer alive across requests. No model, editor or network service is required at runtime.

Explore [Tarn](examples/tarn.json), a daylight alpine lake, or [Cove](examples/cove.json), a sunrise scene with a moving sailboat. Rylvo 0.2 generates mountains, conifer forests and rocky shores from a seed. The renderer combines textured terrain, atmospheric haze, local shadows, animated water and half-resolution planar reflections. It uses up to 4× MSAA with alpha-to-coverage for foliage.

![Cove, rendered on Android with Rylvo](assets/cove.svg)

This is an early prototype. Motion is constant velocity; there is no collision solver, asset importer or Android app yet.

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

Test with `python3 tests/cli.py build/rylvo examples/cove.json`. Add `--gpu` to exercise scene changes, cached reflections, target resizing and PNG output. Both previews are downsampled from 2560×1440 Android captures on a Mali-G57 MC2.

## Android performance

Rylvo 0.2.1 on a TECNO KJ6 (Mali-G57 MC2), with 4× MSAA. Each cell is a separate 300-frame run. These are offscreen averages, excluding display, pixel readback and PNG encoding. Results vary with device temperature and camera position.

| Scene | Camera | 1280×720 | 1920×1080 |
| --- | --- | ---: | ---: |
| Tarn | Fixed | 13.15 ms (76.0 fps) | 25.46 ms (39.3 fps) |
| Tarn | Sweep | 17.11 ms (58.4 fps) | 28.67 ms (34.9 fps) |
| Cove | Fixed | 12.48 ms (80.1 fps) | 21.43 ms (46.7 fps) |
| Cove | Sweep | 12.86 ms (77.8 fps) | 20.00 ms (50.0 fps) |

Water moves in both scenes. With a fixed view, Tarn reuses its reflection and shadow map; Cove updates both every frame as the boat moves. The sweep moves the camera ±2.5 units along X and pans ±12° in one cycle. To compare the modes, send these requests to `./build/rylvo serve examples/tarn.json`:

```jsonl
{"op":"bench","frames":300,"width":1280,"height":720}
{"op":"bench","frames":300,"width":1280,"height":720,"sweep":true}
```

## Credits

Rylvo code is [MIT licensed](LICENSE). Third-party sources are fetched into the build directory and retain their own licenses: [nlohmann/json](https://github.com/nlohmann/json) (MIT), [stb_image and stb_image_write](https://github.com/nothings/stb) (MIT or public domain), [GLFW](https://www.glfw.org/) (zlib), [glad](https://github.com/Dav1dde/glad) (MIT and Khronos notices), [EGL headers](https://github.com/KhronosGroup/EGL-Registry) (Khronos). See [dependency pins](cmake/dependencies.cmake).

Embedded JPEGs are adapted from [Poly Haven](https://polyhaven.com/license) (CC0): [Kloppenheim 06 Pure Sky](https://polyhaven.com/a/kloppenheim_06_puresky) by Greg Zaal and Jarod Guest, and [Mossy Rock](https://polyhaven.com/a/mossy_rock) and [Aerial Grass Rock](https://polyhaven.com/a/aerial_grass_rock) by Rob Tuytel. The engine generates the pine atlas at startup.
