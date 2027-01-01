#include "render.hpp"
#include "model.hpp"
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
int assetTool(int argc, char **argv) {
#ifdef _WIN32
  wchar_t path[32768];
  if (!GetModuleFileNameW(nullptr, path, 32768))
    throw std::runtime_error("cannot locate rylvo");
  auto script = fs::path(path).parent_path() / "rylvo-assets.py";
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
  auto script = fs::read_symlink("/proc/self/exe").parent_path() / "rylvo-assets.py";
  std::vector<const char *> args{"python3", script.c_str()};
  for (int i = 2; i < argc; i++)
    args.push_back(argv[i]);
  args.push_back(nullptr);
  execvp("python3", const_cast<char **>(args.data()));
#endif
  throw std::runtime_error("assets search/fetch/convert require Python 3.9+");
}
struct Session {
  World world;
  std::unique_ptr<Renderer> renderer;

  Json run(const Json &cmd) {
    auto op = cmd.at("op").get<std::string>();
    if (op == "inspect") {
      auto state = world.snapshot();
      if (cmd.contains("id"))
        return state.at("entities").at(cmd.at("id").get<std::string>());
      return state;
    }
    if (op == "assets") {
      auto models = Json::object();
      for (auto &[name, model] : world.models)
        models[name] = model->info();
      return {{"builtin", catalog()}, {"models", models}};
    }
    if (op == "model")
      return Model(world.folder / cmd.at("file").get<std::string>()).info();
    if (op == "place" || op == "reload") {
      auto next = world.snapshot();
      if (op == "place")
        next["entities"][cmd.at("id").get<std::string>()] = cmd.at("entity");
      world = World::parse(next, world.folder, op == "place" ? &world : nullptr);
      if (renderer)
        renderer->invalidate();
    } else if (op == "patch") {
      auto next = world.snapshot();
      const auto &patch = cmd.at("data");
      next.merge_patch(patch);
      world = World::parse(next, world.folder, &world);
      if (renderer && (patch.contains("entities") || patch.contains("seed") ||
                       patch.contains("landscape") || patch.contains("tick")))
        renderer->invalidate();
    } else if (op == "step") {
      world.step(integer(cmd.at("frames"), 0, 36000));
    } else if (op == "save") {
      auto file = cmd.at("file").get<std::string>();
      save(file, world.snapshot(file));
    } else if (op == "render" || op == "bench") {
      int w = integer(cmd.value("width", Json(1280)), 16, 4096);
      int h = integer(cmd.value("height", Json(720)), 16, 4096);
      if (w * h > 8388608)
        throw std::invalid_argument("frame exceeds 8 Mi pixels");
      int frames = op == "bench" ? integer(cmd.at("frames"), 1, 3600) : 1;
      bool sweep = op == "bench" && cmd.value("sweep", false);
      auto file = op == "render" ? cmd.at("file").get<std::string>() : "";
      if (op == "render" && file.empty())
        throw std::invalid_argument("expected output path");
      if (!renderer)
        renderer = std::make_unique<Renderer>();
      return renderer->capture(world, w, h, file, frames, sweep);
    } else
      throw std::invalid_argument("unknown op: " + op);
    return {{"tick", world.tick}, {"entities", world.entities.size()}};
  }
};
void reply(const Json &data) {
  std::cout << data.dump(-1, ' ', false, Json::error_handler_t::replace) << std::endl;
}
void serve(Session &session) {
  std::string line;
  while (std::getline(std::cin, line)) {
    try {
      reply({{"ok", true}, {"result", session.run(Json::parse(line))}});
    } catch (const std::exception &e) {
      reply({{"ok", false}, {"error", e.what()}});
    }
  }
}
Json command(const std::string &op, int argc, char **argv) {
  Json cmd = {{"op", op}};
  if (op == "place" && argc == 11) {
    std::string source = argv[4];
    cmd["id"] = argv[3];
    auto &entity = cmd["entity"];
    entity["position"] =
        Json::array({Json::parse(argv[5]), Json::parse(argv[6]), Json::parse(argv[7])});
    entity["scale"] = Json::parse(argv[8]);
    auto yaw = Json::parse(argv[9]);
    if (catalog().contains(source)) {
      if (yaw != 0)
        throw std::invalid_argument("yaw is only available for models");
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
  } else if (op == "inspect" && argc == 4)
    cmd["id"] = argv[3];
  else if (op == "inspect" && argc == 3)
    return cmd;
  else if (op == "patch" && argc == 5)
    cmd["data"] = load(argv[3]);
  else if (op == "step" && argc == 5)
    cmd["frames"] = Json::parse(argv[3]);
  else if ((op == "bench" || op == "render") && (argc == 4 || argc == 6)) {
    if (op == "bench")
      cmd["frames"] = Json::parse(argv[3]);
    else
      cmd["file"] = argv[3];
    if (argc == 6) {
      cmd["width"] = Json::parse(argv[4]);
      cmd["height"] = Json::parse(argv[5]);
    }
  } else
    throw std::invalid_argument("invalid arguments; see rylvo --help");
  return cmd;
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
  if (argc < 2 || std::string(argv[1]) == "--help") {
    std::cout << "Rylvo " RYLVO_VERSION
                 "\nrylvo assets list | inspect file.gltf | search [query [limit]]\n"
                 "  rylvo assets fetch ID [folder [1k|2k|4k]] | convert source new.glb\n"
                 "rylvo <command> scene.json [args]\n"
                 "  place id kind-or-file x y z scale yaw out.json\n"
                 "  inspect [id]\n  patch edits.json out.json\n  step ticks out.json\n"
                 "  render out.png [width height]\n  bench frames [width height]\n  serve\n"
#ifndef __ANDROID__
                 "  play\n"
#endif
        ;
    return 0;
  }
  if (argc < 3)
    throw std::invalid_argument("missing scene path");
  std::string op = argv[1];
  if (op == "assets") {
    std::string sub = argv[2];
    if (sub == "list" && argc == 3)
      reply({{"ok", true}, {"result", catalog()}});
    else if (sub == "inspect" && argc == 4)
      reply({{"ok", true}, {"result", Model(fs::absolute(argv[3])).info()}});
    else if (sub == "search" || sub == "fetch" || sub == "convert")
      return assetTool(argc, argv);
    else
      throw std::invalid_argument("invalid assets arguments; see rylvo --help");
    return 0;
  }
  Session session{World::parse(load(argv[2]), fs::absolute(argv[2]).parent_path()), {}};
  if (op == "serve" && argc == 3) {
    serve(session);
    return 0;
  }
#ifndef __ANDROID__
  if (op == "play" && argc == 3) {
    Renderer(true).play(session.world);
    return 0;
  }
#endif
  auto result = session.run(command(op, argc, argv));
  if (op == "step" || op == "patch" || op == "place")
    save(argv[argc - 1], session.world.snapshot(argv[argc - 1]));
  reply({{"ok", true}, {"result", result}});
  return 0;
} catch (const std::exception &e) {
  rylvo::reply({{"ok", false}, {"error", e.what()}});
  return 1;
}
