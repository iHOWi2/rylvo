---
name: rylvo-physics
description: Simulate rigid bodies in Rylvo (gravity, collisions, buoyancy, seabed, kinematic pushers, contacts). Use when objects should fall, float, sink, collide or be pushed, or when reading contact events.
---

# Rylvo physics

Jolt Physics, single-threaded and cross-platform deterministic: the same scene and requests give bit-identical results on every platform.

## Roles
- **Dynamic:** an entity with a `body`. It falls, collides, tumbles and floats; `step` updates its position, rotation, velocity and angular_velocity.
- **Kinematic:** a moving entity without a body (non-zero `velocity` or an animation track). It follows its motion exactly and pushes bodies.
- **Static:** everything else, including islands and the distant landscape.

```json
"crate": {"kind": "box", "position": [0, 6, 0], "body": {"density": 600}},
"anchor": {"kind": "rock", "position": [3, 2, 0], "body": {"mass": 900, "friction": 0.9}},
"ferry": {"kind": "boat", "position": [-10, 0, 0], "velocity": [2, 0, 0]}
```

## Body fields
`mass` (kg) or `density` (kg/m3, not both), `friction` 0 to 2 (0.6), `restitution` 0 to 1 (0.2). Default densities: boat 300, box 600, pine 550, model 700, tower 1800, island 2000, rock 2500. Lighter than water (1000) floats; a 600 crate sits 60 % under. Heavy bodies sink to the seabed.

Scene settings: `"physics": {"gravity": 9.81, "water_density": 1000, "seabed": -30}`; water_density 0 removes water.

## Reading results
`step` returns up to 256 new contacts `{a, b, tick, point, speed}` (speed is impact speed in m/s; `a/b` may be `seabed` or `terrain`) and `contacts_total`.

## Tips
- Start bodies slightly above surfaces (use `ground`) so they settle instead of overlapping.
- Let a scene settle (`step 120`) before recording if objects should start at rest.
- Animated entities cannot have bodies; to move a body, set its `velocity` in a patch.
- Any patch, place or restore rebuilds bodies; splitting steps (60 + 60 = 120) does not change results.
- Integration is 60 Hz; there is no air drag, so free fall after 1 s is exactly 9.81 m/s.
- Wind: `"physics": {"wind": 1}` with `weather.wind` pushes bodies. Attached entities (`parent`) can ride on bodies; trigger actions (`impulse`, `velocity`) kick them (see rylvo-behaviors).
