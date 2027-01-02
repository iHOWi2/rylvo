#pragma once
#include "texture.hpp"
#include "world.hpp"
#include <memory>

namespace rylvo {
// A signed-distance-field font atlas: glyph outlines stay sharp at any size.
struct Font {
  struct Glyph {
    float u0, v0, u1, v1; // Atlas rectangle
    float x0, y0, w, h;   // Placement relative to the pen at the baseline, in base pixels
    float advance;
  };
  float base = 48; // Pixel size the atlas was made at
  float ascent = 0, descent = 0, gap = 0;
  float spread = 6;   // SDF range in base pixels
  Pixels atlas{1, 1}; // Distance in the red channel
  std::map<uint32_t, Glyph> glyphs;
  float width(const std::string &text, float size) const; // Widest line, in pixels at size
  float lineHeight(float size) const { return (ascent - descent + gap) * size / base; }
};
const Font &builtinFont(const std::string &name); // "body" (Rubik) or "display" (Russo One)
// The game's icon as a size x size picture: game.icon fitted into the square, or a generated
// tile with the title's first letter (game.icon_text, game.icon_color) when there is no icon.
Pixels gameIcon(const World &world, int size);
std::array<float, 3> iconColour(const Game &game);
std::shared_ptr<const Font> loadFont(const std::filesystem::path &file);
std::vector<uint32_t> codepoints(const std::string &utf8);

// One HUD element laid out for a frame size: pixel rectangle, resolved text and value.
struct HudItem {
  std::string name, type;
  float x = 0, y = 0, w = 0, h = 0; // Pixels, origin top left
  float scale = 1;                  // Pixels per reference pixel (frame height / 1080)
  std::string text;
  double value = 0, max = 1;
  bool pressed = false;
  float knobX = 0, knobY = 0; // Joystick deflection -1..1
  const HudElement *element = nullptr;
};
std::vector<HudItem> layoutHud(const World &world, int width, int height);
// The layout as JSON (the hud op): rectangles, resolved text, bars, buttons, joysticks.
Json hudReport(const World &world, int width, int height);
// Resolves {id.meta.key}, {id.position.x}, {tick}, {time} and {name|fallback} in text.
std::string resolveText(const World &world, const std::string &text);
// The action under a point (buttons) or the joystick there, with its deflection.
struct HudTouch {
  std::string action, actionY;
  float x = 0, y = 0; // Stick deflection -1..1 (y up)
  bool stick = false;
  float cx = 0, cy = 0, radius = 1; // Centre and radius of the element, in pixels
};
std::optional<HudTouch> touchHud(const World &world, int width, int height, float x, float y);
} // namespace rylvo
