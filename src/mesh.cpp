#include "mesh.hpp"
#include <random>

namespace rylvo {
namespace {
constexpr float tau = 6.2831853f;
Vec rgb(unsigned c) {
  return Vec{float(c >> 16), float((c >> 8) & 255), float(c & 255)} * (1.f / 255);
}
Vec ring(float a, float r, float h) { return {r * std::sin(a), h, -r * std::cos(a)}; }
struct Builder {
  Mesh mesh;
  std::mt19937 rng;
  Vec tint{1, 1, 1};
  float rand() { return float(rng() >> 8) / 16777216.f; }
  void tri(Vec a, Vec b, Vec c, Vec col) {
    col = {col.x * tint.x, col.y * tint.y, col.z * tint.z};
    mesh.insert(mesh.end(), {{a, col}, {b, col}, {c, col}});
  }
  void taper(Vec p, float bottom, float top, float h, Vec color, int sides = 8, float stretch = 1) {
    auto at = [&](int i, float r, float y) {
      auto v = ring(tau * i / sides + 0.392699f, r, y);
      v.x *= stretch;
      return p + v;
    };
    for (int i = 0; i < sides; i++) {
      Vec a = at(i, bottom, 0), b = at(i + 1, bottom, 0), c = at(i, top, h), d = at(i + 1, top, h);
      float sun = std::max(0.f, std::cos((i + .5f) * tau / sides + 0.1f));
      auto shade = color * (0.72f + 0.32f * sun) + rgb(0xff9344) * (sun * sun * 0.16f);
      tri(a, b, c, shade);
      if (top > 0) {
        tri(c, b, d, shade);
        tri(c, d, p + Vec{0, h, 0}, color);
      }
    }
  }
  void pine(Vec p, float h) {
    taper(p, h * .031f, h * .017f, h * .42f, rgb(0x321e30), 5);
    const auto color = rgb(0x13404a) * (0.55f + rand() * .6f);
    for (int i = 0; i < 4; i++)
      taper(p + Vec{0, h * (.14f + i * .16f), 0}, h * (.21f - i * .032f), 0, h * .42f,
            color * (.72f + .11f * i), 7);
  }
  void island(Vec p, float s) {
    taper(p + Vec{0, -s * .04f, 0}, s, s * .72f, s * .17f, rgb(0x5a4350), 13);
    taper(p + Vec{0, s * .12f, 0}, s * .74f, s * .45f, s * .075f, rgb(0x67633c), 13);
    for (int i = 0; i < 39; i++) {
      auto a = tau * rand();
      auto r = .3f + rand() * .45f;
      if (std::cos(a) > -.32f)
        pine(p + ring(a, s * r, s * (.2f - r * .1f)), s * (.23f + rand() * .54f));
      taper(p + ring(a, s * (.82f + rand() * .25f), -s * .03f), s * .15f, s * .07f,
            s * (.07f + .12f * rand()), rgb(0x463947), 6);
    }
  }
  void tower(Vec p, float s) {
    auto part = [&](float y, float r, float top, float h, unsigned col) {
      taper(p + Vec{0, y * s, 0}, s * r, s * top, s * h, rgb(col), 12);
    };
    part(-.3f, 1, .94f, .65f, 0x433647);
    part(.35f, .83f, .7f, 1.8f, 0xffead4);
    part(2.15f, .7f, .62f, 1.2f, 0xd04229);
    part(3.35f, .62f, .53f, 1.5f, 0xffead4);
    part(4.85f, .81f, .81f, .19f, 0x311f39);
    part(5.04f, .46f, .46f, .85f, 0xffc14a);
    for (int i = 0; i < 6; ++i)
      taper(p + ring(i * tau / 6, .46f * s, 5 * s), .043f * s, .043f * s, s, rgb(0x302537), 5);
    part(5.89f, .76f, 0, .66f, 0x90283b);
    part(6.45f, .045f, .04f, .52f, 0x332837);
  }
  void boat(Vec p, float s) {
    taper(p + Vec{0, -.04f * s, 0}, s * .27f, s * .42f, s * .34f, rgb(0x4e2330), 10, 3.4f);
    taper(p + Vec{0, .3f * s, 0}, s * .425f, s * .43f, s * .06f, rgb(0xffac53), 10, 3.4f);
    taper(p, .032f * s, .019f * s, 3.52f * s, rgb(0x381a32), 6);
    auto v = [&](float x, float y, float z = 0) { return p + Vec{x, y, z} * s; };
    auto tip = v(-.055f, 3.25f), corner = v(-1.32f, .58f), fold = v(-.84f, 1.19f, .36f);
    tri(tip, corner, fold, rgb(0xe85828));
    tri(tip, fold, v(-.055f, .53f), rgb(0xff9d42));
    tri(fold, corner, v(-.055f, .53f), rgb(0xff7024));
    tri(v(.07f, 2.86f), v(.07f, .55f), v(1.1f, .62f), rgb(0xffedc1));
    tri(v(0, 3.52f), v(-.6f, 3.46f), v(0, 3.29f), rgb(0xf53c12));
  }
  void mountains() {
    for (int layer = 0; layer < 3; ++layer) {
      const float distance = 155.f - layer * 49;
      const int count = 230 - layer * 45;
      auto point = [&](int i) {
        float a = tau * i / count;
        float gap = std::min(1.f, std::abs(std::sin(a - .25f)) * 2.5f);
        float height = (.025f + gap * (.18f + .07f * std::sin(13 * a + layer) + .088f * rand()) +
                        .03f * rand()) *
                       (1 - layer * .24f);
        return ring(a, distance, distance * height);
      };
      auto a = point(0), first = a;
      for (int i = 1; i <= count; i++) {
        auto b = i < count ? point(i) : first;
        auto base = [](Vec v) { return Vec{v.x * .81f, 0, v.z * .81f}; };
        auto c = base(a), d = base(b);
        auto col = rgb(layer == 0 ? 0x65517d : layer == 1 ? 0x493960 : 0x253050);
        auto face = col * (.8f + .22f * rand()) +
                    rgb(0xff9052) * std::clamp((a.y - b.y) / distance * 3.f, 0.f, .36f);
        tri(b, d, c, col * (.68f + .25f * rand()));
        if (!layer && a.y > distance * .18f && b.y > distance * .17f) {
          Vec snowline = a + (c - a) * (.11f + rand() * .19f);
          tri(a, b, snowline, face + rgb(0x674a46));
          tri(snowline, b, c, face);
        } else
          tri(a, b, c, face);
        if (layer == 2)
          for (int k = 0; k < 5; k++)
            pine(c + (d - c) * (k * .2f), .7f + rand() * 2.5f);
        a = b;
      }
    }
  }
  void add(const Entity &e) {
    tint = e.color;
    auto p = e.position;
    float s = e.scale;
    if (e.kind == "pine")
      pine(p, s);
    if (e.kind == "boat")
      boat(p, s);
    if (e.kind == "island")
      island(p, s);
    if (e.kind == "tower")
      tower(p, s);
    if (e.kind == "rock")
      taper(p, s, .48f * s, .63f * s, rgb(0x433647), 7);
    if (e.kind == "box") {
      Vec a{.5f * s, 0, 0}, b{0, 0, .5f * s}, h{0, s, 0};
      Vec corners[] = {p - a - b, p + a - b, p + a + b, p - a + b};
      for (int i = 0; i < 4; i++) {
        Vec l = corners[i], r = corners[(i + 1) % 4], color = rgb(i % 2 ? 0xffc897 : 0xc8c0d7);
        tri(l, r, l + h, color);
        tri(l + h, r, r + h, color);
        tri(p + h, l + h, r + h, rgb(0xfff6e7));
      }
    }
  }
};
} // namespace
Mesh geometry(const World &world, bool mobile) {
  Builder b{{}, std::mt19937(world.seed)};
  if (world.landscape && !mobile)
    b.mountains();
  for (const auto &[id, e] : world.entities) {
    if ((e.velocity.x != 0 || e.velocity.y != 0 || e.velocity.z != 0) != mobile)
      continue;
    unsigned seed = world.seed;
    for (unsigned char c : id)
      seed = seed * 31u + c;
    b.rng.seed(seed);
    b.add(e);
  }
  return std::move(b.mesh);
}
} // namespace rylvo
