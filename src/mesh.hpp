#pragma once
#include "world.hpp"
#include <vector>

namespace rylvo {
struct Vertex {
  Vec p, color;
};
using Mesh = std::vector<Vertex>;
Mesh geometry(const World &world, bool mobile);
} // namespace rylvo
