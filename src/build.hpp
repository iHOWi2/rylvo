#pragma once
#include "world.hpp"

namespace rylvo {
std::filesystem::path selfPath(); // This executable
struct BuildOptions {
  std::string target = "desktop"; // desktop or android
  std::filesystem::path runtime;  // Executable (or template APK) to ship; default: this one
  std::string name;               // File name of the game; default: from game.title
  bool zip = false, force = false;
  bool unsign = false;            // Android: leave the APK unsigned
  bool dev = false;               // Open the developer channel in the game (not for release)
  std::filesystem::path keystore; // Android: signing keystore (default: a debug key)
  std::string password, alias;
};
Json buildApk(const World &world, const std::filesystem::path &out, const BuildOptions &options,
              const Json &files, const std::string &name);
std::vector<uint8_t> androidManifest(const Game &game);
// Packages a scene as a game: runtime, scene, every file it uses, licenses and credits.
Json buildGame(const World &world, const std::filesystem::path &out, const BuildOptions &options);
} // namespace rylvo
