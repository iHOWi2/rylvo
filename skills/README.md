# Rylvo skills

Short, task-focused instructions for AI agents, in the [Agent Skills](https://docs.claude.com/en/docs/agents-and-tools/agent-skills/overview) format (a folder with a `SKILL.md` whose front matter has `name` and `description`).

| Skill | Covers |
|---|---|
| [rylvo-scenes](rylvo-scenes/SKILL.md) | Scene format, coordinates, editing workflow, errors |
| [rylvo-perception](rylvo-perception/SKILL.md) | look, pick, project, raycast, query, ground, inline renders |
| [rylvo-physics](rylvo-physics/SKILL.md) | Bodies, buoyancy, contacts, determinism |
| [rylvo-camera-animation](rylvo-camera-animation/SKILL.md) | Pitch, roll, look_at, follow, keyframe tracks |
| [rylvo-behaviors](rylvo-behaviors/SKILL.md) | Attached entities, trigger zones and actions, wind on bodies |
| [rylvo-prefabs](rylvo-prefabs/SKILL.md) | Ready-made and custom prefabs, overrides, parts, prefab files |
| [rylvo-logic](rylvo-logic/SKILL.md) | Variables, expressions, when/every triggers, set/if/after/log actions, levels and saved games, the eval op |
| [rylvo-audio](rylvo-audio/SKILL.md) | Sound sources, synthesizer, listen, sound tracks, Freesound |
| [rylvo-build](rylvo-build/SKILL.md) | Game settings, files op, rylvo build for Windows, Linux and Android |
| [rylvo-controls](rylvo-controls/SKILL.md) | Player characters, control schemes, bindings, the input op, gameplay videos |
| [rylvo-dev](rylvo-dev/SKILL.md) | The developer channel of a running game: rylvo device, pause, step, input, eval, events |
| [rylvo-hud](rylvo-hud/SKILL.md) | HUD: themed text, bars, images, crosshairs, buttons, joysticks, fonts |
| [rylvo-effects](rylvo-effects/SKILL.md) | Smoke, fire, sparks, splashes, rain, snow, fog, wind, waves |
| [rylvo-video](rylvo-video/SKILL.md) | record: codecs, sizes, quality, workflow |
| [rylvo-grading](rylvo-grading/SKILL.md) | Colour grading, lens effects, LUTs, presets, keyed grades |
| [rylvo-assets](rylvo-assets/SKILL.md) | Free models, PBR materials and HDRI skies, with credits |

**Using them**
- **MCP:** `rylvo mcp` serves every skill as a resource, `rylvo://skills/NAME`; capable clients list them automatically.
- **Claude Code:** copy or link the folders into `.claude/skills/` in your project (or `~/.claude/skills/`).
- **Other agents:** paste the relevant `SKILL.md` into the system prompt or context.

Skills are kept in step with the engine: each feature that changes agent-facing behaviour updates its skill in the same pull request, and CI checks that every skill has valid front matter.
