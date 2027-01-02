#include "hud.hpp"
#include <functional>
#include "expr.hpp"
#include "material.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <mutex>
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include <stb_truetype.h>

namespace rylvo {
namespace fs = std::filesystem;
namespace {
const unsigned char rubikData[] = {
#include "fonts/rubik.inc"
};
const unsigned char russoData[] = {
#include "fonts/russo.inc"
};
[[noreturn]] void bad(const std::string &path, const std::string &message) {
  throw Error("invalid_field", path + ": " + message);
}
std::shared_ptr<Font> bake(const unsigned char *data, size_t size, const std::string &name) {
  stbtt_fontinfo info;
  if (size < 12 || !stbtt_InitFont(&info, data, stbtt_GetFontOffsetForIndex(data, 0)))
    throw Error("asset_error", name + ": not a TrueType/OpenType font");
  auto font = std::make_shared<Font>();
  float scale = stbtt_ScaleForPixelHeight(&info, font->base);
  int ascent, descent, gap;
  stbtt_GetFontVMetrics(&info, &ascent, &descent, &gap);
  font->ascent = ascent * scale, font->descent = descent * scale, font->gap = gap * scale;
  std::vector<uint32_t> wanted;
  for (uint32_t c = 0x20; c < 0x7f; c++)
    wanted.push_back(c);
  for (uint32_t c = 0xa0; c <= 0xff; c++)
    wanted.push_back(c);
  for (uint32_t c = 0x400; c <= 0x45f; c++)
    wanted.push_back(c);
  for (uint32_t c : {0x2013u, 0x2014u, 0x2022u, 0x2026u, 0x2190u, 0x2191u, 0x2192u, 0x2193u,
                     0x2605u, 0x2606u, 0x2665u, 0x20acu, 0x2116u, 0x00d7u})
    wanted.push_back(c);
  struct Bitmap {
    uint32_t c;
    int w, h, x, y;
    unsigned char *pixels;
  };
  std::vector<Bitmap> bitmaps;
  int pad = int(font->spread);
  for (uint32_t c : wanted) {
    int index = stbtt_FindGlyphIndex(&info, int(c));
    if (!index && c != 0x20)
      continue;
    int w = 0, h = 0, x = 0, y = 0;
    unsigned char *pixels =
        stbtt_GetGlyphSDF(&info, scale, index, pad, 128, 128.f / font->spread, &w, &h, &x, &y);
    int advance, bearing;
    stbtt_GetGlyphHMetrics(&info, index, &advance, &bearing);
    font->glyphs[c] = {0, 0, 0, 0, float(x), float(y), float(w), float(h), advance * scale};
    if (pixels)
      bitmaps.push_back({c, w, h, 0, 0, pixels});
  }
  // Shelf packing into a 1024-wide atlas.
  std::sort(bitmaps.begin(), bitmaps.end(),
            [](const Bitmap &a, const Bitmap &b) { return a.h > b.h; });
  int width = 1024, x = 1, y = 1, shelf = 0;
  for (auto &b : bitmaps) {
    if (x + b.w + 1 > width)
      x = 1, y += shelf + 1, shelf = 0;
    b.x = x, b.y = y;
    x += b.w + 1;
    shelf = std::max(shelf, b.h);
  }
  int height = 64;
  while (height < y + shelf + 1)
    height *= 2;
  font->atlas = Pixels(width, height);
  std::fill(font->atlas.bytes.begin(), font->atlas.bytes.end(), 0);
  for (auto &b : bitmaps) {
    for (int row = 0; row < b.h; row++)
      for (int col = 0; col < b.w; col++) {
        auto *p = font->atlas.at(b.x + col, b.y + row);
        p[0] = p[1] = p[2] = b.pixels[row * b.w + col];
        p[3] = 255;
      }
    auto &g = font->glyphs[b.c];
    g.u0 = float(b.x) / width, g.v0 = float(b.y) / height;
    g.u1 = float(b.x + b.w) / width, g.v1 = float(b.y + b.h) / height;
    stbtt_FreeSDF(b.pixels, nullptr);
  }
  return font;
}
} // namespace

std::vector<uint32_t> codepoints(const std::string &s) {
  std::vector<uint32_t> out;
  for (size_t i = 0; i < s.size();) {
    unsigned char c = s[i];
    int extra = c < 0x80 ? 0 : c < 0xe0 ? 1 : c < 0xf0 ? 2 : 3;
    uint32_t cp = extra == 0 ? c : extra == 1 ? c & 0x1f : extra == 2 ? c & 0x0f : c & 0x07;
    for (int k = 1; k <= extra && i + size_t(k) < s.size(); k++)
      cp = cp << 6 | (uint8_t(s[i + size_t(k)]) & 0x3f);
    out.push_back(cp);
    i += size_t(extra) + 1;
  }
  return out;
}

float Font::width(const std::string &text, float size) const {
  float widest = 0, line = 0;
  for (uint32_t c : codepoints(text)) {
    if (c == '\n') {
      widest = std::max(widest, line), line = 0;
      continue;
    }
    auto it = glyphs.find(c);
    line += (it == glyphs.end() ? glyphs.at('?').advance : it->second.advance) * size / base;
  }
  return std::max(widest, line);
}

const Font &builtinFont(const std::string &name) {
  static std::mutex lock;
  static std::shared_ptr<Font> body, display;
  std::lock_guard guard(lock);
  auto &font = name == "display" ? display : body;
  if (!font)
    font = name == "display" ? bake(russoData, sizeof(russoData), "Russo One")
                             : bake(rubikData, sizeof(rubikData), "Rubik");
  return *font;
}

std::shared_ptr<const Font> loadFont(const fs::path &file) {
  std::ifstream in(confine(file), std::ios::binary);
  if (!in)
    throw Error("not_found", "missing file " + file.lexically_normal().string());
  auto data = std::make_shared<std::vector<unsigned char>>((std::istreambuf_iterator<char>(in)),
                                                           std::istreambuf_iterator<char>());
  if (data->size() > (16u << 20))
    throw Error("limit", file.string() + ": fonts are limited to 16 MiB");
  return bake(data->data(), data->size(), file.string());
}

// ------------------------------------------------------------------ scene field

namespace {
const std::vector<std::string> anchors = {"top_left",    "top",    "top_right",
                                          "left",        "center", "right",
                                          "bottom_left", "bottom", "bottom_right"};
const std::vector<std::string> types = {"text",     "bar",       "image", "panel",  "button",
                                        "joystick", "crosshair", "row",   "column", "grid"};
bool container(const std::string &type) {
  return type == "row" || type == "column" || type == "grid";
}
HudStyle theme(const std::string &name) {
  HudStyle s;
  if (name == "scifi") {
    s.text = {.8f, 1, 1, 1}, s.accent = {.2f, .95f, 1, 1}, s.background = {.02f, .08f, .12f, .6f};
    s.border = {.2f, .95f, 1, .9f}, s.borderWidth = 2, s.radius = 3, s.font = "display",
    s.shadow = .2f;
  } else if (name == "fantasy") {
    s.text = {1, .93f, .8f, 1}, s.accent = {.95f, .75f, .3f, 1},
    s.background = {.22f, .13f, .06f, .78f};
    s.border = {.65f, .48f, .2f, 1}, s.borderWidth = 3, s.radius = 8, s.shadow = .4f,
    s.outline = .08f;
    s.outlineColor = {.15f, .08f, .02f, 1};
  } else if (name == "cartoon") {
    s.text = {1, 1, 1, 1}, s.accent = {1, .55f, .1f, 1}, s.background = {1, 1, 1, .92f};
    s.border = {.13f, .13f, .2f, 1}, s.borderWidth = 4, s.radius = 20, s.font = "display",
    s.shadow = .5f, s.outline = .14f, s.outlineColor = {.13f, .13f, .2f, 1},
    s.fill = {.3f, .8f, .3f, 1};
    s.weight = .03f;
  } else if (name == "minimal") {
    s.background = {0, 0, 0, 0}, s.border = {1, 1, 1, .6f}, s.borderWidth = 0, s.radius = 4,
    s.shadow = .6f;
  }
  return s;
}
std::array<float, 4> colour(const Json &v, const std::string &path) {
  if (!v.is_array() || (v.size() != 3 && v.size() != 4) ||
      !std::all_of(v.begin(), v.end(),
                   [](const Json &c) { return c.is_number() && c >= 0 && c <= 1; }))
    bad(path, "expected [r, g, b] or [r, g, b, a] from 0 to 1");
  return {v[0].get<float>(), v[1].get<float>(), v[2].get<float>(),
          v.size() == 4 ? v[3].get<float>() : 1.f};
}
float number(const Json &j, const char *key, float fallback, float lo, float hi,
             const std::string &path) {
  auto it = j.find(key);
  if (it == j.end())
    return fallback;
  if (!it->is_number() || *it < lo || *it > hi) {
    char text[96];
    std::snprintf(text, sizeof(text), "expected a number from %g to %g", lo, hi);
    bad(path + "." + key, text);
  }
  return it->get<float>();
}
void applyStyle(HudStyle &s, const Json &j, const std::string &path, bool element) {
  for (const auto &[key, v] : j.items()) {
    auto at = path + "." + key;
    if (key == "text_color")
      s.text = colour(v, at);
    else if (key == "accent")
      s.accent = colour(v, at);
    else if (key == "background")
      s.background = colour(v, at);
    else if (key == "border_color")
      s.border = colour(v, at);
    else if (key == "fill")
      s.fill = colour(v, at);
    else if (key == "outline_color")
      s.outlineColor = colour(v, at);
    else if (key == "border_width")
      s.borderWidth = number(j, "border_width", 0, 0, 40, path);
    else if (key == "radius")
      s.radius = number(j, "radius", 0, 0, 500, path);
    else if (key == "shadow")
      s.shadow = number(j, "shadow", 0, 0, 1, path);
    else if (key == "outline")
      s.outline = number(j, "outline", 0, 0, .3f, path);
    else if (key == "weight")
      s.weight = number(j, "weight", 0, -.2f, .2f, path);
    else if (key == "font") {
      if (!v.is_string() || v.get_ref<const std::string &>().empty())
        bad(at, "expected body, display or a .ttf/.otf path");
      s.font = v.get<std::string>();
    } else if (!element)
      bad(at, "unknown style field; expected text_color, accent, background, border_color, fill, "
              "outline_color, border_width, radius, shadow, outline, weight or font");
  }
}
} // namespace

Hud parseHud(const Json &j, const fs::path &folder, const Hud *cache) {
  if (!j.is_object())
    bad("hud", "expected an object");
  Hud h;
  h.source = j;
  for (const auto &[key, v] : j.items())
    if (key != "theme" && key != "style" && key != "safe_area" && key != "elements")
      bad("hud." + key, "unknown field; expected theme, style, safe_area, elements");
  if (auto t = j.find("theme"); t != j.end()) {
    static const std::vector<std::string> themes = {"clean", "scifi", "fantasy", "cartoon",
                                                    "minimal"};
    if (!t->is_string() ||
        std::find(themes.begin(), themes.end(), t->get<std::string>()) == themes.end())
      bad("hud.theme", "expected clean, scifi, fantasy, cartoon or minimal");
    h.theme = t->get<std::string>();
  }
  h.style = theme(h.theme);
  if (auto s = j.find("style"); s != j.end()) {
    if (!s->is_object())
      bad("hud.style", "expected an object");
    applyStyle(h.style, *s, "hud.style", false);
  }
  h.safe = number(j, "safe_area", 24, 0, 200, "hud");
  auto fonts = [&](const std::string &name, const std::string &path) {
    if (name == "body" || name == "display" || h.fonts.contains(name))
      return;
    if (cache && cache->fonts.contains(name))
      h.fonts[name] = cache->fonts.at(name);
    else
      try {
        h.fonts[name] = loadFont(folder / name);
      } catch (const Error &error) {
        throw Error(error.code, path + ": " + error.what());
      }
  };
  fonts(h.style.font, "hud.style.font");
  const auto &elements = j.contains("elements") ? j["elements"] : Json::object();
  if (!elements.is_object() || elements.size() > 256)
    bad("hud.elements", "expected up to 256 elements by name");
  for (const auto &[name, v] : elements.items()) {
    auto path = "hud.elements." + name;
    if (!v.is_object())
      bad(path, "expected an element object");
    HudElement e;
    e.name = name;
    auto type = v.find("type");
    if (type == v.end() || !type->is_string() ||
        std::find(types.begin(), types.end(), type->get<std::string>()) == types.end())
      bad(path + ".type",
          "expected text, bar, image, panel, button, joystick, crosshair, or a container: row, "
          "column, grid");
    e.type = type->get<std::string>();
    static const std::vector<std::string> common = {
        "type",     "anchor",        "offset",       "layer",  "visible",    "opacity",
        "width",    "height",        "size",         "text",   "align",      "panel",
        "value",    "max",           "label",        "file",   "action",     "action_x",
        "action_y", "shape",         "text_color",   "accent", "background", "border_color",
        "fill",     "outline_color", "border_width", "radius", "shadow",     "outline",
        "weight",   "font",          "icon",         "tint",   "in",         "order",
        "gap",      "padding",       "columns"};
    for (const auto &[key, value] : v.items())
      if (std::find(common.begin(), common.end(), key) == common.end())
        bad(path + "." + key, "unknown field");
    e.style = h.style;
    applyStyle(e.style, v, path, true);
    fonts(e.style.font, path + ".font");
    if (auto a = v.find("anchor"); a != v.end()) {
      auto it = a->is_string() ? std::find(anchors.begin(), anchors.end(), a->get<std::string>())
                               : anchors.end();
      if (it == anchors.end())
        bad(path + ".anchor",
            "expected top_left, top, top_right, left, center, right, bottom_left, "
            "bottom or bottom_right");
      e.anchor = int(it - anchors.begin());
      e.anchored = true;
    } else
      e.anchor = e.type == "crosshair" ? 4 : e.type == "joystick" ? 6 : e.type == "button" ? 8 : 0;
    if (auto o = v.find("offset"); o != v.end()) {
      if (!o->is_array() || o->size() != 2 || !(*o)[0].is_number() || !(*o)[1].is_number() ||
          std::abs((*o)[0].get<double>()) > 10000 || std::abs((*o)[1].get<double>()) > 10000)
        bad(path + ".offset", "expected [x, y] in HUD pixels (1080 tall), x right, y down");
      e.offsetX = (*o)[0].get<float>(), e.offsetY = (*o)[1].get<float>();
    }
    e.layer = int(number(v, "layer", 0, -100, 100, path));
    e.opacity = number(v, "opacity", 1, 0, 1, path);
    if (auto vis = v.find("visible"); vis != v.end()) {
      if (vis->is_boolean())
        e.visible = vis->get<bool>() ? "1" : "0";
      else if (vis->is_string())
        e.visible = vis->get<std::string>();
      else
        bad(path + ".visible", "expected true, false or a {template}");
    }
    e.size = number(v, "size", e.type == "crosshair" ? 28 : 36, 4, 400, path);
    float defW = e.type == "bar" ? 320 : e.type == "panel" ? 360 : e.type == "image" ? 0 : 0;
    float defH = e.type == "bar" ? 24 : e.type == "panel" ? 120 : 0;
    e.width = number(v, "width", defW, 0, 8000, path);
    e.height = number(v, "height", defH, 0, 8000, path);
    auto string = [&](const char *key, std::string &out) {
      if (auto it = v.find(key); it != v.end()) {
        if (!it->is_string())
          bad(path + "." + key, "expected a string");
        out = it->get<std::string>();
      }
    };
    string("text", e.text);
    string("label", e.label);
    string("action", e.action);
    string("action_x", e.actionX);
    string("action_y", e.actionY);
    string("icon", e.icon);
    if (auto t = v.find("tint"); t != v.end())
      e.tint = colour(*t, path + ".tint");
    if (auto a = v.find("align"); a != v.end()) {
      if (container(e.type)) { // Across the container: start, center, end (or stretch)
        static const std::map<std::string, std::string> ways = {
            {"start", "start"}, {"left", "start"}, {"top", "start"},  {"center", "center"},
            {"end", "end"},     {"right", "end"},  {"bottom", "end"}, {"stretch", "stretch"}};
        auto it = a->is_string() ? ways.find(a->get<std::string>()) : ways.end();
        if (it == ways.end())
          bad(path + ".align", "expected start, center, end or stretch (left/top, right/bottom)");
        e.align = it->second;
      } else {
        if (*a != "left" && *a != "center" && *a != "right")
          bad(path + ".align", "expected left, center or right");
        e.align = a->get<std::string>();
      }
    } else if (container(e.type))
      e.align = "start";
    string("in", e.in);
    e.order = number(v, "order", 0, -1e6f, 1e6f, path);
    e.gap = number(v, "gap", 12, 0, 2000, path);
    e.padding = number(v, "padding", container(e.type) && e.panel ? 16 : 0, 0, 2000, path);
    e.columns = int(number(v, "columns", 2, 1, 32, path));
    for (auto key : {"gap", "padding", "columns"})
      if (v.contains(key) && !container(e.type))
        bad(path + "." + key, "only containers (row, column, grid) take " + std::string(key));
    if (v.contains("columns") && e.type != "grid")
      bad(path + ".columns", "only a grid has columns");
    if (auto p = v.find("panel"); p != v.end()) {
      if (!p->is_boolean())
        bad(path + ".panel", "expected true or false");
      e.panel = p->get<bool>();
    }
    if (container(e.type) && v.contains("padding") == false && e.panel)
      e.padding = 16; // A framed container keeps its contents off the frame
    if (auto val = v.find("value"); val != v.end()) {
      if (val->is_number())
        e.value = std::to_string(val->get<double>());
      else if (val->is_string())
        e.value = val->get<std::string>();
      else
        bad(path + ".value", "expected a number or a {template}");
    }
    e.max = number(v, "max", 100, 1e-6f, 1e9f, path);
    if (auto s = v.find("shape"); s != v.end()) {
      if (*s != "dot" && *s != "cross" && *s != "circle")
        bad(path + ".shape", "expected dot, cross or circle");
      e.shape = s->get<std::string>();
    }
    if (e.type == "text" && e.text.empty())
      bad(path + ".text", "required for text");
    if (e.type == "button" && e.action.empty())
      bad(path + ".action", "required for a button: the control action it holds");
    if (e.type == "joystick") {
      if (e.actionX.empty())
        e.actionX = "move_x";
      if (e.actionY.empty())
        e.actionY = "move_y";
    }
    if (e.type == "bar" && e.value.empty())
      bad(path + ".value", "required for a bar: a number or {id.meta.key}");
    // Pictures: PNG and JPEG as they are; SVG rasterized at twice the drawn size (sharp up to
    // 2160p), so one SVG used at two sizes gets two entries.
    auto picture = [&](const std::string &file, int longSide, const std::string &where) {
      bool vector = svgFile(folder / file);
      std::string key = vector ? file + "#" + std::to_string(longSide) : file;
      if (h.images.contains(key))
        return key;
      if (cache && cache->images.contains(key))
        h.images[key] = cache->images.at(key);
      else
        try {
          h.images[key] = std::make_shared<Pixels>(loadPicture(folder / file, longSide));
        } catch (const Error &error) {
          throw Error(error.code, where + ": " + error.what());
        }
      return key;
    };
    if (e.type == "image") {
      if (auto f = v.find("file"); f == v.end() || !f->is_string())
        bad(path + ".file", "required for an image: a PNG, JPEG or SVG path");
      e.file = v["file"].get<std::string>();
      auto probe = picture(e.file, 256, path + ".file"); // Its shape decides the missing side
      const auto &img = *h.images.at(probe);
      if (e.width == 0 && e.height == 0)
        e.width = 160;
      if (e.width == 0)
        e.width = e.height * float(img.width) / float(img.height);
      if (e.height == 0)
        e.height = e.width * float(img.height) / float(img.width);
      e.imageKey = picture(e.file, int(std::ceil(2 * std::max(e.width, e.height))), path + ".file");
      if (e.imageKey != probe && probe.find('#') != std::string::npos)
        h.images.erase(probe);
    }
    if (e.type == "button" || e.type == "joystick") { // Round: one given side sizes the other
      float side = e.type == "button" ? 120 : 240;
      if (e.width == 0 && e.height == 0)
        e.width = e.height = side;
      else if (e.width == 0)
        e.width = e.height;
      else if (e.height == 0)
        e.height = e.width;
    }
    if (!e.icon.empty()) {
      if (e.type != "button")
        bad(path + ".icon", "icons go on buttons; use an image element elsewhere");
      e.iconKey =
          picture(e.icon, int(std::ceil(2 * .62f * std::max(e.width, e.height))), path + ".icon");
    }
    h.elements.push_back(std::move(e));
  }
  // Containers: every "in" names a container, without circles, at most 8 deep; elements in a
  // container are placed by it, so they take no anchor.
  std::map<std::string, const HudElement *> byName;
  for (const auto &e : h.elements)
    byName[e.name] = &e;
  for (const auto &e : h.elements) {
    if (e.in.empty())
      continue;
    auto path = "hud.elements." + e.name;
    auto it = byName.find(e.in);
    if (it == byName.end() || !container(it->second->type))
      bad(path + ".in", "expected the name of a row, column or grid element");
    if (e.anchored)
      bad(path + ".anchor", "elements in a container are placed by it; use offset to nudge");
    int depth = 0;
    for (auto at = it->second; at; at = at->in.empty() ? nullptr : byName.at(at->in))
      if (++depth > 8 || at == &e)
        bad(path + ".in", "containers nest at most 8 deep and not in a circle");
  }
  std::stable_sort(h.elements.begin(), h.elements.end(),
                   [](const HudElement &a, const HudElement &b) { return a.layer < b.layer; });
  return h;
}

// ------------------------------------------------------------------ text and layout

namespace {
std::string format(double v) {
  if (std::abs(v - std::round(v)) < 1e-9 && std::abs(v) < 1e15)
    return std::to_string((long long)std::llround(v));
  char text[32];
  std::snprintf(text, sizeof(text), "%.2f", v);
  std::string s = text;
  while (!s.empty() && s.back() == '0')
    s.pop_back();
  if (!s.empty() && s.back() == '.')
    s.pop_back();
  return s;
}
std::optional<std::string> lookup(const World &w, const std::string &path) {
  if (path == "tick")
    return std::to_string(w.tick);
  if (path == "time") {
    int seconds = int(w.tick / 60);
    char text[16];
    std::snprintf(text, sizeof(text), "%d:%02d", seconds / 60, seconds % 60);
    return std::string(text);
  }
  if (path == "seconds")
    return format(w.tick / 60.0);
  // The longest id that exists: parts are OWNER.PART ({torch.flame.position.y}).
  auto it = w.entities.end();
  auto dot = std::string::npos;
  for (auto d = path.rfind('.'); d != std::string::npos && d > 0; d = path.rfind('.', d - 1))
    if (auto found = w.entities.find(path.substr(0, d)); found != w.entities.end()) {
      it = found, dot = d;
      break;
    }
  if (it == w.entities.end())
    return std::nullopt;
  const auto &e = it->second;
  auto rest = path.substr(dot + 1);
  auto vec = [&](Vec v, const std::string &axis) -> std::optional<std::string> {
    if (axis == "x")
      return format(v.x);
    if (axis == "y")
      return format(v.y);
    if (axis == "z")
      return format(v.z);
    return std::nullopt;
  };
  if (rest.rfind("position.", 0) == 0)
    return vec(e.position, rest.substr(9));
  if (rest.rfind("velocity.", 0) == 0)
    return vec(e.velocity, rest.substr(9));
  if (rest == "speed")
    return format(std::sqrt(e.velocity.x * e.velocity.x + e.velocity.y * e.velocity.y +
                            e.velocity.z * e.velocity.z));
  if (rest.rfind("meta.", 0) == 0) {
    const Json *node = &e.meta;
    std::string key = rest.substr(5);
    size_t start = 0;
    while (node && node->is_object()) {
      auto next = key.find('.', start);
      auto part = key.substr(start, next == std::string::npos ? std::string::npos : next - start);
      auto found = node->find(part);
      if (found == node->end())
        return std::nullopt;
      node = &*found;
      if (next == std::string::npos)
        break;
      start = next + 1;
    }
    if (!node)
      return std::nullopt;
    if (node->is_string())
      return node->get<std::string>();
    if (node->is_number())
      return format(node->get<double>());
    if (node->is_boolean())
      return std::string(node->get<bool>() ? "true" : "false");
    return node->dump();
  }
  return std::nullopt;
}
bool truthy(const std::string &s) {
  return !(s.empty() || s == "0" || s == "false" || s == "null" || s == "no");
}
} // namespace

std::string resolveText(const World &world, const std::string &text) {
  std::string out;
  for (size_t i = 0; i < text.size();) {
    if (text[i] == '{') {
      auto end = text.find('}', i);
      if (end != std::string::npos) {
        auto token = text.substr(i + 1, end - i - 1);
        std::string fallback;
        if (auto bar = token.find('|'); bar != std::string::npos)
          fallback = token.substr(bar + 1), token = token.substr(0, bar);
        // A variable, then a field (tick, time as m:ss, id.meta.key...), then an expression.
        if (auto var = world.vars.find(token); var != world.vars.end())
          out += display(var->second);
        else if (auto found = lookup(world, token))
          out += *found;
        else
          try {
            auto value = evaluate(token, world);
            out += value.is_null() ? fallback : display(value);
          } catch (const std::exception &) {
            out += fallback;
          }
        i = end + 1;
        continue;
      }
    }
    out += text[i++];
  }
  return out;
}

std::vector<HudItem> layoutHud(const World &world, int width, int height) {
  std::vector<HudItem> items;
  const auto &hud = world.hud;
  if (hud.source.is_null())
    return items;
  float scale = float(height) / 1080.f;
  float W = float(width) / scale, H = 1080, safe = hud.safe;
  // First every visible element with its own size (HUD units); a hidden container hides all in it.
  std::map<std::string, const HudElement *> byName;
  for (const auto &e : hud.elements)
    byName[e.name] = &e;
  std::map<std::string, bool> shown;
  std::function<bool(const HudElement &)> visible = [&](const HudElement &e) {
    if (auto it = shown.find(e.name); it != shown.end())
      return it->second;
    bool yes = (e.visible.empty() || truthy(resolveText(world, e.visible))) &&
               (e.in.empty() || visible(*byName.at(e.in)));
    return shown[e.name] = yes;
  };
  std::map<std::string, HudItem> made;
  std::map<std::string, std::vector<const HudElement *>> inside; // Container -> its elements
  for (const auto &e : hud.elements) {
    if (!visible(e))
      continue;
    HudItem item;
    item.name = e.name, item.type = e.type, item.scale = scale, item.element = &e;
    float w = e.width, h = e.height;
    const Font &font = e.style.font == "body" || e.style.font == "display"
                           ? builtinFont(e.style.font)
                           : *hud.fonts.at(e.style.font);
    if (e.type == "text") {
      item.text = resolveText(world, e.text);
      float pad = e.panel ? e.size * .4f : 0;
      if (w == 0)
        w = font.width(item.text, e.size) + 2 * pad;
      if (h == 0) {
        int lines = 1 + int(std::count(item.text.begin(), item.text.end(), '\n'));
        h = font.lineHeight(e.size) * float(lines) + 2 * pad;
      }
    } else if (e.type == "crosshair") {
      w = h = e.size;
    }
    if (e.type == "bar" || !e.label.empty())
      item.text = resolveText(world, e.label);
    if (e.type == "bar") {
      char *end = nullptr;
      auto resolved = resolveText(world, e.value);
      item.value = std::strtod(resolved.c_str(), &end);
      if (end == resolved.c_str())
        item.value = 0;
      item.max = e.max;
    }
    if (e.type == "button") {
      auto held = world.controls.held.find(e.action);
      item.pressed = held != world.controls.held.end() && std::abs(held->second) > .5f;
    }
    if (e.type == "joystick") {
      auto get = [&](const std::string &a) {
        auto it = world.controls.held.find(a);
        return it == world.controls.held.end() ? 0.f : it->second;
      };
      item.knobX = get(e.actionX), item.knobY = -get(e.actionY);
    }
    item.w = w, item.h = h; // HUD units until the end
    made[e.name] = item;
    if (!e.in.empty())
      inside[e.in].push_back(&e);
  }
  for (auto &[name, list] : inside)
    std::stable_sort(list.begin(), list.end(), [](const HudElement *a, const HudElement *b) {
      return a->order != b->order ? a->order < b->order : a->name < b->name;
    });
  // Containers fit their elements (their own width and height, when given, are the least size).
  std::function<void(const std::string &)> measure = [&](const std::string &name) {
    auto &item = made.at(name);
    const auto &e = *item.element;
    if (!container(e.type))
      return;
    const auto &list = inside[name];
    float main = 0, cross = 0, cellW = 0, cellH = 0;
    for (const auto *child : list) {
      measure(child->name);
      const auto &c = made.at(child->name);
      cellW = std::max(cellW, c.w), cellH = std::max(cellH, c.h);
      if (e.type == "column")
        main += c.h, cross = std::max(cross, c.w);
      else if (e.type == "row")
        main += c.w, cross = std::max(cross, c.h);
    }
    float gaps = list.empty() ? 0 : e.gap * float(list.size() - 1);
    float w = 0, h = 0;
    if (e.type == "column")
      w = cross, h = main + gaps;
    else if (e.type == "row")
      w = main + gaps, h = cross;
    else {
      int cols = std::min<int>(e.columns, std::max<int>(1, int(list.size())));
      int rows = (int(list.size()) + e.columns - 1) / e.columns;
      w = list.empty() ? 0 : cellW * float(cols) + e.gap * float(cols - 1);
      h = list.empty() ? 0 : cellH * float(rows) + e.gap * float(std::max(rows - 1, 0));
    }
    item.w = std::max(e.width, w + 2 * e.padding);
    item.h = std::max(e.height, h + 2 * e.padding);
  };
  // Then places: top-level elements at their anchors, the rest inside their containers.
  std::function<void(const std::string &, float, float)> place = [&](const std::string &name,
                                                                     float x, float y) {
    auto &item = made.at(name);
    const auto &e = *item.element;
    item.x = x + e.offsetX, item.y = y + e.offsetY;
    if (!container(e.type))
      return;
    const auto &list = inside[name];
    float innerW = item.w - 2 * e.padding, innerH = item.h - 2 * e.padding;
    float left = item.x + e.padding, top = item.y + e.padding;
    auto across = [&](float room, float size) {
      return e.align == "center" ? (room - size) / 2 : e.align == "end" ? room - size : 0.f;
    };
    float cellW = 0, cellH = 0;
    for (const auto *child : list)
      cellW = std::max(cellW, made.at(child->name).w),
      cellH = std::max(cellH, made.at(child->name).h);
    float cursor = 0;
    for (size_t i = 0; i < list.size(); i++) {
      auto &c = made.at(list[i]->name);
      if (e.type == "column") {
        if (e.align == "stretch")
          c.w = innerW;
        place(c.name, left + across(innerW, c.w), top + cursor);
        cursor += c.h + e.gap;
      } else if (e.type == "row") {
        if (e.align == "stretch")
          c.h = innerH;
        place(c.name, left + cursor, top + across(innerH, c.h));
        cursor += c.w + e.gap;
      } else {
        int col = int(i) % e.columns, row = int(i) / e.columns;
        if (e.align == "stretch")
          c.w = cellW, c.h = cellH;
        place(c.name, left + float(col) * (cellW + e.gap) + across(cellW, c.w),
              top + float(row) * (cellH + e.gap) + across(cellH, c.h));
      }
    }
  };
  for (const auto &e : hud.elements) {
    if (!made.contains(e.name) || !e.in.empty())
      continue;
    measure(e.name);
    const auto &item = made.at(e.name);
    float w = item.w, h = item.h;
    int col = e.anchor % 3, row = e.anchor / 3;
    float ax = col == 0 ? safe : col == 1 ? W / 2 : W - safe;
    float ay = row == 0 ? safe : row == 1 ? H / 2 : H - safe;
    place(e.name,
          col == 0   ? ax
          : col == 1 ? ax - w / 2
                     : ax - w,
          row == 0   ? ay
          : row == 1 ? ay - h / 2
                     : ay - h);
  }
  // Drawn by layer, containers before what they hold, then in name order.
  std::map<std::string, int> depth;
  for (const auto &e : hud.elements) {
    int d = 0;
    for (auto at = &e; !at->in.empty(); at = byName.at(at->in))
      d++;
    depth[e.name] = d;
  }
  for (const auto &e : hud.elements)
    if (auto it = made.find(e.name); it != made.end()) {
      auto item = it->second;
      item.x *= scale, item.y *= scale, item.w *= scale, item.h *= scale;
      items.push_back(std::move(item));
    }
  std::stable_sort(items.begin(), items.end(), [&](const HudItem &a, const HudItem &b) {
    if (a.element->layer != b.element->layer)
      return a.element->layer < b.element->layer;
    return depth[a.name] < depth[b.name];
  });
  return items;
}

std::optional<HudTouch> touchHud(const World &world, int width, int height, float x, float y) {
  auto items = layoutHud(world, width, height);
  for (auto it = items.rbegin(); it != items.rend(); ++it) {
    if (it->type != "button" && it->type != "joystick")
      continue;
    float cx = it->x + it->w / 2, cy = it->y + it->h / 2, r = std::max(it->w, it->h) / 2;
    float dx = (x - cx) / r, dy = (y - cy) / r;
    bool round = std::abs(it->w - it->h) < 1;
    if (it->type == "button" && !round) { // Menu buttons and the like: their rectangle
      if (std::abs(x - cx) > it->w / 2 || std::abs(y - cy) > it->h / 2)
        continue;
    } else if (dx * dx + dy * dy > (it->type == "joystick" ? 1.6f : 1.f))
      continue;
    HudTouch t;
    if (it->type == "button") {
      t.action = it->element->action;
    } else {
      float length = std::sqrt(dx * dx + dy * dy);
      if (length > 1)
        dx /= length, dy /= length;
      t = {it->element->actionX, it->element->actionY, dx, -dy, true};
    }
    t.cx = cx, t.cy = cy, t.radius = r;
    return t;
  }
  return std::nullopt;
}

Json hudReport(const World &world, int width, int height) {
  auto list = Json::array();
  for (const auto &item : layoutHud(world, width, height)) {
    Json e = {
        {"name", item.name},
        {"type", item.type},
        {"rect", {std::round(item.x), std::round(item.y), std::round(item.w), std::round(item.h)}}};
    if (!item.text.empty())
      e["text"] = item.text;
    if (item.type == "bar")
      e.update({{"value", item.value},
                {"max", item.max},
                {"fraction", std::clamp(item.value / item.max, 0.0, 1.0)}});
    if (item.type == "button")
      e.update({{"action", item.element->action}, {"pressed", item.pressed}});
    if (!item.element->in.empty())
      e["in"] = item.element->in;
    if (item.type == "joystick")
      e.update({{"actions", {item.element->actionX, item.element->actionY}},
                {"deflection", {item.knobX, -item.knobY}}});
    list.push_back(e);
  }
  return {{"width", width}, {"height", height}, {"theme", world.hud.theme}, {"elements", list}};
}
} // namespace rylvo
