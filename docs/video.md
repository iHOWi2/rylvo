# Rendering video

`record` turns the simulation into a video. It steps the world at its 60 Hz tick rate, renders a frame at every exact time k / fps, interpolates positions and rotations between ticks, and streams the frames to [ffmpeg](https://ffmpeg.org).

```sh
rylvo record examples/splash.json splash.mp4 8 1920 1080 60
```

```json
{"op":"record","file":"splash.mp4","seconds":8,"width":3840,"height":2160,"fps":60,"quality":"high","supersample":2}
```

| Field | Default | Values |
|---|---|---|
| `file` | required | `.mp4`, `.mkv`, `.mov`, `.webm`, or a folder for PNG frames |
| `seconds` or `frames` | required | up to 3600 s or 432000 frames |
| `fps` | 30 | 1 to 240, fractions allowed (`29.97`) |
| `width`, `height` | 1280 x 720 | up to 8192 per side and 8192 x 4320 pixels (8K) |
| `codec` | from the extension | `h264`, `h265`, `av1`, `vp9`, `prores`, `png` |
| `quality` | `standard` | `draft`, `standard`, `high`, `lossless`, or a CRF number |
| `bit_depth` | 8 | `10` for h265, av1 and vp9; ProRes is always 10-bit 4:2:2 |
| `supersample` | 1 | 2 to 4 renders larger and averages in linear light for cleaner edges |

- **Codecs.** H.264 plays everywhere; H.265 and AV1 are smaller at the same quality; VP9 is for WebM; ProRes 422 is an editing format. `lossless` is mathematically lossless 4:4:4 for h264, h265 and vp9 (the RGB to YUV conversion itself rounds; use `png` for bit-exact RGB). AV1 (SVT-AV1) and ProRes have no lossless mode and refuse `lossless`. 4:2:0 video needs even sizes.
- **Time.** The world advances by the recorded duration rounded to whole ticks, physics included: recording 2 s leaves the world where `step 120` would. When the last frame falls between ticks after that point (fps above 60 or not dividing 60), the clock advances to the tick the frame needs; the reply `ticks` always equals the ticks advanced. Take a `checkpoint` first to record again from the same start.
- **Speed.** Rendering is exact rather than real time. An 8K frame takes about 4 s on a software GPU and far less on a real one; progress is printed to stderr every two seconds. Agents should record a short, small `draft` first.
- **Files.** Video is written to a temporary file beside the target and renamed over it only when encoding succeeds; a failed recording removes only its own temporary file, so an existing target stays byte for byte as it was. A PNG take is written to a hidden sibling folder and published only when complete: it replaces the previous take's `frame_NNNNNN.png` files (other files in the folder are kept), and a failed take leaves nothing. Publishing is reversible: if a new file cannot be put in place (for example because a folder has a frame's name) the previous take is restored and nothing is lost. `--root` confines the output like any other file.
- **ffmpeg.** Install it with `apt install ffmpeg`, `pkg install ffmpeg` (Termux), `brew install ffmpeg` or `winget install ffmpeg`, or point `RYLVO_FFMPEG` at a binary. Without it, `codec: "png"` still writes numbered frames. Missing ffmpeg fails with code `unavailable`; an encoder error with `encoder_failed` and ffmpeg's message.

The reply lists the file, frame count, fps, size, codec settings, `bytes`, the GPU, `render_fps`, the new `tick`, and contacts when bodies are simulated.
