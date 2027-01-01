#include "schema.hpp"

namespace rylvo {
namespace {
// JSON Schema (draft 2020-12) for scenes and for the input of every protocol op.
// Descriptions double as MCP tool documentation, so they are written for agents.
const char *source = R"json({
  "scene": {
    "$schema": "https://json-schema.org/draft/2020-12/schema",
    "$id": "https://github.com/iHOWi2/rylvo/blob/main/docs/schema/scene.schema.json",
    "title": "Rylvo scene",
    "description": "A Rylvo world. +Y is up, the water surface is y = 0, yaw 0 looks toward -Z and positive yaw turns right toward +X. Time advances in ticks of 1/60 s.",
    "type": "object",
    "additionalProperties": false,
    "required": ["camera", "entities"],
    "properties": {
      "camera": {"$ref": "#/$defs/point", "description": "Camera position. y must be at least 0.1 (above the water)."},
      "yaw": {"type": "number", "minimum": -360, "maximum": 360, "default": 0, "description": "Camera heading in degrees."},
      "pitch": {"type": "number", "minimum": -89, "maximum": 89, "default": 0, "description": "Camera tilt in degrees; positive looks up."},
      "roll": {"type": "number", "minimum": -180, "maximum": 180, "default": 0, "description": "Camera bank in degrees; positive turns the image clockwise."},
      "look_at": {"description": "Aim the camera at an entity id or a point; yaw and pitch then follow it. The target appears at the image's principal point (centre, 42 % from the top).", "anyOf": [{"type": "string", "minLength": 1}, {"$ref": "#/$defs/point"}]},
      "follow": {"type": "object", "additionalProperties": false, "required": ["id"], "description": "Keep the camera at an offset from an entity.", "properties": {"id": {"type": "string", "minLength": 1}, "offset": {"type": "array", "items": {"type": "number", "minimum": -1000, "maximum": 1000}, "minItems": 3, "maxItems": 3, "default": [0, 3, 8]}, "frame": {"enum": ["world", "entity"], "default": "world", "description": "entity turns the offset with the entity's heading, for chase cameras."}}},
      "animation": {"type": "object", "additionalProperties": false, "description": "Keyframe tracks evaluated at time tick / 60 s. Keys must have increasing times; properties interpolate between the keys that set them.", "properties": {
        "camera": {"type": "array", "minItems": 1, "maxItems": 1024, "items": {"$ref": "#/$defs/cameraKey"}},
        "environment": {"type": "array", "minItems": 1, "maxItems": 1024, "items": {"$ref": "#/$defs/environmentKey"}},
        "entities": {"type": "object", "additionalProperties": {"type": "array", "minItems": 1, "maxItems": 1024, "items": {"$ref": "#/$defs/entityKey"}}, "description": "Tracks by entity id. Animated entities must not have a body or velocity; they push bodies."}}},
      "sun": {"type": "number", "minimum": -1, "maximum": 1, "default": 0.18, "description": "Horizontal sun position, -1 left to 1 right."},
      "daylight": {"type": "number", "minimum": 0, "maximum": 1, "default": 0, "description": "0 is golden hour, 1 is noon."},
      "fov": {"type": "number", "minimum": 20, "maximum": 85, "default": 54.3, "description": "Vertical field of view in degrees."},
      "seed": {"type": "integer", "minimum": 0, "maximum": 1000000, "default": 1, "description": "Seed for procedural shapes."},
      "tick": {"type": "integer", "minimum": 0, "maximum": 100000000, "default": 0, "description": "Current simulation tick."},
      "landscape": {"type": "boolean", "default": true, "description": "Draw the distant mountain landscape. It is also solid ground for bodies."},
      "triggers": {"type": "object", "maxProperties": 64, "additionalProperties": {"type": "object", "additionalProperties": false, "properties": {"zone": {"type": "object", "additionalProperties": false, "required": ["center"], "properties": {"center": {"type": "array", "items": {"type": "number"}, "minItems": 3, "maxItems": 3}, "size": {"type": "array", "items": {"type": "number"}, "minItems": 3, "maxItems": 3, "description": "Box size"}, "radius": {"type": "number", "exclusiveMinimum": 0, "maximum": 10000}}, "description": "An axis-aligned box (size) or a sphere (radius); an entity is inside when its base point is"}, "who": {"type": "object", "additionalProperties": false, "properties": {"ids": {"type": "array", "minItems": 1, "maxItems": 64, "items": {"type": "string", "minLength": 1}}, "tags": {"type": "array", "minItems": 1, "maxItems": 64, "items": {"type": "string", "minLength": 1}}, "kinds": {"type": "array", "minItems": 1, "maxItems": 64, "items": {"type": "string", "minLength": 1}}}}, "on": {"enum": ["enter", "exit", "inside"], "default": "enter"}, "once": {"type": "boolean", "default": false}, "cooldown": {"type": "number", "minimum": 0, "maximum": 86400, "description": "Seconds between firings"}, "actions": {"type": "array", "maxItems": 32, "items": {"oneOf": [{"type": "object", "additionalProperties": false, "properties": {"patch": {"type": "object", "description": "JSON Merge Patch of the scene"}}, "required": ["patch"]}, {"type": "object", "additionalProperties": false, "properties": {"impulse": {"type": "object", "additionalProperties": false, "properties": {"id": {"type": "string", "minLength": 1}, "velocity": {"type": "array", "items": {"type": "number"}, "minItems": 3, "maxItems": 3}}, "required": ["id", "velocity"]}}, "required": ["impulse"]}, {"type": "object", "additionalProperties": false, "properties": {"velocity": {"type": "object", "additionalProperties": false, "properties": {"id": {"type": "string", "minLength": 1}, "velocity": {"type": "array", "items": {"type": "number"}, "minItems": 3, "maxItems": 3}}, "required": ["id", "velocity"]}}, "required": ["velocity"]}, {"type": "object", "additionalProperties": false, "properties": {"color": {"type": "object", "additionalProperties": false, "properties": {"id": {"type": "string", "minLength": 1}, "color": {"type": "array", "items": {"type": "number"}, "minItems": 3, "maxItems": 3}}, "required": ["id", "color"]}}, "required": ["color"]}, {"type": "object", "additionalProperties": false, "properties": {"tag": {"type": "object", "additionalProperties": false, "properties": {"id": {"type": "string", "minLength": 1}, "add": {"type": "string", "minLength": 1}, "remove": {"type": "string", "minLength": 1}}, "required": ["id"]}}, "required": ["tag"]}, {"type": "object", "additionalProperties": false, "properties": {"meta": {"type": "object", "additionalProperties": false, "properties": {"id": {"type": "string", "minLength": 1}, "set": {"type": "object"}}, "required": ["id", "set"]}}, "required": ["meta"]}, {"type": "object", "additionalProperties": false, "properties": {"remove": {"type": "string", "minLength": 1}}, "required": ["remove"]}, {"type": "object", "additionalProperties": false, "properties": {"spawn": {"type": "object", "additionalProperties": false, "properties": {"id": {"type": "string", "minLength": 1}, "entity": {"type": "object"}}, "required": ["id", "entity"]}}, "required": ["spawn"]}, {"type": "object", "additionalProperties": false, "properties": {"effect": {"type": "object", "additionalProperties": false, "properties": {"id": {"type": "string", "minLength": 1}, "duration": {"type": "number", "exclusiveMinimum": 0, "maximum": 86400}}, "required": ["id"]}}, "required": ["effect"]}, {"type": "object", "additionalProperties": false, "properties": {"clip": {"type": "object", "additionalProperties": false, "properties": {"id": {"type": "string", "minLength": 1}, "name": {"type": "string", "minLength": 1}, "speed": {"type": "number"}, "loop": {"type": "boolean"}}, "required": ["id", "name"]}}, "required": ["clip"]}], "description": "One action. Strings may use $entity (who fired it), $trigger and $n (times fired)."}}, "state": {"type": "object", "description": "Written by snapshots: who is inside, times fired, last tick"}}, "required": ["zone"]}, "description": "Zones checked every tick; when entities enter, leave or stay, their actions change the world. step and record report what fired."},
      "grade": {"type": "object", "additionalProperties": false, "description": "Colour grading and lens effects on every rendered and recorded frame (not on look/pick, which see the scene itself). Values can be keyed in animation.environment under \"grade\".", "properties": {"preset": {"enum": ["none", "cinematic", "vivid", "warm", "cold", "noir", "vintage", "dreamy"], "description": "Starting values; other fields override them"}, "lut": {"type": "string", "minLength": 1, "description": "3D .cube LUT applied after the grade, relative to the scene"}, "shadow_tint": {"type": "array", "items": {"type": "number", "minimum": 0, "maximum": 2}, "minItems": 3, "maxItems": 3, "description": "RGB multiplier for dark tones (split toning); [1, 1, 1] is neutral"}, "highlight_tint": {"type": "array", "items": {"type": "number", "minimum": 0, "maximum": 2}, "minItems": 3, "maxItems": 3, "description": "RGB multiplier for bright tones"}, "exposure": {"type": "number", "minimum": -5, "maximum": 5, "default": 0, "description": "Stops of exposure"}, "brightness": {"type": "number", "minimum": -1, "maximum": 1, "default": 0, "description": "Lifts or lowers the whole image"}, "contrast": {"type": "number", "minimum": 0, "maximum": 3, "default": 1, "description": "Around mid grey; 1 is neutral"}, "saturation": {"type": "number", "minimum": 0, "maximum": 3, "default": 1, "description": "0 is black and white"}, "vibrance": {"type": "number", "minimum": -1, "maximum": 1, "default": 0, "description": "Saturates muted colours more than vivid ones"}, "gamma": {"type": "number", "minimum": 0.2, "maximum": 5, "default": 1, "description": "Midtone brightness; above 1 brighter"}, "temperature": {"type": "number", "minimum": -1, "maximum": 1, "default": 0, "description": "White balance: positive warmer, negative cooler"}, "tint": {"type": "number", "minimum": -1, "maximum": 1, "default": 0, "description": "Positive magenta, negative green"}, "shadows": {"type": "number", "minimum": -1, "maximum": 1, "default": 0, "description": "Lifts (positive) or crushes dark areas"}, "highlights": {"type": "number", "minimum": -1, "maximum": 1, "default": 0, "description": "Brightens (positive) or recovers bright areas"}, "fade": {"type": "number", "minimum": 0, "maximum": 1, "default": 0, "description": "Raises blacks for a faded film look"}, "vignette": {"type": "number", "minimum": 0, "maximum": 1, "default": 0, "description": "Darkens the corners"}, "grain": {"type": "number", "minimum": 0, "maximum": 1, "default": 0, "description": "Film grain, different every frame"}, "sharpen": {"type": "number", "minimum": 0, "maximum": 2, "default": 0, "description": "Unsharp mask"}, "chromatic": {"type": "number", "minimum": 0, "maximum": 1, "default": 0, "description": "Chromatic aberration toward the edges"}, "bloom": {"type": "number", "minimum": 0, "maximum": 2, "default": 0, "description": "Glow around bright areas"}, "bloom_threshold": {"type": "number", "minimum": 0, "maximum": 1, "default": 0.75, "description": "Brightness where bloom starts"}, "bloom_radius": {"type": "number", "minimum": 0.25, "maximum": 4, "default": 1, "description": "Bloom size"}, "lut_strength": {"type": "number", "minimum": 0, "maximum": 1, "default": 1, "description": "Mix of the LUT"}}},
      "sky": {"type": "object", "additionalProperties": false, "required": ["hdri"], "description": "An HDRI panorama as the sky and in water reflections, instead of the built-in sky. Lighting still follows sun and daylight.", "properties": {"hdri": {"type": "string", "minLength": 1, "description": "Equirectangular .hdr, PNG or JPEG (2:1, up to 4096 wide), relative to the scene"}, "rotation": {"type": "number", "minimum": -360, "maximum": 360, "default": 0, "description": "Degrees to turn the panorama"}, "exposure": {"type": "number", "minimum": -10, "maximum": 10, "default": 0, "description": "Stops of brightness"}}},
      "weather": {"type": "object", "additionalProperties": false, "description": "Rain and snow around the camera, fog, wind and wave strength. rain, snow, fog and waves can be keyed in animation.environment.", "properties": {
        "rain": {"type": "number", "minimum": 0, "maximum": 1, "default": 0},
        "snow": {"type": "number", "minimum": 0, "maximum": 1, "default": 0},
        "fog": {"type": "number", "minimum": 0, "maximum": 1, "default": 0, "description": "0 clear, 1 dense fog."},
        "waves": {"type": "number", "minimum": 0, "maximum": 3, "default": 1, "description": "Wave strength on the water: 0 calm mirror, 3 stormy."},
        "wind": {"type": "array", "items": {"type": "number", "minimum": -50, "maximum": 50}, "minItems": 2, "maxItems": 2, "default": [0, 0], "description": "Horizontal wind [x, z] in m/s; it drifts rain, snow and effect particles."}}},
      "physics": {
        "type": "object",
        "additionalProperties": false,
        "description": "Rigid-body simulation settings, used when any entity has a body.",
        "properties": {
          "gravity": {"type": "number", "minimum": 0, "maximum": 100, "default": 9.81, "description": "Downward acceleration in m/s2."},
          "water_density": {"type": "number", "minimum": 0, "maximum": 20000, "default": 1000, "description": "Water density in kg/m3; bodies float when lighter than water. 0 disables water."},
          "seabed": {"type": "number", "minimum": -1000, "maximum": -0.5, "default": -30, "description": "Height of the flat seabed that stops sinking bodies."},
          "wind": {"type": "number", "minimum": 0, "maximum": 10, "default": 0, "description": "Air drag coefficient: weather.wind pushes bodies with 0.5 x 1.2 x wind x area x |v|^2 (about 1 for a box). 0 leaves bodies unaffected."}
        }
      },
      "entities": {
        "type": "object",
        "maxProperties": 512,
        "propertyNames": {"minLength": 1, "maxLength": 64},
        "additionalProperties": {"$ref": "#/$defs/entity"},
        "description": "Entities by id. At most 48 of them may be islands or woodlands."
      }
    },
    "$defs": {
      "cameraKey": {"type": "object", "additionalProperties": false, "required": ["time"], "properties": {"time": {"$ref": "#/$defs/time"}, "ease": {"$ref": "#/$defs/ease"}, "path": {"$ref": "#/$defs/path"}, "position": {"$ref": "#/$defs/point"}, "yaw": {"type": "number", "minimum": -360, "maximum": 360}, "pitch": {"type": "number", "minimum": -89, "maximum": 89}, "roll": {"type": "number", "minimum": -180, "maximum": 180}, "fov": {"type": "number", "minimum": 20, "maximum": 85}}},
      "gradeValues": {"type": "object", "additionalProperties": false, "minProperties": 1, "description": "Colour grading values to key.", "properties": {"exposure": {"type": "number", "minimum": -5, "maximum": 5, "default": 0, "description": "Stops of exposure"}, "brightness": {"type": "number", "minimum": -1, "maximum": 1, "default": 0, "description": "Lifts or lowers the whole image"}, "contrast": {"type": "number", "minimum": 0, "maximum": 3, "default": 1, "description": "Around mid grey; 1 is neutral"}, "saturation": {"type": "number", "minimum": 0, "maximum": 3, "default": 1, "description": "0 is black and white"}, "vibrance": {"type": "number", "minimum": -1, "maximum": 1, "default": 0, "description": "Saturates muted colours more than vivid ones"}, "gamma": {"type": "number", "minimum": 0.2, "maximum": 5, "default": 1, "description": "Midtone brightness; above 1 brighter"}, "temperature": {"type": "number", "minimum": -1, "maximum": 1, "default": 0, "description": "White balance: positive warmer, negative cooler"}, "tint": {"type": "number", "minimum": -1, "maximum": 1, "default": 0, "description": "Positive magenta, negative green"}, "shadows": {"type": "number", "minimum": -1, "maximum": 1, "default": 0, "description": "Lifts (positive) or crushes dark areas"}, "highlights": {"type": "number", "minimum": -1, "maximum": 1, "default": 0, "description": "Brightens (positive) or recovers bright areas"}, "fade": {"type": "number", "minimum": 0, "maximum": 1, "default": 0, "description": "Raises blacks for a faded film look"}, "vignette": {"type": "number", "minimum": 0, "maximum": 1, "default": 0, "description": "Darkens the corners"}, "grain": {"type": "number", "minimum": 0, "maximum": 1, "default": 0, "description": "Film grain, different every frame"}, "sharpen": {"type": "number", "minimum": 0, "maximum": 2, "default": 0, "description": "Unsharp mask"}, "chromatic": {"type": "number", "minimum": 0, "maximum": 1, "default": 0, "description": "Chromatic aberration toward the edges"}, "bloom": {"type": "number", "minimum": 0, "maximum": 2, "default": 0, "description": "Glow around bright areas"}, "bloom_threshold": {"type": "number", "minimum": 0, "maximum": 1, "default": 0.75, "description": "Brightness where bloom starts"}, "bloom_radius": {"type": "number", "minimum": 0.25, "maximum": 4, "default": 1, "description": "Bloom size"}, "lut_strength": {"type": "number", "minimum": 0, "maximum": 1, "default": 1, "description": "Mix of the LUT"}}},
      "environmentKey": {"type": "object", "additionalProperties": false, "required": ["time"], "properties": {"time": {"$ref": "#/$defs/time"}, "ease": {"$ref": "#/$defs/ease"}, "grade": {"$ref": "#/$defs/gradeValues"}, "sun": {"type": "number", "minimum": -1, "maximum": 1}, "daylight": {"type": "number", "minimum": 0, "maximum": 1}, "rain": {"type": "number", "minimum": 0, "maximum": 1}, "snow": {"type": "number", "minimum": 0, "maximum": 1}, "fog": {"type": "number", "minimum": 0, "maximum": 1}, "waves": {"type": "number", "minimum": 0, "maximum": 3}}},
      "entityKey": {"type": "object", "additionalProperties": false, "required": ["time"], "properties": {"time": {"$ref": "#/$defs/time"}, "ease": {"$ref": "#/$defs/ease"}, "path": {"$ref": "#/$defs/path"}, "position": {"$ref": "#/$defs/point"}, "rotation": {"type": "array", "items": {"type": "number", "minimum": -1, "maximum": 1}, "minItems": 4, "maxItems": 4}, "scale": {"type": "number", "minimum": 0.01, "maximum": 100}, "color": {"type": "array", "items": {"type": "number", "minimum": 0, "maximum": 1}, "minItems": 3, "maxItems": 3}}},
      "time": {"type": "number", "minimum": 0, "maximum": 86400, "description": "Seconds from tick 0."},
      "ease": {"enum": ["linear", "in", "out", "in_out", "step"], "default": "linear", "description": "Timing of the segment that ends at this key; step holds the previous value."},
      "path": {"enum": ["linear", "spline"], "default": "linear", "description": "spline moves positions along a smooth Catmull-Rom curve through the keys."},
      "point": {"type": "array", "items": {"type": "number", "minimum": -10000, "maximum": 10000}, "minItems": 3, "maxItems": 3},
      "rgb": {"type": "array", "items": {"type": "number", "minimum": 0, "maximum": 1}, "minItems": 3, "maxItems": 3},
      "entity": {
        "type": "object",
        "additionalProperties": false,
        "required": ["kind", "position"],
        "properties": {
          "kind": {"enum": ["boat", "box", "effect", "island", "pine", "rock", "tower", "woodland", "model"], "description": "Built-in shape, effect for a particle emitter, or model for a glTF/GLB asset."},
          "effect": {"type": "object", "additionalProperties": false, "required": ["type"], "description": "Kind effect only: a particle emitter. Particles leave along the entity's up axis (turn it with rotation); scale multiplies sizes and distances, color tints. Not solid.", "properties": {
            "type": {"enum": ["smoke", "steam", "fire", "sparks", "splash", "dust", "fountain"], "description": "Preset; every other field overrides it."},
            "rate": {"type": "number", "minimum": 0, "maximum": 2000, "description": "Particles per second."},
            "lifetime": {"type": "number", "minimum": 0.05, "maximum": 60, "description": "Seconds each particle lives. rate x lifetime is at most 4096."},
            "size": {"description": "Radius in metres, or [start, end].", "anyOf": [{"type": "number", "minimum": 0.001, "maximum": 50}, {"type": "array", "items": {"type": "number", "minimum": 0.001, "maximum": 50}, "minItems": 2, "maxItems": 2}]},
            "speed": {"type": "number", "minimum": 0, "maximum": 100, "description": "Launch speed in m/s."},
            "spread": {"type": "number", "minimum": 0, "maximum": 180, "description": "Cone half-angle in degrees."},
            "gravity": {"type": "number", "minimum": -50, "maximum": 50, "description": "Vertical acceleration in m/s2: negative falls (sparks -9.81), positive rises (smoke)."},
            "drag": {"type": "number", "minimum": 0, "maximum": 10, "description": "How fast particles lose their launch speed."},
            "color": {"description": "RGB, or [start RGB, end RGB].", "anyOf": [{"$ref": "#/$defs/rgb"}, {"type": "array", "items": {"$ref": "#/$defs/rgb"}, "minItems": 2, "maxItems": 2}]},
            "opacity": {"type": "number", "minimum": 0, "maximum": 1},
            "glow": {"type": "number", "minimum": 0, "maximum": 1, "description": "1 adds light (fire, sparks); 0 covers (smoke)."},
            "turbulence": {"type": "number", "minimum": 0, "maximum": 10},
            "wind": {"type": "number", "minimum": 0, "maximum": 2, "description": "How strongly weather.wind pushes the particles."},
            "start": {"type": "number", "minimum": 0, "maximum": 86400, "description": "Scene seconds when emission begins."},
            "end": {"type": "number", "minimum": 0, "maximum": 86400, "description": "Scene seconds when emission stops; live particles finish."},
            "burst": {"type": "integer", "minimum": 0, "maximum": 4096, "description": "Release this many particles at once at start instead of a stream (splash)."}}},
          "position": {"$ref": "#/$defs/point", "description": "Base point of the entity in world units (about metres)."},
          "velocity": {"type": "array", "items": {"type": "number", "minimum": -100, "maximum": 100}, "minItems": 3, "maxItems": 3, "default": [0, 0, 0], "description": "Units per second, applied on every step."},
          "color": {"type": "array", "items": {"type": "number", "minimum": 0, "maximum": 1}, "minItems": 3, "maxItems": 3, "default": [1, 1, 1], "description": "RGB tint."},
          "scale": {"type": "number", "minimum": 0.01, "maximum": 100, "default": 1},
          "asset": {"type": "string", "minLength": 1, "description": "glTF/GLB path relative to the scene, optionally with #node, or a built-in primitive with UVs: builtin:cube, builtin:plane, builtin:sphere, builtin:cylinder (1 m, standing on y = 0). Models only."},
          "material": {"description": "Models only: replaces the model's materials. A material.json path (from rylvo assets fetch) or an object; an object may name a base file and override fields.", "oneOf": [{"type": "string", "minLength": 1}, {"type": "object", "additionalProperties": false, "properties": {"file": {"type": "string", "minLength": 1}, "albedo": {"type": "string", "description": "Base color PNG/JPEG"}, "normal": {"type": "string", "description": "OpenGL (+Y) tangent-space normal map"}, "arm": {"type": "string", "description": "Packed occlusion, roughness (G), metalness (B)"}, "roughness_map": {"type": "string"}, "metallic_map": {"type": "string"}, "color": {"type": "array", "items": {"type": "number", "minimum": 0, "maximum": 1}, "minItems": 3, "maxItems": 3}, "roughness": {"type": "number", "minimum": 0, "maximum": 1, "default": 1}, "metallic": {"type": "number", "minimum": 0, "maximum": 1, "description": "Default 1 with a metalness map, else 0"}, "normal_strength": {"type": "number", "minimum": 0, "maximum": 4, "default": 1}, "tiling": {"type": "array", "items": {"type": "number", "minimum": 0.01, "maximum": 1000}, "minItems": 2, "maxItems": 2, "description": "Texture repeats along u and v"}}}]},
          "yaw": {"type": "number", "minimum": -360, "maximum": 360, "default": 0, "description": "Heading in degrees. Models only. Simulated models fold it into rotation."},
          "rotation": {"type": "array", "items": {"type": "number", "minimum": -1, "maximum": 1}, "minItems": 4, "maxItems": 4, "default": [0, 0, 0, 1], "description": "Orientation as a unit quaternion [x, y, z, w] about the base point."},
          "tags": {"type": "array", "maxItems": 16, "items": {"type": "string", "minLength": 1, "maxLength": 32}, "description": "Free labels; query can filter by tag."},
          "meta": {"type": "object", "description": "Free JSON kept with the entity (up to 16 KiB): game state, notes, links."},
          "parent": {"type": "string", "minLength": 1, "description": "Attach to another entity: position and rotation become relative to it and it carries this one along (bodies and animated parents included). Attached entities cannot have a body, velocity or track."},
          "variant": {"type": "integer", "minimum": 0, "maximum": 4294967295, "description": "Seed of a procedural shape (rock, island, tree...). Absent: derived from the entity id; rename and duplicate set it so the shape is kept."},
          "clips": {"type": "array", "maxItems": 8, "description": "Models only: animation clips of the glTF file to play (see the model op for names). Layers blend by weight; if weights sum below 1 the rest pose fills in.", "items": {"type": "object", "additionalProperties": false, "required": ["name"], "properties": {
            "name": {"type": "string", "minLength": 1},
            "speed": {"type": "number", "minimum": -10, "maximum": 10, "default": 1},
            "offset": {"type": "number", "minimum": 0, "maximum": 86400, "default": 0, "description": "Seconds into the clip at start."},
            "weight": {"type": "number", "minimum": 0, "maximum": 1, "default": 1},
            "start": {"type": "number", "minimum": 0, "maximum": 86400, "default": 0, "description": "Scene time in seconds when the layer begins."},
            "end": {"type": "number", "minimum": 0, "maximum": 86400, "description": "Scene time when the layer stops."},
            "fade_in": {"type": "number", "minimum": 0, "maximum": 600, "default": 0, "description": "Seconds to ramp the weight up after start."},
            "fade_out": {"type": "number", "minimum": 0, "maximum": 600, "default": 0, "description": "Seconds to ramp the weight down before end."},
            "loop": {"type": "boolean", "default": true}}}},
          "angular_velocity": {"type": "array", "items": {"type": "number", "minimum": -100, "maximum": 100}, "minItems": 3, "maxItems": 3, "default": [0, 0, 0], "description": "Spin in rad/s about world axes. Bodies only."},
          "body": {
            "type": "object",
            "additionalProperties": false,
            "description": "Makes the entity a dynamic rigid body: gravity, collisions, buoyancy. Its velocity, rotation and angular_velocity are then updated by step. Without a body, moving entities push bodies and still entities are solid scenery.",
            "properties": {
              "mass": {"type": "number", "minimum": 0.001, "maximum": 1000000, "description": "Mass in kg. Default: density times collision volume."},
              "density": {"type": "number", "minimum": 1, "maximum": 30000, "description": "kg/m3. Defaults: boat 300, box 600, pine 550, model 700, tower 1800, island 2000, rock 2500. Lighter than water floats."},
              "friction": {"type": "number", "minimum": 0, "maximum": 2, "default": 0.6},
              "restitution": {"type": "number", "minimum": 0, "maximum": 1, "default": 0.2, "description": "Bounciness."}
            },
            "not": {"required": ["mass", "density"]}
          }
        },
        "dependentRequired": {"angular_velocity": ["body"]},
        "if": {"properties": {"kind": {"const": "model"}}},
        "then": {"required": ["asset"]},
        "else": {"not": {"anyOf": [{"required": ["asset"]}, {"required": ["yaw"]}]}}
      }
    }
  },
  "defs": {
    "vector": {"type": "array", "items": {"type": "number", "minimum": -100000, "maximum": 100000}, "minItems": 3, "maxItems": 3},
    "width": {"type": "integer", "minimum": 16, "maximum": 4096, "default": 1280, "description": "Image width in pixels."},
    "height": {"type": "integer", "minimum": 16, "maximum": 4096, "default": 720, "description": "Image height in pixels."},
    "name": {"type": "string", "minLength": 1, "maxLength": 64, "description": "Checkpoint name."},
    "file": {"type": "string", "minLength": 1, "description": "Path relative to the working directory, confined by --root."}
  },
  "ops": {
    "version": {"readOnly": true, "description": "Engine and protocol versions, platform, every op with its accepted fields, entity kinds and limits.", "input": {}},
    "schema": {"readOnly": true, "description": "This document: JSON Schema for scenes and for the input of every op.", "input": {}},
    "inspect": {"readOnly": true, "description": "The whole scene, or one entity when id is given.", "input": {"properties": {"id": {"type": "string", "description": "Entity id."}}}},
    "patch": {"readOnly": false, "description": "Apply a JSON Merge Patch (RFC 7396) to the scene: objects merge, null deletes. Example: {\"entities\":{\"boat\":{\"velocity\":[2,0,0]},\"old\":null}}. The whole patch is validated first and rejected atomically.", "input": {"required": ["data"], "properties": {"data": {"type": "object", "description": "Merge patch for the scene."}}}},
    "place": {"readOnly": false, "description": "Add or replace one entity.", "input": {"required": ["id", "entity"], "properties": {"id": {"type": "string", "minLength": 1, "maxLength": 64}, "entity": {"$ref": "#/$defs/entity"}}}},
    "step": {"readOnly": false, "description": "Advance the simulation by a number of 1/60 s ticks. With bodies, runs rigid-body physics and returns new contacts (a, b, tick, point, impact speed in m/s). Fails without changes if an entity would leave the world.", "input": {"required": ["frames"], "properties": {"frames": {"type": "integer", "minimum": 0, "maximum": 36000}}}},
    "save": {"readOnly": false, "description": "Write the scene as JSON (atomically).", "input": {"required": ["file"], "properties": {"file": {"$ref": "#/defs/file"}}}},
    "reload": {"readOnly": false, "description": "Reread all model files from disk.", "input": {}},
    "render": {"readOnly": false, "description": "Render a PNG with the GPU. With inline the PNG is returned as base64 and file is optional; with objects the visible entities of the frame are listed as in look.", "input": {"properties": {"file": {"$ref": "#/defs/file"}, "width": {"$ref": "#/defs/width"}, "height": {"$ref": "#/defs/height"}, "inline": {"type": "boolean", "default": false}, "objects": {"type": "boolean", "default": false}}}},
    "record": {"readOnly": false, "description": "Render a video of the simulation with the GPU and encode it with ffmpeg: MP4, MKV, MOV or WebM up to 8192x4320 and 240 fps, or numbered PNG frames in a folder (codec png, no ffmpeg needed). Frames are taken at exact times k/fps; motion between 60 Hz ticks is interpolated, so high frame rates are smooth. The world advances by the recorded duration with physics, exactly like step. Long or large videos take a while: 8K on a software GPU needs seconds per frame.", "input": {"required": ["file"], "properties": {"file": {"$ref": "#/defs/file", "description": "Output .mp4, .mkv, .mov or .webm file, or a folder for codec png."}, "seconds": {"type": "number", "minimum": 0.001, "maximum": 3600, "description": "Duration; give seconds or frames."}, "frames": {"type": "integer", "minimum": 1, "maximum": 432000}, "fps": {"type": "number", "minimum": 1, "maximum": 240, "default": 30}, "width": {"type": "integer", "minimum": 16, "maximum": 8192, "default": 1280}, "height": {"type": "integer", "minimum": 16, "maximum": 8192, "default": 720}, "codec": {"enum": ["h264", "h265", "av1", "vp9", "prores", "png"], "description": "Default from the extension: h264 for .mp4/.mkv/.mov, vp9 for .webm, png for a folder."}, "quality": {"description": "draft, standard (default), high, lossless, or a CRF number (lower is better).", "anyOf": [{"enum": ["draft", "standard", "high", "lossless"]}, {"type": "integer", "minimum": 0, "maximum": 63}]}, "bit_depth": {"enum": [8, 10], "description": "10-bit for h265, av1 and vp9; prores is always 10-bit."}, "supersample": {"type": "integer", "minimum": 1, "maximum": 4, "default": 1, "description": "Render at N times the size and average in linear light for smoother edges."}}}},
    "bench": {"readOnly": true, "description": "Render frames off screen and report GPU timings; sweep moves the camera.", "input": {"required": ["frames"], "properties": {"frames": {"type": "integer", "minimum": 1, "maximum": 3600}, "width": {"$ref": "#/defs/width"}, "height": {"$ref": "#/defs/height"}, "sweep": {"type": "boolean", "default": false}}}},
    "assets": {"readOnly": true, "description": "Built-in entity kinds and the models loaded by the scene.", "input": {}},
    "model": {"readOnly": true, "description": "Inspect a glTF/GLB file: bounds, node names, triangles, materials, and for animated files the joint count and clips with durations.", "input": {"required": ["file"], "properties": {"file": {"type": "string", "minLength": 1, "description": "Path relative to the scene, optionally with #node."}}}},
    "raycast": {"readOnly": true, "description": "First surface hit by a ray: entity id (null for terrain and water), surface, point, normal and distance, or null.", "input": {"required": ["origin", "direction"], "properties": {"origin": {"$ref": "#/defs/vector"}, "direction": {"$ref": "#/defs/vector", "description": "Any non-zero length."}, "range": {"type": "number", "minimum": 0, "maximum": 100000, "default": 10000}, "water": {"type": "boolean", "default": true, "description": "Stop at the water surface."}, "ignore": {"type": "array", "items": {"type": "string"}, "description": "Entity ids to pass through."}}}},
    "pick": {"readOnly": true, "description": "What is under an image pixel, counted from the top-left corner.", "input": {"required": ["x", "y"], "properties": {"x": {"type": "number", "minimum": 0}, "y": {"type": "number", "minimum": 0}, "width": {"$ref": "#/defs/width"}, "height": {"$ref": "#/defs/height"}}}},
    "project": {"readOnly": true, "description": "Image position [u, v, depth] of world points, or null for points behind the camera.", "input": {"required": ["points"], "properties": {"points": {"type": "array", "maxItems": 4096, "items": {"$ref": "#/defs/vector"}}, "width": {"$ref": "#/defs/width"}, "height": {"$ref": "#/defs/height"}}}},
    "look": {"readOnly": true, "description": "What the camera sees: visible entities with share of the image, pixel bounding box [x0, y0, x1, y1] and distance, largest first, plus sky, water and terrain shares, the visible particles and bounding box of each effect, and the weather. Works without a GPU.", "input": {"properties": {"width": {"$ref": "#/defs/width"}, "height": {"$ref": "#/defs/height"}, "columns": {"type": "integer", "minimum": 8, "maximum": 512, "default": 128, "description": "Sampling grid; higher is finer and slower."}, "rows": {"type": "integer", "minimum": 8, "maximum": 512}}}},
    "query": {"readOnly": true, "description": "Entities whose position lies within a radius, nearest first, with world bounds and tags.", "input": {"required": ["center", "radius"], "properties": {"center": {"$ref": "#/defs/vector"}, "radius": {"type": "number", "minimum": 0, "maximum": 100000}, "kind": {"type": "string"}, "has_tag": {"type": "string", "description": "Only entities carrying this tag (the request tag field is the reply correlation id)."}, "limit": {"type": "integer", "minimum": 1, "maximum": 512, "default": 512}}}},
    "ground": {"readOnly": true, "description": "Height of the highest surface at (x, z): y, surface (entity, terrain or water), entity id and normal. Use it to place things on islands.", "input": {"required": ["x", "z"], "properties": {"x": {"type": "number", "minimum": -100000, "maximum": 100000}, "z": {"type": "number", "minimum": -100000, "maximum": 100000}}}},
    "undo": {"readOnly": false, "description": "Revert the last changes (patch, place, step, record, batch, duplicate, remove, rename, restore, reload). Up to 200 are kept for the session.", "input": {"properties": {"steps": {"type": "integer", "minimum": 1, "maximum": 1000, "default": 1}}}},
    "redo": {"readOnly": false, "description": "Re-apply changes undone since the last new change.", "input": {"properties": {"steps": {"type": "integer", "minimum": 1, "maximum": 1000, "default": 1}}}},
    "history": {"readOnly": true, "description": "The undo and redo lists, oldest first, with the op and tick of each entry.", "input": {}},
    "batch": {"readOnly": false, "description": "Run several requests as one change: all succeed or nothing changes, and it is one undo step. Failures name the request, e.g. requests[2]: .... With dry_run the changes are previewed as a JSON Patch list and not applied. Not allowed inside: batch, undo, redo, history, save, render, record, bench, checkpoint, restore, forget.", "input": {"required": ["requests"], "properties": {"requests": {"type": "array", "minItems": 1, "maxItems": 256, "items": {"type": "object"}}, "dry_run": {"type": "boolean", "default": false}}}},
    "duplicate": {"readOnly": false, "description": "Copy an entity under a new id, optionally moved by offset.", "input": {"required": ["id", "as"], "properties": {"id": {"type": "string"}, "as": {"type": "string", "minLength": 1, "maxLength": 64}, "offset": {"$ref": "#/defs/vector"}}}},
    "remove": {"readOnly": false, "description": "Delete entities. Fails with conflict if look_at, follow or an animation track still uses one.", "input": {"required": ["ids"], "properties": {"ids": {"type": "array", "minItems": 1, "items": {"type": "string"}}}}},
    "rename": {"readOnly": false, "description": "Give an entity a new id; look_at, follow and its animation track follow the new name.", "input": {"required": ["id", "to"], "properties": {"id": {"type": "string"}, "to": {"type": "string", "minLength": 1, "maxLength": 64}}}},
    "diff": {"readOnly": true, "description": "What changed since a checkpoint, or since the previous undo step: a JSON Patch (RFC 6902) list.", "input": {"properties": {"from": {"type": "string", "default": "previous", "description": "A checkpoint name, or previous."}}}},
    "checkpoint": {"readOnly": false, "description": "Remember the whole world under a name (up to 64, for this session).", "input": {"required": ["name"], "properties": {"name": {"$ref": "#/defs/name"}}}},
    "restore": {"readOnly": false, "description": "Return the world to a checkpoint.", "input": {"required": ["name"], "properties": {"name": {"$ref": "#/defs/name"}}}},
    "forget": {"readOnly": false, "description": "Drop a checkpoint.", "input": {"required": ["name"], "properties": {"name": {"$ref": "#/defs/name"}}}},
    "checkpoints": {"readOnly": true, "description": "Checkpoint names with their tick and entity count.", "input": {}}
  }
})json";

