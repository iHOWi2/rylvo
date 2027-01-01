#pragma once
#include <cmath>
#include <filesystem>
#include <functional>
#include <memory>
#include <map>
#include <nlohmann/json.hpp>
#include <optional>
#include <stdexcept>
#include <string>

namespace rylvo {
using Json = nlohmann::json;
// An error with a stable machine-readable code, reported as "code" in replies.
struct Error : std::runtime_error {
  std::string code;
  Error(std::string code, const std::string &message)
      : std::runtime_error(message), code(std::move(code)) {}
};
struct Vec {
  float x{}, y{}, z{};
  Vec operator+(Vec b) const { return {x + b.x, y + b.y, z + b.z}; }
  Vec operator-(Vec b) const { return {x - b.x, y - b.y, z - b.z}; }
  Vec operator*(float s) const { return {x * s, y * s, z * s}; }
};
inline void to_json(Json &j, Vec v) { j = {v.x, v.y, v.z}; }
// Unit quaternion (x, y, z, w).
struct Quat {
  float x = 0, y = 0, z = 0, w = 1;
  bool identity() const { return x == 0 && y == 0 && z == 0 && w == 1; }
  Quat operator*(Quat b) const {
    return {w * b.x + x * b.w + y * b.z - z * b.y, w * b.y - x * b.z + y * b.w + z * b.x,
            w * b.z + x * b.y - y * b.x + z * b.w, w * b.w - x * b.x - y * b.y - z * b.z};
  }
  Vec rotate(Vec v) const {
    Vec u{x, y, z};
    auto cross = [](Vec a, Vec b) {
      return Vec{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
    };
    Vec t = cross(u, v) * 2;
    return v + t * w + cross(u, t);
  }
};
inline void to_json(Json &j, Quat q) { j = {q.x, q.y, q.z, q.w}; }
// The model heading used before rotations existed: x' = cos(yaw) x - sin(yaw) z.
inline Quat yawQuat(float degrees) {
  float half = degrees * .0087266463f;
  return {0, -std::sin(half), 0, std::cos(half)};
}
// A dynamic rigid body simulated by the physics engine.
struct Body {
  float mass = 0;    // kg; 0 means density * volume
  float density = 0; // kg/m3; 0 means the default for the kind
  float friction = .6f, restitution = .2f;
};
struct Entity {
  std::string kind;
  Vec position, velocity, color;
  float scale;
  std::string asset;
  float yaw;
  Quat rotation;
  Vec spin; // Angular velocity in rad/s (bodies only)
  std::optional<Body> body;
  // Full orientation, including the legacy model yaw.
  Quat orientation() const { return kind == "model" ? rotation * yawQuat(yaw) : rotation; }
  // Entities that change position over time; they are redrawn every tick.
  bool moving() const { return body || velocity.x != 0 || velocity.y != 0 || velocity.z != 0; }
};
struct PhysicsSettings {
  float gravity = 9.81f, waterDensity = 1000, seabed = -30;
  bool operator==(const PhysicsSettings &) const = default;
};
struct Model;
Json catalog();
struct World {
  Vec camera;
  float yaw, sun, daylight, fov;
  int seed, tick;
  bool landscape;
  PhysicsSettings physics;
  std::map<std::string, Entity> entities;
  bool dynamic() const; // Any entity with a body
  std::filesystem::path folder;
  std::map<std::string, std::shared_ptr<const Model>> models;
  static World parse(const Json &j, const std::filesystem::path &folder,
                     const World *cache = nullptr);
  Json snapshot(const std::filesystem::path &output = {}) const;
  void step(int frames);
};
int integer(const Json &value, int lo, int hi, const std::string &path = "value");
Json load(const std::string &path);
void save(const std::string &path, const Json &j);
// Writes through a temporary sibling file and renames it over path, so readers
// never observe a partially written file. write returns false on failure.
void replaceFile(const std::filesystem::path &path,
                 const std::function<bool(const std::filesystem::path &)> &write);
// Confines every file the protocol reads or writes (scene saves, PNGs, models and
// their dependencies) to one folder. Without a root, paths are unrestricted.
void setRoot(const std::filesystem::path &folder);
const std::filesystem::path *root();
// Returns path unchanged, or throws Error("forbidden") if it resolves outside the
// root, following symbolic links.
const std::filesystem::path &confine(const std::filesystem::path &path);
// Drops the "[json.exception.kind.N] " prefix from nlohmann/json messages.
std::string plain(const char *message);
} // namespace rylvo
