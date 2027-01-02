#pragma once
#include <cmath>
#include <filesystem>
#include <functional>
#include <memory>
#include <map>
#include <vector>
#include <nlohmann/json.hpp>
#include <array>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>

namespace rylvo {
using Json = nlohmann::json;
// An error with a stable machine-readable code, reported as "code" in replies.
struct Error : std::runtime_error {
  std::string code;
  Error(std::string code, const std::string &message)
      : std::runtime_error(message), code(std::move(code)) {}
};
struct Vec {
  float x{}, y{}, z{};
  Vec operator+(Vec b) const { return {x + b.x, y + b.y, z + b.z}; }
  Vec operator-(Vec b) const { return {x - b.x, y - b.y, z - b.z}; }
  Vec operator*(float s) const { return {x * s, y * s, z * s}; }
};
inline void to_json(Json &j, Vec v) { j = {v.x, v.y, v.z}; }
// Unit quaternion (x, y, z, w).
struct Quat {
  float x = 0, y = 0, z = 0, w = 1;
  bool identity() const { return x == 0 && y == 0 && z == 0 && w == 1; }
  Quat operator*(Quat b) const {
    return {w * b.x + x * b.w + y * b.z - z * b.y, w * b.y - x * b.z + y * b.w + z * b.x,
            w * b.z + x * b.y - y * b.x + z * b.w, w * b.w - x * b.x - y * b.y - z * b.z};
  }
  Vec rotate(Vec v) const {
    Vec u{x, y, z};
    auto cross = [](Vec a, Vec b) {
      return Vec{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
    };
    Vec t = cross(u, v) * 2;
    return v + t * w + cross(u, t);
  }
};
// The world's limits: positions derived from keys or parents are clipped to them.
inline Vec inWorld(Vec p) {
  return {p.x < -10000.f  ? -10000.f
          : p.x > 10000.f ? 10000.f
                          : p.x,
          p.y < -10000.f  ? -10000.f
          : p.y > 10000.f ? 10000.f
                          : p.y,
          p.z < -10000.f  ? -10000.f
          : p.z > 10000.f ? 10000.f
                          : p.z};
}
inline void to_json(Json &j, Quat q) { j = {q.x, q.y, q.z, q.w}; }
// The model heading used before rotations existed: x' = cos(yaw) x - sin(yaw) z.
inline Quat yawQuat(float degrees) {
  float half = degrees * .0087266463f;
  return {0, -std::sin(half), 0, std::cos(half)};
}
// A dynamic rigid body simulated by the physics engine.
struct Body {
  float mass = 0;    // kg; 0 means density * volume
  float density = 0; // kg/m3; 0 means the default for the kind
  float friction = .6f, restitution = .2f;
};
// A capsule moved by the controls (the player): feet at the entity position.
struct Character {
  float height = 1.8f, radius = .35f, mass = 80;
  Json source;
};
// One input bound to an action: device 0 key, 1 mouse button, 2 mouse axis, 3 gamepad
// button, 4 gamepad axis; codes are GLFW's. sign flips or directs the value.
struct Binding {
  int device = 0, code = 0;
  float sign = 1;
  std::string text;
};
// Player controls: a scheme (camera and movement), action bindings and settings, plus the
// state they build up (camera angles, heading) and the inputs currently held.
struct Controls {
  std::string scheme = "none", player;
  std::map<std::string, std::vector<Binding>> bindings;
  float sensitivity = 1, deadZone = .15f, smoothing = .1f, speed = 4.5f, runSpeed = 8, jump = 5,
        turnSpeed = 180, distance = 5, height = 1.6f, pitch = -12, yaw = 0;
  bool invertY = false, facingPlusZ = true;
  Json source;          // The validated "controls" object (null: no controls)
  bool implied = false; // Made for HUD buttons in a scene without controls (not saved)
  // State
  float camYaw = 0, camPitch = 0, heading = 0, vehicleSpeed = 0;
  std::map<std::string, float> held;   // Action values held now (-1..1)
  std::set<std::string> down, pressed; // Held last tick; newly pressed this tick
  float lookYaw = 0, lookPitch = 0;    // Mouse-style look deltas for the next tick (degrees)
  Vec move;                            // Intended velocity this tick
  bool jumping = false;
  bool active() const { return !source.is_null(); }
  float value(const std::string &action) const; // With the dead zone applied
  Quat facing() const;                          // Rotation for the player's heading
};
// How a scene ships as a game: window, title, identity (used by rylvo build and play).
struct Game {
  Json source; // The validated "game" object (null: none)
  std::string title = "Rylvo", id, version = "1.0.0", icon, orientation = "landscape";
  int width = 1280, height = 720;
  bool fullscreen = false;
  std::optional<std::array<float, 3>> iconColor; // The generated icon's tile (no icon file)
  std::string iconText;                          // Its letters (default: the title's first)
  bool active() const { return !source.is_null(); }
};
struct World;
Game parseGame(const Json &j);
// Every file the scene needs (models and their buffers, materials, sounds, skies, LUTs, HUD
// images and fonts, files named by triggers, the game icon, credits), relative to its folder.
Json sceneFiles(const World &world);
// HUD look: colours (RGBA), border, corner radius, shadow, text outline and font.
struct HudStyle {
  std::array<float, 4> text{1, 1, 1, 1}, accent{.3f, .7f, 1, 1}, background{0, 0, 0, .4f},
      border{1, 1, 1, .8f}, fill{.9f, .25f, .25f, 1}, outlineColor{0, 0, 0, 1};
  float borderWidth = 0, radius = 10, shadow = .3f, outline = 0, weight = .06f;
  std::string font = "body"; // body, display or a font file
};
struct HudElement {
  std::string name, type, text, label, value, action, actionX, actionY, file, visible, icon,
      align = "left", shape = "cross";
  std::string imageKey, iconKey;         // Entries in Hud::images (SVGs per drawn size)
  std::array<float, 4> tint{1, 1, 1, 1}; // Multiplies image and icon colours
  int anchor = 0, layer = 0;
  float offsetX = 0, offsetY = 0, width = 0, height = 0, size = 36, max = 100, opacity = 1;
  bool panel = false;
  HudStyle style;
  // Containers (row, column, grid) place the elements that name them in "in", by order then name.
  std::string in;  // The container this element sits in (empty: placed by its anchor)
  float order = 0; // Place among the container's elements
  float gap = 12, padding = 0;
  int columns = 2;       // grid
  bool anchored = false; // anchor given (not allowed inside a container)
};
struct Font;
struct Pixels;
// The heads-up display drawn over every frame: elements in 1080-pixel-tall HUD units.
struct Hud {
  Json source; // The validated "hud" object (null: none)
  std::string theme = "clean";
  HudStyle style;
  float safe = 24;
  std::vector<HudElement> elements; // By layer, then name
  std::map<std::string, std::shared_ptr<const Font>> fonts;
  std::map<std::string, std::shared_ptr<const Pixels>> images;
};
Hud parseHud(const Json &j, const std::filesystem::path &folder, const Hud *cache);
// A particle emitter (kind "effect"). Particles are a pure function of time, so effects
// are deterministic, undoable and exact at any frame time.
struct Effect {
  std::string type; // Preset: smoke, steam, fire, sparks, splash, dust, fountain
  float rate = 0, lifetime = 1, size0 = 1, size1 = 1, speed = 0, spread = 0, gravity = 0, drag = 0,
        opacity = 1, glow = 0, turbulence = 0, wind = 0, start = 0;
  Vec color0{1, 1, 1}, color1{1, 1, 1};
  std::optional<float> end;
  int burst = 0; // Particles released at once at start; 0 for a continuous stream
  Json source;   // The validated "effect" object, kept for snapshots
};
// A sound source (entity kind sound): a file or a synthesized clip placed in the world.
struct Sound {
  std::string file; // WAV, MP3, FLAC or OGG, relative to the scene
  Json synth;       // Or a synthesizer spec (preset and/or layers)
  float volume = 1, pitch = 1, range = 50;
  bool loop = false, spatial = true;
  double start = 0; // Scene seconds when it starts playing
  std::optional<double> end;
  Json source;     // The validated "sound" object, kept for snapshots
  std::string key; // Clip key in World::sounds
};
// Scene-wide weather. wind is horizontal (y unused), in m/s.
struct Weather {
  float rain = 0, snow = 0, fog = 0, waves = 1;
  Vec wind;
  bool operator==(const Weather &o) const {
    return rain == o.rain && snow == o.snow && fog == o.fog && waves == o.waves &&
           wind.x == o.wind.x && wind.z == o.wind.z;
  }
};
// Playback of one animation clip of a model; several layers blend by weight.
struct ClipPlayback {
  std::string name;
  float speed = 1, offset = 0, weight = 1, start = 0, fadeIn = 0, fadeOut = 0;
  std::optional<float> end;
  bool loop = true;
  bool operator==(const ClipPlayback &) const = default;
};
// An entity as a scene declares it, with its prefab applied and its parts made entities.
struct Expanded {
  std::string id, path, prefab, owner, part; // owner/part: for parts, the entity they belong to
  Json json, base;                           // base: the prefab alone (null: no prefab)
  std::vector<std::string> templateParts;    // Parts the prefab gives
};
// Ready-made prefabs (builtin:NAME), scene prefabs (objects or files) and expansion.
const Json &builtinPrefabs();
Json loadPrefabs(const Json &j, const std::filesystem::path &folder);
std::vector<Expanded> expandPrefabs(const Json &entities, const Json &prefabs);
// The smallest JSON Merge Patch that turns base into full.
Json prefabDiff(const Json &base, const Json &full);
struct Entity {
  std::string kind;
  Vec position, velocity, color;
  float scale;
  std::string asset;
  float yaw;
  Quat rotation;
  Vec spin; // Angular velocity in rad/s (bodies only)
  std::optional<Body> body;
  bool animated = false; // Driven by an animation track
  std::vector<ClipPlayback> clips;
  std::vector<std::string> tags; // Free labels for queries
  Json meta;                     // Free JSON data kept with the entity (game state, notes)
  std::optional<Effect> effect;
  // Procedural shape seed (rocks, islands, trees...). Absent: derived from the id, so
  // rename and duplicate store it explicitly to keep the shape.
  std::optional<uint32_t> variant;
  std::optional<Sound> sound;
  std::optional<Character> character;
  std::string parent;      // Entity this one is attached to; position/rotation are then relative
  Vec local;               // Position in the parent's frame (parented entities)
  Quat localRotation;      // Rotation relative to the parent
  Json material;           // Model material override (null: the model's own materials)
  std::string key;         // Key of the model in World::models: the asset, plus the material if any
  std::string prefab = {}; // Prefab it was made from (saved as a reference)
  std::string owner = {}, part = {};           // A part of owner, named part (id owner.part)
  std::vector<std::string> templateParts = {}; // Parts its prefab gives
  std::shared_ptr<const Entity> base = {};     // Its prefab alone, for saving only what differs
  // Full orientation, including the legacy model yaw.
  Quat orientation() const { return kind == "model" ? rotation * yawQuat(yaw) : rotation; }
  // Entities that change position over time; they are redrawn every tick.
  bool moving() const {
    return body || animated || !clips.empty() || !parent.empty() || velocity.x != 0 ||
           velocity.y != 0 || velocity.z != 0;
  }
};
// Camera axes. yaw 0 looks toward -Z and positive yaw turns right; positive pitch
// looks up; positive roll banks the image clockwise.
struct CameraBasis {
  Vec right, up, forward;
};
inline CameraBasis cameraBasis(float yaw, float pitch, float roll) {
  float y = yaw * .017453293f, p = pitch * .017453293f, r = roll * .017453293f;
  Vec right{std::cos(y), 0, std::sin(y)};
  Vec forward{std::sin(y) * std::cos(p), std::sin(p), -std::cos(y) * std::cos(p)};
  Vec up{right.y * forward.z - right.z * forward.y, right.z * forward.x - right.x * forward.z,
         right.x * forward.y - right.y * forward.x};
  if (r == 0)
    return {right, up, forward};
  float c = std::cos(r), s = std::sin(r);
  return {right * c - up * s, up * c + right * s, forward};
}
// One keyframe. Absent properties are not keyed here. ease shapes the segment that ends
// at this key; spline makes positions follow a Catmull-Rom curve through the keys.
struct Key {
  double time = 0;
  int ease = 0; // 0 linear, 1 in, 2 out, 3 in_out, 4 step
  bool spline = false;
  std::optional<Vec> position, color;
  std::optional<Quat> rotation;
  std::optional<float> yaw, pitch, roll, fov, scale, sun, daylight, rain, snow, fog, waves;
  std::map<std::string, float> grade; // Environment keys: colour grading values
};
using Track = std::vector<Key>;
struct Animation {
  Track camera, environment;
  std::map<std::string, Track> entities;
  std::string lookId, followId;
  std::optional<Vec> lookPoint;
  Vec followOffset;
  bool followEntityFrame = false;
  Json source = Json::object(); // The validated "animation", "look_at" and "follow" fields
};
// A 3D colour lookup table from a .cube file: size^3 RGB entries, red fastest.
struct Lut {
  int size = 0;
  std::vector<float> rgb;
  Vec low{0, 0, 0}, high{1, 1, 1}; // DOMAIN_MIN / DOMAIN_MAX
};
// Colour grading and lens effects applied to every rendered and recorded frame.
struct Grade {
  Json source;                         // The validated "grade" object (null: none)
  std::map<std::string, float> base;   // Preset plus source values
  std::map<std::string, float> values; // base with environment keyframes applied
  Vec shadowTint{1, 1, 1}, highlightTint{1, 1, 1};
  std::shared_ptr<const Lut> lut;
  bool animated = false; // Environment keys change grade values
  bool active() const { return !source.is_null() || animated; }
  float operator[](const std::string &name) const {
    auto it = values.find(name);
    return it == values.end() ? 0.f : it->second;
  }
};
bool gradeField(const std::string &name);
float gradeNumber(const std::string &name, const Json &value, const std::string &path);
struct World;
std::optional<Binding> parseBinding(const std::string &text);
std::optional<Character> parseCharacter(const Json &j, const std::string &path);
Controls parseControls(const Json &j, const World &w);
Json controlsSnapshot(const Controls &c);
std::optional<Sound> parseSound(const Json &j, const std::string &kind, const std::string &path);
void parseTriggers(const Json &j, World &w);
Json triggerSnapshot(const World &w);
Grade parseGrade(const Json &j, const std::filesystem::path &folder, const Grade *cache);
std::shared_ptr<const Lut> loadCube(const std::filesystem::path &file);
// A zone that runs actions when entities enter, leave or stay in it (checked every tick).
struct Trigger {
  Vec center, size;
  float radius = 0;                          // > 0: a sphere; otherwise a box of size
  std::vector<std::string> ids, tags, kinds; // Who counts (empty: every entity but effects)
  int on = 0;                                // 0 enter, 1 exit, 2 inside (every tick)
  std::string action; // Fires when this control action is pressed (inside the zone, if any)
  bool hasZone = true;
  bool once = false;
  double cooldown = 0; // Seconds between firings
  Json actions, source;
  std::set<std::string> inside; // State: who is in the zone now
  int fired = 0, last = -1;     // State: times fired, tick of the last firing
  std::string when;             // Condition trigger: fires on its edges (on: enter/exit/inside)
  int every = 0;                // Timer trigger: fires every this many ticks
  std::string guard;            // "if": an expression that must hold for a firing
  bool was = false;             // State: the condition's value on the last tick
  std::string failure;          // The last condition error reported (not saved)
  bool contains(Vec p) const;
  bool accepts(const std::string &id, const struct Entity &e) const;
};
// Actions waiting for their time (the after action); saved with the scene.
struct Timer {
  int at = 0; // Tick when the actions run
  std::string trigger, entity;
  int n = 0;
  Json actions; // With $entity, $trigger and $n already replaced
};
void parseVars(const Json &j, World &w);
void parseTimers(const Json &j, World &w);
Json timerSnapshot(const World &w);
// Calls fn for every action in a list, including those nested in if/then/else and after/do.
void eachAction(Json &actions, const std::function<void(Json &)> &fn);
struct PhysicsSettings {
  float gravity = 9.81f, waterDensity = 1000, seabed = -30, wind = 0;
  bool operator==(const PhysicsSettings &) const = default;
};
struct Model;
struct Panorama;
struct AudioClip;
Json catalog();
struct World {
  Vec camera;
  float yaw, sun, daylight, fov;
  int seed, tick;
  bool landscape;
  PhysicsSettings physics;
  std::map<std::string, Entity> entities;
  bool dynamic() const; // Any entity with a body
  std::filesystem::path folder;
  std::map<std::string, std::shared_ptr<const Model>> models;
  float pitch = 0, roll = 0;
  Animation animation;
  Weather weather;
  // Optional HDRI sky: the validated "sky" object and its decoded panorama.
  Json sky;
  std::shared_ptr<const Panorama> panorama;
  float skyRotation = 0, skyExposure = 0;
  Grade grade = {};
  Controls controls = {};
  // Changes whenever the world's content changes outside stepping (parsing, trigger actions);
  // renderers compare it to know when to rebuild what they uploaded.
  uint64_t revision = 0;
  void touch();
  Hud hud = {};
  Game game = {};
  // Reads the held inputs for one tick: looking, movement intent, fly camera, presses.
  void controlTick();
  // Puts the camera where the control scheme wants it (called by animate).
  void placeCamera();
  std::map<std::string, std::shared_ptr<const AudioClip>> sounds = {}; // By Sound::key
  std::map<std::string, Trigger> triggers = {};
  // Runs the due timers and the triggers for the current tick and returns what fired.
  Json fire();
  std::map<std::string, Json> vars = {}; // Scene variables (numbers, text, true/false)
  std::vector<Timer> timers = {};        // In the order they were started
  mutable uint64_t draws = 0;            // random() calls this tick
  // Runs a list of trigger actions (already substituted); errors and log lines are collected.
  void runActions(Json actions, const std::string &entity, const std::string &trigger, int n,
                  Json &errors, Json &logs, int depth = 0);
  // Applies a JSON Merge Patch to the scene from inside a tick (inputs held carry over).
  void patchScene(const Json &patch);
  std::string origin = {};          // The scene's file name in folder (restart; empty: none)
  std::filesystem::path saves = {}; // Folder of saved games (empty: saving is unavailable)
  Json change = {};                 // A scene change asked for this tick (restart, goto, load_game)
  // Replaces the world as a pending change asks, at the end of a tick; reports it in events.
  void applyChange(Json &events);
  Json prefabs = {};      // The scene's prefabs as loaded (files read); null: none
  Json prefabSource = {}; // As the scene wrote them (file names kept)
  // One entity as JSON with every field (parts too), for inspect.
  Json entityJson(const std::string &id) const;
  // Removes an entity from a scene snapshot; a part is removed through its owner's parts.
  void removeFrom(Json &scene, const std::string &id) const;
  // Places parented entities from their parents (called by animate).
  void resolveParents();
  CameraBasis basis() const { return cameraBasis(yaw, pitch, roll); }
  // Applies animation tracks, follow and look_at at a time in seconds.
  void animate(double seconds);
  // Position and rotation of an animated entity at a time.
  void pose(const std::string &id, double seconds, Vec &position, Quat &rotation) const;
  static World parse(const Json &j, const std::filesystem::path &folder,
                     const World *cache = nullptr);
  Json snapshot(const std::filesystem::path &output = {}) const;
  void step(int frames);
};
int integer(const Json &value, int lo, int hi, const std::string &path = "value");
Json load(const std::string &path);
void save(const std::string &path, const Json &j);
// Writes through a temporary sibling file and renames it over path, so readers
// never observe a partially written file. write returns false on failure.
void replaceFile(const std::filesystem::path &path,
                 const std::function<bool(const std::filesystem::path &)> &write);
// Confines every file the protocol reads or writes (scene saves, PNGs, models and
// their dependencies) to one folder. Without a root, paths are unrestricted.
void setRoot(const std::filesystem::path &folder);
const std::filesystem::path *root();
// Returns path unchanged, or throws Error("forbidden") if it resolves outside the
// root, following symbolic links.
const std::filesystem::path &confine(const std::filesystem::path &path);
// Drops the "[json.exception.kind.N] " prefix from nlohmann/json messages.
std::string plain(const char *message);
} // namespace rylvo
