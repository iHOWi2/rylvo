# Prefabs · Rylvo 0.24

A prefab is a reusable entity: a crate, a torch with its flame, a coin worth some points. Make one once, place it many times, change it in one place. Rylvo ships ready-made prefabs, and a scene can declare its own, build them on the ready-made ones, or load them from files shared by several levels.

```json
{"prefabs": {
   "torch":    {"kind": "box", "scale": 0.2, "color": [0.4, 0.3, 0.2],
                "parts": {"flame": {"kind": "effect", "position": [0, 1, 0], "effect": {"type": "fire"}}}},
   "bigcrate": {"prefab": "builtin:crate", "scale": 2, "color": [0.2, 0.4, 0.9]},
   "bell":     "kit/bell.json"},
 "entities": {
   "t1":   {"prefab": "torch", "position": [-3, 0, 0]},
   "t2":   {"prefab": "torch", "position": [-6, 0, 0], "scale": 0.5,
            "parts": {"flame": {"position": [0, 2, 0]}, "glow": {"kind": "rock", "position": [0, 3, 0], "scale": 0.1}}},
   "box1": {"prefab": "bigcrate", "position": [4, 5, 0]},
   "camp": {"prefab": "builtin:campfire", "position": [0, 0.5, -4], "parts": {"smoke": null}}}}
```

## Using a prefab

An entity with `"prefab": NAME` starts from the prefab and its own fields override the prefab's (a JSON Merge Patch: objects such as `meta` or `body` merge, lists and values replace). `kind` may come from the prefab; `position` is usually the entity's own. Spawn actions use prefabs the same way: `{"spawn": {"id": "coin$n", "entity": {"prefab": "builtin:coin", "position": [0, 1, 0]}}}`.

## Ready-made prefabs

| Name | What |
|---|---|
| `builtin:crate` | A wooden box with a body: falls, tumbles, floats |
| `builtin:buoy` | A light red float that bobs on the waves |
| `builtin:coin` | A small gold pickup, tags `coin` and `pickup`, `meta.value` 1 |
| `builtin:rock_pile` | Three rocks (parts `left`, `right`) |
| `builtin:campfire` | Fire with smoke and a stone (parts `smoke`, `stones`) |
| `builtin:fountain` | A fountain with a stone basin (part `basin`) |
| `builtin:lookout` | A tower with a beacon fire on top (part `beacon`) |

The `prefabs` op returns their full definitions (and the scene's own prefabs), to use as they are, override per entity, build on (`{"prefab": "builtin:crate", ...}` in the scene's prefabs), or copy and change.

## Your own prefabs

`prefabs` maps names to entity templates: any entity fields, `parts`, and `prefab` to build on another prefab (up to 8 levels; circles are refused). A string is a `.json` file with one template, so several levels can share it; paths inside the file (models, materials, sound files) are relative to the file. `files` and `rylvo build` ship prefab files and everything any prefab uses (a spawn may use any of them).

## Parts

`parts` attaches entities to their owner: each part is an entity named `OWNER.PART` (`t1.flame`), positioned relative to its owner and carried by it. An instance changes a prefab's parts by name (`{"flame": {"position": [0, 2, 0]}}` merges), adds new ones, or drops one with `null`. Part names are letters, digits, `_` and `-`; parts may have parts (4 levels) and prefabs of their own.

Parts are ordinary entities in every other way: expressions (`t1.flame.position.y`, `exists(camp.smoke)`), HUD text (`{t1.flame.meta.lit}`), triggers (`who.ids`, action targets) and `inspect` (`{"op": "inspect", "id": "t1.flame"}` shows it whole, with `part_of`). Their id comes from the owner, so they cannot be renamed or duplicated on their own: rename or duplicate the owner and its parts follow, references to them included. `remove` (the op or the action) on a part drops it in the owner's `parts`.

## What is saved

A saved scene keeps each instance's `prefab` and only what differs from it, parts included (changed ones, added ones, `null` for removed ones). So changing a prefab changes every instance that did not override that field, and run-time changes (a part's meta set by a trigger, a part removed) survive saving, undo and checkpoints. Entities count toward the 512 limit with their parts.
