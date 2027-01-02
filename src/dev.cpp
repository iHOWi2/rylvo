#include "dev.hpp"
#include "expr.hpp"
#include "hud.hpp"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <iostream>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
using socklen = int;
namespace {
void closeSocket(intptr_t s) { closesocket(SOCKET(s)); }
void nonBlocking(intptr_t s) {
  u_long on = 1;
  ioctlsocket(SOCKET(s), FIONBIO, &on);
}
bool wouldBlock() { return WSAGetLastError() == WSAEWOULDBLOCK; }
void startup() {
  static bool done = [] {
    WSADATA data;
    return WSAStartup(MAKEWORD(2, 2), &data) == 0;
  }();
  (void)done;
}
} // namespace
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
using socklen = socklen_t;
namespace {
void closeSocket(intptr_t s) { ::close(int(s)); }
void nonBlocking(intptr_t s) { fcntl(int(s), F_SETFL, fcntl(int(s), F_GETFL) | O_NONBLOCK); }
bool wouldBlock() { return errno == EAGAIN || errno == EWOULDBLOCK; }
void startup() {}
} // namespace
#endif

namespace rylvo {
namespace {
#ifdef MSG_NOSIGNAL
constexpr int sendFlags = MSG_NOSIGNAL; // A client that went away must not kill the game
#else
constexpr int sendFlags = 0;
#endif
bool sendAll(intptr_t s, const std::string &data) {
  size_t done = 0;
  while (done < data.size()) {
    auto n = ::send(decltype(::socket(0, 0, 0))(s), data.data() + done, int(data.size() - done),
                    sendFlags);
    if (n > 0) {
      done += size_t(n);
      continue;
    }
    if (n < 0 && wouldBlock())
      continue; // Replies are small; the client reads them at once
    return false;
  }
  return true;
}
Json failure(const std::string &code, const std::string &message) {
  return {{"ok", false}, {"code", code}, {"error", message}};
}
} // namespace

DevServer::~DevServer() {
  if (client >= 0)
    closeSocket(client);
  if (listener >= 0)
    closeSocket(listener);
}

void DevServer::listenTcp(int port) {
  startup();
  auto s = ::socket(AF_INET, SOCK_STREAM, 0);
  if (intptr_t(s) < 0)
    throw Error("io_error", "--dev: cannot open a socket");
  int on = 1;
  setsockopt(s, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char *>(&on), sizeof(on));
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_port = htons(uint16_t(port));
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK); // This computer only
  if (::bind(s, reinterpret_cast<sockaddr *>(&address), sizeof(address)) != 0 ||
      ::listen(s, 1) != 0) {
    closeSocket(intptr_t(s));
    throw Error("io_error", "--dev: port " + std::to_string(port) + " is in use");
  }
  listener = intptr_t(s);
  nonBlocking(listener);
}

void DevServer::listenAbstract(const std::string &name) {
#ifdef _WIN32
  (void)name;
  throw Error("unavailable", "abstract sockets exist on Linux and Android only");
#else
  int s = ::socket(AF_UNIX, SOCK_STREAM, 0);
  if (s < 0)
    throw Error("io_error", "dev channel: cannot open a socket");
  sockaddr_un address{};
  address.sun_family = AF_UNIX;
  // Abstract namespace: a leading zero byte, no file; apps need no permission for it.
  std::memcpy(address.sun_path + 1, name.data(),
              std::min(name.size(), sizeof(address.sun_path) - 2));
  auto size = socklen(offsetof(sockaddr_un, sun_path) + 1 + name.size());
  if (::bind(s, reinterpret_cast<sockaddr *>(&address), size) != 0 || ::listen(s, 1) != 0) {
    ::close(s);
    throw Error("io_error", "dev channel: @" + name + " is in use");
  }
  listener = s;
  nonBlocking(listener);
#endif
}

void DevServer::record(const Json &events) {
  for (const auto &e : events.value("triggers", Json::array())) {
    Json item = e;
    item["seq"] = next++;
    kept.push_back(item);
  }
  if (kept.size() > 512)
    kept.erase(kept.begin(), kept.begin() + std::ptrdiff_t(kept.size() - 512));
}

void DevServer::hold(World &world) const {
  // Time going back means a new scene (restart, goto, load_game): what was held is let go.
  if (world.tick >= heldUntil || world.tick < heldFrom)
    return;
  for (const auto &[action, value] : held)
    world.controls.held[action] = value;
}

