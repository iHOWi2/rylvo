#pragma once
#include <cmath>
#include <map>
#include <nlohmann/json.hpp>
#include <string>

namespace rylvo {
using Json = nlohmann::json;
struct Vec {
  float x{}, y{}, z{};
  Vec operator+(Vec b) const { return {x + b.x, y + b.y, z + b.z}; }
  Vec operator-(Vec b) const { return {x - b.x, y - b.y, z - b.z}; }
  Vec operator*(float s) const { return {x * s, y * s, z * s}; }
};
inline void to_json(Json &j, Vec v) { j = {v.x, v.y, v.z}; }
struct Entity {
  std::string kind;
  Vec position, velocity, color;
  float scale;
};
struct World {
  Vec camera;
  float yaw, sun, daylight, fov;
  int seed, tick;
  bool landscape;
  std::map<std::string, Entity> entities;
  static World parse(const Json &j);
  Json snapshot() const;
  void step(int frames);
};
int integer(const Json &value, int lo, int hi);
Json load(const std::string &path);
void save(const std::string &path, const Json &j);
} // namespace rylvo
