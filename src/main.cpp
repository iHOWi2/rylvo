#include "render.hpp"
#include "model.hpp"
#include "mesh.hpp"
#include "audio.hpp"
#include "build.hpp"
#include "expr.hpp"
#include "dev.hpp"
#include "query.hpp"
#include "effects.hpp"
#include "physics.hpp"
#include "schema.hpp"
#include "video.hpp"
#include <algorithm>
#include <chrono>
#include <set>
#include <fstream>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <memory>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <process.h>
#else
#include <unistd.h>
#endif

namespace rylvo {
namespace {
namespace fs = std::filesystem;
constexpr int protocolVersion = 2; // 2: query filters with has_tag
const char *platform() {
#if defined(__ANDROID__)
  return "android";
#elif defined(_WIN32)
  return "windows";
#elif defined(__APPLE__)
  return "macos";
#else
  return "linux";
#endif
}
// Runs a Python helper installed beside the executable with argv[2...].
int pythonTool(const char *name, int argc, char **argv) {
#ifdef _WIN32
  wchar_t path[32768];
  if (!GetModuleFileNameW(nullptr, path, 32768))
    throw std::runtime_error("cannot locate rylvo");
  auto script = fs::path(path).parent_path() / name;
  std::vector<std::wstring> args{L"python", L"\"" + script.wstring() + L"\""};
  for (int i = 2; i < argc; i++) {
    auto value = fs::path(argv[i]).wstring();
    if (value.find(L'\"') != std::wstring::npos)
      throw std::invalid_argument("unexpected quote in argument");
    if (value.ends_with(L'\\'))
      value.back() = L'/';
    args.push_back(L"\"" + value + L"\"");
  }
  std::vector<const wchar_t *> pointers;
  for (auto &arg : args)
    pointers.push_back(arg.c_str());
  pointers.push_back(nullptr);
  auto code = _wspawnvp(_P_WAIT, L"python", pointers.data());
  if (code != -1)
    return int(code);
#else
  auto script = fs::read_symlink("/proc/self/exe").parent_path() / name;
  std::vector<const char *> args{"python3", script.c_str()};
  for (int i = 2; i < argc; i++)
    args.push_back(argv[i]);
  args.push_back(nullptr);
  execvp("python3", const_cast<char **>(args.data()));
#endif
  throw Error("unavailable", std::string(name) + " requires Python 3.9+");
}

// Request fields accepted by each operation, in addition to "op" and "tag".
const std::map<std::string, std::vector<std::string>> &operations() {
  static const std::map<std::string, std::vector<std::string>> ops = {
      {"inspect", {"id"}},
      {"patch", {"data"}},
      {"step", {"frames"}},
      {"save", {"file"}},
      {"render", {"file", "width", "height", "inline", "objects", "hud"}},
      {"record",
       {"file", "width", "height", "fps", "seconds", "frames", "codec", "quality", "bit_depth",
        "supersample", "audio", "input", "hud"}},
      {"hud", {"width", "height"}},
      {"files", {}},
      {"prefabs", {}},
      {"icon", {"size"}},
      {"eval", {"expr"}},
      {"listen", {"file", "id", "seconds", "spectrogram", "save"}},
      {"input", {"actions", "frames", "look", "sequence", "hold"}},
      {"tap", {"x", "y", "width", "height", "frames"}},
      {"raycast", {"origin", "direction", "range", "water", "ignore"}},
      {"pick", {"x", "y", "width", "height"}},
      {"project", {"points", "width", "height"}},
      {"look", {"width", "height", "columns", "rows"}},
      {"query", {"center", "radius", "kind", "has_tag", "limit"}},
      {"ground", {"x", "z"}},
      {"checkpoint", {"name"}},
      {"restore", {"name"}},
      {"forget", {"name"}},
      {"checkpoints", {}},
      {"bench", {"frames", "width", "height", "sweep"}},
      {"assets", {}},
      {"model", {"file"}},
      {"place", {"id", "entity"}},
      {"reload", {}},
      {"version", {}},
      {"schema", {}},
      {"undo", {"steps"}},
      {"redo", {"steps"}},
      {"history", {}},
      {"batch", {"requests", "dry_run"}},
      {"duplicate", {"id", "as", "offset"}},
      {"remove", {"ids"}},
      {"rename", {"id", "to"}},
      {"diff", {"from"}}};
  return ops;
}
Json version() {
  auto ops = Json::object();
  for (const auto &[op, fields] : operations())
    ops[op] = fields;
  auto kinds = Json::array();
  static const auto builtins = catalog();
  for (const auto &[kind, description] : builtins.items())
    kinds.push_back(kind);
  kinds.push_back("model");
  return {{"engine", "rylvo"},
          {"version", RYLVO_VERSION},
          {"protocol", protocolVersion},
          {"platform", platform()},
          {"root", root() ? Json(root()->generic_string()) : Json()},
          {"ops", ops},
          {"kinds", kinds},
          {"limits",
           {{"entities", 512},
            {"islands", 48},
            {"step_frames", 36000},
            {"bench_frames", 3600},
            {"max_dimension", 4096},
            {"max_pixels", 8388608},
            {"world_extent", 10000},
            {"video_max_pixels", 35389440},
            {"video_max_dimension", 8192},
            {"video_max_fps", 240},
            {"video_max_frames", 432000},
            {"tick_rate", 60}}}};
}
[[noreturn]] void invalid(const std::string &message) { throw Error("invalid_request", message); }
const Json &field(const Json &cmd, const char *key) {
  auto it = cmd.find(key);
  if (it == cmd.end())
    invalid(std::string(key) + ": required");
  return *it;
}
std::string text(const Json &cmd, const char *key) {
  const auto &value = field(cmd, key);
  if (!value.is_string() || value.get_ref<const std::string &>().empty())
    invalid(std::string(key) + ": expected non-empty string");
  return value.get<std::string>();
}
void validate(const Json &cmd) {
  if (!cmd.is_object())
    invalid("expected a JSON object such as {\"op\":\"inspect\"}");
  auto op = cmd.find("op");
  if (op == cmd.end() || !op->is_string())
    invalid("op: required string");
  auto known = operations().find(op->get<std::string>());
  if (known == operations().end()) {
    std::string list;
    for (const auto &[name, fields] : operations())
      list += (list.empty() ? "" : ", ") + name;
    throw Error("unknown_op",
                "unknown op '" + op->get<std::string>() + "'; expected one of " + list);
  }
  for (const auto &[key, value] : cmd.items())
    if (key != "op" && key != "tag" &&
        std::find(known->second.begin(), known->second.end(), key) == known->second.end())
      invalid(key + ": unknown field for op '" + known->first + "'");
}

float real(const Json &cmd, const char *key, float fallback, float lo, float hi) {
  auto it = cmd.find(key);
  if (it == cmd.end())
    return fallback;
  if (!it->is_number() || !(it->get<double>() >= lo && it->get<double>() <= hi))
    invalid(std::string(key) + ": expected number in [" + std::to_string(lo) + ", " +
            std::to_string(hi) + "]");
  return it->get<float>();
}
Vec point(const Json &value, const std::string &name) {
  if (!value.is_array() || value.size() != 3)
    invalid(name + ": expected [x, y, z]");
  float v[3];
  for (int i = 0; i < 3; i++) {
    if (!value[i].is_number() || !std::isfinite(value[i].get<double>()) ||
        std::abs(value[i].get<double>()) > 100000)
      invalid(name + "[" + std::to_string(i) + "]: expected number in [-100000, 100000]");
    v[i] = value[i].get<float>();
  }
  return {v[0], v[1], v[2]};
}
bool flag(const Json &cmd, const char *key) {
  auto it = cmd.find(key);
  if (it == cmd.end())
    return false;
  if (!it->is_boolean())
    invalid(std::string(key) + ": expected true or false");
  return it->get<bool>();
}
std::string name(const Json &cmd) {
  auto value = text(cmd, "name");
  if (value.size() > 64)
    invalid("name: at most 64 bytes");
  return value;
}

Json failure(const std::exception &e);
// A PNG take is written to a private sibling folder and published only when the whole
// recording succeeded. Publishing replaces the previous take's frame_NNNNNN.png files
// (and nothing else) in the destination; a failed take removes only its own folder.
struct Staging {
  fs::path target, folder;
  bool committed = false;
  explicit Staging(const fs::path &file) : target(file) {
    if (fs::exists(target) && !fs::is_directory(target))
      throw Error("invalid_request", "file: " + target.string() + " exists and is not a folder");
    folder = fs::path(target).lexically_normal();
    if (folder.filename().empty())
      folder = folder.parent_path();
    folder = folder.parent_path() /
             ("." + folder.filename().string() + ".rylvo-take-" + std::to_string(std::rand()));
    std::error_code error;
    fs::create_directories(folder, error);
    if (error)
      throw Error("io_error", "cannot create " + folder.string() + ": " + error.message());
  }
  static bool frameName(const std::string &name) {
    if (name == "audio.wav")
      return true; // The take's sound track belongs to the take
    if (name.size() != 16 || name.rfind("frame_", 0) != 0 || name.substr(12) != ".png")
      return false;
    return std::all_of(name.begin() + 6, name.begin() + 12,
                       [](char c) { return c >= '0' && c <= '9'; });
  }
  // Publishing is reversible: nothing in the destination changes until every step can be
  // undone. The previous take is moved aside first and restored if any new file cannot go in.
  void commit() {
    std::error_code error;
    fs::create_directories(target, error);
    if (error)
      throw Error("io_error", "cannot create " + target.string() + ": " + error.message());
    std::vector<fs::path> incoming;
    for (const auto &entry : fs::directory_iterator(folder))
      incoming.push_back(entry.path().filename());
    for (const auto &name : incoming) { // Preflight: something that is not a file is in the way
      auto status = fs::symlink_status(target / name, error);
      if (fs::exists(status) && !fs::is_regular_file(status))
        throw Error("conflict", "cannot publish " + name.string() + ": " +
                                    (target / name).string() +
                                    " exists and is not a file; the previous take is unchanged");
    }
    auto backup = folder.parent_path() / (folder.filename().string() + "-previous");
    fs::create_directories(backup, error);
    if (error)
      throw Error("io_error", "cannot create " + backup.string() + ": " + error.message());
    std::vector<fs::path> movedAside, published;
    auto rollback = [&] {
      std::error_code ignore;
      for (const auto &name : published)
        fs::remove(target / name, ignore);
      for (const auto &name : movedAside)
        fs::rename(backup / name, target / name, ignore);
      fs::remove_all(backup, ignore);
    };
    for (const auto &entry : fs::directory_iterator(target)) {
      auto name = entry.path().filename();
      if (!entry.is_regular_file() || !frameName(name.string()))
        continue;
      fs::rename(entry.path(), backup / name, error);
      if (error) {
        rollback();
        throw Error("io_error", "cannot move aside " + name.string() + ": " + error.message());
      }
      movedAside.push_back(name);
    }
    for (const auto &name : incoming) {
      fs::rename(folder / name, target / name, error);
      if (error) {
        auto message = error.message();
        for (const auto &done : published) // Back into staging so the destructor removes them
          fs::rename(target / done, folder / done, error);
        published.clear();
        rollback();
        throw Error("io_error", "cannot publish " + name.string() + ": " + message +
                                    "; the previous take is unchanged");
      }
      published.push_back(name);
    }
    committed = true;
    fs::remove_all(backup, error);
    fs::remove_all(folder, error);
  }
  ~Staging() {
    if (!committed) {
      std::error_code ignore;
      fs::remove_all(folder, ignore);
    }
  }
};

struct Session {
  World world;
  std::unique_ptr<Renderer> renderer;
  Spatial spatial;
  std::map<std::string, World> checkpoints;
  Physics physics;

