---
name: rylvo-camera-animation
description: Frame shots and animate Rylvo scenes with pitch, roll, look_at, follow and keyframe tracks for the camera, sun and entities. Use when directing a shot, moving objects along paths, or preparing a video.
---

# Camera and animation in Rylvo

## Camera
`camera` position (y at least 0.1), `yaw`, `pitch` (-89 to 89), `roll`, `fov` (vertical, 20 to 85).
- `"look_at": "boat"` or `[x, y, z]` aims yaw and pitch automatically.
- `"follow": {"id": "boat", "offset": [0, 3, 10], "frame": "entity"}` is a chase camera; `"world"` keeps a fixed offset.
- A `look_at` target appears 42 % from the top of the frame. To keep a tall subject whole, back off or raise the offset rather than tilting more.

## Keyframes
```json
"animation": {
  "camera": [{"time": 0, "position": [0, 4, 18], "fov": 50},
             {"time": 6, "position": [10, 8, 6], "fov": 40, "ease": "in_out", "path": "spline"}],
  "environment": [{"time": 0, "sun": -0.4, "daylight": 0}, {"time": 6, "sun": 0.3, "daylight": 0.4, "grade": {"exposure": 0.3}}],
  "entities": {"ferry": [{"time": 0, "position": [-20, 0, -8]},
                         {"time": 6, "position": [20, 0, -10], "rotation": [0, -0.38, 0, 0.92], "path": "spline"}]}
}
```
- Camera keys: position, yaw, pitch, roll, fov. Environment: sun, daylight. Entities: position, rotation (quaternion), scale, color.
- `time` is seconds from tick 0 and must increase. Properties interpolate between the keys that set them and hold outside.
- `ease` on a key shapes the segment ending there: linear, in, out, in_out, step. `"path": "spline"` curves positions smoothly through keys; overshoot is clipped to the world (camera stays at y >= 0.1).
- Rules: animated entities have no body or velocity (they push bodies). With look_at, don't key yaw/pitch; with follow, don't key camera position.

## Directing tips
- Block the shot first: place the camera, `render inline`, adjust, then add keys.
- Use 3+ keys with `spline` for natural camera moves; `in_out` for starts and stops.
- Check framing over time: `step` through the shot and `look` at a few times; the subject's coverage should stay in a steady range.
- To face an entity along heading h degrees (same convention as camera yaw: 0 faces -Z, 90 faces +X), use `rotation` [0, -sin(h/2), 0, cos(h/2)]; for example h = 90 gives [0, -0.7071, 0, 0.7071].

## Character and object animation (glTF clips)
Animated glTF/GLB models (skins or animated nodes) play their own clips. `model` lists the clips and durations.
```json
"fox": {"kind": "model", "asset": "Fox.glb", "position": [0, 0, 0], "scale": 0.02,
        "clips": [{"name": "Walk", "end": 3, "fade_out": 0.4}, {"name": "Run", "start": 2.6, "fade_in": 0.4}]}
```
- Layer fields: `name`, `speed`, `offset`, `weight`, `start`/`end` (scene seconds), `fade_in`/`fade_out`, `loop`.
- Crossfade by overlapping an ending layer's `fade_out` with a starting layer's `fade_in`. Weights summing below 1 blend toward the rest pose.
- Move the character with an entity track (position/rotation) while a clip plays; match `speed` to the travel speed to avoid foot sliding.
- Queries see the current pose; physics uses the rest pose.
