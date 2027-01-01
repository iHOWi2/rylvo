# Controls · Rylvo 0.16

`controls` turns a scene into something you can play: a ready **scheme** (how the camera and the player move), default **bindings** for keyboard, mouse and gamepad, your own actions and bindings, and settings such as sensitivity and speed. The same controls are driven by a person in the desktop viewer, by an AI agent with the `input` op, and by a script inside `record`.

```json
"entities": {
  "hero": {"kind": "model", "asset": "assets/khronos-Fox/model.glb", "scale": 0.02, "position": [0, 0.2, 0],
           "character": {"height": 1.2, "radius": 0.35}}
},
"controls": {"scheme": "third_person", "player": "hero", "sensitivity": 1.2, "speed": 5,
             "bindings": {"interact": ["key:e", "gamepad:x"], "map": ["key:m"]}}
```

## Schemes

| Scheme | Camera | Movement |
|---|---|---|
| `third_person` | Behind and above the player (`distance`, `height`), turned by looking | Relative to the camera; the player turns toward where it walks |
| `first_person` | At eye height (0.92 × character height) | Relative to the view; the player faces the view |
| `top_down` | High above at a fixed `pitch` (−60°) and `yaw` | Relative to the screen |
| `vehicle` | Chases the player's heading | `move_y` throttle (reverse at 40%), `move_x` steers (more with speed), no side slip |
| `fly` | A free camera, no player | Along the view; `up`/`down` rise and sink |
| `none` | Untouched (free for tracks, `follow`, `look_at`) | None; actions still fire triggers |

The player is an entity with a `character`: an upright capsule (`height` 1.8, `radius` 0.35, `mass` 80 by default) standing on the entity position, simulated by the physics engine (it collides, pushes crates, is pushed back, floats in water) but never tips over. A character replaces `body`. Attach models, lights or sounds to it with `parent`, or make the character itself a model. Schemes other than `none` own the camera, so `follow`, `look_at` and camera keys are refused with them.

## Actions and bindings

| Action | Default inputs |
|---|---|
| `move_x` | D/A, right/left arrows, left stick X |
| `move_y` | W/S, up/down arrows, left stick Y |
| `look_x`, `look_y` | Mouse, right stick |
| `jump` | Space, gamepad A |
| `run` | Left Shift, LB (fly: left stick press) |
| `interact` | F, gamepad X |
| `fire` | Left mouse button, RT |
| `up`, `down` (fly) | Space/E/RB, Left Ctrl/Q/LB |

`bindings` maps an action to a list of inputs; an action you list replaces its defaults, and any new name is your own action. Inputs are `key:NAME` (letters, digits, `space`, `enter`, `tab`, `left_shift`, `left_control`, `up`, `f1`…), `mouse:left`/`right`/`middle` or `mouse:x`/`y`, and `gamepad:a`/`b`/`x`/`y`/`lb`/`rb`/`lt`/`rt`/`start`/`back`/`left_stick`/`right_stick`/`dpad_up`…, `gamepad:left_x`/`left_y`/`right_x`/`right_y`. A trailing `+` or `-` makes an input push an axis one way (`"move_y": ["key:w+", "key:s-"]`) or inverts an axis (`"gamepad:left_y-"`).

Triggers can fire on presses: `"action": "interact"` fires when the action is pressed by an entity inside the zone (a door, a chest, a lever), and without a `zone` on every press by the player (a horn, a menu key). See [behaviors.md](behaviors.md).

## Settings

| Field | Default | Meaning |
|---|---|---|
| `sensitivity` | 1 | Look speed multiplier (mouse and sticks) |
| `invert_y` | false | Inverted looking |
| `dead_zone` | 0.15 | Stick values below this count as zero; above it the range is rescaled |
| `smoothing` | 0.1 | 0 responds instantly; higher eases starts and stops |
| `speed`, `run_speed` | 4.5 / 8 (vehicle 14 / 24, fly 8 / 25) | m/s |
| `jump` | 5 | Take-off speed, m/s |
| `turn_speed` | 180 (vehicle 90) | Degrees per second for sticks and steering |
| `distance`, `height` | 5 / 1.6 (vehicle 8 / 2.5, top down 18) | Camera offset from the player |
| `pitch`, `yaw` | −12 (top down −60), the scene yaw | Starting camera angles |
| `facing` | +z for models, −z for built-in shapes | The player's front |

## Driving the controls

**People.** `rylvo play scene.json` reads the bindings from the keyboard, mouse (captured for looking; Esc quits) and the first gamepad, and plays the scene's sounds.

**AI agents.** The `input` op holds actions for some ticks and advances the world like `step`:

```json
{"op": "input", "actions": {"move_y": 1, "run": true}, "frames": 60}
{"op": "input", "look": {"yaw": 45}, "frames": 1}
{"op": "input", "sequence": [{"actions": {"move_y": 1}, "frames": 40}, {"actions": {"jump": true}, "frames": 20},
                             {"actions": {"move_x": -1}, "frames": 30}]}
```

Axes take −1…1, buttons `true`/`false`; `look` turns the camera by degrees like a mouse. A press counts once when an action goes from released to held, so repeat a jump with a gap between steps. The reply has the player's position, velocity and heading, the camera, and what fired. Inputs are released afterwards unless `"hold": true`. Like every change, `input` can be undone, and the same inputs always give the same result.

**Videos.** `record` takes the same steps as `"input": [...]` to film gameplay.

Camera angles, heading, vehicle speed and momentum are saved with the scene (`controls.state`); held inputs are not. Edits that do not change the scheme or player (a patch of the sun, a new crate) keep held inputs and momentum; changing the scheme or player resets momentum. `rename` of the player updates `player`, and `remove` refuses to remove it.