  std::pair<int, int> frameSize(const Json &cmd) {
    int w = integer(cmd.value("width", Json(1280)), 16, 4096, "width");
    int h = integer(cmd.value("height", Json(720)), 16, 4096, "height");
    if (w * h > 8388608)
      throw Error("limit", "frame exceeds 8388608 pixels");
    return {w, h};
  }
  Json look(const Json &cmd, int w, int h) {
    int columns = integer(cmd.value("columns", Json(128)), 8, 512, "columns");
    int rows = integer(cmd.value("rows", Json(std::max(8, columns * h / w))), 8, 512, "rows");
    spatial.sync(world);
    auto result = spatial.look(world, w, h, columns, rows);
    // Effects are not solid, so rays pass through them; report their particles instead.
    View view(world, w, h);
    auto effects = Json::array();
    std::vector<Particle> list;
    for (const auto &[id, e] : world.entities) {
      if (!e.effect)
        continue;
      list.clear();
      emit(world, id, e, world.tick / 60.0, list);
      int visible = 0;
      float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
      for (const auto &particle : list) {
        auto p = view.project(particle.position);
        if (!p || particle.a <= .01f)
          continue;
        float r = particle.size * view.focal / p->z * h * .5f;
        if (p->x + r < 0 || p->x - r > w || p->y + r < 0 || p->y - r > h)
          continue;
        visible++;
        x0 = std::min(x0, p->x - r), y0 = std::min(y0, p->y - r);
        x1 = std::max(x1, p->x + r), y1 = std::max(y1, p->y + r);
      }
      Json item = {
          {"id", id}, {"type", e.effect->type}, {"particles", list.size()}, {"visible", visible}};
      if (visible)
        item["bbox"] = {std::round(std::max(x0, 0.f)), std::round(std::max(y0, 0.f)),
                        std::round(std::min(x1, float(w))), std::round(std::min(y1, float(h)))};
      effects.push_back(item);
    }
    result["effects"] = effects;
    const auto &wx = world.weather;
    if (wx.rain > 0 || wx.snow > 0 || wx.fog > 0)
      result["weather"] = {{"rain", wx.rain}, {"snow", wx.snow}, {"fog", wx.fog}};
    return result;
  }
  // Entities between two consecutive ticks, for frames that fall between them.
  static World between(const World &from, const World &to, float t) {
    World shown = to;
    for (auto &[id, e] : shown.entities) {
      auto before = from.entities.find(id);
      if (before == from.entities.end())
        continue;
      const auto &a = before->second;
      e.position = a.position + (e.position - a.position) * t;
      auto q = a.rotation, r = e.rotation;
      float dot = q.x * r.x + q.y * r.y + q.z * r.z + q.w * r.w, sign = dot < 0 ? -1.f : 1.f;
      Quat mix{q.x + (sign * r.x - q.x) * t, q.y + (sign * r.y - q.y) * t,
               q.z + (sign * r.z - q.z) * t, q.w + (sign * r.w - q.w) * t};
      float length = std::sqrt(mix.x * mix.x + mix.y * mix.y + mix.z * mix.z + mix.w * mix.w);
      if (length > 0)
        e.rotation = {mix.x / length, mix.y / length, mix.z / length, mix.w / length};
    }
    return shown;
  }
  Renderer &gpu() {
    if (!renderer) {
      try {
        renderer = std::make_unique<Renderer>();
      } catch (const std::exception &error) {
        throw Error("gpu_unavailable", error.what());
      }
    }
    return *renderer;
  }
  // Held inputs for a stretch of ticks: actions (-1..1 or true/false) and look deltas.
  struct InputSegment {
    std::map<std::string, float> actions;
    int frames = 1;
    float yaw = 0, pitch = 0;
  };
  std::vector<InputSegment> inputSequence(const Json &cmd, const std::string &path) const {
    if (!world.controls.active())
      invalid(path + ": the scene has no controls; add a controls object (see docs/controls.md)");
    Json list = cmd.contains("sequence")
                    ? cmd["sequence"]
                    : Json::array({Json{{"actions", cmd.value("actions", Json::object())},
                                        {"frames", cmd.value("frames", Json(1))},
                                        {"look", cmd.value("look", Json())}}});
    if (!list.is_array() || list.empty() || list.size() > 1024)
      invalid(path + ": expected 1 to 1024 steps of {actions, frames, look}");
    std::vector<InputSegment> out;
    long long total = 0;
    for (size_t i = 0; i < list.size(); i++) {
      auto where = path + "[" + std::to_string(i) + "]";
      const auto &step = list[i];
      if (!step.is_object())
        invalid(where + ": expected {actions, frames, look}");
      InputSegment seg;
      seg.frames =
          step.contains("frames") ? integer(step["frames"], 0, 36000, where + ".frames") : 1;
      total += seg.frames;
      const Json actions = step.value("actions", Json::object());
      if (!actions.is_object())
        invalid(where + ".actions: expected an object of action values");
      for (const auto &[action, value] : actions.items()) {
        // Bound actions, the stick axes, and actions of HUD buttons and joysticks (often unbound)
        bool onHud = std::any_of(
            world.hud.elements.begin(), world.hud.elements.end(), [&](const HudElement &e) {
              return e.action == action || e.actionX == action || e.actionY == action;
            });
        if (!world.controls.bindings.contains(action) && !onHud && action != "move_x" &&
            action != "move_y" && action != "look_x" && action != "look_y")
          invalid(where + ".actions." + action +
                  ": not an action of the controls (bind it in "
                  "controls.bindings)");
        if (value.is_boolean())
          seg.actions[action] = value.get<bool>() ? 1.f : 0.f;
        else if (value.is_number() && std::abs(value.get<double>()) <= 1)
          seg.actions[action] = value.get<float>();
        else
          invalid(where + ".actions." + action + ": expected true/false or a number from -1 to 1");
      }
      if (auto look = step.find("look"); look != step.end() && !look->is_null()) {
        if (!look->is_object())
          invalid(where + ".look: expected {yaw, pitch} in degrees");
        for (const auto &[key, value] : look->items()) {
          if ((key != "yaw" && key != "pitch") || !value.is_number() ||
              std::abs(value.get<double>()) > 360)
            invalid(where + ".look." + key + ": expected yaw or pitch in degrees (-360 to 360)");
          (key == "yaw" ? seg.yaw : seg.pitch) = value.get<float>();
        }
      }
      out.push_back(seg);
    }
    if (total > 36000)
      throw Error("limit", path + ": at most 36000 ticks of input at once");
    return out;
  }
  Json input(const Json &cmd) {
    auto sequence = inputSequence(cmd, "sequence");
    auto contacts = Json::array(), fired = Json::array();
    size_t contactsTotal = 0, firedTotal = 0;
    for (const auto &seg : sequence) {
      world.controls.held = seg.actions;
      world.controls.lookYaw += seg.yaw;
      world.controls.lookPitch += seg.pitch;
      auto events = advance(physics, world, seg.frames);
      contactsTotal += events.value("contacts_total", size_t(0));
      for (auto &c : events.value("contacts", Json::array()))
        if (contacts.size() < 256)
          contacts.push_back(c);
      firedTotal += events.value("triggers_total", size_t(0));
      for (auto &e : events.value("triggers", Json::array()))
        if (fired.size() < 256)
          fired.push_back(e);
    }
    if (!(cmd.contains("hold") && flag(cmd, "hold")))
      world.controls.held.clear();
    Json result = {
        {"tick", world.tick},          {"camera", world.camera},      {"yaw", world.yaw},
        {"pitch", world.pitch},        {"held", world.controls.held}, {"triggers", fired},
        {"triggers_total", firedTotal}};
    if (world.dynamic())
      result.update({{"contacts", contacts}, {"contacts_total", contactsTotal}});
    if (auto it = world.entities.find(world.controls.player); it != world.entities.end())
      result["player"] = {{"id", it->first},
                          {"position", it->second.position},
                          {"velocity", it->second.velocity},
                          {"heading", world.controls.heading}};
    return result;
  }
  // What a sound or the scene sounds like, in words and numbers (and a spectrogram).
  Json listen(const Json &cmd) {
    bool picture = cmd.contains("spectrogram") && flag(cmd, "spectrogram");
    std::vector<float> samples;
    int channels = 2;
    Json extra = Json::object();
    if (cmd.contains("file") + cmd.contains("id") + cmd.contains("seconds") > 1)
      invalid("give one of file, id or seconds");
    if (cmd.contains("file") || cmd.contains("id")) {
      std::shared_ptr<const AudioClip> clip;
      if (cmd.contains("file"))
        clip = loadAudio(world.folder / text(cmd, "file"));
      else {
        auto id = text(cmd, "id");
        auto it = world.entities.find(id);
        if (it == world.entities.end())
          throw Error("not_found", "id: unknown entity " + id);
        if (!it->second.sound)
          invalid("id: " + id + " is not a sound entity");
        clip = world.sounds.at(it->second.sound->key);
      }
      samples = toFloat(*clip);
      channels = clip->channels;
      extra["channels"] = channels;
    } else {
      double seconds = 2;
      if (cmd.contains("seconds")) {
        const auto &v = cmd["seconds"];
        if (!v.is_number() || v.get<double>() < .1 || v.get<double>() > 60)
          invalid("seconds: expected 0.1 to 60");
        seconds = v.get<double>();
      }
      // Heard from the camera over the next seconds, on a copy of the world.
      World copy = world;
      Physics engine;
      double t0 = copy.tick / 60.0;
      std::vector<AudioFrame> frames{{t0, listener(copy), voices(copy)}};
      for (int i = 0, ticks = int(std::ceil(seconds * 60)); i < ticks; i++) {
        advance(engine, copy, 1);
        frames.push_back({copy.tick / 60.0, listener(copy), voices(copy)});
      }
      samples = mix(frames, t0, t0 + seconds);
      struct Heard {
        float gain = 0, left = 0, right = 0, distance = 0;
        bool behind = false, playing = false;
      };
      std::map<std::string, Heard> heard;
      for (const auto &f : frames)
        for (const auto &v : f.voices) {
          auto [l, r] = gains(v, f.ear);
          auto &h = heard[v.id];
          double length = v.clip->seconds() / v.pitch;
          bool playing =
              f.time >= v.start && f.time < v.end && (v.loop || f.time < v.start + length);
          h.playing |= playing;
          if (playing && std::max(l, r) > h.gain) {
            Vec d = v.position - f.ear.position;
            h = {std::max(l, r),
                 l,
                 r,
                 std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z),
                 d.x * f.ear.forward.x + d.y * f.ear.forward.y + d.z * f.ear.forward.z < 0,
                 true};
          }
        }
      auto sources = Json::array();
      for (const auto &[id, h] : heard) {
        Json s = {{"id", id}, {"playing", h.playing}};
        if (h.playing) {
          s["level_db"] = h.gain > 1e-6f ? std::round(200 * std::log10(h.gain)) / 10 : -120;
          s["side"] = h.left > h.right * 1.3f   ? "left"
                      : h.right > h.left * 1.3f ? "right"
                                                : "centre";
          s["behind"] = h.behind;
          s["distance"] = std::round(h.distance * 10) / 10;
        }
        sources.push_back(s);
      }
      std::sort(sources.begin(), sources.end(), [](const Json &a, const Json &b) {
        return a.value("level_db", -200.0) > b.value("level_db", -200.0);
      });
      extra.update({{"from_tick", world.tick}, {"sources", sources}});
      if (cmd.contains("save")) {
        auto path = confine(world.folder / text(cmd, "save"));
        auto wav = wavFile(samples);
        replaceFile(path, [&](const fs::path &file) { // Written beside, then renamed over
          std::ofstream out(file, std::ios::binary);
          out.write(reinterpret_cast<const char *>(wav.data()), std::streamsize(wav.size()));
          out.close();
          return bool(out);
        });
        extra["file"] = text(cmd, "save");
      }
    }
    std::vector<uint8_t> image;
    auto result = analyze(samples, channels, picture ? &image : nullptr);
    result.update(extra);
    if (picture)
      result["spectrogram"] = base64(encodePng(256, 96, image.data(), false));
    return result;
  }
  Json record(const Json &cmd) {
    auto file = text(cmd, "file");
    confine(file);
    int w = integer(cmd.value("width", Json(1280)), 16, 8192, "width");
    int h = integer(cmd.value("height", Json(720)), 16, 8192, "height");
    if (static_cast<long long>(w) * h > 35389440)
      throw Error("limit", "video frames are limited to 35389440 pixels (8192x4320)");
    double fps = real(cmd, "fps", 30, 1, 240);
    if (cmd.contains("frames") == cmd.contains("seconds"))
      invalid("give either seconds or frames");
    long long frames = cmd.contains("frames")
                           ? integer(cmd["frames"], 1, 432000, "frames")
                           : std::llround(double(real(cmd, "seconds", 0, .001f, 3600)) * fps);
    frames = std::max(frames, 1LL);
    if (frames > 432000)
      throw Error("limit", "at most 432000 frames per recording");
    int factor = integer(cmd.value("supersample", Json(1)), 1, 4, "supersample");
    auto format = videoFormat(cmd, file, w, h);
    int rw = w * factor, rh = h * factor;
    if (static_cast<long long>(rw) * rh > 67108864)
      throw Error("limit", "width x height x supersample^2 is limited to 67108864 pixels");
    auto &r = gpu();
    r.showHud = !cmd.contains("hud") || flag(cmd, "hud");
    if (std::max(rw, rh) > r.maxSize())
      throw Error("limit", "this GPU renders at most " + std::to_string(r.maxSize()) +
                               " pixels per side; lower the size or supersample");
    // The clock advances by the clip length rounded to whole ticks, but never less than
    // the tick the last frame needs, so the reported ticks always match the final tick.
    long long ticks = std::max(std::llround(frames * 60.0 / fps),
                               (long long)std::ceil((frames - 1) * 60.0 / fps - 1e-9));
    if (world.tick > 100000000 - ticks)
      throw Error("limit", "tick limit exceeded (at most 100000000)");
    bool withAudio = cmd.contains("audio") ? flag(cmd, "audio") : true;
    std::vector<InputSegment> script;
    if (cmd.contains("input"))
      script = inputSequence(Json{{"sequence", cmd["input"]}}, "input");
    std::vector<AudioFrame> audioFrames;
    std::unique_ptr<Encoder> encoder;
    std::unique_ptr<Staging> staging;
    if (format.codec == "png")
      staging = std::make_unique<Staging>(file);
    else
      encoder = std::make_unique<Encoder>(file, w, h, fps, format);
    auto started = std::chrono::steady_clock::now(), reported = started;
    int start = world.tick;
    long long done = 0;
    World previous = world;
    auto contacts = Json::array();
    size_t contactsTotal = 0;
    auto fired = Json::array();
    size_t firedTotal = 0;
    auto advance = [&] {
      previous = world;
      if (!script.empty()) { // Scripted input: what is held during this tick of the take
        long long at = 0;
        world.controls.held.clear();
        for (const auto &seg : script) {
          if (done >= at && done < at + seg.frames) {
            world.controls.held = seg.actions;
            if (done == at)
              world.controls.lookYaw += seg.yaw, world.controls.lookPitch += seg.pitch;
            break;
          }
          at += seg.frames;
        }
      }
      auto events = Session::advance(physics, world, 1);
      // Sound follows every simulation tick (not the video frames), so a sound that starts and
      // ends between two frames is still heard, at the same moment at any frame rate.
      if (withAudio)
        audioFrames.push_back({world.tick / 60.0, listener(world), voices(world)});
      contactsTotal += events.value("contacts_total", size_t(0));
      for (auto &c : events.value("contacts", Json::array()))
        if (contacts.size() < 256)
          contacts.push_back(c);
      firedTotal += events.value("triggers_total", size_t(0));
      for (auto &e : events.value("triggers", Json::array()))
        if (fired.size() < 256)
          fired.push_back(e);
      done++;
    };
    if (withAudio)
      audioFrames.push_back({world.tick / 60.0, listener(world), voices(world)});
    std::vector<unsigned char> rendered, scaled;
    size_t bytes = 0;
    for (long long k = 0; k < frames; k++) {
      double target = k * 60.0 / fps; // Ticks after the start
      while (done < (long long)std::ceil(target - 1e-9))
        advance();
      double t = target - double(done - 1);
      World shown = done == 0 || t >= 1 - 1e-9 ? world : between(previous, world, float(t));
      shown.animate((start + target) / 60.0); // Tracks and camera rigs at the exact frame time
      r.still(shown, rw, rh, (start + target) / 60.0, true, rendered);
      const auto *frame = &rendered;
      if (factor > 1) {
        downsample(rendered, rw, rh, factor, scaled);
        frame = &scaled;
      }
      if (encoder)
        encoder->write(*frame);
      else {
        char name[32];
        std::snprintf(name, sizeof(name), "frame_%06lld.png", k + 1);
        auto png = encodePng(w, h, frame->data(), true);
        bytes += png.size();
        std::ofstream out(staging->folder / name, std::ios::binary);
        out.write(reinterpret_cast<const char *>(png.data()), std::streamsize(png.size()));
        out.close();
        if (!out)
          throw Error("io_error", "cannot write " + (staging->folder / name).string());
      }
      auto now = std::chrono::steady_clock::now();
      if (now - reported > std::chrono::seconds(2)) {
        std::fprintf(stderr, "rylvo: recorded %lld/%lld frames\n", k + 1, frames);
        reported = now;
      }
    }
    while (done < ticks)
      advance();
    if (!script.empty())
      world.controls.held.clear();
    // Sound: the frames' sources heard from the camera, mixed after the pictures.
    Json audio = false;
    struct Scratch {
      fs::path path;
      ~Scratch() {
        std::error_code ignore;
        if (!path.empty())
          fs::remove(path, ignore);
      }
    } scratch;
    std::set<std::string> heard;
    for (const auto &f : audioFrames)
      for (const auto &v : f.voices)
        heard.insert(v.id);
    if (!heard.empty()) {
      double t0 = double(start) / 60;
      auto stereo = mix(audioFrames, t0, t0 + double(frames) / fps);
      auto wav = wavFile(stereo);
      auto summary = analyze(stereo, 2);
      audio = {{"sources", heard},
               {"peak_db", summary["peak_db"]},
               {"description", summary["description"]}};
      fs::path target = encoder ? fs::path(file).parent_path() /
                                      ("." + fs::path(file).filename().string() + ".rylvo-audio-" +
                                       std::to_string(std::rand()) + ".wav")
                                : staging->folder / "audio.wav";
      if (encoder)
        scratch.path = target;
      std::ofstream out(target, std::ios::binary);
      out.write(reinterpret_cast<const char *>(wav.data()), std::streamsize(wav.size()));
      out.close();
      if (!out)
        throw Error("io_error", "cannot write the sound track " + target.string());
      if (!encoder)
        bytes += wav.size();
    }
    if (encoder) {
      encoder->finish(scratch.path);
      bytes = size_t(fs::file_size(file));
    } else
      staging->commit();
    double ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started)
            .count();
    Json result = format.describe();
    result.update({{"file", file},
                   {"frames", frames},
                   {"fps", fps},
                   {"seconds", frames / fps},
                   {"width", w},
                   {"height", h},
                   {"supersample", factor},
                   {"bytes", bytes},
                   {"gpu", r.gpu()},
                   {"render_fps", frames / std::max(ms / 1000, 1e-9)},
                   {"tick", world.tick},
                   {"ticks", ticks},
                   {"audio", audio}});
    if (world.dynamic())
      result.update({{"contacts", contacts}, {"contacts_total", contactsTotal}});
    if (!world.triggers.empty())
      result.update({{"triggers", fired}, {"triggers_total", firedTotal}});
    return result;
  }
  // The one way time moves: Jolt for scenes with bodies, kinematics and tracks otherwise.
  // With triggers, time moves one tick at a time so zones are checked every tick; actions
  // change the world between ticks and the physics engine is rebuilt after them.
  static Json advance(Physics &engine, World &w, int frames) {
    return advanceWorld(engine, w, frames);
  }
  // A procedural shape seeded by its id would change under a new id; pin the seed.
  void keepShape(Json &entity, const std::string &id) const {
    const auto &e = world.entities.at(id);
    if (e.kind != "model" && e.kind != "effect" && e.kind != "sound" && !e.variant)
      entity["variant"] = uint32_t(proceduralSeed(world, id, e) - unsigned(world.seed));
  }
  void changed() {
    physics.invalidate();
    if (renderer)
      renderer->invalidate();
  }

