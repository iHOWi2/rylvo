// libFuzzer target: SVG parsing and rasterizing from an untrusted file.
#include "material.hpp"
#include <cstdint>
#include <fstream>
#include <string>
#include <unistd.h>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  namespace fs = std::filesystem;
  static const auto folder = [] {
    auto path = fs::temp_directory_path() / ("rylvo-fuzz-svg-" + std::to_string(getpid()));
    fs::create_directories(path);
    return path;
  }();
  auto file = folder / "input.svg";
  std::ofstream(file, std::ios::binary)
      .write(reinterpret_cast<const char *>(data), std::streamsize(size));
  try {
    auto image = rylvo::loadPicture(file, 256);
    if (image.width < 1 || image.height < 1 || image.width > 256 || image.height > 256 ||
        image.bytes.size() != size_t(image.width) * size_t(image.height) * 4)
      __builtin_trap();
  } catch (const std::exception &) {
  }
  return 0;
}
