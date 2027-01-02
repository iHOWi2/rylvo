// The game's icon at any size: the scene's own picture (PNG, JPEG or SVG) fitted into a square, or
// a generated one - the title's first letter on a coloured tile - when the scene gives none.
#include "hud.hpp"
#include "material.hpp"
#include <algorithm>
#include <array>
#include <cmath>

namespace rylvo {
namespace {
// A picture scaled (area average, premultiplied alpha) into the middle of a transparent square.
Pixels fit(const Pixels &src, int size) {
  Pixels out(size, size);
  std::fill(out.bytes.begin(), out.bytes.end(), 0);
  double s = double(size) / std::max(src.width, src.height);
  double ox = (size - src.width * s) / 2, oy = (size - src.height * s) / 2;
  double area = 1 / (s * s);
  for (int y = 0; y < size; y++)
    for (int x = 0; x < size; x++) {
      double sx0 = std::max(0.0, (x - ox) / s), sx1 = std::min<double>(src.width, (x + 1 - ox) / s);
      double sy0 = std::max(0.0, (y - oy) / s),
             sy1 = std::min<double>(src.height, (y + 1 - oy) / s);
      if (sx1 <= sx0 || sy1 <= sy0)
        continue;
      double sum[4] = {0, 0, 0, 0};
      for (int iy = int(sy0); iy < int(std::ceil(sy1)); iy++)
        for (int ix = int(sx0); ix < int(std::ceil(sx1)); ix++) {
          double w = (std::min(sx1, ix + 1.0) - std::max(sx0, double(ix))) *
                     (std::min(sy1, iy + 1.0) - std::max(sy0, double(iy)));
          const uint8_t *p = src.bytes.data() + (size_t(iy) * src.width + ix) * 4;
          double a = p[3] / 255.0 * w;
          sum[0] += p[0] * a, sum[1] += p[1] * a, sum[2] += p[2] * a, sum[3] += a;
        }
      uint8_t *q = out.at(x, y);
      double alpha = std::min(1.0, sum[3] / area); // Partly covered edge pixels come out fainter
      for (int c = 0; c < 3; c++)
        q[c] = uint8_t(std::clamp(sum[3] > 0 ? sum[c] / sum[3] : 0.0, 0.0, 255.0) + .5);
      q[3] = uint8_t(std::clamp(alpha * 255, 0.0, 255.0) + .5);
    }
  return out;
}

uint32_t upper(uint32_t c) {
  if ((c >= 'a' && c <= 'z') || (c >= 0x430 && c <= 0x44f))
    return c - 0x20;
  if (c == 0x451)
    return 0x401; // ё
  return c;
}

float smooth(float a, float b, float x) {
  float t = std::clamp((x - a) / (b - a), 0.f, 1.f);
  return t * t * (3 - 2 * t);
}
} // namespace

std::array<float, 3> iconColour(const Game &g) {
  if (g.iconColor)
    return *g.iconColor;
  static const std::array<float, 3> palette[] = {
      {.20f, .45f, .90f}, {.91f, .33f, .27f}, {.16f, .62f, .45f}, {.55f, .36f, .85f},
      {.93f, .55f, .13f}, {.10f, .58f, .72f}, {.85f, .28f, .55f}, {.33f, .38f, .50f}};
  uint32_t h = 2166136261u; // FNV-1a of the title: the same game keeps its colour
  for (unsigned char c : g.title)
    h = (h ^ c) * 16777619u;
  return palette[h % 8];
}

Pixels gameIcon(const World &world, int size) {
  const auto &g = world.game;
  if (!g.icon.empty())
    return fit(loadPicture(world.folder / g.icon, std::max(2 * size, 256)), size);
  Pixels out(size, size);
  auto colour = iconColour(g);
  // A rounded tile, a little lighter at the top.
  float radius = size * .22f, half = size / 2.f;
  for (int y = 0; y < size; y++)
    for (int x = 0; x < size; x++) {
      float px = std::abs(x + .5f - half) - (half - radius),
            py = std::abs(y + .5f - half) - (half - radius);
      float d = std::hypot(std::max(px, 0.f), std::max(py, 0.f)) + std::min(std::max(px, py), 0.f) -
                radius;
      float cover = std::clamp(.5f - d, 0.f, 1.f), light = 1.12f - .24f * (y + .5f) / size;
      uint8_t *q = out.at(x, y);
      for (int c = 0; c < 3; c++)
        q[c] = uint8_t(std::clamp(colour[c] * light, 0.f, 1.f) * 255 + .5f);
      q[3] = uint8_t(cover * 255 + .5f);
    }
  // The letters: icon_text, or the title's first letter, in the display font.
  auto text = codepoints(g.iconText.empty() ? g.title : g.iconText);
  if (g.iconText.empty() && !text.empty()) {
    text.erase(text.begin() + 1, text.end()); // Just the first letter
    text[0] = upper(text[0]);
  }
  static const std::string display = "display";
  const Font &font = builtinFont(display);
  std::vector<const Font::Glyph *> glyphs;
  for (auto c : text) {
    auto it = font.glyphs.find(c);
    glyphs.push_back(it == font.glyphs.end() ? nullptr : &it->second);
  }
  // Ink bounds at the base size, to centre the letters and fit them in the tile.
  float pen = 0, top = 1e9f, bottom = -1e9f, left = 1e9f, right = -1e9f;
  for (const auto *glyph : glyphs) {
    if (glyph && glyph->w > 0) {
      left = std::min(left, pen + glyph->x0 + font.spread);
      right = std::max(right, pen + glyph->x0 + glyph->w - font.spread);
      top = std::min(top, glyph->y0 + font.spread);
      bottom = std::max(bottom, glyph->y0 + glyph->h - font.spread);
    }
    pen += glyph ? glyph->advance : 0;
  }
  if (right <= left || bottom <= top)
    return out;
  float k = std::min(size * .52f / (bottom - top), size * .76f / (right - left)); // Pixels per base
  float ox = half - (left + right) / 2 * k, oy = half - (top + bottom) / 2 * k;
  float luma = .3f * colour[0] + .59f * colour[1] + .11f * colour[2];
  float ink = luma > .7f ? .12f : 1.f; // White letters, or dark ones on a light tile
  float edge = .7f * .5f / (font.spread * k);
  const auto &atlas = font.atlas;
  auto sample = [&](float u, float v) { // Bilinear, the distance in the red channel
    float fx = std::clamp(u * atlas.width - .5f, 0.f, atlas.width - 1.f);
    float fy = std::clamp(v * atlas.height - .5f, 0.f, atlas.height - 1.f);
    int x0 = int(fx), y0 = int(fy), x1 = std::min(x0 + 1, atlas.width - 1),
        y1 = std::min(y0 + 1, atlas.height - 1);
    float tx = fx - x0, ty = fy - y0;
    auto at = [&](int x, int y) { return atlas.bytes[(size_t(y) * atlas.width + x) * 4] / 255.f; };
    return (at(x0, y0) * (1 - tx) + at(x1, y0) * tx) * (1 - ty) +
           (at(x0, y1) * (1 - tx) + at(x1, y1) * tx) * ty;
  };
  pen = 0;
  for (const auto *glyph : glyphs) {
    if (glyph && glyph->w > 0) {
      float rx = ox + (pen + glyph->x0) * k, ry = oy + glyph->y0 * k;
      float rw = glyph->w * k, rh = glyph->h * k;
      for (int y = std::max(0, int(ry)); y < std::min(size, int(std::ceil(ry + rh))); y++)
        for (int x = std::max(0, int(rx)); x < std::min(size, int(std::ceil(rx + rw))); x++) {
          float fx = (x + .5f - rx) / rw, fy = (y + .5f - ry) / rh;
          if (fx < 0 || fx > 1 || fy < 0 || fy > 1)
            continue;
          float d = sample(glyph->u0 + fx * (glyph->u1 - glyph->u0),
                           glyph->v0 + fy * (glyph->v1 - glyph->v0));
          float a = smooth(.5f - edge, .5f + edge, d);
          uint8_t *q = out.at(x, y);
          for (int c = 0; c < 3; c++)
            q[c] = uint8_t(q[c] * (1 - a) + ink * 255 * a + .5f);
        }
    }
    pen += glyph ? glyph->advance : 0;
  }
  return out;
}
} // namespace rylvo
