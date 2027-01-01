#include "world.hpp"
#include "model.hpp"
#include <algorithm>
#include <fstream>
#include <stdexcept>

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
float number(const Json &v, float lo, float hi) {
  if (!v.is_number() || !(v.get<double>() >= lo && v.get<double>() <= hi))
    throw std::invalid_argument("expected number in [" + std::to_string(lo) + ", " +
                                std::to_string(hi) + "]");
  return v.get<float>();
}

Vec vec(const Json &v, float lo, float hi) {
  if (!v.is_array() || v.size() != 3)
    throw std::invalid_argument("expected [x,y,z]");
  return {number(v[0], lo, hi), number(v[1], lo, hi), number(v[2], lo, hi)};
}

void fields(const Json &obj, std::initializer_list<std::string_view> allowed) {
  if (!obj.is_object())
    throw std::invalid_argument("expected object");
  for (const auto &[key, value] : obj.items())
    if (std::find(allowed.begin(), allowed.end(), key) == allowed.end())
      throw std::invalid_argument("unknown field: " + key);
}

Entity entity(const Json &j) {
  auto kind = j.at("kind").get<std::string>();
  std::string asset;
  if (kind == "model") {
    fields(j, {"kind", "position", "velocity", "scale", "color", "asset", "yaw"});
    asset = j.at("asset").get<std::string>();
    if (asset.empty() || asset.find('\0') != std::string::npos)
      throw std::invalid_argument("invalid asset path");
  } else {
    fields(j, {"kind", "position", "velocity", "scale", "color"});
    static const auto builtins = catalog();
    if (!builtins.contains(kind))
      throw std::invalid_argument("unknown kind: " + kind);
  }
  return {kind,
          vec(j.at("position"), -10000, 10000),
          vec(j.value("velocity", Json{0, 0, 0}), -100, 100),
          vec(j.value("color", Json{1, 1, 1}), 0, 1),
          number(j.value("scale", Json(1)), 0.01f, 100),
          asset,
          number(j.value("yaw", Json(0)), -360, 360)};
}
} // namespace

int integer(const Json &v, int lo, int hi) {
  if (!v.is_number_integer() || v.get<double>() < lo || v.get<double>() > hi)
    throw std::invalid_argument("expected integer in [" + std::to_string(lo) + ", " +
                                std::to_string(hi) + "]");
  return v.get<int>();
}

World World::parse(const Json &j, const fs::path &folder, const World *cache) {
  fields(j, {"camera", "yaw", "sun", "daylight", "fov", "seed", "tick", "landscape", "entities"});
  World w{vec(j.at("camera"), -10000, 10000),
          number(j.value("yaw", Json(0)), -360, 360),
          number(j.value("sun", Json(0.18)), -1, 1),
          number(j.value("daylight", Json(0)), 0, 1),
          number(j.value("fov", Json(54.3)), 20, 85),
          integer(j.value("seed", Json(1)), 0, 1000000),
          integer(j.value("tick", Json(0)), 0, 100000000),
          j.value("landscape", true),
          {},
          folder,
          {}};
  if (w.camera.y < 0.1f)
    throw std::invalid_argument("camera must be above water");
  const auto &items = j.at("entities");
  if (!items.is_object() || items.size() > 512)
    throw std::invalid_argument("expected up to 512 named entities");
  int islands = 0;
  size_t bytes = 0;
  for (const auto &[name, object] : items.items()) {
    if (name.empty() || name.size() > 64)
      throw std::invalid_argument("invalid entity id");
    w.entities.emplace(name, entity(object));
    const auto &e = w.entities.at(name);
    const auto &kind = e.kind;
    if (kind == "model" && !w.models.contains(e.asset)) {
      auto model = cache && cache->models.contains(e.asset)
                       ? cache->models.at(e.asset)
                       : std::make_shared<Model>(folder / e.asset);
      bytes += model->bytes();
      if (bytes > 256u << 20)
        throw std::invalid_argument("scene models exceed 256 MiB");
      w.models.emplace(e.asset, std::move(model));
    }
    if ((kind == "island" || kind == "woodland") && ++islands > 48)
      throw std::invalid_argument("maximum 48 islands and woodlands");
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
  return {{"camera", camera},   {"yaw", yaw},   {"sun", sun},   {"daylight", daylight},
          {"fov", fov},         {"seed", seed}, {"tick", tick}, {"landscape", landscape},
          {"entities", objects}};
}

void World::step(int frames) {
  if (frames < 0 || frames > 36000 || tick > 100000000 - frames)
    throw std::invalid_argument("tick limit exceeded");
  std::vector<std::pair<Entity *, Vec>> next;
  for (auto &[id, e] : entities) {
    if (!e.velocity.x && !e.velocity.y && !e.velocity.z)
      continue;
    const auto delta = e.velocity * (1.f / 60.f);
    auto p = e.position;
    for (int n = 0; n < frames; ++n)
      p = p + delta;
    if (std::max({std::abs(p.x), std::abs(p.y), std::abs(p.z)}) > 10000)
      throw std::invalid_argument("outside world: " + id);
    next.emplace_back(&e, p);
  }
  for (auto &[entity, position] : next)
    entity->position = position;
  tick += frames;
}

Json load(const std::string &path) {
  std::ifstream in(path);
  if (!in)
    throw std::runtime_error("cannot read " + path);
  return Json::parse(in);
}
void save(const std::string &path, const Json &j) {
  std::ofstream out(path);
  out << j.dump(2) << '\n';
  out.close();
  if (!out)
    throw std::runtime_error("cannot write " + path);
}
} // namespace rylvo
