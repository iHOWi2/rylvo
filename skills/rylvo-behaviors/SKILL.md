---
name: rylvo-behaviors
description: Make Rylvo scenes react - attach entities to parents (flags on boats, lights on cars), trigger zones that run actions when something enters, leaves or stays (scores, doors, explosions, spawns, weather or grade changes), and wind that pushes bodies. Use for game-like logic and cause-and-effect shots.
---

# Behaviours in Rylvo

## Attach
`{"kind": "box", "position": [0, 2, 0], "parent": "boat"}`: position/rotation are relative to the parent, which carries the child (bodies and animated parents too). Children have no body, velocity or track. `inspect` shows local offsets; `query` shows world positions.

## Trigger zones
```json
{"op": "patch", "data": {"triggers": {"goal": {
  "zone": {"center": [0, 1, -20], "size": [6, 3, 1]}, "who": {"tags": ["ball"]}, "on": "enter",
  "actions": [{"effect": {"id": "fireworks"}}, {"meta": {"id": "board", "set": {"score": "$n"}}}]}}}}
```
- `zone`: box `{center, size}` or sphere `{center, radius}`; inside = the entity's base point.
- `on`: enter | exit | inside (every tick); `once`; `cooldown` seconds. `action`: fire on a control press (skill rylvo-controls).
- Actions: impulse, velocity, color, tag, meta, remove, spawn, effect (restart now), clip (play now), patch (anything in the scene).
- `$entity`, `$trigger`, `$n` are replaced in action strings (`"spawn": {"id": "coin_$n", ...}`).
- `step`/`record` replies list fired triggers with ticks; failed actions appear in `errors`.
- Variables, conditions (`when`), timers (`every`, `after`), `set`/`if`/`log`: skill rylvo-logic.

## Wind
`"weather": {"wind": [x, z]}` plus `"physics": {"wind": 1}` makes bodies drift with the wind (0 = off).

## Tips
- Test with `batch` + `dry_run` or a `checkpoint`, then `step` and read `triggers`.
- Use tags in `who` so spawned entities can trigger zones too.
- Chain reactions: an action's `patch` can add or change other triggers.
- `rename` updates literal action targets, but not ids written inside a `patch` action: prefer `$entity` or direct actions.
