---
name: rylvo-assets
description: Find, download, inspect and place glTF/GLB models in Rylvo, including free Poly Haven assets. Use when a scene needs real-world objects beyond the built-in kinds.
---

# Models and assets in Rylvo

## Built-in kinds
`boat`, `box`, `island`, `pine`, `rock`, `tower`, `woodland` are procedural and need no files.

## Free library (CC0, Poly Haven)
```sh
rylvo assets search "barrel" 10
rylvo assets fetch barrel_01 assets 1k
rylvo assets inspect assets/barrel_01-1k/model.gltf
```
Fetch writes `assets/ID-RES/model.gltf` with its textures. Search, fetch and convert need Python 3.9+.

## Placing a model
```json
{"op": "place", "id": "barrel", "entity": {"kind": "model", "asset": "assets/barrel_01-1k/model.gltf", "position": [2, 0, -3], "scale": 1, "yaw": 30}}
```
- `asset` is relative to the scene file's folder; add `#node` to use one node of a file.
- `model` (the op) reports bounds, node names, triangles and materials; use bounds to choose `scale` and to sit the model on the ground (its base is its local origin).
- Models can have a `rotation` quaternion, a `body` (convex hull collision) or animation tracks.
- Limits: 256 MiB of models per scene; glTF 2.0 meshes with PBR textures and alpha masks. Skinned and node-animated files keep their clips (up to 1024 joints); play them with the entity field `clips` (see rylvo-camera-animation).

## Tips
- Inspect first, then scale: many assets are authored in metres but some are huge or tiny.
- Reuse one asset for many instances; each file is loaded once.
- A missing package error tells you the exact `rylvo assets fetch` command to run.
