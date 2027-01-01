#include "query.hpp"
#include "mesh.hpp"
#include "model.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace rylvo {
namespace {
constexpr float radians = .017453293f;
float dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec cross(Vec a, Vec b) {
  return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
Vec unit(Vec a) {
  float length = std::sqrt(dot(a, a));
  return length > 0 ? a * (1 / length) : Vec{0, 1, 0};
}
Vec lower(Vec a, Vec b) { return {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)}; }
Vec upper(Vec a, Vec b) { return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)}; }
float axis(Vec v, int i) { return i == 0 ? v.x : i == 1 ? v.y : v.z; }
// Slab test; returns the entry distance or infinity.
float enter(Vec low, Vec high, Vec origin, Vec inverse, float best) {
  float t0 = 0, t1 = best;
  for (int i = 0; i < 3; i++) {
    float a = (axis(low, i) - axis(origin, i)) * axis(inverse, i);
    float b = (axis(high, i) - axis(origin, i)) * axis(inverse, i);
    if (a > b)
      std::swap(a, b);
    t0 = std::max(t0, a);
    t1 = std::min(t1, b);
    if (t0 > t1)
      return std::numeric_limits<float>::infinity();
  }
  return t0;
}
bool placementChanged(const Entity &a, const Entity &b) {
  return a.kind != b.kind || a.position.x != b.position.x || a.position.y != b.position.y ||
         a.position.z != b.position.z || a.scale != b.scale || a.asset != b.asset ||
         a.yaw != b.yaw || a.rotation.x != b.rotation.x || a.rotation.y != b.rotation.y ||
         a.rotation.z != b.rotation.z || a.rotation.w != b.rotation.w || a.clips != b.clips ||
         a.variant != b.variant;
}
} // namespace

View::View(const World &world, int width, int height)
    : eye(world.camera), right(world.basis().right), up(world.basis().up),
      forward(world.basis().forward), focal(1.f / std::tan(world.fov * .008726646f)),
      aspect(float(width) / float(height)), width(width), height(height) {}
Vec View::ray(float u, float v) const {
  float x = (2 * u / float(width) - 1) * aspect / focal;
  float y = (1 - 2 * v / float(height) - .16f) / focal;
  return unit(forward + right * x + up * y);
}
std::optional<Vec> View::project(Vec p) const {
  auto offset = p - eye;
  float d = dot(offset, forward);
  if (d < .06f)
    return std::nullopt;
  float x = dot(offset, right) * focal / (aspect * d), y = dot(offset, up) * focal / d + .16f;
  return Vec{(x + 1) * .5f * float(width), (1 - y) * .5f * float(height), d};
}

Json toJson(const std::optional<Hit> &hit) {
  if (!hit)
    return nullptr;
  return {{"id", hit->id.empty() ? Json() : Json(hit->id)},
          {"surface", hit->surface},
          {"point", hit->point},
          {"normal", hit->normal},
          {"distance", hit->distance}};
}

