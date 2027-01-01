// libFuzzer target: scene JSON validation, snapshot round trips, stepping and
// CPU mesh generation. Every rejected input must fail with rylvo::Error.
#include "mesh.hpp"
#include "world.hpp"
#include <cstdint>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  auto json = rylvo::Json::parse(data, data + size, nullptr, false);
  if (json.is_discarded())
    return 0;
  try {
    auto world = rylvo::World::parse(json, "/nonexistent/rylvo-fuzz");
    auto snapshot = world.snapshot();
    if (rylvo::World::parse(snapshot, world.folder).snapshot() != snapshot)
      __builtin_trap(); // A saved scene must load back unchanged.
    try {
      world.step(7);
    } catch (const rylvo::Error &) {
    }
    if (world.entities.size() <= 24) {
      world.landscape = false; // The fixed landscape is covered by the seed corpus.
      int landscape = 0;
      auto mesh = rylvo::geometry(world, false, landscape);
      if (landscape < 0 || size_t(landscape) > mesh.size())
        __builtin_trap();
    }
  } catch (const rylvo::Error &) {
  }
  return 0;
}
