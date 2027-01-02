#include "world.hpp"
#include <atomic>
#include "material.hpp"
#include "audio.hpp"
#include "model.hpp"
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <optional>

namespace rylvo {
namespace fs = std::filesystem;
Json catalog() {
  return {{"effect", "particle effect: smoke, steam, fire, sparks, splash, dust, fountain"},
          {"sound", "sound source: an audio file or synthesized sound, heard from the camera"},
          {"pine", "billboard tree"},
          {"rock", "stone"},
          {"boat", "rowboat"},
          {"box", "cuboid"},
          {"tower", "tower"},
          {"island", "rocky island"},
          {"woodland", "forested island"}};
}
namespace {
std::optional<fs::path> sandbox;
}
void setRoot(const fs::path &folder) {
  std::error_code error;
  auto full = fs::canonical(folder, error);
  if (error || !fs::is_directory(full))
    throw Error("io_error", "--root must be an existing folder: " + folder.string());
  sandbox = full;
}
const fs::path *root() { return sandbox ? &*sandbox : nullptr; }
const fs::path &confine(const fs::path &path) {
  if (!sandbox)
    return path;
  std::error_code error;
  auto full = fs::weakly_canonical(fs::absolute(path, error), error);
  auto relative = full.lexically_relative(*sandbox);
  if (error || relative.empty() || relative.is_absolute() || *relative.begin() == "..")
    throw Error("forbidden", path.string() + " is outside the --root folder");
  return path;
}
std::string plain(const char *message) {
  std::string text(message);
  if (text.starts_with("[json.exception."))
    if (auto end = text.find("] "); end != std::string::npos)
      return text.substr(end + 2);
  return text;
}
namespace {
std::string show(double v) {
  char text[32];
  std::snprintf(text, sizeof(text), "%g", v);
  return text;
}
std::string join(const std::string &path, std::string_view key) {
  return path.empty() ? std::string(key) : path + "." + std::string(key);
}
[[noreturn]] void bad(const std::string &path, const std::string &what) {
  throw Error("invalid_field", path + ": " + what);
}
const Json &need(const Json &obj, const char *key, const std::string &path) {
  auto it = obj.find(key);
  if (it == obj.end())
    bad(join(path, key), "required");
  return *it;
}
const Json *optional(const Json &obj, const char *key) {
  auto it = obj.find(key);
  return it == obj.end() ? nullptr : &*it;
}
float number(const Json &v, float lo, float hi, const std::string &path) {
  if (!v.is_number() || !(v.get<double>() >= lo && v.get<double>() <= hi))
    bad(path, "expected number in [" + show(lo) + ", " + show(hi) + "]");
  return v.get<float>();
}
float number(const Json &obj, const char *key, float fallback, float lo, float hi,
             const std::string &path) {
  auto v = optional(obj, key);
  return v ? number(*v, lo, hi, join(path, key)) : fallback;
}
Vec vec(const Json &v, float lo, float hi, const std::string &path) {
  if (!v.is_array() || v.size() != 3)
    bad(path, "expected [x, y, z]");
  return {number(v[0], lo, hi, path + "[0]"), number(v[1], lo, hi, path + "[1]"),
          number(v[2], lo, hi, path + "[2]")};
}
Vec vec(const Json &obj, const char *key, Vec fallback, float lo, float hi,
        const std::string &path) {
  auto v = optional(obj, key);
  return v ? vec(*v, lo, hi, join(path, key)) : fallback;
}
void fields(const Json &obj, std::initializer_list<std::string_view> allowed,
            const std::string &path) {
  if (!obj.is_object())
    bad(path.empty() ? "scene" : path, "expected object");
  for (const auto &[key, value] : obj.items())
    if (std::find(allowed.begin(), allowed.end(), key) == allowed.end()) {
      std::string list;
      for (auto name : allowed)
        list += (list.empty() ? "" : ", ") + std::string(name);
      bad(join(path, key), "unknown field; expected one of " + list);
    }
}
std::string kinds() {
  std::string list;
  static const auto builtins = catalog();
  for (const auto &[kind, description] : builtins.items())
    list += kind + ", ";
  return list + "model";
}

Quat quaternion(const Json &v, const std::string &path) {
  if (!v.is_array() || v.size() != 4)
    bad(path, "expected unit quaternion [x, y, z, w]");
  float q[4];
  for (int i = 0; i < 4; i++)
    q[i] = number(v[i], -1, 1, path + "[" + std::to_string(i) + "]");
  float length = q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3];
  if (!(std::abs(length - 1) <= 2e-3f))
    bad(path, "expected unit quaternion [x, y, z, w] (length 1)");
  return {q[0], q[1], q[2], q[3]};
}
std::optional<Body> body(const Json &j, const std::string &path) {
  auto v = optional(j, "body");
  if (!v)
    return std::nullopt;
  auto where = join(path, "body");
  fields(*v, {"mass", "density", "friction", "restitution"}, where);
  if (v->contains("mass") && v->contains("density"))
    bad(where, "give mass or density, not both");
  Body b;
  b.mass = number(*v, "mass", 0, .001f, 1000000, where);
  b.density = number(*v, "density", 0, 1, 30000, where);
  b.friction = number(*v, "friction", b.friction, 0, 2, where);
  b.restitution = number(*v, "restitution", b.restitution, 0, 1, where);
  return b;
}
struct Preset {
  float rate, lifetime, size0, size1, speed, spread, gravity, drag, opacity, glow, turbulence, wind;
  Vec color0, color1;
  int burst;
};
const std::map<std::string, Preset> &presets() {
  static const std::map<std::string, Preset> table = {
      {"smoke",
       {18,
        6,
        .6f,
        3.2f,
        1.2f,
        18,
        .35f,
        .6f,
        .55f,
        0,
        .6f,
        1,
        {.33f, .33f, .34f},
        {.62f, .62f, .64f},
        0}},
      {"steam",
       {25, 3, .3f, 1.8f, 1.6f, 14, .5f, .8f, .35f, 0, .5f, 1, {.92f, .93f, .95f}, {1, 1, 1}, 0}},
      {"fire",
       {45,
        .9f,
        .5f,
        .12f,
        1.8f,
        12,
        1.5f,
        .3f,
        .32f,
        1,
        .3f,
        .3f,
        {1, .58f, .16f},
        {.85f, .18f, .03f},
        0}},
      {"sparks",
       {30, 1.2f, .06f, .03f, 5, 35, -9.81f, .1f, 1, 1, 0, .1f, {1, .9f, .6f}, {1, .4f, .1f}, 0}},
      {"splash",
       {0,
        1.1f,
        .12f,
        .05f,
        4.5f,
        40,
        -9.81f,
        .2f,
        .8f,
        0,
        0,
        .2f,
        {.85f, .9f, .95f},
        {.85f, .9f, .95f},
        120}},
      {"dust",
       {12,
        4,
        .4f,
        1.5f,
        .6f,
        60,
        .05f,
        .9f,
        .35f,
        0,
        .4f,
        1,
        {.6f, .52f, .4f},
        {.66f, .6f, .5f},
        0}},
      {"fountain",
       {80,
        1.6f,
        .1f,
        .08f,
        7,
        6,
        -9.81f,
        0,
        .7f,
        0,
        0,
        .2f,
        {.82f, .88f, .95f},
        {.82f, .88f, .95f},
        0}}};
  return table;
}
std::optional<Effect> effect(const Json &j, const std::string &kind, const std::string &path) {
  auto v = optional(j, "effect");
  if (kind != "effect") {
    if (v)
      bad(join(path, "effect"), "only entities of kind effect have an effect");
    return std::nullopt;
  }
  auto where = join(path, "effect");
  if (!v)
    bad(where, "required for kind effect");
  fields(*v,
         {"type", "rate", "lifetime", "size", "speed", "spread", "gravity", "drag", "color",
          "opacity", "glow", "turbulence", "wind", "start", "end", "burst"},
         where);
  const auto &type = need(*v, "type", where);
  if (!type.is_string() || !presets().contains(type.get<std::string>()))
    bad(join(where, "type"), "expected smoke, steam, fire, sparks, splash, dust or fountain");
  const auto &p = presets().at(type.get<std::string>());
  Effect e;
  e.type = type.get<std::string>();
  e.rate = number(*v, "rate", p.rate, 0, 2000, where);
  e.lifetime = number(*v, "lifetime", p.lifetime, .05f, 60, where);
  e.speed = number(*v, "speed", p.speed, 0, 100, where);
  e.spread = number(*v, "spread", p.spread, 0, 180, where);
  e.gravity = number(*v, "gravity", p.gravity, -50, 50, where);
  e.drag = number(*v, "drag", p.drag, 0, 10, where);
  e.opacity = number(*v, "opacity", p.opacity, 0, 1, where);
  e.glow = number(*v, "glow", p.glow, 0, 1, where);
  e.turbulence = number(*v, "turbulence", p.turbulence, 0, 10, where);
  e.wind = number(*v, "wind", p.wind, 0, 2, where);
  e.start = number(*v, "start", 0, 0, 86400, where);
  e.size0 = p.size0, e.size1 = p.size1, e.color0 = p.color0, e.color1 = p.color1;
  if (auto size = optional(*v, "size")) {
    if (size->is_array() && size->size() == 2) {
      e.size0 = number((*size)[0], .001f, 50, join(where, "size") + "[0]");
      e.size1 = number((*size)[1], .001f, 50, join(where, "size") + "[1]");
    } else
      e.size0 = e.size1 = number(*size, .001f, 50, join(where, "size"));
  }
  if (auto color = optional(*v, "color")) {
    if (color->is_array() && color->size() == 2 && (*color)[0].is_array()) {
      e.color0 = vec((*color)[0], 0, 1, join(where, "color") + "[0]");
      e.color1 = vec((*color)[1], 0, 1, join(where, "color") + "[1]");
    } else
      e.color0 = e.color1 = vec(*color, 0, 1, join(where, "color"));
  }
  if (auto end = optional(*v, "end")) {
    e.end = number(*end, 0, 86400, join(where, "end"));
    if (*e.end <= e.start)
      bad(join(where, "end"), "must be after start");
  }
  e.burst = v->contains("burst") ? integer((*v)["burst"], 0, 4096, join(where, "burst")) : p.burst;
  if (e.burst == 0 && e.rate * e.lifetime > 4096)
    bad(where, "rate x lifetime must stay at or below 4096 live particles");
  e.source = *v;
  return e;
}
Entity entity(const Json &j, const std::string &path) {
  if (!j.is_object())
    bad(path, "expected object");
  const auto &k = need(j, "kind", path);
  if (!k.is_string())
    bad(join(path, "kind"), "expected string");
  auto kind = k.get<std::string>();
  std::string asset;
  if (kind == "model") {
    fields(j,
           {"kind", "position", "velocity", "scale", "color", "asset", "yaw", "rotation",
            "angular_velocity", "body", "clips", "tags", "meta", "material", "parent", "character"},
           path);
    const auto &a = need(j, "asset", path);
    if (!a.is_string() || a.get_ref<const std::string &>().empty() ||
        a.get_ref<const std::string &>().find('\0') != std::string::npos)
      bad(join(path, "asset"), "expected glTF/GLB path");
    asset = a.get<std::string>();
  } else {
    static const auto builtins = catalog();
    if (!builtins.contains(kind))
      bad(join(path, "kind"), "unknown kind '" + kind + "'; expected one of " + kinds());
    fields(j,
           {"kind", "position", "velocity", "scale", "color", "rotation", "angular_velocity",
            "body", "tags", "meta", "effect", "variant", "parent", "sound", "character"},
           path);
  }
  auto rotation = optional(j, "rotation");
  Entity e{kind,
           vec(need(j, "position", path), -10000, 10000, join(path, "position")),
           vec(j, "velocity", {}, -100, 100, path),
           vec(j, "color", {1, 1, 1}, 0, 1, path),
           number(j, "scale", 1, 0.01f, 100, path),
           asset,
           number(j, "yaw", 0, -360, 360, path),
           rotation ? quaternion(*rotation, join(path, "rotation")) : Quat{},
           vec(j, "angular_velocity", {}, -100, 100, path),
           body(j, path),
           false,
           {},
           {},
           {},
           {},
           {},
           {},
           {},
           {},
           {},
           {},
           {},
           {}};
  if (auto list = optional(j, "clips")) {
    auto where = join(path, "clips");
    if (!list->is_array() || list->size() > 8)
      bad(where, "expected up to 8 clip layers");
    for (size_t i = 0; i < list->size(); ++i) {
      auto at = where + "[" + std::to_string(i) + "]";
      const auto &c = (*list)[i];
      fields(c,
             {"name", "speed", "offset", "weight", "start", "end", "fade_in", "fade_out", "loop"},
             at);
      ClipPlayback p;
      const auto &name = need(c, "name", at);
      if (!name.is_string() || name.get_ref<const std::string &>().empty())
        bad(join(at, "name"), "expected clip name");
      p.name = name.get<std::string>();
      p.speed = number(c, "speed", 1, -10, 10, at);
      p.offset = number(c, "offset", 0, 0, 86400, at);
      p.weight = number(c, "weight", 1, 0, 1, at);
      p.start = number(c, "start", 0, 0, 86400, at);
      p.fadeIn = number(c, "fade_in", 0, 0, 600, at);
      p.fadeOut = number(c, "fade_out", 0, 0, 600, at);
      if (auto end = optional(c, "end")) {
        p.end = number(*end, 0, 86400, join(at, "end"));
        if (*p.end <= p.start)
          bad(join(at, "end"), "must be after start");
      }
      if (auto loop = optional(c, "loop")) {
        if (!loop->is_boolean())
          bad(join(at, "loop"), "expected true or false");
        p.loop = loop->get<bool>();
      }
      e.clips.push_back(p);
    }
  }
  e.effect = effect(j, kind, path);
  e.sound = parseSound(j, kind, path);
  e.character = parseCharacter(j, path);
  if (e.character) {
    if (j.contains("body"))
      bad(join(path, "character"), "a character is already a body; remove its body field");
    if (kind == "effect" || kind == "sound")
      bad(join(path, "character"), "effects and sounds cannot be characters");
    e.body = Body{e.character->mass, 0, 0, 0}; // Simulated as an upright capsule
  }
  if (e.sound && e.body)
    bad(join(path, "body"), "sounds are not solid and cannot have a body");
  if (e.effect && e.body)
    bad(join(path, "body"), "effects are not solid and cannot have a body");
  if (auto tags = optional(j, "tags")) {
    if (!tags->is_array() || tags->size() > 16)
      bad(join(path, "tags"), "expected up to 16 tags");
    for (size_t i = 0; i < tags->size(); ++i) {
      const auto &tag = (*tags)[i];
      auto at = join(path, "tags") + "[" + std::to_string(i) + "]";
      if (!tag.is_string() || tag.get_ref<const std::string &>().empty() ||
          tag.get_ref<const std::string &>().size() > 32)
        bad(at, "expected a tag of 1 to 32 characters");
      if (std::find(e.tags.begin(), e.tags.end(), tag.get<std::string>()) == e.tags.end())
        e.tags.push_back(tag.get<std::string>());
    }
  }
  if (auto meta = optional(j, "meta")) {
    if (!meta->is_object())
      bad(join(path, "meta"), "expected an object");
    if (meta->dump().size() > 16384)
      bad(join(path, "meta"), "at most 16 KiB of JSON");
    e.meta = *meta;
  }
  if (auto variant = optional(j, "variant")) {
    if (!variant->is_number_integer() || variant->get<double>() < 0 ||
        variant->get<double>() > 4294967295.0)
      bad(join(path, "variant"), "expected an integer from 0 to 4294967295");
    e.variant = variant->get<uint32_t>();
  }
  if (auto parent = optional(j, "parent")) {
    if (!parent->is_string() || parent->get_ref<const std::string &>().empty())
      bad(join(path, "parent"), "expected the id of an entity");
    if (e.body)
      bad(join(path, "parent"), "bodies are simulated and cannot be attached to a parent");
    if (e.velocity.x || e.velocity.y || e.velocity.z)
      bad(join(path, "velocity"), "attached entities move with their parent; remove the velocity");
    e.parent = parent->get<std::string>();
    e.local = e.position;
    e.localRotation = e.rotation;
  }
  if (auto material = optional(j, "material")) {
    checkMaterial(*material, join(path, "material"));
    e.material = *material;
  }
  e.key = e.material.is_null() ? e.asset : e.asset + "\n" + e.material.dump();
  if (!e.body && j.contains("angular_velocity"))
    bad(join(path, "angular_velocity"), "only bodies spin; add a body");
  return e;
}
Track track(const Json &keys, const std::string &path,
            std::initializer_list<std::string_view> allowed) {
  if (!keys.is_array() || keys.empty() || keys.size() > 1024)
    bad(path, "expected 1 to 1024 keyframes");
  Track result;
  static const std::map<std::string, int> eases = {
      {"linear", 0}, {"in", 1}, {"out", 2}, {"in_out", 3}, {"step", 4}};
  for (size_t i = 0; i < keys.size(); i++) {
    auto where = path + "[" + std::to_string(i) + "]";
    const auto &k = keys[i];
    std::vector<std::string_view> names(allowed);
    names.insert(names.end(), {"time", "ease", "path"});
    if (!k.is_object())
      bad(where, "expected keyframe object");
    for (const auto &[key, value] : k.items())
      if (std::find(names.begin(), names.end(), key) == names.end())
        bad(join(where, key), "unknown field for this track");
    Key key;
    key.time = number(need(k, "time", where), 0, 86400, join(where, "time"));
    if (!result.empty() && key.time <= result.back().time)
      bad(join(where, "time"), "keyframe times must increase");
    if (auto e = optional(k, "ease")) {
      if (!e->is_string() || !eases.contains(e->get<std::string>()))
        bad(join(where, "ease"), "expected linear, in, out, in_out or step");
      key.ease = eases.at(e->get<std::string>());
    }
    if (auto p = optional(k, "path")) {
      if (!p->is_string() || (*p != "linear" && *p != "spline"))
        bad(join(where, "path"), "expected linear or spline");
      key.spline = *p == "spline";
    }
    if (k.contains("position"))
      key.position = vec(k["position"], -10000, 10000, join(where, "position"));
    if (k.contains("color"))
      key.color = vec(k["color"], 0, 1, join(where, "color"));
    if (k.contains("rotation"))
      key.rotation = quaternion(k["rotation"], join(where, "rotation"));
    auto scalar = [&](const char *name, std::optional<float> &out, float lo, float hi) {
      if (k.contains(name))
        out = number(k[name], lo, hi, join(where, name));
    };
    scalar("yaw", key.yaw, -360, 360);
    scalar("pitch", key.pitch, -89, 89);
    scalar("roll", key.roll, -180, 180);
    scalar("fov", key.fov, 20, 85);
    scalar("scale", key.scale, .01f, 100);
    scalar("sun", key.sun, -1, 1);
    scalar("daylight", key.daylight, 0, 1);
    scalar("rain", key.rain, 0, 1);
    scalar("snow", key.snow, 0, 1);
    scalar("fog", key.fog, 0, 1);
    scalar("waves", key.waves, 0, 3);
    if (auto g = k.find("grade"); g != k.end()) {
      if (!g->is_object() || g->empty())
        bad(join(where, "grade"), "expected an object of grade values");
      for (const auto &[name, value] : g->items()) {
        if (!gradeField(name))
          bad(join(join(where, "grade"), name), "not a keyable grade value");
        key.grade[name] = gradeNumber(name, value, join(join(where, "grade"), name));
      }
    }
    if (key.position && std::string_view(path) == "animation.camera" && key.position->y < .1f)
      bad(join(where, "position[1]"), "must be at least 0.1 (above the water)");
    result.push_back(key);
  }
  return result;
}
float ease(float u, int kind) {
  switch (kind) {
  case 1:
    return u * u;
  case 2:
    return 1 - (1 - u) * (1 - u);
  case 3:
    return u * u * (3 - 2 * u);
  case 4:
    return 0;
  default:
    return u;
  }
}
Quat slerp(Quat a, Quat b, float t) {
  float dot = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
  if (dot < 0) {
    b = {-b.x, -b.y, -b.z, -b.w};
    dot = -dot;
  }
  float wa = 1 - t, wb = t;
  if (dot < .9995f) {
    float angle = std::acos(std::min(dot, 1.f)), sine = std::sin(angle);
    wa = std::sin((1 - t) * angle) / sine;
    wb = std::sin(t * angle) / sine;
  }
  Quat q{a.x * wa + b.x * wb, a.y * wa + b.y * wb, a.z * wa + b.z * wb, a.w * wa + b.w * wb};
  float length = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
  return {q.x / length, q.y / length, q.z / length, q.w / length};
}
// Value of one property at time t, from the keys that set it.
template <class T, class Mix>
std::optional<T> sample(const Track &keys, std::optional<T> Key::*field, double t, Mix mix) {
  const Key *before = nullptr, *after = nullptr;
  for (const auto &key : keys) {
    if (!(key.*field))
      continue;
    if (key.time <= t)
      before = &key;
    else {
      after = &key;
      break;
    }
  }
  if (!before && !after)
    return std::nullopt;
  if (!after)
    return *(before->*field);
  if (!before)
    return *(after->*field);
  float u = ease(float((t - before->time) / (after->time - before->time)), after->ease);
  return mix(*(before->*field), *(after->*field), u, before, after);
}
std::optional<Vec> samplePosition(const Track &keys, double t) {
  return sample<Vec>(keys, &Key::position, t,
                     [&](Vec a, Vec b, float u, const Key *from, const Key *to) {
                       if (!to->spline)
                         return a + (b - a) * u;
                       // Catmull-Rom through the neighbouring keyed positions.
                       Vec p0 = a, p3 = b;
                       for (auto it = keys.begin(); it != keys.end(); ++it) {
                         if (&*it == from)
                           for (auto back = it; back != keys.begin();)
                             if ((--back)->position) {
                               p0 = *back->position;
                               break;
                             }
                         if (&*it == to)
                           for (auto next = it + 1; next != keys.end(); ++next)
                             if (next->position) {
                               p3 = *next->position;
                               break;
                             }
                       }
                       float u2 = u * u, u3 = u2 * u;
                       return (a * 2 + (b - p0) * u + (p0 * 2 - a * 5 + b * 4 - p3) * u2 +
                               (a * 3 - p0 - b * 3 + p3) * u3) *
                              .5f;
                     });
}
// Value of one grade field at time t, from the environment keys that set it.
std::optional<float> sampleGrade(const Track &keys, const std::string &name, double t) {
  const Key *before = nullptr, *after = nullptr;
  for (const auto &key : keys) {
    if (!key.grade.contains(name))
      continue;
    if (key.time <= t)
      before = &key;
    else {
      after = &key;
      break;
    }
  }
  if (!before && !after)
    return std::nullopt;
  if (!after)
    return before->grade.at(name);
  if (!before)
    return after->grade.at(name);
  float u = ease(float((t - before->time) / (after->time - before->time)), after->ease);
  float a = before->grade.at(name), b = after->grade.at(name);
  return a + (b - a) * u;
}
std::optional<float> sampleScalar(const Track &keys, std::optional<float> Key::*field, double t) {
  return sample<float>(keys, field, t, [](float a, float b, float u, const Key *, const Key *) {
    return a + (b - a) * u;
  });
}
} // namespace