void Spatial::sync(const World &world) {
  Vec right{std::cos(world.yaw * radians), 0, std::sin(world.yaw * radians)};
  // Foliage cards are widened along the camera's right axis, exactly as drawn.
  auto add = [&](Body &body, Mesh mesh) {
    for (auto &v : mesh)
      if (v.u >= 0) {
        v.p.x += right.x * v.v;
        v.p.z += right.z * v.v;
        body.cards = true;
      }
    for (size_t i = 0; i + 2 < mesh.size(); i += 3)
      body.tris.push_back({mesh[i].p, mesh[i + 1].p, mesh[i + 2].p});
    build(body);
  };
  bool reseed = world.seed != seed;
  if (reseed || world.landscape != landscape || (terrain.cards && terrain.yaw != world.yaw)) {
    terrain = {};
    terrain.yaw = world.yaw;
    if (world.landscape)
      add(terrain, landscapeMesh(world));
  }
  seed = world.seed;
  landscape = world.landscape;
  std::erase_if(bodies, [&](const auto &item) { return !world.entities.contains(item.first); });
  for (const auto &[id, e] : world.entities) {
    auto found = bodies.find(id);
    double now = world.tick / 60.0;
    auto model = e.kind == "model" ? world.models.at(e.asset) : nullptr;
    if (found != bodies.end() && !reseed && !placementChanged(found->second.entity, e) &&
        found->second.model == model && (!found->second.cards || found->second.yaw == world.yaw) &&
        (e.clips.empty() || found->second.time == now))
      continue;
    Body body;
    body.entity = e;
    body.yaw = world.yaw;
    body.model = model;
    if (model) {
      const auto &model = *body.model;
      auto q = e.orientation();
      std::vector<Vec> posed; // Animated models are measured in their current pose.
      if (model.skinned() && !e.clips.empty()) {
        std::vector<Mat4> palette;
        model.palette(model.layers(e.clips, now), palette);
        model.pose(palette, posed);
        body.time = now;
      }
      auto place = [&](uint32_t index) {
        return e.position +
               q.rotate((posed.empty() ? model.vertices[index].position : posed[index]) * e.scale);
      };
      for (const auto &part : model.parts)
        for (int i = part.first; i + 2 < part.first + part.count; i += 3)
          body.tris.push_back(
              {place(model.indices[i]), place(model.indices[i + 1]), place(model.indices[i + 2])});
      build(body);
    } else
      add(body, entityMesh(world, id, e));
    bodies.insert_or_assign(id, std::move(body));
  }
}

void Spatial::build(Body &body) {
  body.nodes.clear();
  if (body.tris.empty())
    return;
  auto center = [](const Tri &t) { return (t.a + t.b + t.c) * (1.f / 3); };
  auto split = [&](auto &self, int start, int count) -> void {
    Vec low = body.tris[start].a, high = low, cl = center(body.tris[start]), ch = cl;
    for (int i = start; i < start + count; i++) {
      const auto &t = body.tris[i];
      low = lower(lower(low, t.a), lower(t.b, t.c));
      high = upper(upper(high, t.a), upper(t.b, t.c));
      cl = lower(cl, center(t));
      ch = upper(ch, center(t));
    }
    int index = int(body.nodes.size());
    body.nodes.push_back({low, high, start, count, 0});
    auto extent = ch - cl;
    if (count <= 4 || std::max({extent.x, extent.y, extent.z}) <= 0)
      return;
    int a = extent.x >= extent.y && extent.x >= extent.z ? 0 : extent.y >= extent.z ? 1 : 2;
    auto begin = body.tris.begin() + start, middle = begin + count / 2;
    std::nth_element(begin, middle, begin + count, [&](const Tri &l, const Tri &r) {
      return axis(center(l), a) < axis(center(r), a);
    });
    body.nodes[index].count = 0;
    self(self, start, count / 2);
    body.nodes[index].right = int(body.nodes.size());
    self(self, start + count / 2, count - count / 2);
  };
  split(split, 0, int(body.tris.size()));
}

bool Spatial::intersect(const Body &body, Vec origin, Vec direction, float &best, Vec &normal) {
  if (body.nodes.empty())
    return false;
  Vec inverse{1 / (direction.x ? direction.x : 1e-30f), 1 / (direction.y ? direction.y : 1e-30f),
              1 / (direction.z ? direction.z : 1e-30f)};
  bool found = false;
  int stack[64], depth = 0;
  stack[depth++] = 0;
  while (depth) {
    const auto &node = body.nodes[stack[--depth]];
    if (enter(node.low, node.high, origin, inverse, best) >= best)
      continue;
    if (node.count == 0) {
      int left = int(&node - body.nodes.data()) + 1;
      if (depth + 2 > 64)
        continue; // Degenerate trees deeper than 64 levels are cut off.
      stack[depth++] = node.right;
      stack[depth++] = left;
      continue;
    }
    for (int i = node.start; i < node.start + node.count; i++) {
      const auto &t = body.tris[i];
      // Moller-Trumbore, two-sided.
      Vec e1 = t.b - t.a, e2 = t.c - t.a, p = cross(direction, e2);
      float det = dot(e1, p);
      if (std::abs(det) < 1e-12f)
        continue;
      float inv = 1 / det;
      Vec s = origin - t.a;
      float u = dot(s, p) * inv;
      if (u < 0 || u > 1)
        continue;
      Vec q = cross(s, e1);
      float v = dot(direction, q) * inv;
      if (v < 0 || u + v > 1)
        continue;
      float distance = dot(e2, q) * inv;
      if (distance > 1e-4f && distance < best) {
        best = distance;
        normal = unit(cross(e1, e2));
        found = true;
      }
    }
  }
  return found;
}

