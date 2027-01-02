// Android packages: a binary AndroidManifest.xml written here, the game as assets, the engine
// as lib/<abi>/librylvo.so, signed with apksigner.
#include "build.hpp"
#include "zip.hpp"
#include "hud.hpp"
#include "render.hpp"
#include <algorithm>
#include <fstream>
#include <regex>
#ifdef _WIN32
#define NOMINMAX
#include <process.h>
#include <windows.h>
#else
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
extern char **environ;
#endif

namespace rylvo {
namespace fs = std::filesystem;
namespace {
// ------------------------------------------------------------------ binary XML (AXML)
struct Attr {
  std::string name;
  uint32_t resource = 0; // android: attribute id; 0 for plain attributes (package)
  uint8_t type = 0x03;   // 0x03 string, 0x10 decimal, 0x11 hex, 0x12 boolean, 0x01 reference
  uint32_t data = 0;
  std::string text;
};
struct Node {
  std::string name;
  std::vector<Attr> attrs;
  std::vector<Node> children;
};
Attr str(const char *name, uint32_t id, const std::string &v) { return {name, id, 0x03, 0, v}; }
Attr num(const char *name, uint32_t id, uint32_t v, uint8_t type = 0x10) {
  return {name, id, type, v, {}};
}
Attr flag(const char *name, uint32_t id, bool v) {
  return {name, id, 0x12, v ? 0xffffffffu : 0u, {}};
}

class Axml {
public:
  std::vector<uint8_t> encode(const Node &root) {
    // Attribute names with resource ids come first, in the order of the resource map.
    walk(root, [&](const Node &n) {
      for (const auto &a : n.attrs)
        if (a.resource && !index.contains(a.name)) {
          intern(a.name);
          ids.push_back(a.resource);
        }
    });
    intern("android");
    intern(uriText);
    walk(root, [&](const Node &n) {
      intern(n.name);
      for (const auto &a : n.attrs) {
        intern(a.name);
        if (a.type == 0x03)
          intern(a.text);
      }
    });
    std::vector<uint8_t> body;
    chunk(body, 0x0100, 16, [&](std::vector<uint8_t> &b) {
      u32(b, 1), u32(b, 0xffffffff), u32(b, index["android"]), u32(b, index[uriText]);
    });
    element(body, root);
    chunk(body, 0x0101, 16, [&](std::vector<uint8_t> &b) {
      u32(b, 1), u32(b, 0xffffffff), u32(b, index["android"]), u32(b, index[uriText]);
    });
    std::vector<uint8_t> out;
    std::vector<uint8_t> pool = stringPool(), map;
    chunk(map, 0x0180, 8, [&](std::vector<uint8_t> &b) {
      for (auto id : ids)
        u32(b, id);
    });
    u16(out, 0x0003), u16(out, 8), u32(out, uint32_t(8 + pool.size() + map.size() + body.size()));
    out.insert(out.end(), pool.begin(), pool.end());
    out.insert(out.end(), map.begin(), map.end());
    out.insert(out.end(), body.begin(), body.end());
    return out;
  }

private:
  const std::string uriText = "http://schemas.android.com/apk/res/android";
  std::vector<std::string> strings;
  std::map<std::string, uint32_t> index;
  std::vector<uint32_t> ids;
  static void u16(std::vector<uint8_t> &b, uint16_t v) {
    b.push_back(uint8_t(v)), b.push_back(uint8_t(v >> 8));
  }
  static void u32(std::vector<uint8_t> &b, uint32_t v) {
    for (int i = 0; i < 4; i++)
      b.push_back(uint8_t(v >> (8 * i)));
  }
  template <class F> static void walk(const Node &n, F &&f) {
    f(n);
    for (const auto &c : n.children)
      walk(c, f);
  }
  void intern(const std::string &s) {
    if (!index.contains(s)) {
      index[s] = uint32_t(strings.size());
      strings.push_back(s);
    }
  }
  template <class F>
  static void chunk(std::vector<uint8_t> &out, uint16_t type, uint16_t header, F &&fill) {
    std::vector<uint8_t> b;
    fill(b);
    u16(out, type), u16(out, header), u32(out, uint32_t(8 + b.size()));
    out.insert(out.end(), b.begin(), b.end());
  }
  std::vector<uint8_t> stringPool() { // UTF-16 strings
    std::vector<uint8_t> offsets, data;
    for (const auto &s : strings) {
      u32(offsets, uint32_t(data.size()));
      std::u16string wide;
      for (uint32_t c : codepointsOf(s)) {
        if (c >= 0x10000) {
          c -= 0x10000;
          wide += char16_t(0xd800 + (c >> 10)), wide += char16_t(0xdc00 + (c & 0x3ff));
        } else
          wide += char16_t(c);
      }
      u16(data, uint16_t(wide.size()));
      for (char16_t c : wide)
        u16(data, uint16_t(c));
      u16(data, 0);
    }
    while (data.size() % 4)
      data.push_back(0);
    std::vector<uint8_t> out;
    uint32_t start = uint32_t(28 + offsets.size());
    u16(out, 0x0001), u16(out, 28), u32(out, uint32_t(28 + offsets.size() + data.size()));
    u32(out, uint32_t(strings.size())), u32(out, 0), u32(out, 0), u32(out, start), u32(out, 0);
    out.insert(out.end(), offsets.begin(), offsets.end());
    out.insert(out.end(), data.begin(), data.end());
    return out;
  }
  static std::vector<uint32_t> codepointsOf(const std::string &s) {
    std::vector<uint32_t> out;
    for (size_t i = 0; i < s.size();) {
      unsigned char c = s[i];
      int extra = c < 0x80 ? 0 : c < 0xe0 ? 1 : c < 0xf0 ? 2 : 3;
      uint32_t cp = extra == 0 ? c : extra == 1 ? c & 0x1f : extra == 2 ? c & 0x0f : c & 0x07;
      for (int k = 1; k <= extra && i + size_t(k) < s.size(); k++)
        cp = cp << 6 | (uint8_t(s[i + size_t(k)]) & 0x3f);
      out.push_back(cp);
      i += size_t(extra) + 1;
    }
    return out;
  }
  void element(std::vector<uint8_t> &out, const Node &n) {
    auto attrs = n.attrs; // Sorted by resource id, as Android looks them up
    std::stable_sort(attrs.begin(), attrs.end(), [](const Attr &a, const Attr &b) {
      if (!a.resource || !b.resource)
        return a.resource && !b.resource;
      return a.resource < b.resource;
    });
    chunk(out, 0x0102, 16, [&](std::vector<uint8_t> &b) {
      u32(b, 1), u32(b, 0xffffffff), u32(b, 0xffffffff), u32(b, index[n.name]);
      u16(b, 20), u16(b, 20), u16(b, uint16_t(attrs.size())), u16(b, 0), u16(b, 0), u16(b, 0);
      for (const auto &a : attrs) {
        u32(b, a.resource ? index[uriText] : 0xffffffff);
        u32(b, index[a.name]);
        u32(b, a.type == 0x03 ? index[a.text] : 0xffffffff);
        u16(b, 8), b.push_back(0), b.push_back(a.type);
        u32(b, a.type == 0x03 ? index[a.text] : a.data);
      }
    });
    for (const auto &c : n.children)
      element(out, c);
    chunk(out, 0x0103, 16, [&](std::vector<uint8_t> &b) {
      u32(b, 1), u32(b, 0xffffffff), u32(b, 0xffffffff), u32(b, index[n.name]);
    });
  }
};

// ------------------------------------------------------------------ resources (the icon)
// Launcher icons by screen density; the resource table names them @mipmap/ic_launcher.
struct Density {
  const char *name;
  uint16_t dpi;
  int size;
};
constexpr Density densities[] = {{"mdpi", 160, 48},
                                 {"hdpi", 240, 72},
                                 {"xhdpi", 320, 96},
                                 {"xxhdpi", 480, 144},
                                 {"xxxhdpi", 640, 192}};
constexpr uint32_t iconResource = 0x7f010000; // Package 0x7f, type 1 (mipmap), entry 0

std::string iconPath(const Density &d) {
  return std::string("res/mipmap-") + d.name + "-v4/ic_launcher.png";
}

void put16(std::vector<uint8_t> &b, uint16_t v) {
  b.push_back(uint8_t(v)), b.push_back(uint8_t(v >> 8));
}
void put32(std::vector<uint8_t> &b, uint32_t v) {
  for (int i = 0; i < 4; i++)
    b.push_back(uint8_t(v >> (8 * i)));
}
void patch32(std::vector<uint8_t> &b, size_t at, uint32_t v) {
  for (int i = 0; i < 4; i++)
    b[at + size_t(i)] = uint8_t(v >> (8 * i));
}
// A string pool of ASCII strings in UTF-16.
std::vector<uint8_t> pool(const std::vector<std::string> &strings) {
  std::vector<uint8_t> offsets, data;
  for (const auto &s : strings) {
    put32(offsets, uint32_t(data.size()));
    put16(data, uint16_t(s.size()));
    for (char c : s)
      put16(data, uint16_t(static_cast<unsigned char>(c)));
    put16(data, 0);
  }
  while (data.size() % 4)
    data.push_back(0);
  std::vector<uint8_t> out;
  put16(out, 0x0001), put16(out, 28), put32(out, uint32_t(28 + offsets.size() + data.size()));
  put32(out, uint32_t(strings.size())), put32(out, 0), put32(out, 0);
  put32(out, uint32_t(28 + offsets.size())), put32(out, 0);
  out.insert(out.end(), offsets.begin(), offsets.end());
  out.insert(out.end(), data.begin(), data.end());
  return out;
}
// The resource table with one resource, mipmap/ic_launcher, in every density.
std::vector<uint8_t> resourceTable(const std::string &package) {
  std::vector<std::string> paths;
  for (const auto &d : densities)
    paths.push_back(iconPath(d));
  auto values = pool(paths), types = pool({"mipmap"}), keys = pool({"ic_launcher"});
  std::vector<uint8_t> pkg;
  put16(pkg, 0x0200), put16(pkg, 288), put32(pkg, 0); // Size patched below
  put32(pkg, 0x7f);
  for (size_t i = 0; i < 128; i++) // Name, UTF-16, zero padded
    put16(pkg, i < package.size() ? uint16_t(static_cast<unsigned char>(package[i])) : 0);
  put32(pkg, 288), put32(pkg, 1); // Type strings, last public type
  put32(pkg, uint32_t(288 + types.size())), put32(pkg, 1), put32(pkg, 0); // Key strings, last key
  pkg.insert(pkg.end(), types.begin(), types.end());
  pkg.insert(pkg.end(), keys.begin(), keys.end());
  // Type spec: one entry that varies by density.
  put16(pkg, 0x0202), put16(pkg, 16), put32(pkg, 20);
  pkg.push_back(1), pkg.push_back(0), put16(pkg, 0), put32(pkg, 1), put32(pkg, 0x0100);
  for (size_t i = 0; i < std::size(densities); i++) {
    const uint32_t header = 8 + 12 + 64, entries = header + 4;
    put16(pkg, 0x0201), put16(pkg, uint16_t(header)), put32(pkg, entries + 16);
    pkg.push_back(1), pkg.push_back(0), put16(pkg, 0), put32(pkg, 1), put32(pkg, entries);
    std::vector<uint8_t> config(64, 0); // ResTable_config: size, density, sdkVersion 4
    patch32(config, 0, 64);
    config[14] = uint8_t(densities[i].dpi), config[15] = uint8_t(densities[i].dpi >> 8);
    config[24] = 4;
    pkg.insert(pkg.end(), config.begin(), config.end());
    put32(pkg, 0);                               // The entry's offset
    put16(pkg, 8), put16(pkg, 0), put32(pkg, 0); // Entry: size, flags, key 0
    put16(pkg, 8), pkg.push_back(0), pkg.push_back(0x03), put32(pkg, uint32_t(i)); // A string
  }
  patch32(pkg, 4, uint32_t(pkg.size()));
  std::vector<uint8_t> out;
  put16(out, 0x0002), put16(out, 12), put32(out, uint32_t(12 + values.size() + pkg.size()));
  put32(out, 1);
  out.insert(out.end(), values.begin(), values.end());
  out.insert(out.end(), pkg.begin(), pkg.end());
  return out;
}

uint32_t versionCode(const std::string &version) { // 1.2.3 -> 10203 (four parts at most)
  uint32_t code = 0;
  size_t start = 0;
  for (int part = 0; part < 4; part++) {
    uint32_t v = 0;
    if (start < version.size()) {
      auto end = version.find('.', start);
      v = uint32_t(std::stoul(version.substr(start, end - start)));
      start = end == std::string::npos ? version.size() : end + 1;
    }
    code = code * 100 + std::min(v, 99u);
  }
  return std::max(code / 100, 1u);
}

std::vector<uint8_t> manifest(const Game &g) {
  int orientation = g.orientation == "portrait" ? 7 : g.orientation == "any" ? -1 : 6;
  Node activity{
      "activity",
      {str("name", 0x01010003, "android.app.NativeActivity"), flag("exported", 0x01010010, true),
       num("screenOrientation", 0x0101001e, uint32_t(orientation)),
       num("configChanges", 0x0101001f, 0x07f0, 0x11)},
      {{"meta-data",
        {str("name", 0x01010003, "android.app.lib_name"), str("value", 0x01010024, "rylvo")},
        {}},
       {"intent-filter",
        {},
        {{"action", {str("name", 0x01010003, "android.intent.action.MAIN")}, {}},
         {"category", {str("name", 0x01010003, "android.intent.category.LAUNCHER")}, {}}}}}};
  Node application{"application",
                   {num("theme", 0x01010000, 0x01030007, 0x01), str("label", 0x01010001, g.title),
                    num("icon", 0x01010002, iconResource, 0x01),
                    num("roundIcon", 0x0101052c, iconResource, 0x01),
                    flag("hasCode", 0x0101000c, false),
                    flag("extractNativeLibs", 0x010104ea, true)},
                   {activity}};
  Node root{
      "manifest",
      {num("versionCode", 0x0101021b, versionCode(g.version)),
       str("versionName", 0x0101021c, g.version), str("package", 0, g.id)},
      {{"uses-sdk",
        {num("minSdkVersion", 0x0101020c, 26), num("targetSdkVersion", 0x01010270, 34)},
        {}},
       {"uses-feature",
        {num("glEsVersion", 0x01010281, 0x00030000, 0x11), flag("required", 0x0101028e, true)},
        {}},
       application}};
  return Axml().encode(root);
}

std::vector<uint8_t> bytesOf(const fs::path &file) {
  std::ifstream in(file, std::ios::binary);
  if (!in)
    throw Error("not_found", "missing file " + file.string());
  return {std::istreambuf_iterator<char>(in), {}};
}

// The engine libraries by ABI, from a runtime ZIP (lib/<abi>/librylvo.so) or folder.
std::map<std::string, std::vector<uint8_t>> runtimeLibraries(const fs::path &runtime) {
  std::map<std::string, std::vector<uint8_t>> libs;
  if (fs::is_directory(runtime)) {
    for (auto abi : {"arm64-v8a", "armeabi-v7a", "x86_64", "x86"})
      if (auto file = runtime / "lib" / abi / "librylvo.so"; fs::is_regular_file(file))
        libs[abi] = bytesOf(file);
  } else
    for (auto &e : readZip(runtime)) {
      std::smatch m;
      if (e.method == 0 &&
          std::regex_match(e.name, m, std::regex("(?:.*/)?lib/([a-z0-9_-]+)/librylvo\\.so")))
        libs[m[1]] = std::move(e.data);
      else if (std::regex_match(e.name, std::regex("(?:.*/)?lib/[a-z0-9_-]+/librylvo\\.so")))
        throw Error("asset_error",
                    runtime.string() + ": libraries must be stored uncompressed (zip -0)");
    }
  if (libs.empty())
    throw Error("not_found", runtime.string() +
                                 ": no lib/<abi>/librylvo.so inside; use the "
                                 "rylvo-android-runtime.zip of the same Rylvo version");
  return libs;
}

// Runs a program with arguments (no shell) and returns its exit code; output goes to log.
int run(std::vector<std::string> args, const fs::path &log) {
#ifdef _WIN32
  std::wstring command;
  for (const auto &a : args)
    command += (command.empty() ? L"\"" : L" \"") + fs::path(a).wstring() + L"\"";
  SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
  HANDLE out = CreateFileW(log.wstring().c_str(), GENERIC_WRITE, FILE_SHARE_READ, &inherit,
                           CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  STARTUPINFOW startup{};
  startup.cb = sizeof(startup);
  startup.dwFlags = STARTF_USESTDHANDLES;
  startup.hStdOutput = out, startup.hStdError = out;
  PROCESS_INFORMATION info{};
  // cmd.exe runs .bat launchers such as apksigner.bat
  std::wstring line = L"cmd.exe /c \"" + command + L"\"";
  BOOL started = CreateProcessW(nullptr, line.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
                                nullptr, nullptr, &startup, &info);
  CloseHandle(out);
  if (!started)
    return 9009;
  CloseHandle(info.hThread);
  WaitForSingleObject(info.hProcess, INFINITE);
  DWORD code = 1;
  GetExitCodeProcess(info.hProcess, &code);
  CloseHandle(info.hProcess);
  return int(code);
#else
  posix_spawn_file_actions_t actions;
  posix_spawn_file_actions_init(&actions);
  posix_spawn_file_actions_addopen(&actions, 0, "/dev/null", O_RDONLY, 0);
  posix_spawn_file_actions_addopen(&actions, 1, log.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
  posix_spawn_file_actions_adddup2(&actions, 1, 2);
  std::vector<char *> argv;
  for (auto &a : args)
    argv.push_back(a.data());
  argv.push_back(nullptr);
  pid_t pid = -1;
  int error = posix_spawnp(&pid, argv[0], &actions, nullptr, argv.data(), environ);
  posix_spawn_file_actions_destroy(&actions);
  if (error)
    return 127;
  int status = 0;
  while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
  }
  return WIFEXITED(status) ? WEXITSTATUS(status) : 1;
#endif
}
std::string tail(const fs::path &log) {
  std::ifstream in(log);
  std::string text((std::istreambuf_iterator<char>(in)), {});
  return text.size() > 800 ? text.substr(text.size() - 800) : text;
}
// apksigner from RYLVO_APKSIGNER, the Android SDK (ANDROID_HOME / ANDROID_SDK_ROOT) or PATH.
std::string apksigner() {
  if (auto *env = std::getenv("RYLVO_APKSIGNER"))
    return env;
  for (auto var : {"ANDROID_HOME", "ANDROID_SDK_ROOT"})
    if (auto *home = std::getenv(var); home && fs::is_directory(fs::path(home) / "build-tools")) {
      std::vector<fs::path> found;
      for (const auto &dir : fs::directory_iterator(fs::path(home) / "build-tools"))
        for (auto name : {"apksigner", "apksigner.bat"})
          if (fs::is_regular_file(dir.path() / name))
            found.push_back(dir.path() / name);
      if (!found.empty()) {
        std::sort(found.begin(), found.end());
        return found.back().string();
      }
    }
  return "apksigner";
}
} // namespace

// The manifest alone, for tests and tools.
std::vector<uint8_t> androidManifest(const Game &game) { return manifest(game); }

Json buildApk(const World &world, const fs::path &out, const BuildOptions &o, const Json &files,
              const std::string &name) {
  const auto &g = world.game;
  if (g.id.empty())
    throw Error("invalid_request",
                "Android packages need game.id, a reverse domain such as com.example.mygame");
  if (o.runtime.empty())
    throw Error("invalid_request",
                "--runtime: give rylvo-android-runtime.zip (from the release of this Rylvo "
                "version) or a folder with lib/<abi>/librylvo.so");
  auto libs = runtimeLibraries(fs::absolute(o.runtime));
  auto apk = fs::absolute(out).lexically_normal();
  if (apk.extension() != ".apk")
    apk /= name + ".apk";
  if (fs::exists(apk) && !o.force)
    throw Error("conflict", apk.string() + " exists; choose another name or add --force");
  fs::create_directories(apk.parent_path());
  auto unsigned_ = apk.parent_path() / ("." + apk.filename().string() + ".rylvo-unsigned");
  struct Cleanup {
    std::vector<fs::path> paths;
    ~Cleanup() {
      std::error_code e;
      for (const auto &p : paths)
        fs::remove(p, e);
    }
  } cleanup{{unsigned_}};
  {
    ZipWriter zip(unsigned_);
    zip.add("AndroidManifest.xml", manifest(g));
    // The launcher icon in every density, named by the resource table (stored: Android maps it).
    zip.add("resources.arsc", resourceTable(g.id), 4);
    for (const auto &d : densities) {
      Pixels icon(1, 1);
      try {
        icon = gameIcon(world, d.size);
      } catch (const std::exception &error) {
        throw Error("invalid_field", "game.icon: " + std::string(error.what()));
      }
      zip.add(iconPath(d), encodePng(d.size, d.size, icon.bytes.data(), false));
    }
    for (const auto &[abi, data] : libs)
      zip.add("lib/" + abi + "/librylvo.so", data, 16384);
    std::string list;
    uint32_t stamp = crc32(reinterpret_cast<const uint8_t *>(g.version.data()), g.version.size());
    auto scene = world.snapshot().dump(2) + "\n";
    std::vector<uint8_t> sceneBytes(scene.begin(), scene.end());
    auto put = [&](const std::string &file, const std::vector<uint8_t> &data) {
      zip.add("assets/game/" + file, data);
      list += file + "\n";
      stamp = crc32(reinterpret_cast<const uint8_t *>(file.data()), file.size(), stamp);
      stamp = crc32(data.data(), data.size(), stamp);
    };
    put("scene.json", sceneBytes);
    for (const auto &f : files["files"]) {
      auto file = f["file"].get<std::string>();
      put(file, bytesOf(world.folder / file));
    }
    zip.add("assets/game/files.txt", std::vector<uint8_t>(list.begin(), list.end()));
    if (o.dev) { // Opens the developer channel; never publish such a build
      std::string note = "The developer channel is open (built with --dev).\n";
      zip.add("assets/game/dev.txt", std::vector<uint8_t>(note.begin(), note.end()));
    }
    char text[16];
    std::snprintf(text, sizeof(text), "%08x", stamp);
    zip.add("assets/game/build.txt", std::vector<uint8_t>(text, text + 8));
    auto dir = selfPath().parent_path();
    for (auto candidate : {dir / "licenses", dir / ".." / "share" / "rylvo" / "licenses"})
      if (fs::is_directory(candidate)) {
        for (const auto &e : fs::recursive_directory_iterator(candidate))
          if (e.is_regular_file())
            zip.add("assets/licenses/" + fs::relative(e.path(), candidate).generic_string(),
                    bytesOf(e.path()));
        break;
      }
    zip.finish();
  }
  Json result = {{"apk", apk.generic_string()}, {"package", g.id},
                 {"version", g.version},        {"version_code", versionCode(g.version)},
                 {"abis", Json::array()},       {"files", files["files"].size()},
                 {"signed", !o.unsign}};
  for (const auto &[abi, data] : libs)
    result["abis"].push_back(abi);
  if (o.unsign) {
    fs::rename(unsigned_, apk);
    cleanup.paths.clear();
    result["bytes"] = fs::file_size(apk);
    return result;
  }
  // Signing: your keystore, or a debug key made once with keytool (~/.android/debug.keystore).
  fs::path keystore = o.keystore;
  std::string password = o.password, alias = o.alias;
  if (keystore.empty()) {
    auto *home = std::getenv("HOME");
    if (!home)
      home = std::getenv("USERPROFILE");
    keystore = fs::path(home ? home : ".") / ".android" / "debug.keystore";
    password = "android", alias = "androiddebugkey";
    if (!fs::exists(keystore)) {
      fs::create_directories(keystore.parent_path());
      auto log = apk.parent_path() / ".rylvo-keytool.log";
      cleanup.paths.push_back(log);
      int code = run({"keytool", "-genkeypair", "-keystore", keystore.string(), "-storepass",
                      "android", "-keypass", "android", "-alias", "androiddebugkey", "-keyalg",
                      "RSA", "-keysize", "2048", "-validity", "10000", "-dname",
                      "CN=Android Debug,O=Android,C=US", "-noprompt"},
                     log);
      if (code != 0)
        throw Error("unavailable",
                    "cannot make a debug key with keytool (install a JDK; on Termux: pkg install "
                    "openjdk-17), or pass --unsigned: " +
                        tail(log));
    }
  }
  auto log = apk.parent_path() / ".rylvo-apksigner.log";
  cleanup.paths.push_back(log);
  auto staged = apk.parent_path() / ("." + apk.filename().string() + ".rylvo-signed");
  cleanup.paths.push_back(staged);
  cleanup.paths.push_back(fs::path(staged.string() + ".idsig"));
  // apksigner adds its signing block without moving entries, so the alignment above stays.
  std::vector<std::string> args = {apksigner(),       "sign",      "--ks",
                                   keystore.string(), "--ks-pass", "pass:" + password};
  if (!alias.empty())
    args.insert(args.end(), {"--ks-key-alias", alias});
  args.insert(args.end(), {"--out", staged.string(), unsigned_.string()});
  int code = run(args, log);
  if (code != 0)
    throw Error("unavailable",
                "apksigner failed (install the Android SDK build-tools or, on Termux, pkg install "
                "apksigner; or pass --unsigned): " +
                    tail(log));
  fs::rename(staged, apk);
  result["bytes"] = fs::file_size(apk);
  result["keystore"] = keystore.generic_string();
  return result;
}
} // namespace rylvo
