# Rylvo as an MCP server

`rylvo mcp scene.json` starts a [Model Context Protocol](https://modelcontextprotocol.io) server on stdio. Every protocol op becomes a tool with a JSON Schema taken from the engine, so agents such as Claude, Cursor or any MCP client can look at, query and edit a Rylvo world. The server needs Python 3.9+ (standard library only) and is installed beside the executable as `rylvo-mcp.py`.

File access is confined to the scene's folder by default; pass `--root DIR` to choose another folder. `render` returns the frame as an MCP image, so multimodal models can see what they build.

## Claude Code

```sh
claude mcp add rylvo -- /path/to/rylvo mcp /path/to/scene.json
```

## Claude Desktop, Cursor and other clients

```json
{
  "mcpServers": {
    "rylvo": {
      "command": "/path/to/rylvo",
      "args": ["mcp", "/path/to/scene.json"]
    }
  }
}
```

On Linux, MCP clients usually start servers with a minimal environment. The server falls back to the first local X display and the usual `XAUTHORITY` locations; if rendering still reports `gpu_unavailable`, add `"env": {"DISPLAY": ":0", "XAUTHORITY": "/path/to/Xauthority"}` to the server entry. Queries such as `look`, `raycast` and `ground` never need a GPU.

## What the server exposes

- **Tools**: all ops listed by `rylvo schema`, with descriptions written for agents and `readOnlyHint` annotations. Results are returned as text and as `structuredContent`; failures set `isError` and start with the error code, for example `invalid_field: entities.boat.scale: expected number in [0.01, 100]`.
- **Resources**: `rylvo://scene` (the current scene), `rylvo://schema/scene` (its JSON Schema) and `rylvo://skills/NAME`, short guides for scenes, perception, physics, camera and animation, video and assets (see [skills](../skills/README.md)).
- **Instructions**: a short primer on coordinates and a suggested workflow: `look` first, `ground` before placing, `checkpoint` before experiments.

The server speaks protocol versions 2025-06-18, 2025-03-26 and 2024-11-05 and was tested with the official Python SDK.

## Python

`python/rylvo.py` is a standard-library client (`pip install ./python`). Every op is a method, failures raise `RylvoError` with the engine's code, and `Env` wraps an engine in a Gymnasium-style `reset()`/`step()` loop. `examples/agent.py` steers a boat around a reef to a buoy using only `inspect` and `raycast`.

## JSON Schema

`rylvo schema` (or the `schema` op) prints the schemas the engine validates against. Generated copies live in [`docs/schema/`](schema/): `scene.schema.json` for scene files and `request.schema.json` for protocol lines. CI fails if they are stale; regenerate with `python3 tools/schema.py build/rylvo`.
