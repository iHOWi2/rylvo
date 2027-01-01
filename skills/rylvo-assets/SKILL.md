---
name: rylvo-assets
description: Find, download, inspect and place free 3D assets in Rylvo - models (Poly Haven, Khronos samples, Sketchfab CC), PBR materials (Poly Haven, ambientCG) and HDRI skies - with credits. Use when a scene needs real objects, realistic surfaces or a photographic sky.
---

# Assets in Rylvo

## Built-in shapes
Procedural kinds `boat`, `box`, `island`, `pine`, `rock`, `tower`, `woodland` need no files. For textured shapes use a model with `"asset": "builtin:cube"`, `builtin:plane`, `builtin:sphere` or `builtin:cylinder` (1 m, base at y = 0) plus a `material`.

## Find and download (free)
```sh
rylvo assets search barrel                      # models
rylvo assets search "wet stone" --type material # PBR materials
rylvo assets search overcast --type hdri        # skies
rylvo assets fetch polyhaven:barrel_01 assets   # -> file to use, license, authors
```
Over MCP use `asset_search` / `asset_fetch` / `asset_credits`; returned paths are relative to the scene.
IDs: `polyhaven:x`, `ambientcg:x`, `khronos:x`, `sketchfab:uid` (needs `SKETCHFAB_TOKEN`; only CC0/CC-BY/CC-BY-SA). `--resolution 2k` for close-ups; 1k is enough for most shots.

## Use what you fetched
- Model: `{"op": "place", "id": "barrel", "entity": {"kind": "model", "asset": "assets/barrel_01-1k/model.gltf", "position": [2, 0, -3]}}`
- Material: `"material": "assets/ambientcg-Ground111-1k/material.json"`, or `{"file": "...", "tiling": [4, 4], "color": [1, 0.9, 0.8]}` to repeat and tint. Plain colours: `{"color": [r, g, b], "roughness": 0.3, "metallic": 1}`.
- Sky: `{"op": "patch", "data": {"sky": {"hdri": "assets/kloppenheim_06-1k/sky.hdr", "rotation": 0, "exposure": 0}}}`. Match `sun`/`daylight` to the picture; the HDRI does not light the scene.

## Check before placing
- `model` (op) or `rylvo assets inspect file`: bounds, nodes, clips. Scale from the bounds; the model's origin is its base.
- `asset` and material paths are relative to the scene folder; `#node` picks one node of a file.
- Limits: 256 MiB of models, textures and sky per scene; textures up to 4096².

## Credits
Every fetch updates `assets/CREDITS.md` (author, license, link). Mention it when you hand over renders or videos; CC-BY assets require attribution. Kenney packs: the user downloads the zip; add it with `rylvo assets import pack.zip assets`.
