#include "render.hpp"
#include <cstdlib>
#include <iostream>
#include <memory>
#ifdef __ANDROID__
#include <unistd.h>
#endif

namespace rylvo {
namespace {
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
    if (op == "patch") {
      auto next = world.snapshot();
      const auto &patch = cmd.at("data");
      next.merge_patch(patch);
      world = World::parse(next);
      if (renderer && (patch.contains("entities") || patch.contains("seed") ||
                       patch.contains("landscape") || patch.contains("tick")))
        renderer->invalidate();
    } else if (op == "step") {
      world.step(integer(cmd.at("frames"), 0, 36000));
    } else if (op == "save") {
      save(cmd.at("file").get<std::string>(), world.snapshot());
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
  if (op == "inspect" && argc == 4)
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
    std::cout << "Rylvo " RYLVO_VERSION "\nrylvo <command> scene.json [args]\n"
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
  Session session{World::parse(load(argv[2])), {}};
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
  if (op == "step" || op == "patch")
    save(argv[4], session.world.snapshot());
  reply({{"ok", true}, {"result", result}});
  return 0;
} catch (const std::exception &e) {
  rylvo::reply({{"ok", false}, {"error", e.what()}});
  return 1;
}
