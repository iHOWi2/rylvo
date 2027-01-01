#include "world.hpp"
#include "model.hpp"
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <optional>

namespace rylvo {
namespace fs = std::filesystem;
Json catalog() {
  return {{"pine", "billboard tree"},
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
            "angular_velocity", "body"},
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
    fields(
        j,
        {"kind", "position", "velocity", "scale", "color", "rotation", "angular_velocity", "body"},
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
           body(j, path)};
  if (!e.body && j.contains("angular_velocity"))
    bad(join(path, "angular_velocity"), "only bodies spin; add a body");
  return e;
}
} // namespace

int integer(const Json &v, int lo, int hi, const std::string &path) {
  if (!v.is_number_integer() || v.get<double>() < lo || v.get<double>() > hi)
    bad(path, "expected integer in [" + std::to_string(lo) + ", " + std::to_string(hi) + "]");
  return v.get<int>();
}

World World::parse(const Json &j, const fs::path &folder, const World *cache) {
  fields(j,
         {"camera", "yaw", "sun", "daylight", "fov", "seed", "tick", "landscape", "physics",
          "entities"},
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
          {}};
  if (auto physics = optional(j, "physics")) {
    fields(*physics, {"gravity", "water_density", "seabed"}, "physics");
    auto &p = w.physics;
    p.gravity = number(*physics, "gravity", p.gravity, 0, 100, "physics");
    p.waterDensity = number(*physics, "water_density", p.waterDensity, 0, 20000, "physics");
    p.seabed = number(*physics, "seabed", p.seabed, -1000, -.5f, "physics");
  }
  if (w.camera.y < 0.1f)
    bad("camera[1]", "must be at least 0.1 (the camera must stay above the water)");
  const std::string root;
  const auto &items = need(j, "entities", root);
  if (!items.is_object())
    bad("entities", "expected object of named entities");
  if (items.size() > 512)
    throw Error("limit", "entities: at most 512 entities");
  int islands = 0;
  size_t bytes = 0;
  for (const auto &[name, object] : items.items()) {
    auto path = "entities." + name;
    if (name.empty() || name.size() > 64)
      bad(path, "entity id must be 1-64 bytes");
    w.entities.emplace(name, entity(object, path));
    const auto &e = w.entities.at(name);
    const auto &kind = e.kind;
    if (kind == "model" && !w.models.contains(e.asset)) {
      std::shared_ptr<const Model> model;
      if (cache && cache->models.contains(e.asset))
        model = cache->models.at(e.asset);
      else
        try {
          model = std::make_shared<Model>(confine(folder / e.asset));
        } catch (const Error &error) {
          throw Error(error.code, path + ".asset: " + error.what());
        } catch (const std::exception &error) {
          throw Error("asset_error", path + ".asset: " + error.what());
        }
      bytes += model->bytes();
      if (bytes > 256u << 20)
        throw Error("limit", path + ".asset: scene models exceed 256 MiB");
      w.models.emplace(e.asset, std::move(model));
    }
    if ((kind == "island" || kind == "woodland") && ++islands > 48)
      throw Error("limit", path + ": at most 48 islands and woodlands");
  }
  return w;
}

Json World::snapshot(const fs::path &output) const {
  auto objects = Json::object();
  for (const auto &[id, e] : entities) {
    objects[id] = {{"kind", e.kind},
                   {"position", e.position},
                   {"velocity", e.velocity},
                   {"scale", e.scale},
                   {"color", e.color}};
    if (!e.rotation.identity())
      objects[id]["rotation"] = e.rotation;
    if (e.body) {
      Json b = {{"friction", e.body->friction}, {"restitution", e.body->restitution}};
      if (e.body->mass)
        b["mass"] = e.body->mass;
      if (e.body->density)
        b["density"] = e.body->density;
      objects[id]["body"] = b;
      objects[id]["angular_velocity"] = e.spin;
    }
    if (e.kind == "model") {
      fs::path path(e.asset);
      if (!output.empty() && path.is_relative())
        path = (folder / path)
                   .lexically_normal()
                   .lexically_proximate(fs::absolute(output).parent_path().lexically_normal());
      objects[id]["asset"] = path.generic_string();
      objects[id]["yaw"] = e.yaw;
    }
  }
  Json scene = {{"camera", camera},   {"yaw", yaw},   {"sun", sun},   {"daylight", daylight},
                {"fov", fov},         {"seed", seed}, {"tick", tick}, {"landscape", landscape},
                {"entities", objects}};
  if (!(physics == PhysicsSettings{}))
    scene["physics"] = {{"gravity", physics.gravity},
                        {"water_density", physics.waterDensity},
                        {"seabed", physics.seabed}};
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
    if (e.body || (!e.velocity.x && !e.velocity.y && !e.velocity.z))
      continue; // Bodies move only in the physics simulation.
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
} // namespace rylvo