// Replaces local references with their targets so tool schemas are self-contained.
void inline_refs(Json &node, const Json &document) {
  if (node.is_object()) {
    if (auto ref = node.find("$ref"); ref != node.end() && ref->is_string()) {
      auto pointer = ref->get<std::string>();
      Json target = pointer.starts_with("#/$defs/") ? document["scene"]["$defs"][pointer.substr(8)]
                                                    : document["defs"][pointer.substr(7)];
      node.erase("$ref");
      inline_refs(target, document);
      for (auto &[key, value] : target.items())
        if (!node.contains(key))
          node[key] = value;
      return;
    }
    for (auto &[key, value] : node.items())
      inline_refs(value, document);
  } else if (node.is_array())
    for (auto &value : node)
      inline_refs(value, document);
}
} // namespace

const Json &schema() {
  static const Json document = [] {
    auto raw = Json::parse(source);
    Json result = {{"scene", raw["scene"]}, {"ops", Json::object()}};
    for (auto &[op, spec] : raw["ops"].items()) {
      Json input = {{"type", "object"},
                    {"additionalProperties", false},
                    {"properties", spec["input"].value("properties", Json::object())}};
      if (spec["input"].contains("required"))
        input["required"] = spec["input"]["required"];
      inline_refs(input, raw);
      result["ops"][op] = {
          {"description", spec["description"]}, {"readOnly", spec["readOnly"]}, {"input", input}};
    }
    return result;
  }();
  return document;
}
} // namespace rylvo
