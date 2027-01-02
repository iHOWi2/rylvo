---
name: rylvo-dev
description: Inspect and drive a running Rylvo game through its developer channel - on a phone (APK built with --dev, over adb) or on the desktop (rylvo play --dev) - with rylvo device - status, eval, hud, events (logs and errors), pause, step, input, live patch and restart. Use to debug a game as it runs on a real device.
---

# Developer channel

- Open: `rylvo build scene.json out --target android --runtime RT.zip --dev` (APK) or `rylvo play scene.json --dev [PORT]` (desktop, 127.0.0.1:7878).
- Talk: `rylvo device REQUEST` (phone: runs adb forward to `localabstract:rylvo-dev`; add `--serial`, `--adb PATH`) or `rylvo device --local --port 7878 REQUEST`. Without REQUEST it relays JSON lines on stdin.
- REQUEST is an op name (`status`) or JSON (`'{"op": "eval", "expr": "coins"}'`).

## Ops
`status` · `inspect` {id} · `eval` {expr} · `hud` (this screen's layout) · `events` {since} (trigger events with `seq`, logs, errors; use `next`) · `pause` / `resume` · `step` {frames} (paused only) · `input` {actions, frames} · `tap` {x, y, frames} · `patch` {data} · `restart`.

## Workflow
1. `status`, then `events` since 0 to read logs and failed actions.
2. `pause`, `input` + `step` to reproduce tick by tick; `eval` / `hud` to check.
3. Fix the scene file, rebuild. Never publish a `--dev` build.
