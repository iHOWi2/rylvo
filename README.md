<p align="center"><img src="assets/rylvo.svg" width="88" alt="Rylvo logo"></p>
<h1 align="center">Rylvo</h1>
<p align="center">A small 3D game engine for scripts and AI agents · C++20 · MIT</p>

![Cove, rendered on Android with Rylvo](assets/cove.svg)

**[Быстрый старт на русском](docs/ru.md)** · [Agent protocol](docs/protocol.md) · [Builds](https://github.com/iHOWi2/rylvo/actions)

Run a scene from the shell, change it with JSON, step time at 60 Hz and capture a PNG. `serve` keeps the scene and renderer alive across requests. No model, editor or network service is required at runtime.

This is an early prototype. Cove uses procedural triangle meshes, atmospheric shading, a half-resolution planar reflection and animated water. Motion is constant velocity; there is no collision solver, asset importer or Android app yet.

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

Test with `python3 tests/cli.py build/rylvo examples/cove.json`. Add `--gpu` to verify PNG dimensions and scene-dependent rendering. The preview above is a downsampled 2560×1440 capture of [Cove](examples/cove.json) on a Mali-G57 MC2.

## Credits

Rylvo code is [MIT licensed](LICENSE). Third-party sources are fetched into the build directory and retain their own licenses: [nlohmann/json](https://github.com/nlohmann/json) (MIT), [stb_image_write](https://github.com/nothings/stb) (MIT or public domain), [GLFW](https://www.glfw.org/) (zlib), [glad](https://github.com/Dav1dde/glad) (MIT and Khronos notices), [EGL headers](https://github.com/KhronosGroup/EGL-Registry) (Khronos). See [dependency pins](cmake/dependencies.cmake).