  // Undo history: the world before each change, newest last.
  struct Entry {
    World world;
    std::string label;
  };
  std::vector<Entry> undone, redone;
  static bool mutating(const std::string &op) {
    static const std::set<std::string> ops = {"patch",     "place",  "step",  "reload",
                                              "restore",   "record", "batch", "remove",
                                              "duplicate", "rename", "input", "tap"};
    return ops.contains(op);
  }
  static std::string label(const Json &cmd) {
    auto op = cmd["op"].get<std::string>();
    if ((op == "place" || op == "duplicate" || op == "rename") && cmd.contains("id"))
      return op + " " + cmd["id"].dump();
    if (op == "step" && cmd.contains("frames"))
      return op + " " + cmd["frames"].dump();
    if (op == "patch" && cmd.contains("data") && cmd["data"].is_object()) {
      std::string keys;
      for (const auto &[key, value] : cmd["data"].items())
        keys += (keys.empty() ? "" : ",") + key;
      return op + " " + keys;
    }
    if (op == "batch" && cmd.contains("requests") && cmd["requests"].is_array())
      return op + " of " + std::to_string(cmd["requests"].size());
    return op;
  }
  Json timeline() const {
    auto list = [](const std::vector<Entry> &entries) {
      auto out = Json::array();
      for (const auto &e : entries)
        out.push_back({{"op", e.label}, {"tick", e.world.tick}});
      return out;
    };
    return {{"undo", list(undone)}, {"redo", list(redone)}};
  }
  // Entry point for every request: keeps history and rolls back failed changes.
  Json execute(const Json &cmd) {
    validate(cmd);
    auto op = cmd.at("op").get<std::string>();
    if (op == "history")
      return timeline();
    if (op == "undo" || op == "redo") {
      int steps = integer(cmd.value("steps", Json(1)), 1, 1000, "steps");
      auto &from = op == "undo" ? undone : redone;
      auto &to = op == "undo" ? redone : undone;
      if (int(from.size()) < steps)
        throw Error("not_found",
                    "nothing to " + op +
                        (from.empty() ? "" : "; only " + std::to_string(from.size()) + " steps"));
      auto labels = Json::array();
      for (int i = 0; i < steps; ++i) {
        auto entry = std::move(from.back());
        from.pop_back();
        labels.push_back(entry.label);
        to.push_back({std::move(world), entry.label});
        world = std::move(entry.world);
      }
      changed();
      return {{op == "undo" ? "undone" : "redone", labels},
              {"tick", world.tick},
              {"can_undo", undone.size()},
              {"can_redo", redone.size()}};
    }
    if (!mutating(op))
      return run(cmd);
    World before = world;
    Json result;
    try {
      result = run(cmd);
    } catch (...) {
      world = std::move(before); // Nothing half-done survives a failure.
      changed();
      throw;
    }
    if (op == "batch" && flag(cmd, "dry_run"))
      return result;
    undone.push_back({std::move(before), label(cmd)});
    if (undone.size() > 200)
      undone.erase(undone.begin());
    redone.clear();
    return result;
  }
  Json scene() const { return world.snapshot(); }
  void adopt(const Json &next) {
    world = World::parse(next, world.folder, &world);
    changed();
  }
  // Parts are named after their owner and made from its prefab: they cannot be renamed or copied.
  void partOf(const std::string &id, const std::string &op) const {
    const auto &e = world.entities.at(id);
    if (!e.owner.empty())
      throw Error("conflict", "id: " + id + " is a part of " + e.owner + "; " + op +
                                  " the owner, or add parts under entities." + e.owner + ".parts");
  }
  std::string entityId(const Json &cmd, const char *key) {
    auto id = text(cmd, key);
    if (!world.entities.contains(id))
      throw Error("not_found", std::string(key) + ": unknown entity " + id);
    return id;
  }

