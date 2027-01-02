#include "world.hpp"
#include <algorithm>
#include <array>
#include <fstream>
#include <sstream>

namespace rylvo {
namespace fs = std::filesystem;
namespace {
[[noreturn]] void bad(const std::string &path, const std::string &message) {
  throw Error("invalid_field", path + ": " + message);
}
// name -> default, minimum, maximum
const std::map<std::string, std::array<float, 3>> fields = {{"exposure", {0, -5, 5}},
                                                            {"brightness", {0, -1, 1}},
                                                            {"contrast", {1, 0, 3}},
                                                            {"saturation", {1, 0, 3}},
                                                            {"vibrance", {0, -1, 1}},
                                                            {"gamma", {1, .2f, 5}},
                                                            {"temperature", {0, -1, 1}},
                                                            {"tint", {0, -1, 1}},
                                                            {"shadows", {0, -1, 1}},
                                                            {"highlights", {0, -1, 1}},
                                                            {"fade", {0, 0, 1}},
                                                            {"vignette", {0, 0, 1}},
                                                            {"grain", {0, 0, 1}},
                                                            {"sharpen", {0, 0, 2}},
                                                            {"chromatic", {0, 0, 1}},
                                                            {"bloom", {0, 0, 2}},
                                                            {"bloom_threshold", {.75f, 0, 1}},
                                                            {"bloom_radius", {1, .25f, 4}},
                                                            {"lut_strength", {1, 0, 1}}};
struct Preset {
  std::map<std::string, float> values;
  Vec shadow{1, 1, 1}, highlight{1, 1, 1};
};
const std::map<std::string, Preset> presets = {
    {"none", {}},
    {"cinematic",
     {{{"contrast", 1.15f}, {"saturation", .92f}, {"vignette", .25f}, {"bloom", .15f}},
      {.92f, 1, 1.08f},
      {1.06f, 1, .92f}}},
    {"vivid", {{{"contrast", 1.1f}, {"saturation", 1.3f}, {"vibrance", .3f}, {"sharpen", .3f}}}},
    {"warm", {{{"temperature", .35f}, {"saturation", 1.05f}}}},
    {"cold", {{{"temperature", -.35f}, {"saturation", .95f}}}},
    {"noir", {{{"saturation", 0}, {"contrast", 1.35f}, {"vignette", .45f}, {"grain", .12f}}}},
    {"vintage",
     {{{"fade", .15f},
       {"contrast", .9f},
       {"saturation", .8f},
       {"temperature", .15f},
       {"grain", .08f},
       {"vignette", .3f}},
      {1.02f, 1, .9f},
      {1.04f, 1, .94f}}},
    {"dreamy",
     {{{"bloom", .5f}, {"bloom_threshold", .6f}, {"contrast", .92f}, {"saturation", 1.05f}}}}};
std::string names() {
  std::string out;
  for (const auto &[name, range] : fields)
    out += (out.empty() ? "" : ", ") + name;
  return out;
}
} // namespace

bool gradeField(const std::string &name) { return fields.contains(name); }

float gradeNumber(const std::string &name, const Json &value, const std::string &path) {
  const auto &range = fields.at(name);
  if (!value.is_number() || value.get<double>() < range[1] || value.get<double>() > range[2])
    bad(path, "expected a number from " + std::to_string(range[1]).substr(0, 5) + " to " +
                  std::to_string(range[2]).substr(0, 5));
  return value.get<float>();
}

std::shared_ptr<const Lut> loadCube(const fs::path &file) {
  std::ifstream in(confine(file));
  if (!in)
    throw Error("not_found", "missing file " + file.lexically_normal().string());
  auto lut = std::make_shared<Lut>();
  Vec low{0, 0, 0}, high{1, 1, 1};
  std::string line;
  auto fail = [&](const std::string &message) {
    throw Error("asset_error", file.string() + ": " + message);
  };
  while (std::getline(in, line)) {
    if (auto hash = line.find('#'); hash != std::string::npos)
      line.resize(hash);
    std::istringstream words(line);
    std::string first;
    if (!(words >> first))
      continue;
    if (first == "TITLE")
      continue;
    if (first == "LUT_1D_SIZE")
      fail("1D LUTs are not supported; use a 3D .cube");
    if (first == "LUT_3D_SIZE") {
      if (!(words >> lut->size) || lut->size < 2 || lut->size > 65)
        fail("LUT_3D_SIZE must be 2 to 65");
      lut->rgb.reserve(size_t(lut->size) * lut->size * lut->size * 3);
      continue;
    }
    if (first == "DOMAIN_MIN" || first == "DOMAIN_MAX") {
      Vec &v = first == "DOMAIN_MIN" ? low : high;
      if (!(words >> v.x >> v.y >> v.z))
        fail("expected three numbers after " + first);
      continue;
    }
    float g = 0, b = 0;
    char *end = nullptr;
    float r = std::strtof(first.c_str(), &end);
    if (end == first.c_str() || !(words >> g >> b))
      fail("unexpected line: " + line.substr(0, 40));
    if (!lut->size)
      fail("data before LUT_3D_SIZE");
    if (lut->rgb.size() >= size_t(lut->size) * lut->size * lut->size * 3)
      fail("more entries than LUT_3D_SIZE^3");
    lut->rgb.insert(lut->rgb.end(), {r, g, b});
  }
  if (!lut->size || lut->rgb.size() != size_t(lut->size) * lut->size * lut->size * 3)
    fail("expected LUT_3D_SIZE and size^3 entries");
  if (high.x <= low.x || high.y <= low.y || high.z <= low.z)
    fail("DOMAIN_MAX must exceed DOMAIN_MIN");
  lut->low = low;
  lut->high = high;
  return lut;
}

Grade parseGrade(const Json &j, const fs::path &folder, const Grade *cache) {
  Grade g;
  if (!j.is_object())
    bad("grade", "expected an object");
  g.source = j;
  const Preset *preset = &presets.at("none");
  if (auto p = j.find("preset"); p != j.end()) {
    if (!p->is_string() || !presets.contains(p->get<std::string>())) {
      std::string list;
      for (const auto &[name, value] : presets)
        list += (list.empty() ? "" : ", ") + name;
      bad("grade.preset", "expected one of " + list);
    }
    preset = &presets.at(p->get<std::string>());
  }
  for (const auto &[name, range] : fields)
    g.base[name] = range[0];
  for (const auto &[name, value] : preset->values)
    g.base[name] = value;
  g.shadowTint = preset->shadow;
  g.highlightTint = preset->highlight;
  for (const auto &[key, value] : j.items()) {
    auto path = "grade." + key;
    if (key == "preset")
      continue;
    if (key == "shadow_tint" || key == "highlight_tint") {
      if (!value.is_array() || value.size() != 3 ||
          !std::all_of(value.begin(), value.end(), [](const Json &c) {
            return c.is_number() && c.get<double>() >= 0 && c.get<double>() <= 2;
          }))
        bad(path, "expected [r, g, b] multipliers from 0 to 2 ([1, 1, 1] is neutral)");
      Vec v{value[0].get<float>(), value[1].get<float>(), value[2].get<float>()};
      (key == "shadow_tint" ? g.shadowTint : g.highlightTint) = v;
    } else if (key == "lut") {
      if (!value.is_string() || value.get_ref<const std::string &>().empty())
        bad(path, "expected a .cube file path");
      if (cache && cache->lut && cache->source.value("lut", Json()) == value)
        g.lut = cache->lut;
      else
        try {
          g.lut = loadCube(folder / value.get<std::string>());
        } catch (const Error &error) {
          throw Error(error.code, path + ": " + error.what());
        }
    } else if (gradeField(key))
      g.base[key] = gradeNumber(key, value, path);
    else
      bad(path,
          "unknown grade field; expected preset, lut, shadow_tint, highlight_tint, " + names());
  }
  g.values = g.base;
  return g;
}
} // namespace rylvo
