#include "mesh.hpp"
#include <algorithm>
#include <random>

namespace rylvo {
namespace {
constexpr float tau = 6.2831853f;
Vec rgb(unsigned c) {
  return Vec{float(c >> 16), float((c >> 8) & 255), float(c & 255)} * (1.f / 255);
}
Vec ring(float a, float r, float h) { return {r * std::sin(a), h, -r * std::cos(a)}; }
Vec cross(Vec a, Vec b) {
  return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
Vec unit(Vec a) { return a * (1.f / std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z + 1e-12f)); }
struct Builder {
  Mesh mesh;
  std::mt19937 rng;
  Vec tint{1, 1, 1};
  float rand() { return float(rng() >> 8) / 16777216.f; }
  void tri(Vec a, Vec b, Vec c, Vec col, float material = -1) {
    col = {col.x * tint.x, col.y * tint.y, col.z * tint.z};
    mesh.insert(mesh.end(), {{a, col, material}, {b, col, material}, {c, col, material}});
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
    auto variant = rng();
    float u = float(variant % 4) * .25f;
    float width = h * (.139f + .125f * rand());
    if (variant & 4)
      width = -width;
    auto color = rgb(rand() < .08f ? 0x797343 : 0x404f32) * (.42f + rand() * .61f);
    color = {color.x * tint.x, color.y * tint.y, color.z * tint.z};
    // Narrow the card toward the crown; foliageUV undoes the taper in texture space.
    Vec top = p + Vec{0, h, 0};
    Vertex a{p, color, u + .014f, -1.12f * width}, b{p, color, u + .236f, 1.12f * width},
        c{top, color, u + 2.105f, -.2f * width}, d{top, color, u + 2.145f, .2f * width};
    mesh.insert(mesh.end(), {a, b, c, c, b, d});
  }
  void boulder(Vec p, float size, int count = 9) {
    Vec rim[9], shoulder[9];
    float h = size * (.26f + .58f * rand());
    Vec top = p + Vec{size * (rand() - .5f) * .46f, h, 0};
    Vec color = rgb(0x625954) * (.68f + rand() * .65f);
    for (int i = 0; i < count; i++) {
      float a = tau * i / count;
      rim[i] = p + ring(a, size * (.8f + .35f * rand()), -size * .82f);
      shoulder[i] = p + ring(a, size * (.42f + .31f * rand()), h * (.43f + .44f * rand()));
    }
    for (int i = 0; i < count; i++) {
      int k = (i + 1) % count;
      float sun = .5f + .5f * std::cos(tau * i / count);
      auto side = color * (.43f + .46f * sun);
      // Darken the buried edges and recesses where the rock meets the bank.
      Vec shade{side.x * tint.x, side.y * tint.y, side.z * tint.z};
      Vertex a{rim[i], shade * .19f, -2}, b{rim[k], shade * .19f, -2};
      Vertex c{shoulder[i], shade, -2}, d{shoulder[k], shade, -2};
      mesh.insert(mesh.end(), {a, b, c, c, b, d});
      tri(shoulder[i], shoulder[k], top, color * (.86f + .5f * sun), -2);
      tri(rim[i], p - Vec{0, size * 1.34f, 0}, rim[k], color * .4f, -2);
    }
  }
  void island(Vec p, float s, bool woodland) {
    auto height = [&](float a, float radius) {
      if (woodland) {
        float contour = .98f + .07f * std::cos(3 * a) + .045f * std::sin(7 * a);
        float gullies = .053f * std::sin(5 * a + radius * 3) +
                        .019f * std::sin(13 * a + radius * 5) +
                        .012f * std::sin(27 * a - 3 * radius);
        return s * (.52f * (1 - radius * radius / contour) + radius * gullies);
      }
      return s * (.195f -
                  radius * radius * (.222f + .022f * std::cos(5 * a) + .015f * std::sin(9 * a)));
    };
    auto point = [&](float a, float r) { return p + ring(a, s * r, height(a, r)); };
    int segments = woodland ? 80 : 48, steps = woodland ? 13 : 6;
    for (int i = 0; i < segments; ++i) {
      float a = tau * i / segments, b = tau * (i + 1) / segments;
      for (int j = 0; j < steps; j++) {
        float outer = woodland ? 1.18f : 1.08f;
        float lo = j * outer / steps, hi = (j + 1) * outer / steps;
        auto l = point(a, lo), r = point(b, lo), m = point(a, hi), n = point(b, hi);
        auto ground = rgb(0xe6d8bd) * (.83f + .15f * std::cos(a));
        if (j)
          tri(l, r, m, ground, -5);
        tri(r, n, m, ground, -5);
      }
    }
    for (int i = 0; i < (woodland ? 44 : 78); i++) {
      float a = tau * rand(), r = .72f + rand() * .31f;
      float size = s * (.021f + rand() * (woodland ? .039f : .11f));
      boulder(point(a, r) - Vec{0, woodland ? size * .26f : 0, 0}, size);
      float t = .22f + rand() * .56f;
      if (!woodland && (std::cos(a) > -.41f || std::abs(std::sin(a)) > .86f))
        pine(point(a, t) - Vec{0, .014f * s, 0}, s * (.17f + rand() * .59f));
    }
    if (woodland) {
      for (int i = 0; i < 810; i++) {
        float a = tau * (i + rand()) / 810, r = std::sqrt(rand()) * 1.018f;
        float h = s * (.092f + .22f * rand());
        auto root = point(a, r);
        if (root.y > .014f * s)
          pine(root - Vec{0, .017f * s, 0}, h);
      }
      // Follow the zero contour, leaving clusters of scree on both sides of the waterline.
      auto shoreline = [&](float a) {
        float r = 1;
        for (int k = 0; k < 3; k++)
          r += height(a, r) / s;
        return r;
      };
      for (int i = 0; i < 180; i++) {
        float a = tau * (i + rand()) / 180;
        float r = shoreline(a);
        float size = .006f + .034f * rand() + .009f * std::sin(11 * a);
        boulder(point(a, r + .009f - rand() * .05f), s * std::max(.006f, size), 5);
      }
      for (int i = 0; i < 490; i++) {
        float a = tau * (i + rand()) / 490, r = .77f + rand() * .28f;
        Vec root = point(a, r);
        if (root.y > .016f * s)
          pine(root - Vec{0, .015f * s, 0}, s * (.044f + .11f * rand()));
      }
      for (int i = 0; i < 260; i++) {
        float a = tau * (i + rand()) / 260;
        float r = shoreline(a);
        boulder(point(a, r + .005f - rand() * .028f), s * (.004f + .012f * rand()), 4);
      }
      return;
    }
    for (int i = 0; i < 320; i++) {
      float a = tau * rand(), r = .29f + rand() * .58f;
      Vec base = point(a, r) - Vec{0, s * .009f, 0};
      float height = s * (.018f + .046f * rand());
      for (int j = 0; j < 6; j++) {
        Vec tip = base + Vec{height * (rand() - .5f), height * (.48f + rand() * .58f),
                             height * (rand() - .5f)};
        Vec side = ring(a + j, s * .0015f, 0);
        tri(base - side, base + side, tip, rgb(0xa39a56) * (.32f + .74f * rand()));
      }
    }
  }
  void beam(Vec a, Vec b, float radius, Vec col) {
    Vec axis = unit(b - a);
    Vec side = unit(cross(axis, std::abs(axis.z) < .95f ? Vec{0, 0, 1} : Vec{0, 1, 0})) * radius;
    Vec across = cross(axis, side);
    for (Vec v : {side, across}) {
      tri(a - v, a + v, b + v, col);
      tri(a - v, b + v, b - v, col);
    }
  }
  void tower(Vec p, float s) {
    auto part = [&](float y, float r, float top, float h, unsigned col) {
      taper(p + Vec{0, y * s, 0}, s * r, s * top, s * h, rgb(col), 24);
    };
    part(-.3f, 1, .94f, .65f, 0x504742);
    part(.35f, .83f, .7f, 1.8f, 0xd7c9b6);
    part(2.15f, .7f, .62f, 1.2f, 0x932e22);
    part(3.35f, .62f, .53f, 1.5f, 0xdbccba);
    part(4.65f, .552f, .785f, .27f, 0x594e46);
    part(4.9f, .81f, .81f, .14f, 0x28272b);
    part(5.04f, .46f, .46f, .85f, 0xffdc89);
    Vec iron = rgb(0x242326);
    for (int i = 0; i < 16; i++) {
      auto rail = [&](int j, float y) { return p + ring(tau * j / 16, .76f * s, y * s); };
      beam(rail(i, 5.04f), rail(i, 5.44f), .018f * s, iron);
      for (float y : {5.22f, 5.44f})
        beam(rail(i, y), rail(i + 1, y), .014f * s, iron);
    }
    for (float y : {.35f, 1.68f, 2.64f, 3.87f}) {
      float w = y < 1 ? .145f : .085f, h = y < 1 ? .65f : .26f;
      auto edge = [&](float x, float level) {
        return p + Vec{x, level, .867f - .067f * level} * s;
      };
      tri(edge(-w, y), edge(w, y), edge(w, y + h), iron);
      tri(edge(-w, y), edge(w, y + h), edge(-w, y + h), iron);
      beam(edge(-w, y), edge(w, y), .03f * s, rgb(0x908774));
    }
    for (int i = 0; i < 6; ++i)
      taper(p + ring(i * tau / 6, .46f * s, 5 * s), .043f * s, .043f * s, s, rgb(0x302537), 5);
    part(5.85f, .61f, .61f, .09f, 0x282326);
    part(5.94f, .66f, .09f, .55f, 0x712a22);
    part(6.45f, .045f, .04f, .52f, 0x332837);
  }
  void sail(Vec mast, float s, float height, float span, Vec fabric) {
    auto panel = [&](float u, float t) {
      float bow = 4 * u * (1 - u);
      Vec point{span * (.035f + u * (1 - t)), .64f + height * t + .09f * u * (1 - t),
                (1 - t) * (.29f * bow + .08f * u)};
      float light = .65f + .24f * u + .14f * t + .07f * bow;
      Vec col = {fabric.x * tint.x, fabric.y * tint.y, fabric.z * tint.z};
      return Vertex{mast + point * s, col * light, -4, t};
    };
    for (int i = 0; i < 14; i++) {
      float u = i / 14.f, v = (i + 1) / 14.f;
      auto a = panel(u, 0), b = panel(v, 0), c = panel(u, 1);
      mesh.insert(mesh.end(), {a, b, c});
      beam(a.p, b.p, s * .012f, rgb(0x6d503d));
    }
    beam(panel(1, 0).p, panel(0, 1).p, s * .008f, rgb(0xa08464));
  }
  void boat(Vec p, float s) {
    auto v = [&](float x, float y, float z = 0) { return p + Vec{x, y, z} * s; };
    auto hull = [&](float x, float t, float side) {
      float width = (1 - x * x) * (.41f - .095f * x);
      return v(x * (1.12f + .36f * t), -.095f + t * (.37f + .12f * x * x + .04f * x),
               side * width * (.61f + .39f * t));
    };
    Vec trim = rgb(0xc8ad82), wood = rgb(0x633923), rope = rgb(0x453a34);
    for (float side : {-1.f, 1.f})
      for (int i = 0; i < 24; i++) {
        float x = i / 12.f - 1, z = (i + 1) / 12.f - 1;
        auto l = hull(x, 1, side), r = hull(z, 1, side);
        Vec paint = rgb(0x193040) * (.74f + .65f * x * x);
        tri(hull(x, 0, side), hull(z, 0, side), l, paint);
        tri(l, hull(z, 0, side), r, paint);
        tri(l, r, v(0, .21f), wood * .64f);
        beam(l, r, .022f * s, wood);
        beam(hull(x, .87f, side), hull(z, .87f, side), .026f * s, trim);
        beam(hull(x, .4f, side), hull(z, .4f, side), .012f * s, rgb(0xb83d28));
      }
    for (float x : {-.54f, 0.f, .54f})
      beam(v(x, .28f, -.33f), v(x, .28f, .33f), .052f * s, wood);
    taper(v(0, .23f), .028f * s, .014f * s, 3.37f * s, wood, 8);
    beam(v(0, .64f), v(-1.36f, .72f, .08f), .024f * s, wood);
    for (float x : {-1.42f, 1.44f})
      beam(v(x, .39f), v(0, 3.34f), .006f * s, rope);
    for (float z : {-.39f, .39f})
      beam(v(-.23f, .29f, z), v(0, 2.87f), .005f * s, rope);
    sail(p, s, 2.6f, -1.24f, rgb(0xdb7941));
    sail(p, s, 2.31f, 1.08f, rgb(0xffedc9));
    tri(v(0, 3.57f), v(-.51f, 3.44f, .09f), v(0, 3.36f), rgb(0xb02619));
  }
  void mountains() {
    for (int layer = 0; layer < 3; layer++) {
      const int count = layer == 2 ? 512 : 1024;
      const float distance = 170.f - layer * 57.f;
      std::vector<float> ridge(count + 1);
      for (int i = 0; i < count; i += count / 16)
        ridge[i] = .16f + .19f * rand();
      ridge[count] = ridge[0];
      // Midpoint displacement on a closed ring: no seam at the camera's rear.
      float delta = .117f;
      for (int step = count / 16; step > 1; step /= 2) {
        for (int j = step / 2; j < count; j += step)
          ridge[j] = .5f * (ridge[j - step / 2] + ridge[j + step / 2]) + delta * (rand() - .5f);
        delta *= .578f;
      }
      for (int i = 0; i < count; i++) {
        float a = tau * i / count;
        float gap = std::min(1.f, std::abs(std::sin(a - .238f)) * 2.4f);
        ridge[i] = (.034f + ridge[i] * (.08f + .92f * gap)) * (1.f - .374f * layer);
      }
      ridge[count] = ridge[0];
      // Vary the profile down the slope to break up straight extrusion lines.
      const int rows = 13 - 3 * layer;
      std::vector<Vertex> grid(count * (rows + 1));
      auto at = [&](int i, int j) -> Vertex & { return grid[j * count + (i + count) % count]; };
      for (int i = 0; i < count; i++) {
        float a = tau * i / count;
        for (int j = 0; j <= rows; j++) {
          float t = float(j) / rows;
          float u = a + .038f * std::sin(13 * a + layer) * t;
          float fold = std::sin(24 * u + 6 * t) + .5f * std::sin(63 * u - 9 * t) +
                       .33f * std::sin(141 * u + 14 * t);
          float relief = (.038f * fold + .028f * (rand() - .5f)) * (1 - .35f * layer);
          // Erode narrow spurs into broader, winding foothills.
          int shift = int(10 * std::sin(9 * a + 4 * t) * t);
          int spread = j;
          auto crest = [&](int k) { return ridge[(i + shift + count + k) % count]; };
          float base = .42f * crest(0) + .29f * (crest(spread) + crest(-spread));
          float height = (base * (1 - .28f * t) + relief * std::sin(t * 3.14159f)) * (1 - t);
          float radius =
              1 - t * (.38f + .055f * std::sin(11 * a + layer) + .02f * std::sin(25 * a));
          at(i, j) = {ring(u, distance * radius, distance * height), {}, -3, height};
        }
      }
      for (int i = 0; i < count; i++)
        for (int j = 0; j <= rows; j++) {
          Vec tangent = at(i + 2, j).p - at(i - 2, j).p;
          Vec slope = at(i, std::min(rows, j + 1)).p - at(i, std::max(0, j - 1)).p;
          at(i, j).color = unit(cross(slope, tangent));
        }
      for (int i = 0; i < count; i++)
        for (int j = 0; j < rows; j++) {
          auto a = at(i, j), b = at(i + 1, j), c = at(i, j + 1), d = at(i + 1, j + 1);
          mesh.insert(mesh.end(), {a, b, c, c, b, d});
          if (layer == 2 || (layer == 1 && j >= rows / 3)) {
            int trees = j == rows - 1 ? 4 : rand() < .72f ? 2 : 0;
            if (layer == 2 && j < 2)
              trees = 3;
            for (int k = 0; k < trees; k++) {
              float x = rand(), y = rand();
              Vec root = x + y < 1 ? a.p + (b.p - a.p) * x + (c.p - a.p) * y
                                   : d.p + (c.p - d.p) * (1 - x) + (b.p - d.p) * (1 - y);
              pine(root - Vec{0, .12f, 0}, .58f + rand() * (layer == 2 ? 1.65f : 2.6f));
            }
          }
        }
    }
  }
  // Adds an entity and turns its vertices about its base point.
  void place(const Entity &e) {
    auto first = mesh.size();
    add(e);
    if (e.rotation.identity())
      return;
    for (auto i = first; i < mesh.size(); i++)
      mesh[i].p = e.position + e.rotation.rotate(mesh[i].p - e.position);
  }
  void add(const Entity &e) {
    tint = e.color;
    auto p = e.position;
    float s = e.scale;
    if (e.kind == "pine")
      pine(p, s);
    if (e.kind == "boat")
      boat(p, s);
    if (e.kind == "island" || e.kind == "woodland")
      island(p, s, e.kind == "woodland");
    if (e.kind == "tower")
      tower(p, s);
    if (e.kind == "rock")
      boulder(p, s);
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
unsigned proceduralSeed(const World &world, const std::string &id, const Entity &e) {
  if (e.variant)
    return unsigned(world.seed) + *e.variant;
  unsigned seed = world.seed;
  for (unsigned char c : id)
    seed = seed * 31u + c;
  return seed;
}
Mesh geometry(const World &world, bool mobile, int &landscapeVertices) {
  Builder b{{}, std::mt19937(world.seed)};
  if (world.landscape && !mobile)
    b.mountains();
  landscapeVertices = static_cast<int>(b.mesh.size());
  for (const auto &[id, e] : world.entities) {
    if (e.moving() != mobile)
      continue;
    b.rng.seed(proceduralSeed(world, id, e));
    b.place(e);
  }
  return std::move(b.mesh);
}
Mesh entityMesh(const World &world, const std::string &id, const Entity &entity) {
  Builder b{{}, std::mt19937(proceduralSeed(world, id, entity))};
  b.place(entity);
  return std::move(b.mesh);
}
Mesh landscapeMesh(const World &world) {
  Builder b{{}, std::mt19937(world.seed)};
  b.mountains();
  return std::move(b.mesh);
}
} // namespace rylvo
