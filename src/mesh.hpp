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
} // namespace rylvo
