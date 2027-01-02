#include "material.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <nanosvg.h>
#include <nanosvgrast.h>
#include <stb_image.h>

namespace rylvo {
namespace fs = std::filesystem;
namespace {
[[noreturn]] void fail(const std::string &path, const std::string &message) {
  throw Error("invalid_field", path + ": " + message);
}
std::vector<uint8_t> readAll(const fs::path &file, size_t limit) {
  std::ifstream in(confine(file), std::ios::binary);
  if (!in)
    throw Error("not_found", "missing file " + file.lexically_normal().string());
  std::vector<uint8_t> data((std::istreambuf_iterator<char>(in)), {});
  if (data.size() > limit)
    throw Error("limit", file.string() + " exceeds " + std::to_string(limit >> 20) + " MiB");
  return data;
}

// Primitive builder: triangles are turned to face away from the centre line.
struct Builder {
  Model &m;
  void vertex(Vec p, Vec n, float u, float v) { m.vertices.push_back({p, n, u, v}); }
  void triangle(uint32_t a, uint32_t b, uint32_t c) {
    auto &vs = m.vertices;
    Vec e1 = vs[b].position - vs[a].position, e2 = vs[c].position - vs[a].position;
    Vec n{e1.y * e2.z - e1.z * e2.y, e1.z * e2.x - e1.x * e2.z, e1.x * e2.y - e1.y * e2.x};
    float area = n.x * n.x + n.y * n.y + n.z * n.z;
    if (area < 1e-14f)
      return;
    Vec s = vs[a].normal + vs[b].normal + vs[c].normal;
    if (n.x * s.x + n.y * s.y + n.z * s.z < 0)
      std::swap(b, c);
    m.indices.insert(m.indices.end(), {a, b, c});
  }
  void quad(uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    triangle(a, b, c);
    triangle(a, c, d);
  }
};
constexpr float pi = 3.14159265358979f;
} // namespace

bool builtinAsset(const std::string &asset) { return asset.rfind("builtin:", 0) == 0; }

std::shared_ptr<const Model> primitive(const std::string &asset) {
  auto model = std::make_shared<Model>();
  auto &m = *model;
  Builder b{m};
  auto name = asset.substr(8);
  if (name == "plane") {
    for (int i = 0; i < 4; i++) {
      float x = i == 1 || i == 2 ? .5f : -.5f, z = i >= 2 ? -.5f : .5f;
      b.vertex({x, 0, z}, {0, 1, 0}, x + .5f, z + .5f);
    }
    b.quad(0, 1, 2, 3);
  } else if (name == "cube") {
    const Vec faces[6][3] = {
        {{1, 0, 0}, {0, 0, -1}, {0, 1, 0}}, {{-1, 0, 0}, {0, 0, 1}, {0, 1, 0}},
        {{0, 0, 1}, {1, 0, 0}, {0, 1, 0}},  {{0, 0, -1}, {-1, 0, 0}, {0, 1, 0}},
        {{0, 1, 0}, {1, 0, 0}, {0, 0, -1}}, {{0, -1, 0}, {1, 0, 0}, {0, 0, 1}}};
    for (const auto &[n, u, v] : faces) {
      auto base = uint32_t(m.vertices.size());
      Vec centre = n * .5f + Vec{0, .5f, 0};
      for (int i = 0; i < 4; i++) {
        float s = i == 1 || i == 2 ? .5f : -.5f, t = i >= 2 ? .5f : -.5f;
        b.vertex(centre + u * s + v * t, n, s + .5f, .5f - t);
      }
      b.quad(base, base + 1, base + 2, base + 3);
    }
  } else if (name == "sphere") {
    const int columns = 48, rows = 24;
    for (int j = 0; j <= rows; j++)
      for (int i = 0; i <= columns; i++) {
        float theta = pi * float(j) / rows, phi = 2 * pi * float(i) / columns;
        Vec d{std::sin(theta) * std::sin(phi), std::cos(theta), std::sin(theta) * std::cos(phi)};
        b.vertex(d * .5f + Vec{0, .5f, 0}, d, float(i) / columns, float(j) / rows);
      }
    for (int j = 0; j < rows; j++)
      for (int i = 0; i < columns; i++) {
        auto at = [&](int r, int c) { return uint32_t(r * (columns + 1) + c); };
        b.quad(at(j, i), at(j + 1, i), at(j + 1, i + 1), at(j, i + 1));
      }
  } else if (name == "cylinder") {
    const int columns = 48;
    for (int i = 0; i <= columns; i++) {
      float phi = 2 * pi * float(i) / columns;
      Vec d{std::sin(phi), 0, std::cos(phi)};
      b.vertex(d * .5f, d, float(i) / columns, 1);
      b.vertex(d * .5f + Vec{0, 1, 0}, d, float(i) / columns, 0);
    }
    for (int i = 0; i < columns; i++)
      b.quad(uint32_t(2 * i), uint32_t(2 * i + 2), uint32_t(2 * i + 3), uint32_t(2 * i + 1));
    for (float y : {0.f, 1.f}) {
      Vec n{0, y > 0 ? 1.f : -1.f, 0};
      auto centre = uint32_t(m.vertices.size());
      b.vertex({0, y, 0}, n, .5f, .5f);
      for (int i = 0; i <= columns; i++) {
        float phi = 2 * pi * float(i) / columns, x = .5f * std::sin(phi), z = .5f * std::cos(phi);
        b.vertex({x, y, z}, n, .5f + x, .5f - z * n.y);
      }
      for (int i = 0; i < columns; i++)
        b.triangle(centre, centre + 1 + uint32_t(i), centre + 2 + uint32_t(i));
    }
  } else
    throw Error("invalid_field", "unknown built-in asset '" + asset +
                                     "'; expected builtin:cube, builtin:plane, builtin:sphere "
                                     "or builtin:cylinder");
  Model::Part part{0, int(m.indices.size())};
  part.metallic = 0;
  m.parts.push_back(part);
  m.low = m.high = m.vertices.front().position;
  for (const auto &v : m.vertices) {
    m.low = {std::min(m.low.x, v.position.x), std::min(m.low.y, v.position.y),
             std::min(m.low.z, v.position.z)};
    m.high = {std::max(m.high.x, v.position.x), std::max(m.high.y, v.position.y),
              std::max(m.high.z, v.position.z)};
  }
  return model;
}

namespace {
const char *imageKeys[] = {"albedo", "normal", "arm", "roughness_map", "metallic_map"};
void checkFields(const Json &m, const std::string &path, bool allowFile) {
  if (!m.is_object())
    fail(path, "expected a material.json path or an object");
  for (const auto &[key, value] : m.items()) {
    auto where = path + "." + key;
    if (key == "file" && allowFile) {
      if (!value.is_string() || value.get_ref<const std::string &>().empty())
        fail(where, "expected a material.json path");
    } else if (std::find(std::begin(imageKeys), std::end(imageKeys), key) != std::end(imageKeys)) {
      if (!value.is_string() || value.get_ref<const std::string &>().empty())
        fail(where, "expected a PNG or JPEG path");
    } else if (key == "color") {
      if (!value.is_array() || value.size() != 3 ||
          !std::all_of(value.begin(), value.end(), [](const Json &c) {
            return c.is_number() && c.get<double>() >= 0 && c.get<double>() <= 1;
          }))
        fail(where, "expected [r, g, b] from 0 to 1");
    } else if (key == "tiling") {
      if (!value.is_array() || value.size() != 2 ||
          !std::all_of(value.begin(), value.end(), [](const Json &c) {
            return c.is_number() && c.get<double>() >= .01 && c.get<double>() <= 1000;
          }))
        fail(where, "expected [u, v] repeats from 0.01 to 1000");
    } else if (key == "roughness" || key == "metallic" || key == "normal_strength") {
      double hi = key == "normal_strength" ? 4 : 1;
      if (!value.is_number() || value.get<double>() < 0 || value.get<double>() > hi)
        fail(where, "expected a number from 0 to " + std::to_string(int(hi)));
    } else
      fail(where, "unknown material field; expected file, albedo, normal, arm, roughness_map, "
                  "metallic_map, color, roughness, metallic, normal_strength or tiling");
  }
}
bool looksLikeSvg(const fs::path &file, const std::vector<uint8_t> &data) {
  auto extension = file.extension().string();
  std::transform(extension.begin(), extension.end(), extension.begin(),
                 [](unsigned char c) { return char(std::tolower(c)); });
  if (extension == ".svg")
    return true;
  std::string head(data.begin(), data.begin() + long(std::min<size_t>(data.size(), 1024)));
  return head.find("<svg") != std::string::npos;
}
Pixels rasterSvg(const fs::path &file, const std::vector<uint8_t> &data, int longSide) {
  std::string text(data.begin(), data.end()); // nanosvg parses in place
  NSVGimage *image = nsvgParse(text.data(), "px", 96.f);
  if (!image || image->width <= 0 || image->height <= 0 || !image->shapes) {
    if (image)
      nsvgDelete(image);
    throw Error("asset_error", file.string() + ": not an SVG image with a size (width/height or "
                                               "viewBox) and shapes");
  }
  float scale = float(std::clamp(longSide, 1, 4096)) / std::max(image->width, image->height);
  int w = std::clamp(int(std::lround(image->width * scale)), 1, 4096);
  int h = std::clamp(int(std::lround(image->height * scale)), 1, 4096);
  Pixels out(w, h);
  std::fill(out.bytes.begin(), out.bytes.end(), 0);
  NSVGrasterizer *raster = nsvgCreateRasterizer();
  nsvgRasterize(raster, image, 0, 0, scale, out.bytes.data(), w, h, w * 4);
  nsvgDeleteRasterizer(raster);
  nsvgDelete(image);
  return out;
}
Pixels loadImage(const fs::path &file, size_t &texels, int longSide = 1024) {
  auto data = readAll(file, 64u << 20);
  if (looksLikeSvg(file, data)) { // Vector art: drawn at the size it is used
    auto image = rasterSvg(file, data, longSide);
    if ((texels += size_t(image.width) * size_t(image.height)) > (32u << 20))
      throw Error("limit", file.string() + ": material textures are limited to 32 million pixels");
    return image;
  }
  int w, h;
  if (!stbi_info_from_memory(data.data(), int(data.size()), &w, &h, nullptr) || w <= 0 || h <= 0)
    throw Error("asset_error", file.string() + ": expected a PNG, JPEG or SVG image");
  if (w > 4096 || h > 4096 || (texels += size_t(w) * h) > (32u << 20))
    throw Error("limit", file.string() + ": material textures are limited to 4096x4096 and 32 "
                                         "million pixels in total");
  auto pixels = stbi_load_from_memory(data.data(), int(data.size()), &w, &h, nullptr, 4);
  if (!pixels)
    throw Error("asset_error", file.string() + ": image decode failed");
  Pixels image(w, h);
  std::copy_n(pixels, image.bytes.size(), image.bytes.data());
  stbi_image_free(pixels);
  return image;
}
} // namespace

Pixels loadPicture(const fs::path &file, int longSide) {
  size_t texels = 0;
  return loadImage(file, texels, longSide);
}

bool svgFile(const fs::path &file) {
  std::ifstream in(confine(file), std::ios::binary);
  std::vector<uint8_t> head(1024);
  in.read(reinterpret_cast<char *>(head.data()), std::streamsize(head.size()));
  head.resize(size_t(in.gcount()));
  return looksLikeSvg(file, head);
}

void checkMaterial(const Json &material, const std::string &path) {
  if (material.is_string()) {
    if (material.get_ref<const std::string &>().empty())
      fail(path, "expected a material.json path");
    return;
  }
  checkFields(material, path, true);
}

std::shared_ptr<const Model> applyMaterial(const Model &base, const Json &material,
                                           const fs::path &folder) {
  Json spec = material.is_string() ? Json{{"file", material}} : material;
  std::map<std::string, fs::path> images;
  Json merged = Json::object();
  if (auto file = spec.find("file"); file != spec.end()) {
    auto path = folder / file->get<std::string>();
    auto bytes = readAll(path, 1 << 20);
    Json loaded;
    try {
      loaded = Json::parse(bytes.begin(), bytes.end());
    } catch (const Json::parse_error &error) {
      throw Error("asset_error", path.string() + ": " + plain(error.what()));
    }
    checkFields(loaded, path.filename().string(), false);
    for (const auto &[key, value] : loaded.items()) {
      merged[key] = value;
      if (value.is_string())
        images[key] = path.parent_path() / value.get<std::string>();
    }
  }
  for (const auto &[key, value] : spec.items())
    if (key != "file") {
      merged[key] = value;
      if (value.is_string())
        images[key] = folder / value.get<std::string>();
    }
  auto model = std::make_shared<Model>(base);
  auto &m = *model;
  m.images.clear();
  size_t texels = 0;
  auto add = [&](Pixels image) {
    m.images.push_back(std::move(image));
    return int(m.images.size()) - 1;
  };
  int albedo = images.contains("albedo") ? add(loadImage(images["albedo"], texels)) : -1;
  int normal = images.contains("normal") ? add(loadImage(images["normal"], texels)) : -1;
  int metalRough = -1;
  bool metalMap = false;
  if (images.contains("arm")) { // Ambient occlusion, roughness, metalness: glTF's G and B
    metalRough = add(loadImage(images["arm"], texels));
    metalMap = true;
  } else if (images.contains("roughness_map") || images.contains("metallic_map")) {
    std::optional<Pixels> rough, metal;
    if (images.contains("roughness_map"))
      rough = loadImage(images["roughness_map"], texels);
    if (images.contains("metallic_map"))
      metal = loadImage(images["metallic_map"], texels);
    const Pixels &size = rough ? *rough : *metal;
    Pixels packed(size.width, size.height);
    for (int y = 0; y < size.height; y++)
      for (int x = 0; x < size.width; x++) {
        auto *p = packed.at(x, y);
        p[0] = 255;
        p[1] = rough ? rough->at(x, y)[0] : 255;
        p[2] = metal ? metal->at(x * metal->width / size.width, y * metal->height / size.height)[0]
                     : 255;
        p[3] = 255;
      }
    metalMap = bool(metal);
    metalRough = add(std::move(packed));
  }
  auto color = merged.value("color", Json::array({1, 1, 1}));
  for (auto &part : m.parts) {
    part.albedo = albedo;
    part.normal = normal;
    part.metalRough = metalRough;
    part.color = {color[0].get<float>(), color[1].get<float>(), color[2].get<float>()};
    part.opacity = 1;
    part.cutoff = -1;
    part.roughness = merged.value("roughness", 1.f);
    part.metallic = merged.value("metallic", metalMap ? 1.f : 0.f);
    part.strength = merged.value("normal_strength", 1.f);
  }
  if (auto tiling = merged.find("tiling"); tiling != merged.end()) {
    float u = (*tiling)[0].get<float>(), v = (*tiling)[1].get<float>();
    for (auto *list : {&m.vertices, &m.bind})
      for (auto &vertex : *list)
        vertex.u *= u, vertex.v *= v;
  }
  return model;
}

Json relocateMaterial(const Json &material, const fs::path &from, const fs::path &to) {
  auto move = [&](const Json &value) {
    fs::path path(value.get<std::string>());
    if (path.is_relative())
      path = (from / path).lexically_normal().lexically_proximate(to.lexically_normal());
    return Json(path.generic_string());
  };
  if (material.is_string())
    return move(material);
  Json out = material;
  for (auto &[key, value] : out.items())
    if (value.is_string())
      value = move(value);
  return out;
}

std::shared_ptr<const Panorama> loadPanorama(const fs::path &file) {
  auto data = readAll(file, 256u << 20);
  int w, h;
  if (!stbi_info_from_memory(data.data(), int(data.size()), &w, &h, nullptr) || w <= 0 || h <= 0)
    throw Error("asset_error", file.string() + ": expected a .hdr, PNG or JPEG panorama");
  if (std::abs(w - 2 * h) > w / 50)
    throw Error("asset_error", file.string() + ": an equirectangular sky is twice as wide as high");
  if (w > 4096)
    throw Error("limit", file.string() + ": skies are limited to 4096x2048 (use 1k to 4k)");
  float *pixels = stbi_loadf_from_memory(data.data(), int(data.size()), &w, &h, nullptr, 3);
  if (!pixels)
    throw Error("asset_error", file.string() + ": image decode failed");
  int factor = 1;
  while (w / factor > 2048)
    factor *= 2;
  auto sky = std::make_shared<Panorama>();
  sky->width = w / factor;
  sky->height = h / factor;
  sky->rgb.assign(size_t(sky->width) * sky->height * 3, 0);
  float area = 1.f / float(factor * factor);
  for (int y = 0; y < sky->height * factor; y++)
    for (int x = 0; x < sky->width * factor; x++)
      for (int c = 0; c < 3; c++) {
        float v = pixels[(size_t(y) * w + x) * 3 + c];
        v = std::isfinite(v) ? std::clamp(v, 0.f, 60000.f) : 0.f;
        sky->rgb[(size_t(y / factor) * sky->width + x / factor) * 3 + c] += v * area;
      }
  stbi_image_free(pixels);
  return sky;
}
} // namespace rylvo
