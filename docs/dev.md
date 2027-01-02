# Developer channel · Rylvo 0.23

A running game can answer questions while it plays: what tick it is at, what a variable holds, what the HUD shows, what fired and what failed. It can also be paused, stepped tick by tick, given input, edited live and restarted. The channel speaks the same JSON lines as `serve`, so agents and scripts use it the same way, on the desktop or on a phone.

## Opening it

| Where | How |
|---|---|
| Desktop | `rylvo play scene.json --dev` (port 7878) or `--dev 9000`; a game built with `rylvo build ... --dev` opens it too |
| Android | `rylvo build scene.json out --target android --runtime ... --dev`; the game listens on the local socket `@rylvo-dev` |

On the desktop the channel listens on 127.0.0.1 only, so other computers cannot reach it. On Android it is an abstract local socket; the app needs no extra permission, and only `adb` (USB debugging) reaches it. A `--dev` build says so in `game/dev.txt`. **Do not publish a `--dev` build**: anyone with adb access to the phone could change the game.

## Talking to it

`rylvo device` connects and relays JSON lines between the game and stdin/stdout, or sends one request:

```sh
rylvo device status                          # a phone over USB: adb forward, then the request
rylvo device '{"op": "eval", "expr": "coins"}'
rylvo device --local --port 7878             # rylvo play --dev on this computer; lines on stdin
rylvo device --serial emulator-5554 --adb /path/to/adb status
```

For a phone it runs `adb forward tcp:7878 localabstract:rylvo-dev` first (`--port` picks the computer's port). Any other client can do the same and connect to `127.0.0.1:7878`. One client at a time; requests are answered between frames.

## Requests

| op | Fields | Result |
|---|---|---|
| `status` | | `tick`, `paused`, `scene`, `title`, `version`, `entities`, frame `width`/`height`, `events` (the next event number) |
| `inspect` | `id` | The whole scene as it is now, or one entity |
| `eval` | `expr` | An expression's value ([logic.md](logic.md)) |
| `hud` | | The HUD as laid out on this screen: rectangles, text, bars, buttons, joysticks |
| `events` | `since` | Trigger events from that number on (each has `seq`): logs, errors, scene changes; the last 512 are kept. `next` is the number to ask for next time |
| `pause`, `resume` | | Stops or restarts time; the picture and the channel keep going |
| `step` | `frames` (1) | While paused: advances exactly that many ticks, with the events they fired |
| `input` | `actions`, `frames` (1) | Holds actions (`{"jump": 1}`, axes -1 to 1) for that many ticks, as if pressed on the device. A new scene (restart, goto, load_game) lets go |
| `tap` | `x`, `y`, `frames` (1) | Touches this screen's HUD at a point: the button or stick there is held (returns `hit`, null for nothing) |
| `patch` | `data` | JSON Merge Patch of the running scene (move things, change variables, add triggers) |
| `restart` | | The scene from its file again |

Replies are `{"ok": true, "result": ...}` or `{"ok": false, "code": ..., "error": ...}`; a `tag` in the request comes back. The channel does not save files; changes made through it last until the game closes.

## Typical use

1. Build with `--dev`, install, start the game.
2. `rylvo device status`; `rylvo device '{"op": "events", "since": 0}'` shows what happened so far, with logs and failed actions.
3. `pause`, then `input` and `step` to reproduce a problem tick by tick; `eval` and `hud` to see the result.
4. Fix the scene, rebuild without `--dev` for release.