  Json run(const Json &cmd) {
    validate(cmd);
    auto op = cmd.at("op").get<std::string>();
    if (op == "batch") {
      const auto &requests = field(cmd, "requests");
      if (!requests.is_array() || requests.empty() || requests.size() > 256)
        invalid("requests: expected 1 to 256 requests");
      static const std::set<std::string> excluded = {"batch",   "undo",   "redo",      "history",
                                                     "save",    "render", "record",    "bench",
                                                     "restore", "forget", "checkpoint"};
      World saved = world;
      auto results = Json::array();
      for (size_t i = 0; i < requests.size(); ++i) {
        auto where = "requests[" + std::to_string(i) + "]";
        try {
          validate(requests[i]);
          auto inner = requests[i]["op"].get<std::string>();
          if (excluded.contains(inner))
            invalid("op '" + inner + "' cannot run inside a batch");
          if (inner == "listen" && requests[i].contains("save"))
            invalid("listen with save writes a file, which a batch cannot take back; run it on "
                    "its own");
          results.push_back(run(requests[i]));
        } catch (const std::exception &e) {
          world = std::move(saved);
          changed();
          auto f = failure(e);
          throw Error(f["code"].get<std::string>(), where + ": " + f["error"].get<std::string>());
        }
      }
      Json out = {{"results", results}, {"applied", true}};
      if (flag(cmd, "dry_run")) { // Preview: report the changes, then put everything back.
        out["changes"] = Json::diff(saved.snapshot(), world.snapshot());
        out["applied"] = false;
        world = std::move(saved);
        changed();
      }
      return out;
    }
    if (op == "duplicate") {
      auto id = entityId(cmd, "id");
      partOf(id, "duplicate");
      auto copy = text(cmd, "as");
      if (world.entities.contains(copy))
        throw Error("conflict", "as: entity " + copy + " already exists");
      auto next = scene();
      auto entity = next["entities"][id];
      if (cmd.contains("offset")) {
        auto offset = point(cmd["offset"], "offset");
        auto p = entity.value("position", Json::array({0, 0, 0})); // Left out when as the prefab
        entity["position"] = {p[0].get<float>() + offset.x, p[1].get<float>() + offset.y,
                              p[2].get<float>() + offset.z};
      }
      keepShape(entity, id);
      next["entities"][copy] = entity;
      adopt(next);
      return {{"id", copy}, {"entities", world.entities.size()}};
    }
    if (op == "remove") {
      const auto &ids = field(cmd, "ids");
      if (!ids.is_array() || ids.empty())
        invalid("ids: expected a list of entity ids");
      auto next = scene();
      for (const auto &id : ids) {
        if (!id.is_string() || !world.entities.contains(id.get<std::string>()))
          throw Error("not_found", "ids: unknown entity " + id.dump());
        world.removeFrom(next, id.get<std::string>()); // A part: through its owner's parts
      }
      // What will exist afterwards, parts included (they are made from their owners' prefabs).
      std::set<std::string> alive;
      for (const auto &x : expandPrefabs(next["entities"],
                                         world.prefabs.is_null() ? Json::object() : world.prefabs))
        alive.insert(x.id);
      // Say who still points at a removed entity instead of failing on the reference.
      auto used = [&](const std::string &where) {
        throw Error("conflict", "ids: an entity is still used by " + where +
                                    "; change or remove that reference in the same batch");
      };
      if (next.contains("look_at") && next["look_at"].is_string() &&
          !alive.contains(next["look_at"].get<std::string>()))
        used("look_at");
      if (next.contains("controls") && next["controls"].contains("player") &&
          !alive.contains(next["controls"]["player"].get<std::string>()))
        used("controls.player");
      if (next.contains("follow") && !alive.contains(next["follow"]["id"].get<std::string>()))
        used("follow.id");
      if (next.contains("animation") && next["animation"].contains("entities"))
        for (const auto &[key, track] : next["animation"]["entities"].items())
          if (!alive.contains(key))
            used("animation.entities." + key);
      for (const auto &[key, other] : next["entities"].items())
        if (other.contains("parent") && !alive.contains(other["parent"].get<std::string>()))
          used("entities." + key + ".parent");
      if (next.contains("triggers"))
        for (const auto &[key, trigger] : next["triggers"].items())
          if (trigger.contains("who") && trigger["who"].contains("ids"))
            for (const auto &item : trigger["who"]["ids"])
              if (!alive.contains(item.get<std::string>()))
                used("triggers." + key + ".who.ids");
      adopt(next);
      return {{"removed", ids}, {"entities", world.entities.size()}};
    }
    if (op == "rename") {
      auto id = entityId(cmd, "id");
      partOf(id, "rename");
      auto to = text(cmd, "to");
      if (world.entities.contains(to))
        throw Error("conflict", "to: entity " + to + " already exists");
      // An id after the rename: the entity itself, or one of its parts (OWNER.PART).
      auto renamed = [&](const Json &v) -> std::optional<std::string> {
        if (!v.is_string())
          return std::nullopt;
        auto s = v.get<std::string>();
        if (s == id)
          return to;
        if (s.rfind(id + ".", 0) == 0 && world.entities.contains(s)) {
          for (auto at = s; !world.entities.at(at).owner.empty();) {
            at = world.entities.at(at).owner;
            if (at == id)
              return to + s.substr(id.size());
          }
        }
        return std::nullopt;
      };
      auto next = scene();
      next["entities"][to] = next["entities"][id];
      keepShape(next["entities"][to], id);
      next["entities"].erase(id);
      // References follow the new name.
      for (auto &[key, other] : next["entities"].items())
        if (other.contains("parent") && other["parent"] == id)
          other["parent"] = to;
      if (next.contains("triggers"))
        for (auto &[key, trigger] : next["triggers"].items())
          if (trigger.contains("who") && trigger["who"].contains("ids"))
            for (auto &item : trigger["who"]["ids"])
              if (auto r = renamed(item))
                item = *r;
      if (next.contains("controls") && next["controls"].contains("player"))
        if (auto r = renamed(next["controls"]["player"]))
          next["controls"]["player"] = *r;
      if (next.contains("triggers")) // Literal targets of actions ($entity and the like stay)
        for (auto &[key, trigger] : next["triggers"].items())
          eachAction(trigger["actions"], [&](Json &action) { // Nested if/after lists too
            if (action.contains("if") || action.contains("after"))
              return;
            auto it = action.begin();
            if (it == action.end())
              return;
            auto &v = it.value();
            if (it.key() == "remove" && renamed(v))
              v = *renamed(v);
            else if (it.key() != "spawn" && v.is_object() && v.contains("id") && renamed(v["id"]))
              v["id"] = *renamed(v["id"]);
            else if (it.key() == "spawn" && v.is_object() && v.contains("entity") &&
                     v["entity"].is_object() && v["entity"].value("parent", std::string()) == id)
              v["entity"]["parent"] = to; // Spawned children of the renamed entity
          });
      if (next.contains("hud") && next["hud"].contains("elements"))
        for (auto &[key, element] : next["hud"]["elements"].items())
          for (auto field : {"text", "label", "value", "visible"})
            if (element.contains(field) && element[field].is_string()) {
              // One pass: never search the text just inserted (the new id may contain the old).
              auto text = element[field].get<std::string>(), needle = "{" + id + ".";
              std::string out;
              size_t from = 0;
              for (size_t at; (at = text.find(needle, from)) != std::string::npos;
                   from = at + needle.size())
                out += text.substr(from, at - from) + "{" + to + ".";
              element[field] = out + text.substr(from);
            }
      if (next.contains("look_at"))
        if (auto r = renamed(next["look_at"]))
          next["look_at"] = *r;
      if (next.contains("follow"))
        if (auto r = renamed(next["follow"]["id"]))
          next["follow"]["id"] = *r;
      if (next.contains("animation") && next["animation"].contains("entities") &&
          next["animation"]["entities"].contains(id)) {
        next["animation"]["entities"][to] = next["animation"]["entities"][id];
        next["animation"]["entities"].erase(id);
      }
      adopt(next);
      return {{"id", to}};
    }
    if (op == "diff") {
      const World *base = nullptr;
      auto from = cmd.contains("from") ? text(cmd, "from") : std::string("previous");
      if (from == "previous") {
        if (undone.empty())
          throw Error("not_found", "from: there is no previous state");
        base = &undone.back().world;
      } else if (auto found = checkpoints.find(from); found != checkpoints.end())
        base = &found->second;
      else
        throw Error("not_found", "from: unknown checkpoint " + from + " (or use \"previous\")");
      auto changes = Json::diff(base->snapshot(), scene());
      return {{"from", from}, {"changes", changes}, {"count", changes.size()}};
    }

    if (op == "version")
      return version();
    if (op == "record")
      return record(cmd);
    if (op == "schema")
      return schema();
    if (op == "raycast") {
      auto direction = point(field(cmd, "direction"), "direction");
      if (!direction.x && !direction.y && !direction.z)
        invalid("direction: must not be [0, 0, 0]");
      std::set<std::string> ignore;
      if (auto it = cmd.find("ignore"); it != cmd.end()) {
        if (!it->is_array())
          invalid("ignore: expected array of entity ids");
        for (const auto &id : *it) {
          if (!id.is_string())
            invalid("ignore: expected array of entity ids");
          ignore.insert(id.get<std::string>());
        }
      }
      spatial.sync(world);
      auto it = cmd.find("water");
      return {{"hit", toJson(spatial.raycast(point(field(cmd, "origin"), "origin"), direction,
                                             real(cmd, "range", 10000, 0, 100000),
                                             it == cmd.end() || flag(cmd, "water"), ignore))}};
    }
    if (op == "pick") {
      auto [w, h] = frameSize(cmd);
      float x = real(cmd, "x", 0, 0, float(w)), y = real(cmd, "y", 0, 0, float(h));
      field(cmd, "x"), field(cmd, "y");
      View view(world, w, h);
      auto direction = view.ray(x, y);
      spatial.sync(world);
      return {{"hit", toJson(spatial.raycast(view.eye, direction, 20000))},
              {"ray", {{"origin", view.eye}, {"direction", direction}}}};
    }
    if (op == "project") {
      auto [w, h] = frameSize(cmd);
      const auto &points = field(cmd, "points");
      if (!points.is_array() || points.size() > 4096)
        invalid("points: expected array of at most 4096 [x, y, z] points");
      View view(world, w, h);
      auto result = Json::array();
      for (size_t i = 0; i < points.size(); i++) {
        auto projected = view.project(point(points[i], "points[" + std::to_string(i) + "]"));
        result.push_back(projected ? Json{projected->x, projected->y, projected->z} : Json());
      }
      return {{"points", result}};
    }
    if (op == "look") {
      auto [w, h] = frameSize(cmd);
      return look(cmd, w, h);
    }
    if (op == "query") {
      auto center = point(field(cmd, "center"), "center");
      float radius = real(cmd, "radius", 0, 0, 100000);
      field(cmd, "radius");
      std::string kind = cmd.contains("kind") ? text(cmd, "kind") : "";
      std::string tag =
          cmd.contains("has_tag") ? text(cmd, "has_tag") : ""; // "tag" is the reply id
      int limit = integer(cmd.value("limit", Json(512)), 1, 512, "limit");
      spatial.sync(world);
      auto found = Json::array();
      for (const auto &[id, e] : world.entities) {
        if ((!kind.empty() && e.kind != kind) ||
            (!tag.empty() && std::find(e.tags.begin(), e.tags.end(), tag) == e.tags.end()))
          continue;
        auto offset = e.position - center;
        float distance = std::sqrt(offset.x * offset.x + offset.y * offset.y + offset.z * offset.z);
        if (distance > radius)
          continue;
        Json item = {
            {"id", id}, {"kind", e.kind}, {"position", e.position}, {"distance", distance}};
        if (!e.tags.empty())
          item["tags"] = e.tags;
        if (auto box = spatial.bounds(id))
          item["bounds"] = {{"min", box->first}, {"max", box->second}};
        found.push_back(item);
      }
      std::sort(found.begin(), found.end(), [](const Json &a, const Json &b) {
        return a["distance"].get<float>() < b["distance"].get<float>();
      });
      if (found.size() > size_t(limit))
        found.erase(found.begin() + limit, found.end());
      return {{"entities", found}};
    }
    if (op == "ground") {
      float x = real(cmd, "x", 0, -100000, 100000), z = real(cmd, "z", 0, -100000, 100000);
      field(cmd, "x"), field(cmd, "z");
      spatial.sync(world);
      auto hit = spatial.raycast({x, 20000, z}, {0, -1, 0}, 40000);
      return {{"y", hit->point.y},
              {"surface", hit->surface},
              {"id", hit->id.empty() ? Json() : Json(hit->id)},
              {"normal", hit->normal}};
    }
    if (op == "checkpoint") {
      auto key = name(cmd);
      if (!checkpoints.contains(key) && checkpoints.size() >= 64)
        throw Error("limit", "at most 64 checkpoints; forget one first");
      checkpoints.insert_or_assign(key, world);
      return {{"name", key}, {"tick", world.tick}};
    }
    if (op == "restore" || op == "forget") {
      auto key = name(cmd);
      auto found = checkpoints.find(key);
      if (found == checkpoints.end())
        throw Error("not_found", "unknown checkpoint: " + key);
      if (op == "forget") {
        checkpoints.erase(found);
        return {{"name", key}};
      }
      world = found->second;
      changed();
      return {{"name", key}, {"tick", world.tick}, {"entities", world.entities.size()}};
    }
    if (op == "checkpoints") {
      auto list = Json::object();
      for (const auto &[key, saved] : checkpoints)
        list[key] = {{"tick", saved.tick}, {"entities", saved.entities.size()}};
      return list;
    }
    if (op == "inspect") {
      if (!cmd.contains("id"))
        return world.snapshot();
      return world.entityJson(text(cmd, "id")); // A part too, with its prefab applied
    }
    if (op == "icon") { // The launcher and window icon as it will look, as a PNG
      int size = cmd.contains("size") ? integer(cmd["size"], 16, 1024, "size") : 192;
      auto icon = gameIcon(world, size);
      return {{"png", base64(encodePng(size, size, icon.bytes.data(), false))},
              {"size", size},
              {"generated", world.game.icon.empty()}};
    }
    if (op == "prefabs") // Ready-made prefabs and the scene's own, to use, copy or build on
      return {{"builtin", builtinPrefabs()},
              {"scene", world.prefabs.is_null() ? Json::object() : world.prefabs}};
    if (op == "assets") {
      auto models = Json::object();
      for (auto &[name, model] : world.models)
        if (name.find('\n') == std::string::npos) // Material variants share their asset's entry
          models[name] = model->info();
      return {{"builtin", catalog()}, {"models", models}};
    }
    if (op == "listen")
      return listen(cmd);
    if (op == "input")
      return input(cmd);
    if (op == "tap") { // A finger on the HUD: whatever button or stick is there is pressed
      auto [w, h] = frameSize(cmd);
      auto coordinate = [&](const char *key, int size) {
        const auto &v = field(cmd, key);
        if (!v.is_number() || v < 0 || v > size)
          invalid(std::string(key) + ": expected pixels within the frame (0 to " +
                  std::to_string(size) + ")");
        return v.get<float>();
      };
      float x = coordinate("x", w), y = coordinate("y", h);
      auto touch = touchHud(world, w, h, x, y);
      if (!touch)
        return {{"hit", nullptr}, {"tick", world.tick}};
      Json actions = Json::object();
      if (touch->stick)
        actions[touch->action] = touch->x, actions[touch->actionY] = touch->y;
      else
        actions[touch->action] = 1;
      Json press = {
          {"op", "input"}, {"actions", actions}, {"frames", cmd.value("frames", Json(1))}};
      auto result = input(press);
      result["hit"] = actions;
      return result;
    }
    if (op == "eval") { // An expression as the game logic sees it now
      auto expr = text(cmd, "expr");
      return {{"value", evaluate(expr, world)}};
    }
    if (op == "files") // What a build would ship
      return sceneFiles(world);
    if (op == "hud") { // The HUD as laid out for a frame size: what a player would read
      auto [w, h] = frameSize(cmd);
      return hudReport(world, w, h);
    }
    if (op == "model") {
      try {
        return Model(confine(world.folder / text(cmd, "file"))).info();
      } catch (const Error &) {
        throw;
      } catch (const std::exception &error) {
        throw Error("asset_error", error.what());
      }
    }
    if (op == "place" || op == "reload") {
      auto next = world.snapshot();
      if (op == "place") {
        auto id = text(cmd, "id");
        next["entities"][id] = field(cmd, "entity");
      }
      auto origin = world.origin;
      auto saves = world.saves;
      world = World::parse(next, world.folder, op == "place" ? &world : nullptr);
      world.origin = origin, world.saves = saves;
      if (op == "reload")
        spatial.clear();
      changed();
    } else if (op == "patch") {
      auto next = world.snapshot();
      const auto &patch = field(cmd, "data");
      if (!patch.is_object())
        invalid("data: expected object (JSON Merge Patch)");
      next.merge_patch(patch);
      world = World::parse(next, world.folder, &world);
      changed(); // Any field (animation tracks, clips, weather...) can change what is drawn

    } else if (op == "step") {
      int frames = integer(field(cmd, "frames"), 0, 36000, "frames");
      auto events = advance(physics, world, frames); // Physics, triggers and held controls
      events["tick"] = world.tick;
      events["entities"] = world.entities.size();
      return events;
    } else if (op == "save") {
      auto file = text(cmd, "file");
      save(file, world.snapshot(file));
    } else if (op == "render" || op == "bench") {
      auto [w, h] = frameSize(cmd);
      bool encode = op == "render" && flag(cmd, "inline");
      int frames = op == "bench" ? integer(field(cmd, "frames"), 1, 3600, "frames") : 1;
      bool sweep = false;
      if (auto it = cmd.find("sweep"); it != cmd.end()) {
        if (!it->is_boolean())
          invalid("sweep: expected true or false");
        sweep = it->get<bool>();
      }
      auto file = op == "render" && (!encode || cmd.contains("file")) ? text(cmd, "file") : "";
      if (!file.empty())
        confine(file); // Fail before rendering, not after.
      if (!renderer) {
        try {
          renderer = std::make_unique<Renderer>();
        } catch (const std::exception &error) {
          throw Error("gpu_unavailable", error.what());
        }
      }
      renderer->showHud = !cmd.contains("hud") || flag(cmd, "hud");
      // A benchmark steps its own copy of the world with its own physics engine, the
      // same way step and record do, and leaves the session untouched.
      Physics bench;
      auto result = renderer->capture(world, w, h, file, frames, sweep, encode,
                                      [&](World &copy, int n) { advance(bench, copy, n); });
      if (op == "bench")
        result["physics"] = world.dynamic();
      if (op == "render" && flag(cmd, "objects"))
        result["objects"] = look(Json::object(), w, h)["objects"];
      return result;
    }
    return {{"tick", world.tick}, {"entities", world.entities.size()}};
  }
};
void reply(const Json &data) {
  std::cout << data.dump(-1, ' ', false, Json::error_handler_t::replace) << std::endl;
}
Json failure(const std::exception &e) {
  std::string code = "error";
  if (auto error = dynamic_cast<const Error *>(&e))
    code = error->code;
  else if (dynamic_cast<const Json::parse_error *>(&e))
    code = "parse_error";
  else if (dynamic_cast<const Json::exception *>(&e) ||
           dynamic_cast<const std::invalid_argument *>(&e))
    code = "invalid_request";
  return {{"ok", false}, {"error", plain(e.what())}, {"code", code}};
}
Json answer(Session &session, const std::string &line) {
  Json tag;
  Json response;
  try {
    auto cmd = Json::parse(line);
    if (cmd.is_object() && cmd.contains("tag"))
      tag = cmd["tag"];
    response = {{"ok", true}, {"result", session.execute(cmd)}};
  } catch (const std::exception &e) {
    response = failure(e);
  }
  if (!tag.is_null())
    response["tag"] = tag;
  return response;
}
std::string journalPath; // serve --journal FILE appends every request and reply
void serve(Session &session) {
  std::ofstream journal;
  if (!journalPath.empty()) {
    journal.open(journalPath, std::ios::app | std::ios::binary);
    if (!journal)
      throw Error("io_error", "cannot open journal " + journalPath);
  }
  std::string line;
  while (std::getline(std::cin, line)) {
    if (line.find_first_not_of(" \t\r") == std::string::npos)
      continue;
    auto response = answer(session, line);
    if (journal.is_open()) {
      Json request;
      try {
        request = Json::parse(line);
      } catch (const std::exception &) {
        request = line;
      }
      journal << Json{{"request", request}, {"response", response}}.dump(
                     -1, ' ', false, Json::error_handler_t::replace)
              << '\n';
      journal.flush();
    }
    reply(response);
  }
}
// Re-runs a journal and compares replies; timings and file output are not compared.
Json replay(Session &session, const std::string &file) {
  std::ifstream in(file, std::ios::binary);
  if (!in)
    throw Error("io_error", "cannot read " + file);
  // Fields that legitimately differ between runs or machines; everything else in a reply
  // (sizes, codec, frames, ticks, version, protocol...) must match.
  static const std::map<std::string, std::set<std::string>> volatileFields = {
      {"render", {"gpu", "mean_ms", "png", "triangles", "submitted_triangles"}},
      {"bench", {"gpu", "mean_ms", "triangles", "submitted_triangles"}},
      {"record", {"gpu", "render_fps", "bytes"}},
      {"version", {"platform", "root"}}};
  auto normal = [&](const std::string &op, Json reply) {
    auto found = volatileFields.find(op);
    if (found != volatileFields.end() && reply.is_object() && reply.contains("result") &&
        reply["result"].is_object())
      for (const auto &key : found->second)
        reply["result"].erase(key);
    return reply;
  };
  std::string line;
  int count = 0, matched = 0, number = 0;
  auto mismatches = Json::array();
  while (std::getline(in, line)) {
    number++;
    if (line.find_first_not_of(" \t\r") == std::string::npos)
      continue;
    Json entry;
    try {
      entry = Json::parse(line);
    } catch (const Json::parse_error &) {
      throw Error("parse_error", file + ":" + std::to_string(number) + ": not a journal line");
    }
    if (!entry.is_object() || !entry.contains("request") || !entry.contains("response"))
      throw Error("parse_error",
                  file + ":" + std::to_string(number) + ": expected request and response");
    const auto &request = entry["request"];
    auto got = answer(session, request.is_string() ? request.get<std::string>() : request.dump());
    const auto &expected = entry["response"];
    std::string op = request.is_object() && request.contains("op") && request["op"].is_string()
                         ? request["op"].get<std::string>()
                         : "";
    bool same = normal(op, got) == normal(op, expected);
    count++;
    if (same)
      matched++;
    else if (mismatches.size() < 10)
      mismatches.push_back({{"line", number}, {"op", op}, {"expected", expected}, {"got", got}});
  }
  return {{"requests", count}, {"matched", matched}, {"mismatches", mismatches}};
}
Json number(const char *arg) {
  try {
    return Json::parse(arg);
  } catch (const Json::parse_error &) {
    invalid(std::string("expected a number, got '") + arg + "'");
  }
}
Json command(const std::string &op, int argc, char **argv) {
  Json cmd = {{"op", op}};
  if (op == "place" && argc == 11) {
    std::string source = argv[4];
    cmd["id"] = argv[3];
    auto &entity = cmd["entity"];
    entity["position"] = Json::array({number(argv[5]), number(argv[6]), number(argv[7])});
    entity["scale"] = number(argv[8]);
    auto yaw = number(argv[9]);
    if (catalog().contains(source)) {
      if (yaw != 0)
        invalid("yaw is only available for models");
      entity["kind"] = source;
    } else {
      entity["kind"] = "model";
      entity["asset"] =
          fs::absolute(source)
              .lexically_normal()
              .lexically_proximate(fs::absolute(argv[2]).parent_path().lexically_normal())
              .generic_string();
      entity["yaw"] = yaw;
    }
  } else if (op == "record" && (argc == 5 || argc == 7 || argc == 8)) {
    cmd["file"] = argv[3];
    cmd["seconds"] = number(argv[4]);
    if (argc >= 7) {
      cmd["width"] = number(argv[5]);
      cmd["height"] = number(argv[6]);
    }
    if (argc == 8)
      cmd["fps"] = number(argv[7]);
  } else if (op == "inspect" && argc == 4)
    cmd["id"] = argv[3];
  else if (op == "inspect" && argc == 3)
    return cmd;
  else if (op == "patch" && argc == 5)
    cmd["data"] = load(argv[3]);
  else if (op == "step" && argc == 5)
    cmd["frames"] = number(argv[3]);
  else if ((op == "bench" || op == "render") && (argc == 4 || argc == 6)) {
    if (op == "bench")
      cmd["frames"] = number(argv[3]);
    else
      cmd["file"] = argv[3];
    if (argc == 6) {
      cmd["width"] = number(argv[4]);
      cmd["height"] = number(argv[5]);
    }
  } else
    invalid("invalid arguments for '" + op + "'; see rylvo --help");
  return cmd;
}
const char *usage =
    "Rylvo " RYLVO_VERSION " - a CLI-first 3D engine for scripts and agents\n"
    "usage:\n"
    "  rylvo --help | --version | version | schema\n"
    "  rylvo mcp scene.json [--root DIR]   Model Context Protocol server on stdio\n"
    "  rylvo build scene.json out-folder [--zip] [--force] [--runtime FILE] [--name NAME]\n"
    "  rylvo assets list | inspect file.gltf[#node]\n"
    "  rylvo assets search [query] [--type model|material|hdri] [--source S] [--limit N]\n"
    "  rylvo assets fetch ID [folder] [--resolution 1k|2k|4k]   (ID: polyhaven:x, ambientcg:x,\n"
    "                     khronos:x, sketchfab:uid with SKETCHFAB_TOKEN)\n"
    "  rylvo assets import pack.zip [folder] | credits [folder] | convert source new.glb\n"
    "  rylvo <command> scene.json [args]\n"
    "    inspect [id]\n"
    "    patch edits.json out.json\n"
    "    step ticks out.json\n"
    "    place id kind-or-file x y z scale yaw out.json\n"
    "    render out.png [width height]\n"
    "    record out.mp4 seconds [width height [fps]]   video via ffmpeg\n"
    "    bench frames [width height]\n"
    "    serve [--journal FILE] JSON lines on stdin, one reply per request\n"
    "    replay journal.jsonl   re-run a journal and compare the replies\n"
    "  --root DIR (any scene command): read and write files only inside DIR\n"
    "  --saves DIR (serve, play...): where save_game writes saved games\n"
    "  rylvo play scene.json --dev [PORT]   also open the developer channel (docs/dev.md)\n"
    "  rylvo device [REQUEST] [--local] [--port N] [--serial S] [--adb PATH]\n"
    "                                      talk to a running game (--dev APK or play --dev)\n"
