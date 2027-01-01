#pragma once
#include "texture.hpp"
#include "world.hpp"

namespace rylvo {
struct Model {
  struct Vertex {
    Vec position, normal;
    float u, v;
  };
  struct Part {
    int first, count;
    Vec color{1, 1, 1};
    float opacity = 1, cutoff = -1, roughness = 1, metallic = 1, strength = 1;
    int albedo = -1, normal = -1, metalRough = -1;
  };
  std::vector<Vertex> vertices;
  std::vector<uint32_t> indices;
  std::vector<Part> parts;
  std::vector<Pixels> images;
  Json nodes = Json::array();
  Vec low, high;
  explicit Model(const std::filesystem::path &path);
  size_t bytes() const;
  Json info() const;
};
} // namespace rylvo
