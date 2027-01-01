// libFuzzer target: glTF 2.0 / GLB import from an untrusted file.
#include "model.hpp"
#include <cstdint>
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
  } catch (const std::exception &) {
  }
  return 0;
}
