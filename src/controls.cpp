#include "world.hpp"
#include <algorithm>
#include <cmath>

namespace rylvo {
namespace {
[[noreturn]] void bad(const std::string &path, const std::string &message) {
  throw Error("invalid_field", path + ": " + message);
}
constexpr float degrees = .017453293f;
// GLFW codes, kept here so the core can validate bindings without a window.
const std::map<std::string, int> &keys() {
  static const std::map<std::string, int> table = [] {
    std::map<std::string, int> t;
    for (char c = 'a'; c <= 'z'; c++)
      t[std::string(1, c)] = 65 + (c - 'a');
    for (char c = '0'; c <= '9'; c++)
      t[std::string(1, c)] = 48 + (c - '0');
    for (int i = 1; i <= 12; i++)
      t["f" + std::to_string(i)] = 289 + i;
    t.insert(
        {{"space", 32},         {"escape", 256},       {"enter", 257},       {"tab", 258},
         {"backspace", 259},    {"insert", 260},       {"delete", 261},      {"right", 262},
         {"left", 263},         {"down", 264},         {"up", 265},          {"page_up", 266},
         {"page_down", 267},    {"home", 268},         {"end", 269},         {"left_shift", 340},
         {"left_control", 341}, {"left_alt", 342},     {"right_shift", 344}, {"right_control", 345},
         {"right_alt", 346},    {"minus", 45},         {"equal", 61},        {"comma", 44},
         {"period", 46},        {"slash", 47},         {"semicolon", 59},    {"apostrophe", 39},
         {"left_bracket", 91},  {"right_bracket", 93}, {"backslash", 92},    {"grave", 96}});
    return t;
  }();
  return table;
}
const std::map<std::string, int> mouseButtons = {{"left", 0}, {"right", 1}, {"middle", 2}};
const std::map<std::string, int> mouseAxes = {{"x", 0}, {"y", 1}};
const std::map<std::string, int> padButtons = {{"a", 0},
                                               {"b", 1},
                                               {"x", 2},
                                               {"y", 3},
                                               {"lb", 4},
                                               {"rb", 5},
                                               {"back", 6},
                                               {"start", 7},
                                               {"guide", 8},
                                               {"left_stick", 9},
                                               {"right_stick", 10},
                                               {"dpad_up", 11},
                                               {"dpad_right", 12},
                                               {"dpad_down", 13},
                                               {"dpad_left", 14}};
const std::map<std::string, int> padAxes = {{"left_x", 0},  {"left_y", 1}, {"right_x", 2},
                                            {"right_y", 3}, {"lt", 4},     {"rt", 5}};
const std::vector<std::string> schemes = {"none",     "first_person", "third_person",
                                          "top_down", "vehicle",      "fly"};
Json defaults(const std::string &scheme) {
  Json b = {{"move_x", {"key:d+", "key:a-", "key:right+", "key:left-", "gamepad:left_x"}},
            {"move_y", {"key:w+", "key:s-", "key:up+", "key:down-", "gamepad:left_y-"}},
            {"look_x", {"mouse:x", "gamepad:right_x"}},
            {"look_y", {"mouse:y-", "gamepad:right_y-"}},
            {"jump", {"key:space", "gamepad:a"}},
            {"run", {"key:left_shift", "gamepad:lb"}},
            {"interact", {"key:f", "gamepad:x"}},
            {"fire", {"mouse:left", "gamepad:rt"}}};
  if (scheme == "fly") {
    b["up"] = {"key:space", "key:e", "gamepad:rb"};
    b["down"] = {"key:left_control", "key:q", "gamepad:lb"};
    b["run"] = {"key:left_shift", "gamepad:left_stick"};
    b.erase("jump");
  }
  return b;
}
} // namespace

std::optional<Binding> parseBinding(const std::string &text) {
  auto colon = text.find(':');
  if (colon == std::string::npos)
    return std::nullopt;
  auto device = text.substr(0, colon), code = text.substr(colon + 1);
  Binding b;
  if (!code.empty() && (code.back() == '+' || code.back() == '-')) {
    b.sign = code.back() == '-' ? -1.f : 1.f;
    code.pop_back();
  }
  auto find = [&](const std::map<std::string, int> &table, int kind) {
    auto it = table.find(code);
    if (it == table.end())
      return false;
    b.device = kind;
    b.code = it->second;
    return true;
  };
  bool ok = device == "key"       ? find(keys(), 0)
            : device == "mouse"   ? find(mouseButtons, 1) || find(mouseAxes, 2)
            : device == "gamepad" ? find(padButtons, 3) || find(padAxes, 4)
                                  : false;
  if (!ok)
    return std::nullopt;
  b.text = text;
  return b;
}

std::optional<Character> parseCharacter(const Json &j, const std::string &path) {
  auto it = j.find("character");
  if (it == j.end())
    return std::nullopt;
  auto where = path + ".character";
  if (!it->is_object())
    bad(where, "expected {height, radius, mass}");
  Character c;
  for (const auto &[key, value] : it->items()) {
    auto range = key == "height"   ? std::pair(.3, 20.0)
                 : key == "radius" ? std::pair(.05, 5.0)
                 : key == "mass"   ? std::pair(1.0, 100000.0)
                                   : std::pair(-1.0, -1.0);
    if (range.first < 0)
      bad(where + "." + key, "unknown field; expected height, radius or mass");
    if (!value.is_number() || value.get<double>() < range.first ||
        value.get<double>() > range.second)
      bad(where + "." + key, "expected a number from " + std::to_string(range.first).substr(0, 4) +
                                 " to " + std::to_string(range.second).substr(0, 6));
    (key == "height" ? c.height : key == "radius" ? c.radius : c.mass) = value.get<float>();
  }
  if (c.radius * 2 > c.height)
    bad(where + ".radius", "at most half the height");
  c.source = *it;
  return c;
}

Controls parseControls(const Json &j, const World &w) {
  if (!j.is_object())
    bad("controls", "expected an object");
  Controls c;
  c.source = j;
  c.source.erase("state");
  auto number = [&](const char *key, float fallback, float lo, float hi) {
    auto it = j.find(key);
    if (it == j.end())
      return fallback;
    if (!it->is_number() || it->get<double>() < lo || it->get<double>() > hi) {
      char text[96];
      std::snprintf(text, sizeof(text), "expected a number from %g to %g", lo, hi);
      bad(std::string("controls.") + key, text);
    }
    return it->get<float>();
  };
  static const std::vector<std::string> known = {
      "scheme",    "player", "bindings",  "sensitivity", "invert_y",   "dead_zone",
      "smoothing", "speed",  "run_speed", "jump",        "turn_speed", "distance",
      "height",    "pitch",  "yaw",       "facing",      "state"};
  for (const auto &[key, value] : j.items())
    if (std::find(known.begin(), known.end(), key) == known.end())
      bad("controls." + key, "unknown field");
  if (auto s = j.find("scheme"); s != j.end()) {
    if (!s->is_string() ||
        std::find(schemes.begin(), schemes.end(), s->get<std::string>()) == schemes.end())
      bad("controls.scheme", "expected none, first_person, third_person, top_down, vehicle or fly");
    c.scheme = s->get<std::string>();
  }
  bool top = c.scheme == "top_down", vehicle = c.scheme == "vehicle";
  c.sensitivity = number("sensitivity", 1, .05f, 10);
  c.deadZone = number("dead_zone", .15f, 0, .9f);
  c.smoothing = number("smoothing", .1f, 0, .95f);
  c.speed = number("speed", vehicle ? 14 : c.scheme == "fly" ? 8 : 4.5f, 0, 100);
  c.runSpeed = number("run_speed", vehicle ? 24 : c.scheme == "fly" ? 25 : 8, 0, 100);
  c.jump = number("jump", 5, 0, 50);
  c.turnSpeed = number("turn_speed", vehicle ? 90 : 180, 1, 1440);
  c.distance = number("distance", top ? 18 : vehicle ? 8 : 5, .5f, 500);
  c.height = number("height", vehicle ? 2.5f : 1.6f, -50, 50);
  c.pitch = number("pitch", top ? -60 : -12, -89, 89);
  c.yaw = number("yaw", w.yaw, -360, 360);
  if (auto invert = j.find("invert_y"); invert != j.end()) {
    if (!invert->is_boolean())
      bad("controls.invert_y", "expected true or false");
    c.invertY = invert->get<bool>();
  }
  // glTF models face +Z; built-in shapes are taken to face -Z (the camera's forward).
  if (auto p = j.find("player");
      p != j.end() && p->is_string() && w.entities.contains(p->get<std::string>()))
    c.facingPlusZ = w.entities.at(p->get<std::string>()).kind == "model";
  if (auto f = j.find("facing"); f != j.end()) {
    if (*f != "+z" && *f != "-z")
      bad("controls.facing", "expected +z (glTF models) or -z");
    c.facingPlusZ = *f == "+z";
  }
  bool needsPlayer = c.scheme != "none" && c.scheme != "fly";
  if (auto p = j.find("player"); p != j.end()) {
    if (!p->is_string() || !w.entities.contains(p->get<std::string>()))
      bad("controls.player", "expected the id of an entity");
    c.player = p->get<std::string>();
    if (!w.entities.at(c.player).character)
      bad("controls.player", "the player needs a \"character\" (a capsule the controls can move)");
  } else if (needsPlayer)
    bad("controls.player", "required for scheme " + c.scheme);
  // Bindings: the scheme's defaults, with any action you list replaced by your own.
  Json bindings = defaults(c.scheme);
  if (auto b = j.find("bindings"); b != j.end()) {
    if (!b->is_object() || b->size() > 64)
      bad("controls.bindings", "expected up to 64 actions, each a list of inputs");
    for (const auto &[action, list] : b->items()) {
      if (action.empty() || action.size() > 32)
        bad("controls.bindings", "action names are 1 to 32 characters");
      if (!list.is_array() || list.size() > 16)
        bad("controls.bindings." + action, "expected a list of up to 16 inputs such as \"key:w\"");
      bindings[action] = list;
    }
  }
  for (const auto &[action, list] : bindings.items())
    for (size_t i = 0; i < list.size(); i++) {
      auto where = "controls.bindings." + action + "[" + std::to_string(i) + "]";
      if (!list[i].is_string())
        bad(where, "expected a string such as \"key:space\"");
      auto parsed = parseBinding(list[i].get<std::string>());
      if (!parsed)
        bad(where,
            "unknown input '" + list[i].get<std::string>() +
                "'; use key:NAME, mouse:left|right|middle|x|y or gamepad:a|b|x|y|lb|rb|lt|rt|"
                "left_x|left_y|right_x|right_y|start|back|dpad_up..., with + or - for axes");
      c.bindings[action].push_back(*parsed);
    }
  c.camYaw = c.yaw;
  c.camPitch = c.pitch;
  if (needsPlayer) {
    auto q = w.entities.at(c.player).orientation();
    Vec f = q.rotate(Vec{0, 0, c.facingPlusZ ? 1.f : -1.f});
    c.heading = std::atan2(f.x, -f.z) / degrees;
    if (vehicle)
      c.camYaw = c.heading;
  }
  if (auto state = j.find("state"); state != j.end() && state->is_object()) {
    c.camYaw = state->value("yaw", c.camYaw);
    c.camPitch = state->value("pitch", c.camPitch);
    c.heading = state->value("heading", c.heading);
    c.vehicleSpeed = state->value("speed", 0.f);
    if (auto move = state->find("move");
        move != state->end() && move->is_array() && move->size() == 3 &&
        std::all_of(move->begin(), move->end(), [](const Json &v) {
          return v.is_number() && std::abs(v.get<double>()) <= 1000;
        }))
      c.move = {(*move)[0].get<float>(), (*move)[1].get<float>(), (*move)[2].get<float>()};
  }
  return c;
}

Json controlsSnapshot(const Controls &c) {
  Json out = c.source;
  out["state"] = {{"yaw", c.camYaw},
                  {"pitch", c.camPitch},
                  {"heading", c.heading},
                  {"speed", c.vehicleSpeed},
                  {"move", c.move}};
  return out;
}

float Controls::value(const std::string &action) const {
  auto it = held.find(action);
  if (it == held.end())
    return 0;
  float v = it->second;
  if (std::abs(v) < deadZone)
    return 0;
  return std::copysign((std::abs(v) - deadZone) / (1 - deadZone), v); // Rescaled past the dead zone
}

void World::controlTick() {
  auto &c = controls;
  if (!c.active())
    return;
  const float dt = 1.f / 60;
  // Presses this tick (for jump and triggers), then what is held for the next tick.
  c.pressed.clear();
  std::set<std::string> down;
  for (const auto &[action, v] : c.held)
    if (std::abs(v) > .5f) {
      down.insert(action);
      if (!c.down.contains(action))
        c.pressed.insert(action);
    }
  c.down = down;
  // Looking: stick rates (turn_speed per second) and one-off mouse-style deltas in degrees.
  float lookX = c.value("look_x"), lookY = c.value("look_y") * (c.invertY ? -1 : 1);
  if (c.scheme != "top_down") {
    c.camYaw += (lookX * c.turnSpeed * dt + c.lookYaw) * c.sensitivity;
    c.camPitch += (lookY * c.turnSpeed * dt + c.lookPitch * (c.invertY ? -1 : 1)) * c.sensitivity;
    c.camYaw = std::remainder(c.camYaw, 360.f);
    c.camPitch = std::clamp(c.camPitch, -85.f, 85.f);
  }
  c.lookYaw = c.lookPitch = 0;
  float mx = c.value("move_x"), my = c.value("move_y");
  float length = std::sqrt(mx * mx + my * my);
  if (length > 1)
    mx /= length, my /= length;
  float speed = c.value("run") > .5f ? c.runSpeed : c.speed;
  c.jumping = c.pressed.contains("jump");
  float k = 1 - std::pow(c.smoothing, dt * 10); // Response per tick: 0 smoothing is instant
  if (c.scheme == "fly") {
    auto b = cameraBasis(c.camYaw, c.camPitch, 0);
    Vec move = b.forward * my + b.right * mx + Vec{0, 1, 0} * (c.value("up") - c.value("down"));
    c.move = c.move + (move * speed - c.move) * k;
    camera = camera + c.move * dt;
    camera = {std::clamp(camera.x, -10000.f, 10000.f), std::clamp(camera.y, .1f, 10000.f),
              std::clamp(camera.z, -10000.f, 10000.f)};
    return;
  }
  if (c.scheme == "vehicle") {
    float target = my * (my >= 0 ? speed : speed * .4f);
    c.vehicleSpeed += (target - c.vehicleSpeed) * k * .5f;
    float grip = std::clamp(c.vehicleSpeed / std::max(.3f * c.speed, .1f), -1.f, 1.f);
    c.heading = std::remainder(c.heading + mx * c.turnSpeed * dt * grip, 360.f);
    float h = c.heading * degrees;
    c.move = Vec{std::sin(h), 0, -std::cos(h)} * c.vehicleSpeed;
    c.camYaw += (c.heading - c.camYaw - 360 * std::round((c.heading - c.camYaw) / 360)) * k * .5f;
    return;
  }
  float y = c.camYaw * degrees;
  Vec forward{std::sin(y), 0, -std::cos(y)}, right{std::cos(y), 0, std::sin(y)};
  Vec dir = forward * my + right * mx;
  c.move = dir * speed;
  if (c.scheme == "first_person")
    c.heading = c.camYaw;
  else if (length > .05f) { // Turn toward the direction of travel
    float want = std::atan2(dir.x, -dir.z) / degrees;
    float delta = want - c.heading - 360 * std::round((want - c.heading) / 360);
    c.heading = std::remainder(c.heading + delta * std::min(1.f, k * 2), 360.f);
  }
}

Quat Controls::facing() const {
  float t = (facingPlusZ ? 180 - heading : -heading) * degrees;
  return {0, std::sin(t / 2), 0, std::cos(t / 2)};
}

void World::placeCamera() {
  const auto &c = controls;
  if (c.scheme == "none" || c.scheme == "fly") {
    if (c.scheme == "fly")
      yaw = c.camYaw, pitch = c.camPitch;
    return;
  }
  auto it = entities.find(c.player);
  if (it == entities.end())
    return;
  const auto &p = it->second;
  float eye = p.character ? p.character->height : 1.6f;
  yaw = c.camYaw;
  pitch = c.camPitch;
  if (c.scheme == "first_person") {
    camera = p.position + Vec{0, eye * .92f, 0};
  } else {
    Vec pivot = p.position + Vec{0, c.scheme == "top_down" ? 0 : c.height, 0};
    camera = pivot - cameraBasis(yaw, pitch, 0).forward * c.distance;
  }
  camera = {std::clamp(camera.x, -10000.f, 10000.f), std::clamp(camera.y, .2f, 10000.f),
            std::clamp(camera.z, -10000.f, 10000.f)};
}
} // namespace rylvo
