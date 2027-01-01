#pragma once
#include <cstdint>
#include <vector>

namespace rylvo {
struct Pixels {
  int width, height;
  std::vector<uint8_t> bytes;
  Pixels(int w, int h) : width(w), height(h), bytes(w * h * 4) {}
  uint8_t *at(int x, int y) { return bytes.data() + (y * width + x) * 4; }
};
Pixels pineAtlas();
Pixels noiseMap();
Pixels panorama(int limit);
Pixels stone();
Pixels meadow();
} // namespace rylvo
