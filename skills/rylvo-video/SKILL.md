---
name: rylvo-video
description: Record Rylvo simulations to MP4, WebM, MOV, MKV or PNG frames up to 8K and 240 fps with the record op. Use when the user wants a video, clip, animation export or frame sequence.
---

# Recording video with Rylvo

```json
{"op": "record", "file": "shot.mp4", "seconds": 6, "width": 1920, "height": 1080, "fps": 60, "quality": "high"}
```
CLI: `rylvo record scene.json shot.mp4 6 1920 1080 60`.

| Field | Values |
|---|---|
| `file` | .mp4 / .mkv / .mov (H.264 default), .webm (VP9), or a folder for PNG frames |
| `seconds` or `frames` | duration |
| `fps` | 1 to 240 |
| `width` x `height` | up to 8192 x 4320; even sizes for normal video |
| `codec` | h264, h265, av1, vp9, prores, png |
| `quality` | draft, standard, high, lossless (h264, h265, vp9; not av1 or prores), or a CRF number |
| `bit_depth` | 10 for h265/av1/vp9 |
| `supersample` | 2 to 4 for cleaner edges (renders larger) |

## How it behaves
- The world advances by exactly the recorded duration, physics and tracks included (recording 2 s equals `step 120`). `checkpoint` first to re-record from the same start.
- Frames are taken at exact times; motion is interpolated between ticks, so high fps is truly smooth.
- Rendering is exact, not real time. On a software GPU 8K takes seconds per frame.

## Workflow
1. `checkpoint` `{"name": "start"}`.
2. Draft: 640x360, 24-30 fps, `"quality": "draft"`, a few seconds. Check it (or `render inline` at key times).
3. `restore` start, then the final: full size, target fps, `high` quality, optional `supersample 2`.

Grade the look first with the scene `grade` (skill rylvo-grading); recordings use it on every frame.

Sound sources heard from the camera are mixed into the video automatically (skill rylvo-audio); `"audio": false` records silence.

A failed recording never touches an existing file; a PNG folder is replaced by the new take only when it completes.

Errors: `unavailable` means ffmpeg is missing (use `codec: "png"` or install ffmpeg); `encoder_failed` carries ffmpeg's message; `limit` means the size or GPU limit was exceeded.
