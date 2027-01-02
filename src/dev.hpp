#pragma once
#include "physics.hpp"
#include "world.hpp"
#include <cstdint>
#include <map>
#include <string>

namespace rylvo {
// The developer channel of a running game (docs/dev.md): JSON lines like serve, on
// 127.0.0.1:PORT (rylvo play --dev) or the abstract local socket @rylvo-dev (APKs built with
// --dev, reached with adb forward). One client at a time; requests are answered between frames.
class DevServer {
public:
  DevServer() = default;
  DevServer(const DevServer &) = delete;
  DevServer &operator=(const DevServer &) = delete;
  ~DevServer();
  void listenTcp(int port);                     // Throws Error on failure
  void listenAbstract(const std::string &name); // Linux and Android only
  // Answers waiting requests; call once per frame, with the frame size (for the hud op).
  void poll(World &world, Physics &physics, int width, int height);
  // Keeps the events of advanceWorld for the events op (the last 512).
  void record(const Json &events);
  // Adds actions held through the channel (the input op) to the controls, until their tick.
  void hold(World &world) const;
  bool paused = false;

private:
  Json handle(const Json &cmd, World &world, Physics &physics, int width, int height);
  intptr_t listener = -1, client = -1;
  std::string input;
  Json kept = Json::array();
  uint64_t next = 0; // Sequence number of the next event
  std::map<std::string, float> held;
  int heldFrom = 0, heldUntil = -1; // Ticks between which held applies (a new scene ends it)
};
// rylvo device: connects to a running game's channel (through adb for phones) and relays JSON
// lines between it and stdin/stdout, or sends one request given on the command line.
int deviceCommand(int argc, char **argv);
} // namespace rylvo