void World::pose(const std::string &id, double t, Vec &position, Quat &rotation) const {
  const auto &keys = animation.entities.at(id);
  const auto &e = entities.at(id);
  position = samplePosition(keys, t).value_or(e.position);
  // A spline may swing past its keys; it is clipped to the world's limits here, so every
  // consumer (kinematic stepping, the physics engine, presentation) sees the same pose.
  position = inWorld(position);
  rotation =
      sample<Quat>(keys, &Key::rotation, t, [](Quat a, Quat b, float u, const Key *, const Key *) {
        return slerp(a, b, u);
      }).value_or(e.rotation);
}

void World::animate(double t) {
  const auto &a = animation;
  if (auto v = sampleScalar(a.environment, &Key::sun, t))
    sun = *v;
  if (auto v = sampleScalar(a.environment, &Key::daylight, t))
    daylight = *v;
  for (auto [field, target] :
       {std::pair{&Key::rain, &weather.rain}, std::pair{&Key::snow, &weather.snow},
        std::pair{&Key::fog, &weather.fog}, std::pair{&Key::waves, &weather.waves}})
    if (auto v = sampleScalar(a.environment, field, t))
      *target = *v;
  if (grade.animated) {
    grade.values = grade.base;
    for (auto &[name, value] : grade.values)
      if (auto v = sampleGrade(a.environment, name, t))
        value = *v;
  }
  for (const auto &[id, keys] : a.entities) {
    auto &e = entities.at(id);
    pose(id, t, e.position, e.rotation); // Clipped to the world's limits
    if (auto v = sampleScalar(keys, &Key::scale, t))
      e.scale = *v;
    if (auto v =
            sample<Vec>(keys, &Key::color, t, [](Vec x, Vec y, float u, const Key *, const Key *) {
              return x + (y - x) * u;
            }))
      e.color = *v;
  }
  resolveParents(); // Attached entities follow their (possibly animated) parents
  if (auto v = samplePosition(a.camera, t)) {
    camera = *v;
    // Spline overshoot is clipped: never under water, never outside the world.
    camera = {std::clamp(camera.x, -10000.f, 10000.f), std::clamp(camera.y, .1f, 10000.f),
              std::clamp(camera.z, -10000.f, 10000.f)};
  }
  for (auto [field, target] : {std::pair{&Key::yaw, &yaw}, std::pair{&Key::pitch, &pitch},
                               std::pair{&Key::roll, &roll}, std::pair{&Key::fov, &fov}})
    if (auto v = sampleScalar(a.camera, field, t))
      *target = *v;
  if (!a.followId.empty()) {
    const auto &e = entities.at(a.followId);
    Vec offset = a.followOffset;
    if (a.followEntityFrame) { // Turn the offset with the entity's heading only.
      auto heading = e.orientation().rotate({0, 0, -1});
      float angle = std::atan2(heading.x, -heading.z);
      float c = std::cos(angle), s = std::sin(angle);
      offset = {c * offset.x - s * offset.z, offset.y, s * offset.x + c * offset.z};
    }
    camera = e.position + offset;
    camera.y = std::max(camera.y, .1f);
  }
  if (!a.lookId.empty() || a.lookPoint) {
    Vec target = a.lookPoint ? *a.lookPoint : entities.at(a.lookId).position;
    Vec d = target - camera;
    float flat = std::sqrt(d.x * d.x + d.z * d.z);
    if (flat > 1e-6f || std::abs(d.y) > 1e-6f) {
      yaw = std::atan2(d.x, -d.z) * 57.29578f;
      pitch = std::clamp(std::atan2(d.y, flat) * 57.29578f, -89.f, 89.f);
    }
  }
  if (controls.active())
    placeCamera(); // The control scheme owns the camera
  // Whatever placed it (keys, follow of an attached entity, controls), the camera stays in the
  // world, so every snapshot can be loaded again.
  camera = {std::clamp(camera.x, -10000.f, 10000.f), std::clamp(camera.y, .1f, 10000.f),
            std::clamp(camera.z, -10000.f, 10000.f)};
}

