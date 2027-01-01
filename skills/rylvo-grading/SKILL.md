---
name: rylvo-grading
description: Colour-grade Rylvo renders and videos like a video editor - exposure, contrast, saturation, white balance, split toning, bloom, vignette, grain, sharpening, LUTs, presets and keyframed grades. Use to give shots a look or to fix exposure and colour.
---

# Colour grading in Rylvo

Add `grade` to the scene (patch it in). It changes rendered and recorded frames only; queries see the raw scene.

```json
{"op": "patch", "data": {"grade": {"preset": "cinematic", "exposure": 0.2, "saturation": 1.1, "vignette": 0.3}}}
```

- Presets: `cinematic` (teal/orange, contrast, light bloom), `vivid`, `warm`, `cold`, `noir`, `vintage`, `dreamy`. Fields after the preset override it.
- Light: `exposure` (stops), `brightness`, `contrast`, `gamma`, `shadows`, `highlights`, `fade`.
- Colour: `saturation` (0 = B/W), `vibrance`, `temperature` (+ warm), `tint` (+ magenta), `shadow_tint`/`highlight_tint` ([r, g, b] multipliers, [1,1,1] neutral).
- Lens and film: `bloom` (+ `bloom_threshold`, `bloom_radius`), `sharpen`, `chromatic`, `vignette`, `grain`.
- LUT: `"lut": "looks/film.cube"` with `lut_strength`.
- Remove with `{"grade": null}`; `{}` is an exact no-op.

## Animate a grade
```json
{"op": "patch", "data": {"animation": {"environment": [
  {"time": 0, "grade": {"saturation": 1}}, {"time": 3, "grade": {"saturation": 0.2, "exposure": -1}, "ease": "in_out"}]}}}
```

## Workflow
1. `render` with `inline: true` at the recording size; compare two or three looks.
2. Small steps: exposure ±0.3, contrast 1.05–1.3, saturation 0.8–1.3 usually suffice; strong looks come from presets, split toning or a LUT.
3. Keep grain below 0.1 and chromatic below 0.3 for clean footage; bloom 0.2–0.6 with threshold 0.6–0.8 for glowing skies and fire.
4. Record (see rylvo-video); every frame is graded the same way.
