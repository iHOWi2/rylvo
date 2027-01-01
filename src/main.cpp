#include "render.hpp"
#include "model.hpp"
#include "query.hpp"
#include "physics.hpp"
#include "schema.hpp"
#include "video.hpp"
#include <chrono>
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
constexpr int protocolVersion = 1;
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
      {"render", {"file", "width", "height", "inline", "objects"}},
      {"record",
       {"file", "width", "height", "fps", "seconds", "frames", "codec", "quality", "bit_depth",
        "supersample"}},
      {"raycast", {"origin", "direction", "range", "water", "ignore"}},
      {"pick", {"x", "y", "width", "height"}},
      {"project", {"points", "width", "height"}},
      {"look", {"width", "height", "columns", "rows"}},
      {"query", {"center", "radius", "kind", "limit"}},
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
      {"schema", {}}};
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
    return spatial.look(world, w, h, columns, rows);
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
    if (std::max(rw, rh) > r.maxSize())
      throw Error("limit", "this GPU renders at most " + std::to_string(r.maxSize()) +
                               " pixels per side; lower the size or supersample");
    long long ticks = std::llround(frames * 60.0 / fps);
    if (world.tick > 100000000 - ticks)
      throw Error("limit", "tick limit exceeded (at most 100000000)");
    std::unique_ptr<Encoder> encoder;
    if (format.codec == "png")
      fs::create_directories(file);
    else
      encoder = std::make_unique<Encoder>(file, w, h, fps, format);
    auto started = std::chrono::steady_clock::now(), reported = started;
    int start = world.tick;
    long long done = 0;
    World previous = world;
    auto contacts = Json::array();
    size_t contactsTotal = 0;
    auto advance = [&] {
      previous = world;
      if (world.dynamic()) {
        auto events = physics.step(world, 1);
        contactsTotal += events["contacts_total"].get<size_t>();
        for (auto &c : events["contacts"])
          if (contacts.size() < 256)
            contacts.push_back(c);
      } else
        world.step(1);
      done++;
    };
    std::vector<unsigned char> rendered, scaled;
    size_t bytes = 0;
    for (long long k = 0; k < frames; k++) {
      double target = k * 60.0 / fps; // Ticks after the start
      while (done < (long long)std::ceil(target - 1e-9))
        advance();
      double t = target - double(done - 1);
      World shown = done == 0 || t >= 1 - 1e-9 ? world : between(previous, world, float(t));
      shown.animate((start + target) / 60.0); // Tracks and camera rigs at the exact frame time
      r.still(shown, rw, rh, float((start + target) / 60.0), true, rendered);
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
        replaceFile(fs::path(file) / name, [&](const fs::path &path) {
          std::ofstream out(path, std::ios::binary);
          out.write(reinterpret_cast<const char *>(png.data()), std::streamsize(png.size()));
          out.close();
          return bool(out);
        });
      }
      auto now = std::chrono::steady_clock::now();
      if (now - reported > std::chrono::seconds(2)) {
        std::fprintf(stderr, "rylvo: recorded %lld/%lld frames\n", k + 1, frames);
        reported = now;
      }
    }
    while (done < ticks)
      advance();
    if (encoder) {
      encoder->finish();
      bytes = size_t(fs::file_size(file));
    }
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
                   {"ticks", ticks}});
    if (world.dynamic())
      result.update({{"contacts", contacts}, {"contacts_total", contactsTotal}});
    return result;
  }
  void changed() {
    physics.invalidate();
    if (renderer)
      renderer->invalidate();
  }

  Json run(const Json &cmd) {
    validate(cmd);
    auto op = cmd.at("op").get<std::string>();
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
      int limit = integer(cmd.value("limit", Json(512)), 1, 512, "limit");
      spatial.sync(world);
      auto found = Json::array();
      for (const auto &[id, e] : world.entities) {
        if (!kind.empty() && e.kind != kind)
          continue;
        auto offset = e.position - center;
        float distance = std::sqrt(offset.x * offset.x + offset.y * offset.y + offset.z * offset.z);
        if (distance > radius)
          continue;
        Json item = {
            {"id", id}, {"kind", e.kind}, {"position", e.position}, {"distance", distance}};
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
      auto state = world.snapshot();
      if (!cmd.contains("id"))
        return state;
      auto id = text(cmd, "id");
      if (!state["entities"].contains(id))
        throw Error("not_found", "unknown entity: " + id);
      return state["entities"][id];
    }
    if (op == "assets") {
      auto models = Json::object();
      for (auto &[name, model] : world.models)
        models[name] = model->info();
      return {{"builtin", catalog()}, {"models", models}};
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
      world = World::parse(next, world.folder, op == "place" ? &world : nullptr);
      changed();
    } else if (op == "patch") {
      auto next = world.snapshot();
      const auto &patch = field(cmd, "data");
      if (!patch.is_object())
        invalid("data: expected object (JSON Merge Patch)");
      next.merge_patch(patch);
      world = World::parse(next, world.folder, &world);
      physics.invalidate();
      if (renderer && (patch.contains("entities") || patch.contains("seed") ||
                       patch.contains("landscape") || patch.contains("tick")))
        renderer->invalidate();
    } else if (op == "step") {
      int frames = integer(field(cmd, "frames"), 0, 36000, "frames");
      if (world.dynamic()) {
        auto events = physics.step(world, frames);
        events["tick"] = world.tick;
        events["entities"] = world.entities.size();
        return events;
      }
      world.step(frames);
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
      auto result = renderer->capture(world, w, h, file, frames, sweep, encode);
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
void serve(Session &session) {
  std::string line;
  while (std::getline(std::cin, line)) {
    if (line.find_first_not_of(" \t\r") == std::string::npos)
      continue;
    Json tag;
    Json response;
    try {
      auto cmd = Json::parse(line);
      if (cmd.is_object() && cmd.contains("tag"))
        tag = cmd["tag"];
      response = {{"ok", true}, {"result", session.run(cmd)}};
    } catch (const std::exception &e) {
      response = failure(e);
    }
    if (!tag.is_null())
      response["tag"] = tag;
    reply(response);
  }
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
    "  rylvo assets list | inspect file.gltf[#node] | search [query [limit]]\n"
    "  rylvo assets fetch ID [folder [1k|2k|4k]] | convert source new.glb\n"
    "  rylvo <command> scene.json [args]\n"
    "    inspect [id]\n"
    "    patch edits.json out.json\n"
    "    step ticks out.json\n"
    "    place id kind-or-file x y z scale yaw out.json\n"
    "    render out.png [width height]\n"
    "    record out.mp4 seconds [width height [fps]]   video via ffmpeg\n"
    "    bench frames [width height]\n"
    "    serve                  JSON lines on stdin, one reply per request\n"
    "  --root DIR (any scene command): read and write files only inside DIR\n"
#ifndef __ANDROID__
    "    play                   live viewport (WASD, arrows, Esc)\n"
#endif
    "Replies are JSON: {\"ok\":true,\"result\":...} or {\"ok\":false,\"error\":...,\"code\":...}.\n"
    "Protocol: https://github.com/iHOWi2/rylvo/blob/main/docs/protocol.md\n";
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
    if (std::string(args[i]) == "--root") {
      if (i + 1 >= args.size())
        invalid("--root needs a folder");
      setRoot(args[i + 1]);
      args.erase(args.begin() + i, args.begin() + i + 2);
    } else
      i++;
  argc = int(args.size());
  args.push_back(nullptr);
  argv = args.data();
  std::string op = argc > 1 ? argv[1] : "";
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
    else if (sub == "inspect" && argc == 4)
      try {
        reply({{"ok", true}, {"result", Model(fs::absolute(argv[3])).info()}});
      } catch (const std::exception &error) {
        throw Error("asset_error", error.what());
      }
    else if (sub == "search" || sub == "fetch" || sub == "convert")
      return pythonTool("rylvo-assets.py", argc, argv);
    else
      invalid("usage: rylvo assets list | inspect | search | fetch | convert; see rylvo --help");
    return 0;
  }
  static const std::vector<std::string> commands = {"inspect", "patch", "step",  "place", "render",
                                                    "record",  "bench", "serve", "play"};
  if (std::find(commands.begin(), commands.end(), op) == commands.end())
    throw Error("unknown_op", "unknown command '" + op + "'; see rylvo --help");
  if (argc < 3)
    invalid("missing scene path; usage: rylvo " + op + " scene.json ...");
  Session session{World::parse(load(argv[2]), fs::absolute(argv[2]).parent_path()), {}, {}, {}, {}};
  if (op == "serve" && argc == 3) {
    serve(session);
    return 0;
  }
  if (op == "play" && argc == 3) {
#ifdef __ANDROID__
    throw Error("unavailable", "play needs a desktop; use render or serve on Termux");
#else
    Renderer(true).play(session.world);
    return 0;
#endif
  }
  auto result = session.run(command(op, argc, argv));
  if (op == "step" || op == "patch" || op == "place")
    save(argv[argc - 1], session.world.snapshot(argv[argc - 1]));
  reply({{"ok", true}, {"result", result}});
  return 0;
} catch (const std::exception &e) {
  rylvo::reply(rylvo::failure(e));
  return 1;
}