void World::touch() {
  static std::atomic<uint64_t> counter{0};
  revision = ++counter;
}

int integer(const Json &v, int lo, int hi, const std::string &path) {
  if (!v.is_number_integer() || v.get<double>() < lo || v.get<double>() > hi)
    bad(path, "expected integer in [" + std::to_string(lo) + ", " + std::to_string(hi) + "]");
  return v.get<int>();
}

World World::parse(const Json &j, const fs::path &folder, const World *cache) {
  fields(j, {"camera",   "yaw",      "pitch",     "roll",    "sun",     "daylight",  "fov",
             "seed",     "tick",     "landscape", "physics", "weather", "sky",       "grade",
             "triggers", "controls", "hud",       "look_at", "follow",  "animation", "entities",
             "game",     "vars",     "timers",    "prefabs"},
         "");
  auto landscape = optional(j, "landscape");
  if (landscape && !landscape->is_boolean())
    bad("landscape", "expected true or false");
  auto seed = optional(j, "seed"), tick = optional(j, "tick");
  World w{vec(need(j, "camera", ""), -10000, 10000, "camera"),
          number(j, "yaw", 0, -360, 360, ""),
          number(j, "sun", 0.18f, -1, 1, ""),
          number(j, "daylight", 0, 0, 1, ""),
          number(j, "fov", 54.3f, 20, 85, ""),
          seed ? integer(*seed, 0, 1000000, "seed") : 1,
          tick ? integer(*tick, 0, 100000000, "tick") : 0,
          landscape ? landscape->get<bool>() : true,
          {},
          {},
          folder,
          {},
          0,
          0,
          {},
          {},
          {},
          {}};
  if (auto weather = optional(j, "weather")) {
    fields(*weather, {"rain", "snow", "fog", "waves", "wind"}, "weather");
    auto &wx = w.weather;
    wx.rain = number(*weather, "rain", 0, 0, 1, "weather");
    wx.snow = number(*weather, "snow", 0, 0, 1, "weather");
    wx.fog = number(*weather, "fog", 0, 0, 1, "weather");
    wx.waves = number(*weather, "waves", 1, 0, 3, "weather");
    if (auto wind = optional(*weather, "wind")) {
      if (!wind->is_array() || wind->size() != 2)
        bad("weather.wind", "expected [x, z] in m/s");
      wx.wind = {number((*wind)[0], -50, 50, "weather.wind[0]"), 0,
                 number((*wind)[1], -50, 50, "weather.wind[1]")};
    }
  }
  w.pitch = number(j, "pitch", 0, -89, 89, "");
  w.roll = number(j, "roll", 0, -180, 180, "");
  if (auto physics = optional(j, "physics")) {
    fields(*physics, {"gravity", "water_density", "seabed", "wind"}, "physics");
    auto &p = w.physics;
    p.gravity = number(*physics, "gravity", p.gravity, 0, 100, "physics");
    p.waterDensity = number(*physics, "water_density", p.waterDensity, 0, 20000, "physics");
    p.seabed = number(*physics, "seabed", p.seabed, -1000, -.5f, "physics");
    p.wind = number(*physics, "wind", p.wind, 0, 10, "physics");
  }
  if (w.camera.y < 0.1f)
    bad("camera[1]", "must be at least 0.1 (the camera must stay above the water)");
  const std::string root;
  if (auto prefabs = optional(j, "prefabs")) {
    w.prefabSource = *prefabs;
    w.prefabs = loadPrefabs(*prefabs, folder);
  }
  const auto &items = need(j, "entities", root);
  if (!items.is_object())
    bad("entities", "expected object of named entities");
  // Prefabs applied and parts made entities (OWNER.PART), in the order they were declared.
  auto expanded = expandPrefabs(items, w.prefabs.is_null() ? Json::object() : w.prefabs);
  if (expanded.size() > 512)
    throw Error("limit", "entities: at most 512 entities, parts included");
  int islands = 0;
  size_t bytes = 0;
  for (const auto &x : expanded) {
    const auto &name = x.id;
    const auto &path = x.path;
    if (name.empty() || name.size() > 64)
      bad(path, "entity id must be 1-64 bytes" +
                    std::string(x.owner.empty() ? "" : " (a part's id is OWNER.PART)"));
    {
      Entity made = entity(x.json, path);
      made.prefab = x.prefab, made.owner = x.owner, made.part = x.part;
      made.templateParts = x.templateParts;
      if (x.base.is_object()) // The prefab alone; if it is not a whole entity, all is saved
        try {
          Json base = x.base;
          if (!x.owner.empty())
            base["parent"] = x.owner;
          if (!base.contains("position")) // Prefabs are placed by their instances
            base["position"] = {0, 0, 0};
          made.base = std::make_shared<const Entity>(entity(base, path));
        } catch (const Error &) {
        }
      w.entities.emplace(name, std::move(made));
    }
    const auto &e = w.entities.at(name);
    const auto &kind = e.kind;
    auto loadModel = [&](const std::string &key, const std::string &field, auto make) {
      if (w.models.contains(key))
        return;
      std::shared_ptr<const Model> model;
      if (cache && cache->models.contains(key))
        model = cache->models.at(key);
      else
        try {
          model = make();
        } catch (const Error &error) {
          throw Error(error.code, path + "." + field + ": " + error.what());
        } catch (const std::exception &error) {
          throw Error("asset_error", path + "." + field + ": " + error.what());
        }
      bytes += model->bytes();
      if (bytes > 256u << 20)
        throw Error("limit", path + "." + field + ": scene models exceed 256 MiB");
      w.models.emplace(key, std::move(model));
    };
    if (kind == "model") {
      loadModel(e.asset, "asset", [&]() -> std::shared_ptr<const Model> {
        if (builtinAsset(e.asset))
          return primitive(e.asset);
        return std::make_shared<Model>(confine(folder / e.asset));
      });
      if (e.key != e.asset)
        loadModel(e.key, "material",
                  [&] { return applyMaterial(*w.models.at(e.asset), e.material, folder); });
    }
    if (kind == "model")
      for (size_t i = 0; i < e.clips.size(); ++i) {
        const auto &model = *w.models.at(e.key);
        if (model.clip(e.clips[i].name) >= 0)
          continue;
        std::string names;
        for (const auto &c : model.clips)
          names += (names.empty() ? "" : ", ") + c.name;
        bad(path + ".clips[" + std::to_string(i) + "].name",
            "unknown clip '" + e.clips[i].name + "'; " +
                (names.empty() ? "the model has no animations" : "the model has: " + names));
      }
    if ((kind == "island" || kind == "woodland") && ++islands > 48)
      throw Error("limit", path + ": at most 48 islands and woodlands");
  }
  for (const auto &[id, e] : w.entities) {
    if (e.parent.empty())
      continue;
    auto path = "entities." + id + ".parent";
    if (!w.entities.contains(e.parent))
      bad(path, "unknown entity " + e.parent);
    std::string at = e.parent;
    for (int depth = 1; !at.empty(); depth++) {
      if (at == id)
        bad(path, "an entity cannot be its own ancestor");
      if (depth > 16)
        bad(path, "at most 16 levels of parents");
      at = w.entities.at(at).parent;
    }
  }
  for (const auto &[id, e] : w.entities) {
    if (!e.sound || w.sounds.contains(e.sound->key))
      continue;
    std::shared_ptr<const AudioClip> clip;
    if (cache && cache->sounds.contains(e.sound->key))
      clip = cache->sounds.at(e.sound->key);
    else
      try {
        clip = e.sound->file.empty() ? synthesize(e.sound->synth, "entities." + id + ".sound.synth")
                                     : loadAudio(folder / e.sound->file);
      } catch (const Error &error) {
        throw Error(error.code, "entities." + id + ".sound: " + error.what());
      }
    bytes += clip->bytes();
    if (bytes > 256u << 20)
      throw Error("limit", "entities." + id + ".sound: scene models and sounds exceed 256 MiB");
    w.sounds.emplace(e.sound->key, std::move(clip));
  }
  if (auto vars = optional(j, "vars"))
    parseVars(*vars, w);
  if (auto triggers = optional(j, "triggers"))
    parseTriggers(*triggers, w);
  if (auto timers = optional(j, "timers"))
    parseTimers(*timers, w);
  // An edit is not a new game: inputs held, presses and momentum carry over (momentum only
  // while the scheme and player stay the same).
  auto carryControls = [&] {
    if (cache && cache->controls.active()) {
      const auto &o = cache->controls;
      auto &c = w.controls;
      c.held = o.held, c.down = o.down, c.pressed = o.pressed;
      c.lookYaw = o.lookYaw, c.lookPitch = o.lookPitch;
      if (o.scheme == c.scheme && o.player == c.player)
        c.move = o.move, c.jumping = o.jumping;
      else
        c.move = {}, c.vehicleSpeed = 0;
    }
  };
  if (auto controls = optional(j, "controls")) {
    w.controls = parseControls(*controls, w);
    carryControls();
  }
  if (auto game = optional(j, "game"))
    w.game = parseGame(*game);
  if (auto hud = optional(j, "hud"))
    w.hud = parseHud(*hud, folder, cache ? &cache->hud : nullptr);
  // HUD buttons and sticks work in any scene: without controls, the scene acts as if it had
  // {"scheme": "none"} (a menu or title screen), which is not saved.
  if (!w.controls.active() &&
      std::any_of(w.hud.elements.begin(), w.hud.elements.end(),
                  [](const HudElement &e) { return e.type == "button" || e.type == "joystick"; })) {
    w.controls = parseControls(Json{{"scheme", "none"}}, w);
    w.controls.implied = true;
    carryControls();
  }
  if (auto grade = optional(j, "grade"))
    w.grade = parseGrade(*grade, folder, cache ? &cache->grade : nullptr);
  if (auto sky = optional(j, "sky")) {
    fields(*sky, {"hdri", "rotation", "exposure"}, "sky");
    Json file = need(*sky, "hdri", "sky");
    if (!file.is_string() || file.get_ref<const std::string &>().empty())
      bad("sky.hdri", "expected a .hdr, PNG or JPEG panorama path");
    w.skyRotation = number(*sky, "rotation", 0, -360, 360, "sky");
    w.skyExposure = number(*sky, "exposure", 0, -10, 10, "sky");
    w.sky = *sky;
    if (cache && cache->panorama && cache->sky.value("hdri", Json()) == file)
      w.panorama = cache->panorama;
    else
      try {
        w.panorama = loadPanorama(folder / file.get<std::string>());
      } catch (const Error &error) {
        throw Error(error.code, std::string("sky.hdri: ") + error.what());
      }
    bytes += w.panorama->bytes();
    if (bytes > 256u << 20)
      throw Error("limit", "sky.hdri: scene models and sky exceed 256 MiB");
  }
  // Camera rigs and animation tracks.
  auto &anim = w.animation;
  auto entityId = [&](const Json &v, const std::string &path) {
    if (!v.is_string() || !w.entities.contains(v.get<std::string>()))
      bad(path, "expected the id of an entity");
    return v.get<std::string>();
  };
  if (auto look = optional(j, "look_at")) {
    if (look->is_string())
      anim.lookId = entityId(*look, "look_at");
    else
      anim.lookPoint = vec(*look, -10000, 10000, "look_at");
    anim.source["look_at"] = *look;
  }
  if (auto follow = optional(j, "follow")) {
    fields(*follow, {"id", "offset", "frame"}, "follow");
    anim.followId = entityId(need(*follow, "id", "follow"), "follow.id");
    anim.followOffset = vec(*follow, "offset", {0, 3, 8}, -1000, 1000, "follow");
    if (auto frame = optional(*follow, "frame")) {
      if (!frame->is_string() || (*frame != "world" && *frame != "entity"))
        bad("follow.frame", "expected world or entity");
      anim.followEntityFrame = *frame == "entity";
    }
    anim.source["follow"] = *follow;
  }
  if (auto tracks = optional(j, "animation")) {
    fields(*tracks, {"camera", "environment", "entities"}, "animation");
    if (auto c = optional(*tracks, "camera"))
      anim.camera = track(*c, "animation.camera", {"position", "yaw", "pitch", "roll", "fov"});
    if (auto e = optional(*tracks, "environment"))
      anim.environment = track(*e, "animation.environment",
                               {"sun", "daylight", "rain", "snow", "fog", "waves", "grade"});
    if (auto list = optional(*tracks, "entities")) {
      if (!list->is_object())
        bad("animation.entities", "expected tracks by entity id");
      for (const auto &[id, keys] : list->items()) {
        auto path = "animation.entities." + id;
        if (!w.entities.contains(id))
          bad(path, "unknown entity");
        auto &e = w.entities.at(id);
        if (e.body)
          bad(path, "bodies are simulated and cannot be animated");
        if (e.velocity.x || e.velocity.y || e.velocity.z)
          bad(path, "remove the entity's velocity; the track sets its position");
        if (!e.parent.empty())
          bad(path, "attached entities follow their parent; animate the parent instead");
        anim.entities[id] = track(keys, path, {"position", "rotation", "scale", "color"});
        e.animated = true;
      }
    }
    if (!anim.lookId.empty() || anim.lookPoint)
      for (const auto &key : anim.camera)
        if (key.yaw || key.pitch)
          bad("animation.camera", "yaw and pitch come from look_at; remove them or look_at");
    if (!anim.followId.empty())
      for (const auto &key : anim.camera)
        if (key.position)
          bad("animation.camera", "the position comes from follow; remove it or follow");
    anim.source["animation"] = *tracks;
  }
  if (std::any_of(anim.environment.begin(), anim.environment.end(),
                  [](const Key &k) { return !k.grade.empty(); })) {
    if (w.grade.source.is_null()) { // Keyframes alone: start from neutral values
      w.grade = parseGrade(Json::object(), folder, nullptr);
      w.grade.source = nullptr;
    }
    w.grade.animated = true;
  }
  if (w.controls.scheme != "none" &&
      (!w.animation.followId.empty() || !w.animation.lookId.empty() || w.animation.lookPoint ||
       !w.animation.camera.empty()))
    bad("controls.scheme", "the control scheme moves the camera; remove follow, look_at and camera "
                           "keys, or use scheme none");
  w.touch();
  w.animate(w.tick / 60.0);
  if (cache) // Where the scene came from and where its games are saved stay with it
    w.origin = cache->origin, w.saves = cache->saves;
  return w;
}

