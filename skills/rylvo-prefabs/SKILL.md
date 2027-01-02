---
name: rylvo-prefabs
description: Reuse entities in Rylvo scenes with prefabs - ready-made ones (builtin:crate, buoy, coin, rock_pile, campfire, fountain, lookout), the scene's own (inline, built on others, or shared .json files), per-entity overrides, parts named OWNER.PART, spawning instances, and how saving keeps only what differs. Use when a scene repeats objects or needs compound objects.
---

# Prefabs in Rylvo

- List: `{"op": "prefabs"}` (ready-made definitions + the scene's own).
- Place: `{"prefab": "builtin:crate", "position": [0, 5, 0]}`; override anything: `"scale": 2, "meta": {"value": 5}`.
- Own: `"prefabs": {"torch": {"kind": "box", "scale": 0.2, "parts": {"flame": {"kind": "effect", "position": [0, 1, 0], "effect": {"type": "fire"}}}}}`; build on another with `"prefab": "builtin:crate"`; share across levels with `"bell": "kit/bell.json"` (paths relative to that file).
- Parts: entities `OWNER.PART` (`t1.flame`), relative to the owner. Per instance: `"parts": {"flame": {"position": [0, 2, 0]}, "extra": {...}, "smoke": null}`.
- Spawn: `{"spawn": {"id": "coin$n", "entity": {"prefab": "builtin:coin", "position": [0, 1, 0]}}}` (parts come too).

## Rules
- Parts work in expressions, HUD, triggers and `inspect` by id; rename/duplicate the owner, not a part; `remove` on a part drops it.
- Saved scenes keep `prefab` + differences only: edit the prefab to change all instances that do not override that field.
- 512 entities including parts; prefabs build on each other up to 8 deep, parts nest 4 deep.
