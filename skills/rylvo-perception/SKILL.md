---
name: rylvo-perception
description: See and measure a Rylvo world without a GPU using look, pick, project, raycast, query and ground, and render frames as images. Use to check what the camera shows, find free space, aim shots or verify placements.
---

# Seeing a Rylvo world

All queries run on a CPU copy of the rendered geometry and match GPU frames to within a few pixels. Image coordinates are pixels from the top-left corner; default frame 1280x720.

| Op | Use it to |
|---|---|
| `look` | List visible entities with `coverage` (share of the image), pixel `bbox` and `distance`, plus sky/water/terrain shares |
| `pick` | Ask what is under pixel (x, y) |
| `project` | Find where world points land in the image (null if behind the camera) |
| `raycast` | First hit along a ray: entity id or terrain/water, point, normal, distance; `ignore` skips ids |
| `query` | Entities within a radius of a point, nearest first, with world bounds; `kind` and `has_tag` filter |
| `ground` | Height and surface at (x, z) before placing something |
| `render` | A real frame; `"inline": true` returns it as an image, `"objects": true` adds the `look` list |

## Recipes
- **Is X in frame?** `look`, then check X's `coverage` (above ~0.01 is clearly visible) and that its `bbox` is not cut by the image edge.
- **Put Y on the island at (x, z):** `ground` gives `y` and `surface`; place Y at [x, y, z] only if `surface` is not `water`.
- **Line of sight A to B:** `raycast` from A towards B with `ignore` [A]; visible if the hit is B or farther than B.
- **Clear space:** `query` around the spot with the radius you need; an empty list means nothing is based there.
- **Check composition:** `render {"inline": true, "width": 640, "height": 360}` is cheap; look at it before long videos.

## Notes
- The camera's forward axis lands 42 % from the top of the image (raised horizon), not at the centre.
- Pine foliage counts as solid in queries; `look` boxes are accurate to one grid cell (raise `columns` up to 512 for finer boxes).