#ifndef __ANDROID__
    "    play                   live viewport (WASD, arrows, Esc)\n"
#endif
    "Replies are JSON: {\"ok\":true,\"result\":...} or {\"ok\":false,\"error\":...,\"code\":...}.\n"
    "Protocol: https://github.com/iHOWi2/rylvo/blob/main/docs/protocol.md\n";
} // namespace
} // namespace rylvo
namespace rylvo {
namespace {
std::string savesPath; // --saves DIR
int devPort = 0;       // play --dev [PORT]
// Where a game's saved games live: --saves, or for play (a person's game) the user's data
// folder named after the game id, or for serve and the other commands a saves folder beside
// the scene (so an agent sees and cleans what its tests write).
std::filesystem::path savesFolder(const World &w, const std::string &scene, bool player) {
  namespace fs = std::filesystem;
  if (!savesPath.empty())
    return fs::absolute(savesPath);
  if (!player)
    return w.folder / "saves";
  std::string name = w.game.id.empty() ? fs::path(scene).stem().string() : w.game.id;
  for (auto &c : name)
    if (!std::isalnum((unsigned char)c) && c != '.' && c != '_' && c != '-')
      c = '_';
#ifdef _WIN32
  const char *base = std::getenv("APPDATA");
  return fs::path(base ? base : ".") / "Rylvo" / name / "saves";
#else
  const char *xdg = std::getenv("XDG_DATA_HOME"), *home = std::getenv("HOME");
  fs::path base = xdg && *xdg ? fs::path(xdg) : home ? fs::path(home) / ".local" / "share" : ".";
  return base / "rylvo" / name / "saves";
#endif
}
} // namespace
} // namespace rylvo