Json World::snapshot(const fs::path &output) const {
  // Every field of one entity.
  auto full = [&](const Entity &e) {
    Json objects = Json::object();
    const std::string id = "entity";
    objects[id] = {{"kind", e.kind},
                   {"position", e.parent.empty() ? e.position : e.local},
                   {"velocity", e.velocity},
                   {"scale", e.scale},
                   {"color", e.color}};
    if (const auto &r = e.parent.empty() ? e.rotation : e.localRotation; !r.identity())
      objects[id]["rotation"] = r;
    if (!e.parent.empty())
      objects[id]["parent"] = e.parent;
    if (e.body) {
      Json b = {{"friction", e.body->friction}, {"restitution", e.body->restitution}};
      if (e.body->mass)
        b["mass"] = e.body->mass;
      if (e.body->density)
        b["density"] = e.body->density;
      if (!e.character)
        objects[id]["body"] = b;
      objects[id]["angular_velocity"] = e.spin;
    }
    if (e.effect)
      objects[id]["effect"] = e.effect->source;
    if (e.character)
      objects[id]["character"] = e.character->source;
    if (e.sound) {
      objects[id]["sound"] = e.sound->source;
      if (!e.sound->file.empty() && !output.empty())
        objects[id]["sound"]["file"] =
            relocateMaterial(e.sound->source["file"], folder, fs::absolute(output).parent_path());
    }
    if (!e.tags.empty())
      objects[id]["tags"] = e.tags;
    if (!e.meta.is_null())
      objects[id]["meta"] = e.meta;
    if (e.variant)
      objects[id]["variant"] = *e.variant;
    if (!e.clips.empty()) {
      auto list = Json::array();
      for (const auto &c : e.clips) {
        Json item = {{"name", c.name},        {"speed", c.speed}, {"offset", c.offset},
                     {"weight", c.weight},    {"start", c.start}, {"fade_in", c.fadeIn},
                     {"fade_out", c.fadeOut}, {"loop", c.loop}};
        if (c.end)
          item["end"] = *c.end;
        list.push_back(item);
      }
      objects[id]["clips"] = list;
    }
    if (e.kind == "model") {
      fs::path path(e.asset);
      if (!e.material.is_null())
        objects[id]["material"] =
            output.empty()
                ? e.material
                : relocateMaterial(e.material, folder, fs::absolute(output).parent_path());
      if (!output.empty() && path.is_relative() && !builtinAsset(e.asset))
        path = (folder / path)
                   .lexically_normal()
                   .lexically_proximate(fs::absolute(output).parent_path().lexically_normal());
      objects[id]["asset"] = path.generic_string();
      objects[id]["yaw"] = e.yaw;
    }
    return objects[id];
  };
  // Prefab instances keep their prefab and only what differs from it; parts are saved inside their
  // owner (changed, added or removed ones), so editing a prefab updates every instance.
  std::function<Json(const std::string &, const Entity &)> save = [&](const std::string &id,
                                                                      const Entity &e) {
    Json j = full(e);
    if (e.base)
      j = prefabDiff(full(*e.base), j);
    if (!e.owner.empty())
      j.erase("parent");
    if (!e.prefab.empty())
      j["prefab"] = e.prefab;
    Json parts = Json::object();
    for (const auto &name : e.templateParts)
      if (!entities.contains(id + "." + name))
        parts[name] = nullptr;
    for (const auto &[pid, p] : entities)
      if (p.owner == id) {
        Json pj = save(pid, p);
        if (!pj.empty() || !p.base)
          parts[p.part] = pj;
      }
    if (!parts.empty())
      j["parts"] = parts;
    return j;
  };
  auto objects = Json::object();
  for (const auto &[id, e] : entities)
    if (e.owner.empty())
      objects[id] = save(id, e);
  Json scene = {{"camera", camera},   {"yaw", yaw},   {"sun", sun},   {"daylight", daylight},
                {"fov", fov},         {"seed", seed}, {"tick", tick}, {"landscape", landscape},
                {"entities", objects}};
  for (const auto &[key, value] : animation.source.items())
    scene[key] = value;
  if (!vars.empty())
    scene["vars"] = vars;
  if (!prefabSource.is_null()) {
    scene["prefabs"] = prefabSource;
    if (!output.empty()) { // Saved elsewhere: prefab files and the files prefabs name move along
      auto to = fs::absolute(output).parent_path();
      std::function<void(Json &)> move = [&](Json &e) {
        if (!e.is_object())
          return;
        if (e.contains("asset") && e["asset"].is_string() &&
            !builtinAsset(e["asset"].get<std::string>()))
          e["asset"] = relocateMaterial(e["asset"], folder, to);
        if (e.contains("material") && (e["material"].is_string() || e["material"].is_object()))
          e["material"] = relocateMaterial(e["material"], folder, to);
        if (e.contains("sound") && e["sound"].is_object() && e["sound"].contains("file") &&
            e["sound"]["file"].is_string())
          e["sound"]["file"] = relocateMaterial(e["sound"]["file"], folder, to);
        if (e.contains("parts") && e["parts"].is_object())
          for (auto &[name, part] : e["parts"].items())
            move(part);
      };
      for (auto &[name, def] : scene["prefabs"].items())
        if (def.is_string())
          def = relocateMaterial(def, folder, to);
        else
          move(def);
    }
  }
  if (!triggers.empty())
    scene["triggers"] = triggerSnapshot(*this);
  if (!timers.empty())
    scene["timers"] = timerSnapshot(*this);
  if (controls.active() && !controls.implied)
    scene["controls"] = controlsSnapshot(controls);
  if (game.active()) {
    scene["game"] = game.source;
    if (!output.empty() && !game.icon.empty())
      scene["game"]["icon"] =
          relocateMaterial(game.source["icon"], folder, fs::absolute(output).parent_path());
  }
  if (!hud.source.is_null()) {
    scene["hud"] = hud.source;
    if (!output.empty()) {
      auto to = fs::absolute(output).parent_path();
      auto move = [&](Json &v) {
        if (v.is_string() && v != "body" && v != "display")
          v = relocateMaterial(v, folder, to);
      };
      auto &h = scene["hud"];
      if (h.contains("style") && h["style"].contains("font"))
        move(h["style"]["font"]);
      if (h.contains("elements"))
        for (auto &[name, e] : h["elements"].items()) {
          if (e.contains("file"))
            move(e["file"]);
          if (e.contains("icon"))
            move(e["icon"]);
          if (e.contains("font"))
            move(e["font"]);
        }
    }
  }
  if (!output.empty() && (scene.contains("triggers") || scene.contains("timers"))) {
    // Files named by spawned entities and patches, in triggers and waiting timers
    auto to = fs::absolute(output).parent_path();
    auto entity = [&](Json &e) {
      if (!e.is_object())
        return;
      if (e.contains("asset") && e["asset"].is_string() &&
          !builtinAsset(e["asset"].get<std::string>()))
        e["asset"] = relocateMaterial(e["asset"], folder, to);
      if (e.contains("material") && (e["material"].is_string() || e["material"].is_object()))
        e["material"] = relocateMaterial(e["material"], folder, to);
      if (e.contains("sound") && e["sound"].is_object() && e["sound"].contains("file") &&
          e["sound"]["file"].is_string())
        e["sound"]["file"] = relocateMaterial(e["sound"]["file"], folder, to);
    };
    auto relocate = [&](Json &action) {
      if (action.contains("spawn"))
        entity(action["spawn"]["entity"]);
      if (action.contains("patch") && action["patch"].is_object()) {
        auto &patch = action["patch"];
        if (patch.contains("entities") && patch["entities"].is_object())
          for (auto &[id, e] : patch["entities"].items())
            entity(e);
        if (patch.contains("sky") && patch["sky"].is_object() && patch["sky"].contains("hdri") &&
            patch["sky"]["hdri"].is_string())
          patch["sky"]["hdri"] = relocateMaterial(patch["sky"]["hdri"], folder, to);
        if (patch.contains("grade") && patch["grade"].is_object() &&
            patch["grade"].contains("lut") && patch["grade"]["lut"].is_string())
          patch["grade"]["lut"] = relocateMaterial(patch["grade"]["lut"], folder, to);
      }
    };
    if (scene.contains("triggers"))
      for (auto &[name, t] : scene["triggers"].items())
        eachAction(t["actions"], relocate);
    if (scene.contains("timers"))
      for (auto &t : scene["timers"])
        eachAction(t["do"], relocate);
  }
  if (!grade.source.is_null()) {
    scene["grade"] = grade.source;
    if (grade.source.contains("lut") && !output.empty())
      scene["grade"]["lut"] =
          relocateMaterial(grade.source["lut"], folder, fs::absolute(output).parent_path());
  }
  if (sky.is_object()) {
    scene["sky"] = sky;
    if (!output.empty())
      scene["sky"]["hdri"] =
          relocateMaterial(sky["hdri"], folder, fs::absolute(output).parent_path());
  }
  if (!(weather == Weather{}))
    scene["weather"] = {{"rain", weather.rain},
                        {"snow", weather.snow},
                        {"fog", weather.fog},
                        {"waves", weather.waves},
                        {"wind", {weather.wind.x, weather.wind.z}}};
  if (pitch)
    scene["pitch"] = pitch;
  if (roll)
    scene["roll"] = roll;
  if (!(physics == PhysicsSettings{}))
    scene["physics"] = {{"gravity", physics.gravity},
                        {"water_density", physics.waterDensity},
                        {"seabed", physics.seabed}};
  if (physics.wind)
    scene["physics"]["wind"] = physics.wind;
  return scene;
}
bool World::dynamic() const {
  return std::any_of(entities.begin(), entities.end(),
                     [](const auto &item) { return bool(item.second.body); });
}

