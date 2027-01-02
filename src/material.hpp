#pragma once
#include "model.hpp"
#include <memory>

namespace rylvo {
// Built-in primitives with UVs, usable wherever a model asset is: "builtin:cube",
// "builtin:plane", "builtin:sphere" and "builtin:cylinder". Each is 1 m across,
// standing on y = 0 and centred on x and z, so materials tile on them.
bool builtinAsset(const std::string &asset);
std::shared_ptr<const Model> primitive(const std::string &asset);

// Checks the shape of an entity "material": a path to a material.json, or an object
// with file, albedo, normal, arm, roughness_map, metallic_map, color, roughness,
// metallic, normal_strength and tiling. Files are read by applyMaterial.
void checkMaterial(const Json &material, const std::string &path);
// A copy of base whose every part uses the material. Image paths of an inline object
// are relative to folder; those of a material.json to the file's own folder.
std::shared_ptr<const Model> applyMaterial(const Model &base, const Json &material,
                                           const std::filesystem::path &folder);
// A PNG, JPEG or SVG file (up to 4096 x 4096). SVGs are rasterized with their longer side at
// longSide pixels (vector art is drawn at the size it is needed).
Pixels loadPicture(const std::filesystem::path &file, int longSide = 1024);
bool svgFile(const std::filesystem::path &file);
// Image files a material reads, for snapshots that move the scene.
Json relocateMaterial(const Json &material, const std::filesystem::path &from,
                      const std::filesystem::path &to);

// An equirectangular sky (.hdr, .png or .jpg, 2:1) in linear RGB, at most 2048 x 1024.
struct Panorama {
  int width = 0, height = 0;
  std::vector<float> rgb;
  size_t bytes() const { return rgb.size() * sizeof(float); }
};
std::shared_ptr<const Panorama> loadPanorama(const std::filesystem::path &file);
} // namespace rylvo
