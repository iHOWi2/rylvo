---
name: rylvo-controls
description: Make a Rylvo scene playable and play it - player characters, control schemes (third person, first person, top down, vehicle, fly), bindings for keyboard/mouse/gamepad, custom actions, sensitivity and speed settings, the input op to move and look as an agent, press-triggered actions, and scripted gameplay videos.
---

# Controls in Rylvo

## Make it playable
1. Give the player a capsule: `"character": {"height": 1.8, "radius": 0.35}` on any entity (often a model).
2. Add `"controls": {"scheme": "third_person", "player": "hero"}`. Schemes: third_person, first_person, top_down, vehicle, fly (no player), none (camera free; actions only).
3. Tune: `speed`, `run_speed`, `jump`, `sensitivity`, `invert_y`, `dead_zone`, `smoothing`, `turn_speed`, `distance`, `height`, `pitch`.
4. Bind your own: `"bindings": {"interact": ["key:e", "gamepad:x"], "map": ["key:m"]}` (listed actions replace defaults; new names are new actions). Axis directions: `"key:w+"`, `"key:s-"`.

## Play as an agent
```json
{"op": "input", "actions": {"move_y": 1}, "frames": 60}
{"op": "input", "sequence": [{"actions": {"move_y": 1, "run": true}, "frames": 45}, {"actions": {"jump": true}, "frames": 20}]}
{"op": "input", "look": {"yaw": -90}, "frames": 1}
```
Read `player.position`, `player.heading`, `camera` and `triggers` in the reply. Walking speed 4.5 m/s means 60 ticks ≈ 4.5 m. Use `look` then `render` to see what the player sees. Undo a bad move with `undo`.

## Reactions to buttons
Trigger with `"action": "interact"` and a zone: fires when the player presses it nearby. Without a zone: every press (horn, menu). Actions: sound, effect, patch (open doors, change grade), spawn, meta (scores).

## Film gameplay
`{"op": "record", "file": "run.mp4", "seconds": 6, "input": [{"actions": {"move_y": 1}, "frames": 360}]}`

## People
`rylvo play scene.json`: keyboard, mouse (captured; Esc quits) and gamepad, with sound.
