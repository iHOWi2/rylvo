#include "build.hpp"
#include <algorithm>
#include "zip.hpp"
#include <fstream>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#endif

namespace rylvo {
namespace fs = std::filesystem;

fs::path selfPath() {
#ifdef _WIN32
  std::wstring buffer(32768, L'\0');
  DWORD size = GetModuleFileNameW(nullptr, buffer.data(), DWORD(buffer.size()));
  if (!size)
    throw Error("unavailable", "cannot locate the rylvo executable");
  buffer.resize(size);
  return fs::path(buffer);
#else
  return fs::read_symlink("/proc/self/exe");
#endif
}

namespace {
std::string slug(const std::string &title) {
  std::string out;
  for (unsigned char c : title) {
    if (std::isalnum(c) || c == '-' || c == '_')
      out += char(c);
    else if ((c == ' ' || c == '.') && !out.empty() && out.back() != '-')
      out += '-';
    else if (c >= 0x80)
      out += char(c); // UTF-8 names are fine on every desktop
  }
  while (!out.empty() && out.back() == '-')
    out.pop_back();
  return out.empty() ? "Rylvo-Game" : out.substr(0, 64);
}
std::vector<uint8_t> bytes(const fs::path &file) {
  std::ifstream in(file, std::ios::binary);
  if (!in)
    throw Error("not_found", "missing file " + file.string());
  return {std::istreambuf_iterator<char>(in), {}};
}
void put(const fs::path &file, const std::string &text) {
  fs::create_directories(file.parent_path());
  std::ofstream out(file, std::ios::binary);
  out << text;
  if (!out)
    throw Error("io_error", "cannot write " + file.string());
}
// Licenses shipped with the engine: beside the executable (build tree) or in the install tree.
fs::path licenses(const fs::path &dir) {
  for (auto candidate :
       {dir / "licenses", dir / ".." / "share" / "rylvo" / "licenses", dir / ".." / "licenses"})
    if (fs::is_directory(candidate))
      return candidate;
  return {};
}
} // namespace

Json buildGame(const World &world, const fs::path &out, const BuildOptions &o) {
  if (o.target != "desktop" && o.target != "android")
    throw Error("invalid_request", "--target: expected desktop or android");
  auto files = sceneFiles(world);
  if (!files["missing"].empty())
    throw Error("not_found", "the scene uses files that do not exist: " + files["missing"].dump());
  if (o.target == "android")
    return buildApk(world, out, o, files, slug(o.name.empty() ? world.game.title : o.name));
  auto runtime = o.runtime.empty() ? selfPath() : fs::absolute(o.runtime);
  if (!fs::is_regular_file(runtime))
    throw Error("not_found", "--runtime: missing file " + runtime.string());
  bool windows = runtime.extension() == ".exe";
  auto name = slug(o.name.empty() ? world.game.title : o.name);
  auto target = fs::absolute(out).lexically_normal();
  if (fs::exists(target) && !(fs::is_directory(target) && fs::is_empty(target)) && !o.force)
    throw Error("conflict",
                target.string() + " exists and is not empty; choose another folder or add --force");
  // Built beside the destination and moved into place only when complete.
  auto stage = target.parent_path() / ("." + target.filename().string() + ".rylvo-build");
  std::error_code ignore;
  fs::remove_all(stage, ignore);
  struct Cleanup {
    fs::path path;
    ~Cleanup() {
      std::error_code e;
      if (!path.empty())
        fs::remove_all(path, e);
    }
  } cleanup{stage};
  fs::create_directories(stage / "game");
  // The executable sits beside game/, licenses/ and README.txt: a game called "game" (say a
  // scene file game.json without game settings) must not take one of those names.
  std::string lower = name + (windows ? ".exe" : "");
  std::transform(lower.begin(), lower.end(), lower.begin(),
                 [](unsigned char c) { return char(std::tolower(c)); });
  if (lower == "game" || lower == "licenses" || lower == "readme.txt")
    name += "-play";
  auto executable = stage / (name + (windows ? ".exe" : ""));
  fs::copy_file(runtime, executable);
#ifndef _WIN32
  fs::permissions(executable,
                  fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec,
                  fs::perm_options::add);
#endif
  put(stage / "game" / "scene.json", world.snapshot().dump(2) + "\n");
  if (o.dev)
    put(stage / "game" / "dev.txt", "The developer channel is open (built with --dev).\n");
  for (const auto &f : files["files"]) {
    auto file = f["file"].get<std::string>();
    fs::create_directories((stage / "game" / file).parent_path());
    fs::copy_file(world.folder / file, stage / "game" / file);
  }
  auto engine = licenses(selfPath().parent_path());
  if (!engine.empty())
    fs::copy(engine, stage / "licenses", fs::copy_options::recursive);
  put(stage / "README.txt",
      world.game.title + " " + world.game.version + "\n\nStart " + executable.filename().string() +
          (windows ? " (double-click)" : " (./" + executable.filename().string() + ")") +
          ". F11: fullscreen. Esc: quit.\n\nMade with Rylvo (https://github.com/iHOWi2/rylvo). "
          "Licenses of "
          "the engine and its parts are in licenses/; credits for assets are in "
          "game/**/CREDITS.md.\n");
  if (fs::exists(target))
    fs::remove_all(target);
  fs::rename(stage, target);
  cleanup.path.clear();
  Json result = {{"folder", target.generic_string()},
                 {"executable", (target / executable.filename()).generic_string()},
                 {"platform", windows ? "windows" : "linux"},
                 {"files", files["files"].size()},
                 {"bytes", files["bytes"]}};
  if (o.zip) { // One archive with the game folder inside, written beside it
    auto archive = target.parent_path() / (target.filename().string() + ".zip");
    auto temporary = archive;
    temporary += ".rylvo-tmp";
    {
      ZipWriter zip(temporary);
      for (const auto &entry : fs::recursive_directory_iterator(target))
        if (entry.is_regular_file())
          zip.add((name / fs::relative(entry.path(), target)).generic_string(),
                  bytes(entry.path()));
      zip.finish();
    }
    fs::rename(temporary, archive);
    result["zip"] = archive.generic_string();
    result["zip_bytes"] = fs::file_size(archive);
  }
  return result;
}
} // namespace rylvo
