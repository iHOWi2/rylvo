# Colour grading · Rylvo 0.13

A scene's `grade` runs a colour and lens pass over every frame the engine renders or records, like the colour page of a video editor. Without it (or with `{}`) frames are untouched, bit for bit.

```json
"grade": {"preset": "cinematic", "exposure": 0.3, "contrast": 1.2, "saturation": 1.1,
          "temperature": 0.15, "vignette": 0.3, "bloom": 0.4, "grain": 0.05,
          "shadow_tint": [0.9, 1.0, 1.1], "highlight_tint": [1.08, 1.0, 0.9],
          "lut": "looks/kodak.cube", "lut_strength": 0.7}
```

| Field | Range (neutral) | Effect |
|---|---|---|
| `preset` | none, cinematic, vivid, warm, cold, noir, vintage, dreamy | Starting values; every other field overrides them |
| `exposure` | −5…5 (0) | Stops, in linear light |
| `brightness` | −1…1 (0) | Lifts or lowers everything |
| `contrast` | 0…3 (1) | Around mid grey |
| `gamma` | 0.2…5 (1) | Midtones; above 1 brighter |
| `saturation` | 0…3 (1) | 0 is black and white |
| `vibrance` | −1…1 (0) | Saturates muted colours more than vivid ones |
| `temperature`, `tint` | −1…1 (0) | White balance: warm/cool, magenta/green |
| `shadows`, `highlights` | −1…1 (0) | Lift or crush dark areas; brighten or recover bright ones |
| `shadow_tint`, `highlight_tint` | RGB 0…2 ([1, 1, 1]) | Split toning, e.g. teal shadows and orange highlights |
| `fade` | 0…1 (0) | Raises blacks (matte film) |
| `bloom`, `bloom_threshold`, `bloom_radius` | 0…2 (0), 0…1 (0.75), 0.25…4 (1) | Glow around bright areas |
| `sharpen` | 0…2 (0) | Unsharp mask |
| `chromatic` | 0…1 (0) | Colour fringes toward the edges |
| `vignette` | 0…1 (0) | Darker corners |
| `grain` | 0…1 (0) | Film grain, new every frame (deterministic per frame time) |
| `lut`, `lut_strength` | .cube path, 0…1 (1) | A 3D LUT (2–65 points per axis, DOMAIN_MIN/MAX honoured) applied after the grade |

Order: chromatic aberration and sharpening, then in linear light bloom, exposure, white balance, shadows/highlights, split toning and contrast (with a soft roll-off when the image is pushed past white), then in display space brightness, gamma, saturation, vibrance, fade, the LUT, vignette and grain.

**Animated grades.** Numeric fields can be keyed in `animation.environment` under `grade`; they interpolate with the key's `ease` and override the scene's values:

```json
"animation": {"environment": [
  {"time": 0, "grade": {"saturation": 1, "exposure": 0}},
  {"time": 4, "grade": {"saturation": 0, "exposure": -1.5}, "ease": "in_out"}]}
```

Keys alone are enough: without a `grade` object they start from neutral values.

**What it affects.** `render`, `record`, `bench` and the desktop viewer. `look`, `pick` and the other queries describe the scene itself and are not graded. Saving elsewhere rebases the LUT path.

**Tips.** Grade at the size you record: bloom, grain and sharpening are scaled to the frame. Use `render` with `inline` to compare looks quickly, then record. Free .cube LUTs are widely available; `lut_strength` below 1 keeps strong looks subtle.
