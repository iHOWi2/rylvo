#pragma once
#include "world.hpp"
#include <memory>

namespace rylvo {
// Rigid-body simulation with Jolt Physics. Entities with a body are dynamic; moving
// entities without one are kinematic and push bodies; everything else is static
// scenery. Bodies float by their submerged volume and rest on a flat seabed.
// The simulation is single-threaded and cross-platform deterministic.
class Physics {
public:
  Physics();
  ~Physics();
  // Advances the world by frames ticks and returns new contacts. On failure the
  // world is unchanged.
  Json step(World &world, int frames);
  // Call whenever the world changed outside step(), so bodies are rebuilt.
  void invalidate();

private:
  struct Impl;
  std::unique_ptr<Impl> impl;
};
Json advanceWorld(Physics &engine, World &world, int frames);
} // namespace rylvo
