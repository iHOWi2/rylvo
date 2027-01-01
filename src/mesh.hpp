#pragma once
#include "world.hpp"
#include <vector>

namespace rylvo {
struct Vertex {
  Vec p, color;
  // u >= 0: foliage card, -1: paint, -2: stone, -3: terrain normal, -4: sail, -5: grass
  float u = -1, v = 0;
};
using Mesh = std::vector<Vertex>;
Mesh geometry(const World &world, bool mobile, int &landscapeVertices);
// The triangles geometry() emits for one entity, and for the distant landscape.
Mesh entityMesh(const World &world, const std::string &id, const Entity &entity);
Mesh landscapeMesh(const World &world);
// Seed of an entity's procedural shape: world seed plus variant, or derived from the id.
unsigned proceduralSeed(const World &world, const std::string &id, const Entity &entity);
} // namespace rylvo
