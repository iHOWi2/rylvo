---
name: rylvo-build
description: Package a Rylvo scene as a game for Windows, Linux or Android (APK) - game settings (title, window, fullscreen, icon, id, version), the files op to see what ships, rylvo build with --zip, --runtime for other platforms, licenses and credits. Use when the user wants a playable build to share.
---

# Building a game

1. Add settings: `{"op": "patch", "data": {"game": {"title": "Sky Raft", "id": "com.example.skyraft", "version": "1.0.0", "window": [1280, 720], "icon": "ui/icon.svg"}}}`.
- `--dev` builds open the developer channel (skill rylvo-dev) for debugging on the device; release builds leave it out.
2. Check what ships: `{"op": "files"}` lists every file with what uses it, and `missing` ones. Keep all files inside the scene folder.
3. Save the scene, then build: `rylvo build scene.json dist/SkyRaft --zip`.
4. Test: run `dist/SkyRaft/Sky-Raft` (no arguments). F11 fullscreen, Esc quit.
5. Other platform: download the runtime from the GitHub release and pass `--runtime rylvo.exe`.

Notes: controls, HUD, sound and triggers all work in the build. CC-BY assets need credits shown to players; the CREDITS.md files are shipped. The ZIP is deterministic.

## Android
`rylvo build scene.json dist --target android --runtime rylvo-android-runtime.zip` (needs `game.id`; apksigner from the Android SDK or Termux signs with a debug key, `--keystore` for releases). Give touch games HUD joysticks and buttons (see examples/mobile.json); a finger elsewhere looks around.

## Icon
- `game.icon` (PNG, JPEG or SVG, square looks best) is the window and Android launcher icon; without it a tile with the title's first letter is generated (`game.icon_text`, `game.icon_color`).
- Look before building: `{"op": "icon", "size": 192}` returns a base64 PNG (`generated` says which).

