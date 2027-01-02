# Building games · Rylvo 0.19

`rylvo build` turns a scene into a game you can hand to someone: a folder (and optionally a ZIP) with the runtime, the scene, every file it uses, the licenses and the asset credits. Double-click (Windows) or start (Linux) the executable inside and the scene plays in a window with its controls, HUD and sound.

```sh
rylvo build mygame/scene.json dist/MyGame --zip
```

```
dist/MyGame/
  My-Game(.exe)        the runtime, named after the game; started without arguments it plays game/scene.json
  game/scene.json      the scene
  game/...             every file the scene uses, in the same folders
  licenses/            Rylvo, its parts and the fonts
  README.txt
dist/MyGame.zip        the same folder, for sharing (deterministic: same input, same bytes)
```

## Game settings

```json
"game": {"title": "My Game", "id": "com.example.mygame", "version": "1.0.0",
         "window": [1280, 720], "fullscreen": false, "icon": "ui/icon.svg", "orientation": "landscape"}
```

`title` names the window and the executable (without a `game` object, the scene file's name is used), `window` and `fullscreen` set how it opens (F11 toggles fullscreen, Esc quits), `icon` (PNG, JPEG or SVG) becomes the window icon. `id`, `version` and `orientation` are for the Android package.

## What gets shipped

The `files` op lists every file the scene uses and what uses it: models (with the buffers and textures a .gltf names; a whole fetched package when the model comes from one), materials and their images, sound files, the HDRI sky, the LUT, HUD images, icons and fonts, files named by trigger spawns and patches, the game icon, and the CREDITS.md files of the asset folders they come from. Files are copied into the same relative place, so nothing in the scene needs rewriting. A file that is missing or lies outside the scene folder stops the build before anything is written; the build is assembled beside the destination and moved into place only when complete. An existing non-empty destination is kept unless `--force`.

## Options

| Option | Meaning |
|---|---|
| `--zip` | Also write `out.zip` |
| `--force` | Replace an existing destination |
| `--name NAME` | Executable and archive name |
| `--runtime FILE` | Ship another runtime, e.g. `rylvo.exe` from the Windows release to build a Windows game on Linux |
| `--target desktop` | The default; `android` follows in the next version |

## Runtimes

Tagged versions publish `rylvo-linux-x86_64.tar.gz` and `rylvo-windows-x86_64.zip` on the GitHub releases page. A game for the platform you build on needs nothing else; for the other one, pass its executable with `--runtime`. The Windows runtime needs the Microsoft Visual C++ runtime, which most Windows PCs already have. Linux builds run where the build machine's C++ library version or newer is present.

## Licenses

Rylvo is MIT-licensed; the fonts use the SIL Open Font License; the other parts are MIT, zlib or public domain (licenses/THIRD-PARTY.md). Games made with Rylvo can be sold and shared: keep the licenses folder and the asset credits with them, and check each asset's own license (CC-BY assets need the credits shown to players, for example on a credits screen).
