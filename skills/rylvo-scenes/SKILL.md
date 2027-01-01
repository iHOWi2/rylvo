---
name: rylvo-scenes
description: Build and edit Rylvo 3D scenes through the rylvo CLI, serve protocol or MCP tools. Use when creating a world, placing or changing entities, fixing validation errors, or planning any Rylvo task.
---

# Building Rylvo scenes

Rylvo is a deterministic 3D engine driven by JSON. A scene is one JSON object; every change goes through a request that is validated first and applied atomically.

## Coordinates and units
- +Y is up, units are about metres. The water surface is the plane y = 0.
- `yaw` 0 looks toward -Z; positive yaw turns right toward +X. `pitch` positive looks up, `roll` positive banks clockwise.
- An entity's `position` is its base point (the bottom centre for boxes, pines, rocks, towers, boats; the waterline centre for islands).
- Time advances in ticks of 1/60 s. `step 60` is one second.

## Minimal scene
```json
{"camera": [0, 4, 14], "landscape": false,
 "entities": {"boat": {"kind": "boat", "position": [0, 0, 0]},
              "crate": {"kind": "box", "position": [3, 0, -2], "scale": 0.8, "color": [0.8, 0.5, 0.3]}}}
```
Kinds: `boat`, `box`, `effect` (particles, see rylvo-effects), `island`, `pine`, `rock`, `tower`, `woodland`, `model` (glTF/GLB via `asset`). Limits: 512 entities, 48 islands+woodlands, positions within +-10000, scale 0.01 to 100.

## Workflow that works
1. `version` once to learn ops, kinds and limits; `schema` for the exact JSON Schema.
2. `look` (or `inspect`) to see what exists before changing anything.
3. Before placing on land, ask `ground` for the height at (x, z); place at that y.
4. Change the world with `patch` (JSON Merge Patch: objects merge, `null` deletes) or `place` (one entity).
5. `checkpoint` before experiments; `restore` to roll back.
6. `save` when the result is good.

```json
{"op": "patch", "data": {"entities": {"crate": {"position": [4, 0, -2]}, "old": null}}}
```

## Editing safely
- `undo` / `redo` (`steps`) revert or re-apply changes; `history` lists them. Every patch, place, step, record, batch, duplicate, remove, rename, restore and reload is one step; failed requests never change the world.
- `batch` runs several requests as one all-or-nothing change: `{"op": "batch", "requests": [...]}`. Add `"dry_run": true` to preview the resulting changes (a JSON Patch list) without applying them.
- `diff` shows what changed since a checkpoint or the previous step.
- `duplicate` (with `offset`), `remove` and `rename` (updates look_at, follow and tracks) save hand-written patches. Procedural rocks, islands and trees keep their exact shape: both set the entity `variant` seed (set `variant` yourself for a different shape).
- `parent` attaches an entity to another (relative position); `triggers` react to entities entering zones (skill rylvo-behaviors).
- Entities take `tags` (filter with `query {"has_tag": ...}`; `tag` on any request is only echoed back) and free `meta` JSON for game state or notes.
- `rylvo serve scene.json --journal log.jsonl` records a session; `rylvo replay scene.json log.jsonl` re-runs it and reports any difference.

## Errors are instructions
Every failure has a `code` and a message starting with the field path, for example `invalid_field: entities.crate.scale: expected number in [0.01, 100]`. Fix exactly that field and retry. Common codes: `invalid_field`, `invalid_request` (wrong or unknown request field), `not_found`, `conflict` (id taken or still referenced), `limit`, `out_of_bounds`, `forbidden` (outside `--root`), `gpu_unavailable`.

## Good habits
- Keep ids short and meaningful; they are used by queries, tracks and contacts.
- Change one thing, then verify with `look` or a small `render`.
- Unknown fields are rejected, so typos fail loudly instead of being ignored.