void World::step(int frames) {
  if (frames < 0 || frames > 36000 || tick > 100000000 - frames)
    throw Error("limit", "tick limit exceeded (at most 100000000)");
  std::vector<std::pair<Entity *, Vec>> next;
  for (auto &[id, e] : entities) {
    if (e.body || e.animated || (!e.velocity.x && !e.velocity.y && !e.velocity.z))
      continue; // Bodies move only in the physics simulation; tracks set animated ones.
    const auto delta = e.velocity * (1.f / 60.f);
    auto p = e.position;
    for (int n = 0; n < frames; ++n)
      p = p + delta;
    if (std::max({std::abs(p.x), std::abs(p.y), std::abs(p.z)}) > 10000)
      throw Error("out_of_bounds", "entity '" + id + "' would leave the world (|x|, |y|, |z| <= " +
                                       "10000); the step was not applied");
    next.emplace_back(&e, p);
  }
  for (auto &[entity, position] : next)
    entity->position = position;
  tick += frames;
  animate(tick / 60.0);
}

Json load(const std::string &path) {
  std::ifstream in(path, std::ios::binary);
  if (!in)
    throw Error("io_error", "cannot read " + path);
  try {
    return Json::parse(in);
  } catch (const Json::parse_error &e) {
    throw Error("parse_error", path + ": " + plain(e.what()));
  }
}
void replaceFile(const fs::path &path, const std::function<bool(const fs::path &)> &write) {
  confine(path);
  auto temporary = path;
  temporary += ".rylvo-tmp";
  std::error_code ignored;
  if (!write(temporary)) {
    fs::remove(temporary, ignored);
    throw Error("io_error", "cannot write " + path.string());
  }
  std::error_code error;
  fs::rename(temporary, path, error);
  if (error) {
    fs::remove(temporary, ignored);
    throw Error("io_error", "cannot replace " + path.string() + ": " + error.message());
  }
}
void save(const std::string &path, const Json &j) {
  replaceFile(path, [&](const fs::path &file) {
    std::ofstream out(file, std::ios::binary);
    out << j.dump(2) << '\n';
    out.close();
    return bool(out);
  });
}

