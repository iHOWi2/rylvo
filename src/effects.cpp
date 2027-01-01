#include "effects.hpp"
#include <algorithm>
#include <cmath>

namespace rylvo {
namespace {
uint32_t mix(uint32_t v) { // PCG-style integer hash
  v = v * 747796405u + 2891336453u;
  uint32_t w = ((v >> ((v >> 28u) + 4u)) ^ v) * 277803737u;
  return (w >> 22u) ^ w;
}
float random(uint32_t seed, uint32_t i, uint32_t k) {
  return float(mix(seed ^ mix(i * 0x9E3779B9u + k * 0x85EBCA6Bu)) >> 8) / 16777216.f;
}
uint32_t seedOf(const World &world, const std::string &id) {
  uint32_t h = 2166136261u ^ uint32_t(world.seed);
  for (unsigned char c : id)
    h = (h ^ c) * 16777619u;
  return h;
}
float smooth(float a, float b, float x) {
  float t = std::clamp((x - a) / (b - a), 0.f, 1.f);
  return t * t * (3 - 2 * t);
}
} // namespace

void emit(const World &world, const std::string &id, const Entity &entity, double t,
          std::vector<Particle> &out) {
  const auto &fx = *entity.effect;
  double local = t - fx.start;
  if (local < 0)
    return;
  uint32_t seed = seedOf(world, id);
  float s = entity.scale;
  auto one = [&](uint32_t i, float age) {
    if (age < 0 || age > fx.lifetime)
      return;
    float f = age / fx.lifetime;
    float u[7];
    for (uint32_t k = 0; k < 7; k++)
      u[k] = random(seed, i, k);
    // Direction in a cone around the entity's up axis.
    float theta = fx.spread * .017453293f * std::sqrt(u[0]), phi = 6.2831853f * u[1];
    Vec local{std::sin(theta) * std::cos(phi), std::cos(theta), std::sin(theta) * std::sin(phi)};
    Vec velocity = entity.rotation.rotate(local) * (fx.speed * (.75f + .5f * u[2]));
    Vec moved =
        fx.drag > 0 ? velocity * ((1 - std::exp(-fx.drag * age)) / fx.drag) : velocity * age;
    moved.y += .5f * fx.gravity * age * age;
    float swirl = fx.turbulence * std::min(age, 2.f) * .35f;
    moved = moved + Vec{std::sin(age * 1.9f + u[3] * 6.2831853f),
                        .5f * std::sin(age * 1.3f + u[4] * 6.2831853f),
                        std::cos(age * 1.7f + u[5] * 6.2831853f)} *
                        swirl;
    // Particles leave from where the emitter was when they were born.
    Vec origin = entity.position - entity.velocity * age;
    if (entity.animated) {
      Quat ignored;
      world.pose(id, t - age, origin, ignored);
    }
    Vec p = origin + moved * s + world.weather.wind * (fx.wind * age);
    if (p.y < -.05f)
      return; // Sunk into the water
    Vec c = fx.color0 + (fx.color1 - fx.color0) * f;
    float alpha = fx.opacity * smooth(0, .12f, f) * (1 - smooth(.55f, 1, f));
    out.push_back({p, (fx.size0 + (fx.size1 - fx.size0) * f) * s * (.75f + .5f * u[6]), 1,
                   c.x * entity.color.x, c.y * entity.color.y, c.z * entity.color.z, alpha,
                   fx.glow});
  };
  if (fx.burst > 0) {
    for (int i = 0; i < fx.burst; i++)
      one(uint32_t(i), float(local));
    return;
  }
  if (fx.rate <= 0)
    return;
  double last = std::floor(local * fx.rate);
  if (fx.end)
    last = std::min(last, std::floor(double(*fx.end - fx.start) * fx.rate));
  double first = std::max(0.0, std::ceil((local - fx.lifetime) * fx.rate));
  for (double i = first; i <= last && i - first < 4096; i++)
    one(uint32_t(int64_t(i)), float(local - i / fx.rate));
}

void precipitation(const World &world, double t, std::vector<Particle> &out) {
  const auto &w = world.weather;
  const Vec eye = world.camera;
  const float cell = 24, height = 22;
  int cx = int(std::floor(eye.x / cell)), cz = int(std::floor(eye.z / cell));
  auto fall = [&](float amount, uint32_t salt, float speed, float size, float stretch, Vec color,
                  float alpha, float drift) {
    int count = int(std::lround(amount * 220));
    for (int dz = -2; dz <= 2; dz++)
      for (int dx = -2; dx <= 2; dx++) {
        uint32_t seed = mix(uint32_t(cx + dx) * 73856093u ^ uint32_t(cz + dz) * 19349663u ^ salt);
        for (int k = 0; k < count; k++) {
          float u0 = random(seed, k, 0), u1 = random(seed, k, 1), u2 = random(seed, k, 2);
          float travel = float(std::fmod(t * speed + u2 * height, double(height)));
          float age = travel / speed;
          Vec p{(cx + dx + u0) * cell, eye.y + 16 - travel, (cz + dz + u1) * cell};
          p = p + w.wind * age;
          if (drift > 0)
            p = p + Vec{std::sin(float(t) * .9f + u2 * 40), 0, std::cos(float(t) * .7f + u0 * 40)} *
                        drift;
          if (p.y < 0)
            continue;
          out.push_back({p, size, stretch, color.x, color.y, color.z, alpha, 0});
        }
      }
  };
  if (w.rain > 0)
    fall(w.rain, 0x52A1u, 9, .018f, 30, {.8f, .84f, .9f}, .5f, 0);
  if (w.snow > 0)
    fall(w.snow, 0x5A0Bu, 1.1f, .065f, 1, {1, 1, 1}, .9f, .35f);
}

void particles(const World &world, double t, std::vector<Particle> &out) {
  out.clear();
  for (const auto &[id, e] : world.entities)
    if (e.effect)
      emit(world, id, e, t, out);
  precipitation(world, t, out);
}
} // namespace rylvo
