# Behaviours · Rylvo 0.14

Three ways to make a scene react without a script: attach entities to each other, let zones trigger actions, and let the wind push bodies. All of it is deterministic, undoable and saved with the scene.

## Attached entities

```json
"boat":  {"kind": "boat", "position": [0, 0, 0]},
"flag":  {"kind": "box", "position": [0, 2.5, 0], "scale": 0.3, "parent": "boat"},
"smoke": {"kind": "effect", "position": [0, 1, 1], "effect": {"type": "smoke"}, "parent": "boat"}
```

With `parent`, `position` and `rotation` are in the parent's frame: the child follows the parent's position and rotation (not its scale), whether the parent is static, moves with a velocity, plays a track, or is a simulated body. Children of children work up to 16 levels. Attached entities push bodies like other movers but cannot have a `body`, a `velocity` or a track of their own. An offset that would carry a child past the edge of the world is clipped to it, like a spline. `inspect` shows the local offset; `query`, `look` and the renderer use the world position. `rename` updates children; `remove` refuses to orphan them unless they are removed in the same request.

## Triggers

```json
"triggers": {
  "goal": {
    "zone": {"center": [0, 1, -20], "size": [6, 3, 1]},
    "who": {"tags": ["ball"]},
    "on": "enter",
    "actions": [
      {"effect": {"id": "fireworks"}},
      {"color": {"id": "scoreboard", "color": [0.1, 1, 0.2]}},
      {"meta": {"id": "scoreboard", "set": {"last_goal": "$entity"}}},
      {"spawn": {"id": "confetti_$n", "entity": {"kind": "effect", "position": [0, 2, -20], "effect": {"type": "sparks", "burst": 80}}}},
      {"patch": {"grade": {"preset": "vivid"}}}]}}
```

| Field | Meaning |
|---|---|
| `zone` | `{center, size}` (axis-aligned box) or `{center, radius}` (sphere). An entity is inside when its base point is. |
| `who` | Optional `ids`, `tags` (any of), `kinds`; all given lists must match. By default every entity except effects. |
| `on` | `enter` (default), `exit`, or `inside` (every tick while inside). |
| `action` | Fire when this control action is pressed (see [controls.md](controls.md)) by an entity inside the zone; without `zone`, on every press by the player. |
| `once`, `cooldown` | Fire only the first time; or wait this many seconds between firings. |
| `actions` | Up to 32, run in order for the entity that fired. |

| Action | Does |
|---|---|
| `{"impulse": {"id", "velocity"}}` | Adds to a body's (or mover's) velocity |
| `{"velocity": {"id", "velocity"}}` | Sets it |
| `{"color": {"id", "color"}}` | Recolours an entity |
| `{"tag": {"id", "add" / "remove"}}` | Edits tags |
| `{"meta": {"id", "set"}}` | Merges into the entity's `meta` (score, state, notes) |
| `{"remove": "id"}` | Removes an entity |
| `{"spawn": {"id", "entity"}}` | Places a new entity (use `$n` in the id for unique names) |
| `{"effect": {"id", "duration"}}` | Restarts an effect now (bursts replay), optionally for a while |
| `{"clip": {"id", "name", "speed", "loop"}}` | Starts a model's animation clip now |
| `{"patch": {...}}` | Any JSON Merge Patch of the scene: weather, grade, sun, other triggers... |

In action strings, `$entity` is the entity that fired the trigger, `$trigger` its name and `$n` how many times it has fired. Each placeholder is replaced once, so ids may contain any characters. Zones are checked after every tick of `step`, `record`, `bench` and the viewer; a scene with triggers steps one tick at a time so nothing is skipped. `step` and `record` replies list what fired (`triggers`: trigger, event, entity, tick; up to 256, with `triggers_total`). `rename` updates literal targets of actions (and parents of spawned entities), but not ids inside a `patch` action. An action that cannot run (a removed entity, an invalid spawn) is reported in the event's `errors` and the others still run. Trigger state (who is inside, times fired) is part of the scene: undo restores it and a reloaded save does not fire `enter` again for entities already inside.

Variables, expressions, condition (`when`) and timer (`every`) triggers, guards (`if`) and the `set`, `if`, `after` and `log` actions are described in [logic.md](logic.md).

## Wind on bodies

```json
"weather": {"wind": [8, 0]}, "physics": {"wind": 1}
```

`physics.wind` (0–10, default 0) is an air drag coefficient: every simulated body feels 0.5 × 1.2 × wind × area × |v|² toward the wind's velocity, with area from its volume. Light bodies drift and tumble; heavy ones barely move. Without it, wind only moves particles, rain and snow.
