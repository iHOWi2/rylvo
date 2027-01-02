# HUD · Rylvo 0.17

`hud` draws a heads-up display over every rendered and recorded frame and in the viewer: text, bars, images, panels, crosshairs, and on-screen buttons and joysticks. Pick a ready **theme**, restyle any part, or build your own look from scratch. The HUD is drawn after colour grading, so a noir grade never greys out your health bar.

```json
"hud": {
  "theme": "scifi",
  "elements": {
    "coins":  {"type": "text", "text": "Монеты: {hero.meta.coins|0}", "panel": true},
    "health": {"type": "bar", "value": "{hero.meta.hp}", "max": 100, "offset": [0, 80], "label": "{hero.meta.hp} HP"},
    "clock":  {"type": "text", "text": "{time}", "anchor": "top", "size": 48},
    "aim":    {"type": "crosshair", "shape": "dot"},
    "jump":   {"type": "button", "action": "jump", "label": "A"},
    "stick":  {"type": "joystick"},
    "logo":   {"type": "image", "file": "ui/logo.png", "anchor": "top_right", "width": 180}
  }
}
```

## Layout

Sizes and offsets are **HUD pixels in a 1080-pixel-tall screen**, so a layout looks the same at 720p, 4K or on a phone. Each element sits at an `anchor` (`top_left` default; `top`, `top_right`, `left`, `center`, `right`, `bottom_left`, `bottom`, `bottom_right`) inside the `safe_area` margin (24; room for notches and rounded corners), moved by `offset` [x right, y down]. `layer` orders overlaps. `visible` is true, false or a template (empty, 0, false and missing values hide). `opacity` fades an element.

## Elements

| Type | Fields |
|---|---|
| `text` | `text` (templates, `\n` for lines), `size` (36), `align`, `panel` (draw a background) |
| `bar` | `value` (number or template), `max` (100), `width` × `height` (320 × 24), `label` |
| `image` | `file` (PNG, JPEG or SVG), `width` and/or `height` (aspect kept), `tint` |
| `panel` | `width` × `height`: a framed background |
| `crosshair` | `shape` dot, cross or circle; `size` (28); centred by default |
| `button` | `action` (a control action), `label` or `icon` (PNG, JPEG or SVG), `tint`, `width` (120, round); lights up while the action is held |
| `joystick` | `action_x` / `action_y` (move_x / move_y), `width` (240); the knob shows the deflection (one given side sizes the other) |

**Templates** in `text`, `label`, `value` and `visible`: `{tick}`, `{time}` (m:ss), `{seconds}`, `{id.meta.key}` (nested keys with dots), `{id.position.x}`, `{id.velocity.y}`, `{id.speed}`, scene variables (`{coins}`) and expressions (`{coins * 10}`, `{won ? 'Victory' : ''}`, see [logic.md](logic.md)), and `{anything|fallback}`. Trigger actions that change `meta` (scores, health, keys) update the HUD on the next frame.

## Themes and style

| Theme | Look |
|---|---|
| `clean` | White text, translucent dark panels, soft corners |
| `scifi` | Cyan accents, thin glowing borders, square corners, Russo One |
| `fantasy` | Parchment gold, dark wood panels, outlined text |
| `cartoon` | White panels, thick dark borders, round corners, bold outlined text |
| `minimal` | Text with shadows only |

`hud.style` changes the theme for every element, and the same fields on an element change just that one: `text_color`, `accent` (pressed buttons, knob), `background`, `border_color`, `fill` (bar), `outline_color` (RGB or RGBA 0–1), `border_width`, `radius`, `shadow` (0–1), `outline` (text outline, 0–0.3), `weight` (text boldness, −0.2…0.2) and `font`: `body` (Rubik), `display` (Russo One) or your own .ttf/.otf file. Both built-in fonts cover Latin and Cyrillic; text is drawn from signed distance fields, so it stays sharp at any size.

## SVG

Images and button icons can be SVG files. They are drawn from the vector data at twice their size on a 1080-pixel screen, so they stay sharp up to 2160p (4K), and `"tint": [r, g, b]` recolours them: keep icon sets white and tint them per theme. Supported: paths, basic shapes, fills, strokes, linear and radial gradients, opacity. Not supported: text inside the SVG (use a text element), filters, masks, CSS stylesheets, animation.

## Touch and reading

In `rylvo play`, on-screen buttons and joysticks respond to the mouse like touches (the mouse is then not captured for looking). The `hud` op returns the layout for a frame size — each element's pixel rectangle, resolved text, bar fraction, button state and joystick deflection — so an agent can read the HUD as a player sees it. `render` and `record` take `"hud": false` for clean shots. Saving the scene to another folder rebases image and font paths, and `rename` updates `{id.…}` templates.

The built-in fonts are licensed under the SIL Open Font License 1.1 (`licenses/fonts`).