int main(int argc, char **argv) try {
  using namespace rylvo;
#ifdef __ANDROID__
  // Termux's library search path can shadow Android's binder dependencies.
  if (std::getenv("LD_LIBRARY_PATH")) {
    unsetenv("LD_LIBRARY_PATH");
    execv("/proc/self/exe", argv);
    throw std::runtime_error("could not restart with Android library paths");
  }
#endif
  // The MCP server parses its own options, including --root.
  if (argc > 1 && std::string(argv[1]) == "mcp") {
    if (argc < 3)
      invalid("usage: rylvo mcp scene.json [--root DIR]");
    return pythonTool("rylvo-mcp.py", argc, argv);
  }
  // --root DIR may appear anywhere after the command; strip it before positional parsing.
  std::vector<char *> args(argv, argv + argc);
  for (size_t i = 2; i < args.size();)
    if (std::string(args[i]) == "--journal") {
      if (i + 1 >= args.size())
        invalid("--journal needs a file");
      journalPath = args[i + 1];
      args.erase(args.begin() + i, args.begin() + i + 2);
    } else if (std::string(args[i]) == "--dev" && std::string(args[1]) == "play") {
      devPort = 7878;
      if (i + 1 < args.size() && std::isdigit((unsigned char)args[i + 1][0])) {
        devPort = std::atoi(args[i + 1]);
        args.erase(args.begin() + i + 1);
      }
      if (devPort < 1 || devPort > 65535)
        invalid("--dev: expected a port from 1 to 65535");
      args.erase(args.begin() + i);
    } else if (std::string(args[i]) == "--saves") {
      if (i + 1 >= args.size())
        invalid("--saves needs a folder");
      savesPath = args[i + 1];
      args.erase(args.begin() + i, args.begin() + i + 2);
    } else if (std::string(args[i]) == "--root") {
      if (i + 1 >= args.size())
        invalid("--root needs a folder");
      setRoot(args[i + 1]);
      args.erase(args.begin() + i, args.begin() + i + 2);
    } else
      i++;
  // A built game: started without arguments next to game/scene.json, it plays that scene.
  static std::string gameScene;
  if (args.size() == 1) {
    std::error_code ignore;
    auto scene = selfPath().parent_path() / "game" / "scene.json";
    if (fs::is_regular_file(scene, ignore)) {
      gameScene = scene.string();
      static std::string play = "play";
      args = {argv[0], play.data(), gameScene.data()};
      if (fs::is_regular_file(scene.parent_path() / "dev.txt", ignore)) // Built with --dev
        devPort = 7878;
    }
  }
  argc = int(args.size());
  args.push_back(nullptr);
  argv = args.data();
  std::string op = argc > 1 ? argv[1] : "";
  if (op == "device") // Talks to a running game; needs no scene
    return deviceCommand(argc, argv);
  if (argc < 2 || op == "--help" || op == "-h" || op == "help") {
    std::cout << usage;
    return 0;
  }
  if (op == "--version" || op == "-V") {
    std::cout << "rylvo " RYLVO_VERSION "\n";
    return 0;
  }
  if (op == "version") {
    reply({{"ok", true}, {"result", version()}});
    return 0;
  }
  if (op == "schema") {
    std::cout << schema().dump(2) << "\n";
    return 0;
  }

  if (op == "assets") {
    std::string sub = argc > 2 ? argv[2] : "";
    if (sub == "list" && argc == 3)
      reply({{"ok", true}, {"result", catalog()}});
    else if (sub == "inspect" && argc == 4 && [&] {
               auto e = fs::path(argv[3]).extension().string();
               std::transform(e.begin(), e.end(), e.begin(),
                              [](unsigned char c) { return char(std::tolower(c)); });
               return e == ".wav" || e == ".mp3" || e == ".flac" || e == ".ogg";
             }()) {
      auto clip = loadAudio(fs::absolute(argv[3]));
      auto info = analyze(toFloat(*clip), clip->channels);
      info["channels"] = clip->channels;
      reply({{"ok", true}, {"result", info}});
    } else if (sub == "inspect" && argc == 4)
      try {
        reply({{"ok", true}, {"result", Model(fs::absolute(argv[3])).info()}});
      } catch (const std::exception &error) {
        throw Error("asset_error", error.what());
      }
    else if (sub == "search" || sub == "fetch" || sub == "import" || sub == "credits" ||
             sub == "convert")
      return pythonTool("rylvo-assets.py", argc, argv);
    else
      invalid("usage: rylvo assets list | inspect | search | fetch | import | credits | convert; "
              "see rylvo --help");
    return 0;
  }
  if (op == "build") {
    if (argc < 4)
      invalid("usage: rylvo build scene.json out-folder [--zip] [--force] [--runtime FILE] [--name "
              "NAME] "
              "[--target desktop|android]");
    BuildOptions options;
    for (int i = 4; i < argc; i++) {
      std::string flag = argv[i];
      auto value = [&] {
        if (i + 1 >= argc)
          invalid(flag + " needs a value");
        return std::string(argv[++i]);
      };
      if (flag == "--zip")
        options.zip = true;
      else if (flag == "--force")
        options.force = true;
      else if (flag == "--runtime")
        options.runtime = value();
      else if (flag == "--name")
        options.name = value();
      else if (flag == "--target")
        options.target = value();
      else if (flag == "--unsigned")
        options.unsign = true;
      else if (flag == "--dev")
        options.dev = true;
      else if (flag == "--keystore")
        options.keystore = value();
      else if (flag == "--alias")
        options.alias = value();
      else
        invalid("unknown option " + flag);
    }
    if (!options.keystore.empty()) { // The password never goes on the command line
      auto *password = std::getenv("RYLVO_KEYSTORE_PASSWORD");
      if (!password)
        invalid("--keystore: set RYLVO_KEYSTORE_PASSWORD to the keystore password");
      options.password = password;
    }
    auto world = World::parse(load(argv[2]), fs::absolute(argv[2]).parent_path());
    world.origin = fs::path(argv[2]).filename().string();
    if (options.name.empty() && !world.game.active()) // No game settings: name it after the file
      options.name = fs::path(argv[2]).stem().string();
    reply({{"ok", true}, {"result", buildGame(world, argv[3], options)}});
    return 0;
  }
  static const std::vector<std::string> commands = {"inspect", "patch", "step",  "place", "render",
                                                    "record",  "bench", "serve", "play",  "replay"};
  if (std::find(commands.begin(), commands.end(), op) == commands.end())
    throw Error("unknown_op", "unknown command '" + op + "'; see rylvo --help");
  if (argc < 3)
    invalid("missing scene path; usage: rylvo " + op + " scene.json ...");
  Session session{
      World::parse(load(argv[2]), fs::absolute(argv[2]).parent_path()), {}, {}, {}, {}, {}, {}};
  session.world.origin = fs::path(argv[2]).filename().string(); // For restart
  session.world.saves = savesFolder(session.world, argv[2], op == "play");
  if (op == "serve" && argc == 3) {
    serve(session);
    return 0;
  }
  if (op == "replay" && argc == 4) {
    auto result = replay(session, argv[3]);
    bool ok = result["matched"] == result["requests"];
    reply({{"ok", ok}, {"result", result}});
    return ok ? 0 : 1;
  }
  if (op == "play" && argc == 3) {
#ifdef __ANDROID__
    throw Error("unavailable", "play needs a desktop; use render or serve on Termux");
#else
    AudioPlayer speakers; // Plays the scene's sounds when an output device exists
    speakers.update(session.world);
    DevServer dev;
    if (devPort) {
      dev.listenTcp(devPort);
      std::fprintf(stderr, "dev channel on 127.0.0.1:%d (rylvo device --local --port %d)\n",
                   devPort, devPort);
    }
    Renderer(true).play(session.world, [&](World &w, int n) {
      dev.poll(w, session.physics, w.game.width, w.game.height);
      if (dev.paused || n == 0)
        return;
      try {
        dev.hold(w);
        auto events = Session::advance(session.physics, w, n);
        dev.record(events);
        for (const auto &e : events.value("triggers", Json::array())) { // The game's log
          auto name = e["trigger"].get<std::string>();
          for (const auto &line : e.value("log", Json::array()))
            std::fprintf(stderr, "[%s] %s\n", name.c_str(), line.get<std::string>().c_str());
          for (const auto &error : e.value("errors", Json::array()))
            std::fprintf(stderr, "[%s] action failed: %s\n", name.c_str(),
                         error.get<std::string>().c_str());
        }
      } catch (const Error &) { // Leaving the world stops motion; the viewer stays open
      }
      speakers.update(w);
    });
    return 0;
#endif
  }
  auto result = session.execute(command(op, argc, argv));
  if (op == "step" || op == "patch" || op == "place")
    save(argv[argc - 1], session.world.snapshot(argv[argc - 1]));
  reply({{"ok", true}, {"result", result}});
  return 0;
} catch (const std::exception &e) {
  rylvo::reply(rylvo::failure(e));
  return 1;
}
