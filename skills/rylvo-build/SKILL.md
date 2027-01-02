---
name: rylvo-build
description: Package a Rylvo scene as a game for Windows or Linux - game settings (title, window, fullscreen, icon, id, version), the files op to see what ships, rylvo build with --zip, --runtime for other platforms, licenses and credits. Use when the user wants a playable build to share.
---

# Building a game

1. Add settings: `{"op": "patch", "data": {"game": {"title": "Sky Raft", "id": "com.example.skyraft", "version": "1.0.0", "window": [1280, 720], "icon": "ui/icon.svg"}}}`.
2. Check what ships: `{"op": "files"}` lists every file with what uses it, and `missing` ones. Keep all files inside the scene folder.
3. Save the scene, then build: `rylvo build scene.json dist/SkyRaft --zip`.
4. Test: run `dist/SkyRaft/Sky-Raft` (no arguments). F11 fullscreen, Esc quit.
5. Other platform: download the runtime from the GitHub release and pass `--runtime rylvo.exe`.

Notes: controls, HUD, sound and triggers all work in the build. CC-BY assets need credits shown to players; the CREDITS.md files are shipped. The ZIP is deterministic.
