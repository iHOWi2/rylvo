// libFuzzer target: glTF 2.0 / GLB import from an untrusted file.
#include "model.hpp"
#include <cstdint>
#include <cmath>
#include <fstream>
#include <string>
#include <unistd.h>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  namespace fs = std::filesystem;
  static const auto folder = [] {
    auto path = fs::temp_directory_path() / ("rylvo-fuzz-" + std::to_string(getpid()));
    fs::create_directories(path);
    return path;
  }();
  auto file = folder / "input.gltf";
  std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char *>(data), size);
  try {
    rylvo::Model model(file);
    auto info = model.info();
    for (const auto &part : model.parts)
      if (part.first < 0 || part.count < 0 ||
          size_t(part.first) + size_t(part.count) > model.indices.size())
        __builtin_trap();
    for (auto index : model.indices)
      if (index >= model.vertices.size())
        __builtin_trap();
    if (model.skinned()) { // Every clip must evaluate to finite joint matrices.
      std::vector<rylvo::Mat4> palette;
      model.palette({}, palette); // The rest pose, also for models without clips
      for (int c = 0; c < int(model.clips.size()) && c < 4; ++c)
        for (float t : {0.f, model.clips[c].duration * .37f, model.clips[c].duration})
          model.palette({{c, t, 1}, {0, t * .5f, .5f}}, palette);
      for (const auto &m : palette)
        for (float v : m.m)
          if (!std::isfinite(v))
            __builtin_trap();
      // Culling relies on posedBounds holding every posed vertex.
      rylvo::Vec low, high;
      model.posedBounds(palette, low, high);
      std::vector<rylvo::Vec> posed;
      model.pose(palette, posed);
      for (const auto &p : posed) {
        // Rounding grows with the magnitudes involved: the vertex and the box itself.
        float size = std::max({std::abs(low.x), std::abs(low.y), std::abs(low.z), std::abs(high.x),
                               std::abs(high.y), std::abs(high.z)});
        float slack = 1e-3f * (1 + std::abs(p.x) + std::abs(p.y) + std::abs(p.z)) + 1e-5f * size;
        if (p.x < low.x - slack || p.y < low.y - slack || p.z < low.z - slack ||
            p.x > high.x + slack || p.y > high.y + slack || p.z > high.z + slack)
          __builtin_trap();
      }
    }
  } catch (const std::exception &) {
  }
  return 0;
}
