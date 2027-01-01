# Camera and animation

## Camera

| Field | Meaning |
|---|---|
| `camera` | Position; y at least 0.1 |
| `yaw` | Heading in degrees; 0 looks toward -Z, positive turns right |
| `pitch` | Tilt, -89 to 89; positive looks up |
| `roll` | Bank, -180 to 180; positive turns the image clockwise |
| `fov` | Vertical field of view, 20 to 85 |
| `look_at` | An entity id or a point; yaw and pitch then aim at it |
| `follow` | `{"id": "boat", "offset": [0, 3, 8], "frame": "entity"}` keeps the camera at an offset from an entity; `frame: entity` turns the offset with the entity's heading (a chase camera), `world` keeps it fixed |

The view keeps Rylvo's raised horizon: the forward axis lands 42 % from the top of the image, so a `look_at` target appears there. Level views (pitch and roll 0) render exactly as before. Spatial queries (`look`, `pick`, `project`) use the same camera.

## Keyframes

```json
"animation": {
  "camera": [
    {"time": 0, "position": [0, 4, 18], "fov": 50},
    {"time": 8, "position": [12, 9, 6], "fov": 38, "ease": "in_out", "path": "spline"}
  ],
  "environment": [{"time": 0, "sun": -0.4, "daylight": 0}, {"time": 8, "sun": 0.3, "daylight": 0.4}],
  "entities": {
    "ferry": [
      {"time": 0, "position": [-20, 0, -10]},
      {"time": 4, "position": [0, 0, -4], "rotation": [0, 0.38, 0, 0.92], "path": "spline"},
      {"time": 8, "position": [20, 0, -12], "path": "spline"}
    ],
    "beacon": [{"time": 0, "color": [1, 0.2, 0.1], "scale": 1}, {"time": 0.5, "color": [1, 1, 0.6], "scale": 1.3, "ease": "step"}]
  }
}
```

- **Tracks.** `camera` keys `position`, `yaw`, `pitch`, `roll`, `fov`; `environment` keys `sun`, `daylight`; each entity track keys `position`, `rotation` (slerped quaternions), `scale`, `color`. A key may set any subset; each property interpolates between the keys that set it and holds its first and last values outside them.
- **Time.** `time` is seconds from tick 0 and must increase within a track. Tracks are applied on load, after every `step` and at the exact time of every recorded frame, so video is smooth at any frame rate.
- **Timing.** `ease` on a key shapes the segment that ends there: `linear`, `in`, `out`, `in_out` or `step` (hold, then jump).
- **Paths.** `"path": "spline"` moves positions along a Catmull-Rom curve through the neighbouring keys instead of a straight line.
- **Rules.** Animated entities may not have a body or a velocity; they move like kinematic objects and push bodies. With `look_at` the camera track may not key yaw or pitch; with `follow` it may not key position. The order each frame is environment, entities, camera track, follow, then look_at.
- **State.** Animated values are written into the scene, so `inspect` shows them; `save` keeps the tracks.

`examples/voyage.json` combines a spline boat path, a chase camera, a sunrise and a flashing beacon:

```sh
rylvo record examples/voyage.json voyage.mp4 10 1920 1080 60
```