Json World::entityJson(const std::string &id) const {
  auto state = snapshot();
  if (state["entities"].contains(id))
    return state["entities"][id];
  auto it = entities.find(id);
  if (it == entities.end())
    throw Error("not_found", "unknown entity: " + id);
  // A part: its owner's saved form, then down the parts to this one, with the prefab applied.
  std::vector<std::string> chain{id};
  while (!entities.at(chain.back()).owner.empty())
    chain.push_back(entities.at(chain.back()).owner);
  Json scene = {{"entities", {{chain.back(), state["entities"][chain.back()]}}}};
  for (const auto &x :
       expandPrefabs(scene["entities"], prefabs.is_null() ? Json::object() : prefabs))
    if (x.id == id) {
      Json out = x.json;
      out["part_of"] = it->second.owner;
      return out;
    }
  throw Error("not_found", "unknown entity: " + id);
}

void World::removeFrom(Json &scene, const std::string &id) const {
  auto it = entities.find(id);
  if (it == entities.end() || it->second.owner.empty()) {
    scene["entities"].erase(id);
    return;
  }
  // A part: null in the parts of its owner (found through the owners up to the top).
  std::vector<std::string> chain{id};
  while (!entities.at(chain.back()).owner.empty())
    chain.push_back(entities.at(chain.back()).owner);
  Json *node = &scene["entities"][chain.back()];
  for (size_t i = chain.size() - 1; i-- > 0;) {
    auto &parts = (*node)["parts"];
    if (!parts.is_object())
      parts = Json::object();
    node = &parts[entities.at(chain[i]).part];
    if (i == 0)
      *node = nullptr;
    else if (!node->is_object())
      *node = Json::object();
  }
}
} // namespace rylvo
