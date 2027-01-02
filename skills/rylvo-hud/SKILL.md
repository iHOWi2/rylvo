---
name: rylvo-hud
description: Build heads-up displays in Rylvo - themed text, health and progress bars, score counters bound to entity meta, images, panels, crosshairs, on-screen buttons and joysticks, custom fonts and styles - and read them back with the hud op. Use for game UI, overlays on videos and touch controls.
---

# HUD in Rylvo

```json
{"op": "patch", "data": {"hud": {"theme": "cartoon", "elements": {
  "score": {"type": "text", "text": "Score {hero.meta.score|0}", "panel": true},
  "hp": {"type": "bar", "value": "{hero.meta.hp}", "max": 100, "offset": [0, 90]},
  "aim": {"type": "crosshair"}}}}}
```

- Units: HUD pixels in a 1080-tall screen; `anchor` (top_left, top, top_right, left, center, right, bottom_left, bottom, bottom_right) + `offset` [x, y down]; `safe_area` margin.
- Types: text, bar, image (PNG/JPEG/SVG), panel, crosshair, button (`action`, `label` or `icon`), joystick (`action_x`/`action_y`). SVG stays sharp at any size; `tint` recolours images and icons.
- Templates: `{id.meta.key}`, `{time}`, `{tick}`, `{id.position.x}`, `{id.speed}`, `{x|fallback}`; `visible` can be a template.
- Themes: clean, scifi, fantasy, cartoon, minimal. Restyle with `style` (whole HUD) or the same fields per element: text_color, accent, background, border_color, fill, outline_color, border_width, radius, shadow, outline, weight, font (body, display or a .ttf).
- Keep scores in `meta` and change them with trigger actions (`{"meta": {"id": "hero", "set": {"score": "$n"}}}`); the HUD follows.
- Check: `{"op": "hud", "width": 1920, "height": 1080}` lists rectangles and resolved text; `render` to see it. `"hud": false` on render/record hides it.
- Touch: buttons and joysticks work with the mouse in `rylvo play` (and with touch on phones later).

## Containers and menus
- `row`, `column`, `grid` place elements that say `"in": "NAME"` (by `order`, then name); fields `gap` (12), `padding` (16 with `panel`), `align` (`start`, `center`, `end`, `stretch`), `columns` (grid). No `anchor` inside a container.
- Menu: a centred `column` with `"visible": "{paused}"`, a title text and buttons with `width` and `height` (rectangular, theme corners); a trigger `{"when": "pressed(resume)", ...}` acts on them. Buttons need no controls block and no binding.
- Test it: `{"op": "tap", "x": ..., "y": ..., "width": 1920, "height": 1080}` presses what is there (use rects from the `hud` op at the same size); the dev channel has `tap` on the device screen.