void DevServer::poll(World &world, Physics &physics, int width, int height) {
  if (listener < 0)
    return;
  if (client < 0) {
    auto s = ::accept(decltype(::socket(0, 0, 0))(listener), nullptr, nullptr);
    if (intptr_t(s) < 0)
      return;
    client = intptr_t(s);
    nonBlocking(client);
    input.clear();
  }
  char buffer[65536];
  while (true) {
    auto n = ::recv(decltype(::socket(0, 0, 0))(client), buffer, sizeof(buffer), 0);
    if (n > 0) {
      input.append(buffer, size_t(n));
      if (input.size() > (16u << 20)) { // A request over 16 MiB: not a client we know
        closeSocket(client), client = -1;
        return;
      }
      continue;
    }
    if (n < 0 && wouldBlock())
      break;
    closeSocket(client), client = -1; // Closed or failed: wait for the next client
    return;
  }
  for (auto end = input.find('\n'); end != std::string::npos; end = input.find('\n')) {
    auto line = input.substr(0, end);
    input.erase(0, end + 1);
    if (line.find_first_not_of(" \t\r") == std::string::npos)
      continue;
    Json reply, cmd;
    try {
      cmd = Json::parse(line);
      if (!cmd.is_object() || !cmd.contains("op") || !cmd["op"].is_string())
        throw Error("invalid_request", "expected {\"op\": ...}");
      reply = {{"ok", true}, {"result", handle(cmd, world, physics, width, height)}};
    } catch (const Json::exception &e) {
      reply = failure("parse_error", plain(e.what()));
    } catch (const Error &e) {
      reply = failure(e.code, e.what());
    } catch (const std::exception &e) {
      reply = failure("error", e.what());
    }
    if (cmd.is_object() && cmd.contains("tag"))
      reply["tag"] = cmd["tag"];
    if (!sendAll(client, reply.dump() + "\n")) {
      closeSocket(client), client = -1;
      return;
    }
  }
}

Json DevServer::handle(const Json &cmd, World &world, Physics &physics, int width, int height) {
  auto op = cmd["op"].get<std::string>();
  auto events = [&](const Json &result) {
    record(result);
    return result.value("triggers", Json::array());
  };
  if (op == "status")
    return {{"tick", world.tick},
            {"paused", paused},
            {"scene", world.origin},
            {"title", world.game.title},
            {"version", world.game.version},
            {"entities", world.entities.size()},
            {"width", width},
            {"height", height},
            {"events", next}};
  if (op == "inspect")
    return cmd.contains("id") ? world.entityJson(cmd["id"].get<std::string>()) : world.snapshot();
  if (op == "eval")
    return {{"value", evaluate(cmd.at("expr").get<std::string>(), world)}};
  if (op == "hud")
    return hudReport(world, width, height);
  if (op == "events") { // What fired since a sequence number (trigger events, logs, errors)
    uint64_t since = cmd.value("since", uint64_t(0));
    auto list = Json::array();
    for (const auto &e : kept)
      if (e["seq"].get<uint64_t>() >= since)
        list.push_back(e);
    return {{"events", list}, {"next", next}};
  }
  if (op == "pause" || op == "resume") {
    paused = op == "pause";
    return {{"paused", paused}, {"tick", world.tick}};
  }
  if (op == "step") {
    if (!paused)
      throw Error("conflict", "pause the game first");
    int frames = integer(cmd.value("frames", Json(1)), 0, 3600, "frames");
    auto fired = Json::array();
    for (int i = 0; i < frames; i++) { // One tick at a time, so input holds as it would
      world.controls.held.clear();
      hold(world);
      for (auto &e : events(advanceWorld(physics, world, 1)))
        fired.push_back(e);
    }
    return {{"tick", world.tick}, {"triggers", fired}};
  }
  if (op == "input") { // Actions held for some ticks, as if pressed on the device
    const auto &actions = cmd.at("actions");
    if (!actions.is_object())
      throw Error("invalid_field", "actions: expected {action: value}");
    held.clear();
    for (const auto &[action, value] : actions.items()) {
      if (!value.is_number() || std::abs(value.get<double>()) > 1)
        throw Error("invalid_field", "actions." + action + ": expected -1 to 1");
      held[action] = value.get<float>();
    }
    heldFrom = world.tick;
    heldUntil = world.tick + integer(cmd.value("frames", Json(1)), 1, 36000, "frames");
    return {{"held", actions}, {"until", heldUntil}};
  }
  if (op == "tap") { // A finger on this screen's HUD: the button or stick there is held
    auto at = [&](const char *key, int size) {
      const auto &v = cmd.at(key);
      if (!v.is_number() || v < 0 || v > size)
        throw Error("invalid_field", std::string(key) + ": expected pixels on the screen (0 to " +
                                         std::to_string(size) + ")");
      return v.get<float>();
    };
    auto touch = touchHud(world, width, height, at("x", width), at("y", height));
    if (!touch)
      return {{"hit", nullptr}};
    held.clear();
    if (touch->stick)
      held[touch->action] = touch->x, held[touch->actionY] = touch->y;
    else
      held[touch->action] = 1;
    heldFrom = world.tick;
    heldUntil = world.tick + integer(cmd.value("frames", Json(1)), 1, 36000, "frames");
    return {{"hit", held}, {"until", heldUntil}};
  }
  if (op == "patch") { // Live edit: merged into the running scene
    const auto &data = cmd.at("data");
    if (!data.is_object())
      throw Error("invalid_field", "data: expected a JSON Merge Patch object");
    world.patchScene(data);
    world.touch();
    physics.invalidate();
    return {{"tick", world.tick}, {"entities", world.entities.size()}};
  }
  if (op == "restart") { // The scene from its file again, as the restart action does
    if (world.origin.empty())
      throw Error("unavailable", "the scene was not loaded from a file");
    world.change = {
        {"kind", "restart"}, {"trigger", "dev"}, {"keep", Json::array()}, {"scene", world.origin}};
    Json fired = Json::array();
    world.applyChange(fired);
    physics.invalidate();
    held.clear();
    record({{"triggers", fired}});
    if (fired[0].contains("errors"))
      throw Error("invalid_field", fired[0]["errors"][0].get<std::string>());
    return {{"tick", world.tick}, {"scene", world.origin}};
  }
  throw Error("unknown_op", "unknown op '" + op +
                                "'; expected one of status, inspect, eval, hud, events, pause, "
                                "resume, step, input, tap, patch, restart");
}