std::optional<Hit> Spatial::raycast(Vec origin, Vec direction, float range, bool water,
                                    const std::set<std::string> &ignore) const {
  direction = unit(direction);
  float best = range;
  std::optional<Hit> hit;
  Vec normal;
  Vec inverse{1 / (direction.x ? direction.x : 1e-30f), 1 / (direction.y ? direction.y : 1e-30f),
              1 / (direction.z ? direction.z : 1e-30f)};
  if (intersect(terrain, origin, direction, best, normal))
    hit = Hit{"", "terrain", {}, normal, best};
  for (const auto &[id, body] : bodies) {
    if (body.nodes.empty() || ignore.contains(id) ||
        enter(body.nodes[0].low, body.nodes[0].high, origin, inverse, best) >= best)
      continue;
    if (intersect(body, origin, direction, best, normal))
      hit = Hit{id, "entity", {}, normal, best};
  }
  if (water && direction.y != 0) {
    float t = -origin.y / direction.y;
    if (t > 1e-4f && t < best) {
      best = t;
      hit = Hit{"", "water", {}, {0, origin.y > 0 ? 1.f : -1.f, 0}, t};
    }
  }
  if (hit) {
    hit->point = origin + direction * hit->distance;
    if (dot(hit->normal, direction) > 0)
      hit->normal = hit->normal * -1;
  }
  return hit;
}

Json Spatial::look(const World &world, int width, int height, int columns, int rows) const {
  View view(world, width, height);
  struct Seen {
    int cells = 0, left, top, right, bottom;
    float distance;
  };
  std::map<std::string, Seen> seen;
  int water = 0, ground = 0, sky = 0;
  float cw = float(width) / float(columns), ch = float(height) / float(rows);
  for (int row = 0; row < rows; row++)
    for (int column = 0; column < columns; column++) {
      auto hit = raycast(view.eye, view.ray((column + .5f) * cw, (row + .5f) * ch), 20000);
      if (!hit) {
        sky++;
        continue;
      }
      if (hit->surface == "water") {
        water++;
        continue;
      }
      if (hit->surface == "terrain") {
        ground++;
        continue;
      }
      auto [it, fresh] =
          seen.try_emplace(hit->id, Seen{0, column, row, column, row, hit->distance});
      auto &s = it->second;
      s.cells++;
      s.left = std::min(s.left, column);
      s.right = std::max(s.right, column);
      s.top = std::min(s.top, row);
      s.bottom = std::max(s.bottom, row);
      s.distance = std::min(s.distance, hit->distance);
    }
  float total = float(columns * rows);
  auto objects = Json::array();
  for (const auto &[id, s] : seen)
    objects.push_back({{"id", id},
                       {"kind", world.entities.at(id).kind},
                       {"coverage", s.cells / total},
                       {"bbox",
                        {std::round(s.left * cw), std::round(s.top * ch),
                         std::round((s.right + 1) * cw), std::round((s.bottom + 1) * ch)}},
                       {"distance", s.distance}});
  std::sort(objects.begin(), objects.end(), [](const Json &a, const Json &b) {
    return a["coverage"].get<float>() > b["coverage"].get<float>();
  });
  return {{"width", width},
          {"height", height},
          {"grid", {columns, rows}},
          {"objects", objects},
          {"background",
           {{"sky", sky / total}, {"water", water / total}, {"terrain", ground / total}}}};
}

std::optional<std::pair<Vec, Vec>> Spatial::bounds(const std::string &id) const {
  auto found = bodies.find(id);
  if (found == bodies.end() || found->second.nodes.empty())
    return std::nullopt;
  return std::pair{found->second.nodes[0].low, found->second.nodes[0].high};
}
} // namespace rylvo
