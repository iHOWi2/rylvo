#pragma once
#include "world.hpp"
#include <vector>

namespace rylvo {
// One camera-facing particle. stretch > 1 elongates it along world up (rain);
// glow 1 adds light instead of covering (fire, sparks).
struct Particle {
  Vec position;
  float size, stretch;
  float r, g, b, a, glow;
};
// Particles of an effect entity at a time in seconds: a pure function of the scene,
// the entity and the time, so any frame can be computed directly.
void emit(const World &world, const std::string &id, const Entity &entity, double seconds,
          std::vector<Particle> &out);
// Rain and snow around the camera.
void precipitation(const World &world, double seconds, std::vector<Particle> &out);
// Everything the scene shows at a time.
void particles(const World &world, double seconds, std::vector<Particle> &out);
} // namespace rylvo
