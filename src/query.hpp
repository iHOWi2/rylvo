#pragma once
#include "world.hpp"
#include <optional>
#include <set>
#include <vector>

namespace rylvo {
// The renderer's camera: level (no pitch), turned by world.yaw about +Y, with the
// horizon raised by 0.16 in normalized device coordinates. Image pixels start at
// the top-left corner; (u, v) are continuous pixel coordinates.
struct View {
  Vec eye, right, up, forward;
  float focal, aspect;
  int width, height;
  View(const World &world, int width, int height);
  Vec ray(float u, float v) const; // Unit direction through image point (u, v)
  // Image point and view depth of p, or nothing when p is behind the camera.
  std::optional<Vec> project(Vec p) const;
};

struct Hit {
  std::string id;      // Entity id, empty for terrain and water
  std::string surface; // "entity", "terrain" or "water"
  Vec point, normal;
  float distance;
};
Json toJson(const std::optional<Hit> &hit);

// CPU copy of the rendered geometry with one bounding volume hierarchy per
// entity. Foliage cards face the camera exactly as drawn and count as solid.
class Spatial {
public:
  // Forgets everything, for changes sync cannot see (such as a reloaded procedural asset).
  void clear() {
    bodies.clear();
    terrain = {};
    seed = -1;
  }
  // Rebuilds only entities whose placement changed since the last call.
  void sync(const World &world);
  std::optional<Hit> raycast(Vec origin, Vec direction, float range, bool water = true,
                             const std::set<std::string> &ignore = {}) const;
  // Casts columns x rows rays through the image and reports what covers it.
  Json look(const World &world, int width, int height, int columns, int rows) const;
  // World-space bounds of an entity's geometry, if it has any.
  std::optional<std::pair<Vec, Vec>> bounds(const std::string &id) const;

private:
  struct Tri {
    Vec a, b, c;
  };
  struct Node {
    Vec low, high;
    int start, count, right; // Leaves have count > 0; inner nodes store the right child
  };
  struct Body {
    Entity entity;
    float yaw = 0;
    double time = -1;                   // Pose time of animated models
    std::shared_ptr<const Model> model; // The model object measured (reload replaces it)
    bool cards = false;
    std::vector<Tri> tris;
    std::vector<Node> nodes;
  };
  std::map<std::string, Body> bodies;
  Body terrain;
  int seed = -1;
  bool landscape = false;
  static void build(Body &body);
  static bool intersect(const Body &body, Vec origin, Vec direction, float &best, Vec &normal);
};
} // namespace rylvo