int deviceCommand(int argc, char **argv) {
  int port = 7878;
  std::string serial, adb = "adb", request;
  bool forward = true;
  for (int i = 2; i < argc; i++) {
    std::string a = argv[i];
    auto value = [&]() -> std::string {
      if (i + 1 >= argc)
        throw Error("invalid_request", a + " needs a value");
      return argv[++i];
    };
    if (a == "--port")
      port = std::atoi(value().c_str());
    else if (a == "--serial")
      serial = value();
    else if (a == "--adb")
      adb = value();
    else if (a == "--local")
      forward = false; // rylvo play --dev on this computer
    else if (!a.empty() && a[0] == '-')
      throw Error("invalid_request", "unknown option " + a);
    else
      request = a[0] == '{' ? a : Json({{"op", a}}).dump();
  }
  if (port < 1 || port > 65535)
    throw Error("invalid_request", "--port: expected 1 to 65535");
  if (forward) { // Android: this computer's port to the game's socket on the device
    std::string command = "\"" + adb + "\"" + (serial.empty() ? "" : " -s " + serial) +
                          " forward tcp:" + std::to_string(port) + " localabstract:rylvo-dev";
#ifdef _WIN32
    command = "\"" + command + "\"";
#endif
    if (std::system(command.c_str()) != 0)
      throw Error("unavailable", "adb forward failed; is the device connected (adb devices) and "
                                 "the game built with --dev and running?");
  }
  startup();
  auto s = ::socket(AF_INET, SOCK_STREAM, 0);
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_port = htons(uint16_t(port));
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (intptr_t(s) < 0 || ::connect(s, reinterpret_cast<sockaddr *>(&address), sizeof(address)) != 0)
    throw Error("unavailable", "no game answers on port " + std::to_string(port) +
                                   "; start it with rylvo play --dev or a --dev APK");
  auto exchange = [&](const std::string &line) {
    if (!sendAll(intptr_t(s), line + "\n"))
      return false;
    std::string reply;
    char c;
    while (true) {
      auto n = ::recv(s, &c, 1, 0);
      if (n <= 0)
        return false;
      if (c == '\n')
        break;
      reply += c;
    }
    std::cout << reply << std::endl;
    return true;
  };
  int code = 0;
  if (!request.empty())
    code = exchange(request) ? 0 : 1;
  else
    for (std::string line; std::getline(std::cin, line);)
      if (!line.empty() && !exchange(line)) {
        code = 1;
        break;
      }
  closeSocket(intptr_t(s));
  if (code)
    throw Error("unavailable", "the game closed the channel");
  return 0;
}
} // namespace rylvo
