#pragma once
#include <cmath>
#include <filesystem>
#include <functional>
#include <memory>
#include <map>
#include <nlohmann/json.hpp>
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
struct Entity {
  std::string kind;
  Vec position, velocity, color;
  float scale;
  std::string asset;
  float yaw;
};
struct Model;
Json catalog();
struct World {
  Vec camera;
  float yaw, sun, daylight, fov;
  int seed, tick;
  bool landscape;
  std::map<std::string, Entity> entities;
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
