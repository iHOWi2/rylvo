#include "texture.hpp"
#include <algorithm>
#include <cmath>
#include <random>
#include <stdexcept>
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_ONLY_HDR
#define STBI_NO_STDIO
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

namespace rylvo {
namespace {
struct Pine {
  Pixels &image;
  int tile;
  std::mt19937 rng;
  float random() { return float(rng() >> 8) / 16777216.f; }
  void dot(float x, float y, float width, float light, bool bark = false) {
    for (int j = int(y - width); j <= int(y + width); ++j)
      for (int i = int(x - width); i <= int(x + width); ++i) {
        if (i < 1 || i >= 255 || j < 1 || j >= 511)
          continue;
        float a = width + .5f - std::sqrt((i - x) * (i - x) + (j - y) * (j - y));
        if (a <= 0)
          continue;
        auto pixel = image.at(tile * 256 + i, j);
        if (a * 255 < pixel[3])
          continue;
        pixel[3] = uint8_t(255 * std::min(1.f, a));
        pixel[0] = uint8_t(pixel[3] * light);
        pixel[1] = bark ? pixel[3] : 0;
        pixel[2] = uint8_t(255 * random());
      }
  }
  void grow() {
    float lean = (random() - .5f) * 17;
    float bare = 43 + random() * 104;
    auto axis = [&](float y) { return 128 + lean * y / 512 + std::sin(y * .021f) * 1.6f; };
    for (int y = 0; y < 505; y++)
      dot(axis(y), y, 4.7f - .008f * y, .18f + random() * .3f, true);
    for (int n = 0; n < 152 + tile * 14; n++) {
      float y = bare + random() * (504 - bare), fraction = (y - bare) / (510 - bare);
      float angle = n * 2.4f, sign = std::sin(angle), depth = std::cos(angle);
      float length = (.39f + random() * .61f) * 111 * std::pow(1. - fraction, .81);
      float droop = (random() * .48f + .09f) * (1.f - fraction) - fraction * .18f;
      float exposure = .29f + .14f * depth + .16f * fraction + .18f * random();
      for (float i = 0; i < length; i += .7f) {
        float t = i / length, x = axis(y) + i * sign;
        float h = y - i * droop + 4 * t * t * t + std::sin(6 * t) * 2;
        dot(x, h, 1.5f - t, exposure * .5f);
        float size = (2 + random() * 11) * (1.24f - t * .85f);
        float dx = (random() - .5f) * 1.4f + sign * .46f;
        float dy = (random() - .59f) * 1.45f + t * .54f;
        for (float k = 0; k < size; k += .8f)
          dot(x + dx * k + random() * 2, h + dy * k + random() * 2, 1.3f - .72f * k / size,
              std::clamp(exposure + .17f * t + dy * .1f + random() * .17f, .05f, 1.f));
      }
    }
  }
};
} // namespace

Pixels pineAtlas() {
  Pixels result(1024, 512);
  for (unsigned i = 0; i < 4; i++)
    Pine{result, int(i), std::mt19937(635 + i)}.grow();
  return result;
}

Pixels noiseMap() {
  constexpr int size = 256;
  Pixels result(size, size);
  std::mt19937 rng(8576);
  for (auto &b : result.bytes)
    b = uint8_t(rng() >> 24);
  return result;
}

static Pixels decode(const uint8_t *jpeg, int length) {
  int w, h, channels;
  auto *p = stbi_load_from_memory(jpeg, length, &w, &h, &channels, 4);
  if (!p)
    throw std::runtime_error("invalid embedded texture");
  Pixels image(w, h);
  std::copy_n(p, image.bytes.size(), image.bytes.data());
  stbi_image_free(p);
  return image;
}
Pixels panorama(int limit) {
  static constexpr uint8_t jpeg[] = {
#include "../assets/kloppenheim.inc"
  };
  auto sky = decode(jpeg, sizeof(jpeg));
  if (sky.width <= limit)
    return sky;
  Pixels small(limit, sky.height);
  for (int y = 0; y < sky.height; y++)
    for (int x = 0; x < limit; x++)
      std::copy_n(sky.at(x * sky.width / limit, y), 4, small.at(x, y));
  return small;
}
Pixels stone() {
  static constexpr uint8_t jpeg[] = {
#include "../assets/mossy_rock.inc"
  };
  return decode(jpeg, sizeof(jpeg));
}
Pixels meadow() {
  static constexpr uint8_t jpeg[] = {
#include "../assets/aerial_grass_rock.inc"
  };
  return decode(jpeg, sizeof(jpeg));
}
} // namespace rylvo
