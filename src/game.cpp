#include "world.hpp"
#include <algorithm>
#include <fstream>
#include <set>
#include <functional>
#include <regex>

namespace rylvo {
namespace fs = std::filesystem;
namespace {
[[noreturn]] void bad(const std::string &path, const std::string &message) {
  throw Error("invalid_field", path + ": " + message);
}
} // namespace

Game parseGame(const Json &j) {
  if (!j.is_object())
    bad("game", "expected an object");
  Game g;
  g.source = j;
  for (const auto &[key, v] : j.items()) {
    auto path = "game." + key;
    auto text = [&](size_t longest) {
      if (!v.is_string() || v.get_ref<const std::string &>().empty() ||
          v.get_ref<const std::string &>().size() > longest)
        bad(path, "expected a string of 1 to " + std::to_string(longest) + " characters");
      return v.get<std::string>();
    };
    if (key == "title")
      g.title = text(64);
    else if (key == "id") {
      g.id = text(128);
      if (!std::regex_match(g.id, std::regex("[a-z][a-z0-9_]*(\\.[a-z][a-z0-9_]*)+")))
        bad(path, "expected a reverse domain such as com.example.mygame");
    } else if (key == "version") {
      g.version = text(32);
      if (!std::regex_match(g.version, std::regex("[0-9]+(\\.[0-9]+){0,3}")))
        bad(path, "expected numbers and dots such as 1.0.2");
    } else if (key == "icon")
      g.icon = text(4096);
    else if (key == "icon_text")
      g.iconText = text(3);
    else if (key == "icon_color") {
      if (!v.is_array() || v.size() != 3 || !std::all_of(v.begin(), v.end(), [](const Json &c) {
            return c.is_number() && c >= 0 && c <= 1;
          }))
        bad(path, "expected [r, g, b] from 0 to 1");
      g.iconColor = std::array<float, 3>{v[0].get<float>(), v[1].get<float>(), v[2].get<float>()};
    } else if (key == "orientation") {
      g.orientation = text(16);
      if (g.orientation != "landscape" && g.orientation != "portrait" && g.orientation != "any")
        bad(path, "expected landscape, portrait or any");
    } else if (key == "window") {
      if (!v.is_array() || v.size() != 2 || !v[0].is_number_integer() ||
          !v[1].is_number_integer() || v[0] < 320 || v[0] > 7680 || v[1] < 240 || v[1] > 4320)
        bad(path, "expected [width, height] from 320 x 240 to 7680 x 4320");
      g.width = v[0].get<int>(), g.height = v[1].get<int>();
    } else if (key == "fullscreen") {
      if (!v.is_boolean())
        bad(path, "expected true or false");
      g.fullscreen = v.get<bool>();
    } else
      bad(path, "unknown field; expected title, id, version, icon, icon_text, icon_color, window, "
                "fullscreen, orientation");
  }
  if (!g.icon.empty() && (j.contains("icon_text") || j.contains("icon_color")))
    bad(j.contains("icon_text") ? "game.icon_text" : "game.icon_color",
        "shapes the generated icon; with game.icon your picture is used as it is");
  return g;
}

// ------------------------------------------------------------------ files a scene uses

namespace {
struct Collector {
  fs::path folder;
  std::map<std::string, std::string> files; // Relative path -> why
  std::vector<std::string> missing;
  void add(const fs::path &relative, const std::string &why) {
    auto normal = relative.lexically_normal();
    auto absolute = (folder / normal).lexically_normal();
    auto inside = absolute.lexically_relative(folder.lexically_normal());
    if (inside.empty() || *inside.begin() == "..")
      throw Error("invalid_request", why + ": " + relative.generic_string() +
                                         " is outside the scene folder; move it inside to ship it");
    if (!fs::is_regular_file(absolute)) {
      missing.push_back(inside.generic_string() + " (" + why + ")");
      return;
    }
    files.emplace(inside.generic_string(), why);
  }
  void folderTree(const fs::path &relative, const std::string &why) {
    for (const auto &entry : fs::recursive_directory_iterator(folder / relative))
      if (entry.is_regular_file())
        add(fs::relative(entry.path(), folder), why);
  }
  void model(const std::string &asset, const std::string &why) {
    if (asset.rfind("builtin:", 0) == 0)
      return;
    fs::path file = asset.substr(0, asset.find('#'));
    auto package = file.parent_path();
    if (!package.empty() && fs::exists(folder / package / "rylvo.json")) { // A fetched package
      folderTree(package, why);
      return;
    }
    add(file, why);
    auto extension = file.extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char c) { return char(std::tolower(c)); });
    if (extension != ".gltf")
      return;
    std::ifstream in(folder / file);
    Json doc = Json::parse(in, nullptr, false);
    if (doc.is_discarded())
      return;
    for (auto list : {"buffers", "images"}) {
      const Json items = doc.value(list, Json::array());
      for (const auto &item : items)
        if (item.contains("uri") && item["uri"].is_string()) {
          auto uri = item["uri"].get<std::string>();
          if (uri.rfind("data:", 0) != 0)
            add(file.parent_path() / uri, why);
        }
    }
  }
  void material(const Json &m, const std::string &why) {
    if (m.is_string()) {
      materialFile(m.get<std::string>(), why);
      return;
    }
    if (!m.is_object())
      return;
    for (const auto &[key, v] : m.items())
      if (v.is_string()) {
        if (key == "file")
          materialFile(v.get<std::string>(), why);
        else
          add(v.get<std::string>(), why);
      }
  }
  void materialFile(const fs::path &file, const std::string &why) {
    add(file, why);
    std::ifstream in(folder / file);
    Json doc = Json::parse(in, nullptr, false);
    if (doc.is_object())
      for (const auto &[key, v] : doc.items())
        if (v.is_string())
          add(file.parent_path() / v.get<std::string>(), why);
  }
  void entity(const Json &e, const std::string &why) {
    if (!e.is_object())
      return;
    if (e.contains("asset") && e["asset"].is_string())
      model(e["asset"].get<std::string>(), why);
    if (e.contains("material"))
      material(e["material"], why + ".material");
    if (e.contains("sound") && e["sound"].is_object() && e["sound"].contains("file") &&
        e["sound"]["file"].is_string())
      add(e["sound"]["file"].get<std::string>(), why + ".sound");
  }
  Json prefabs = Json::object(); // The scene's prefabs as loaded, for patches and levels
  // A prefab definition and its parts (a spawn or patch may use any prefab, so all ship).
  void prefab(const Json &def, const std::string &why) {
    if (!def.is_object())
      return;
    entity(def, why);
    if (def.contains("parts") && def["parts"].is_object())
      for (const auto &[name, p] : def["parts"].items())
        prefab(p, why + ".parts." + name);
  }
  void scene(const Json &s, const std::string &where) {
    Json local = prefabs;
    if (s.contains("prefabs") && s["prefabs"].is_object()) {
      for (const auto &[name, def] : s["prefabs"].items())
        if (def.is_string())
          add(def.get<std::string>(), where + "prefabs." + name);
      try {
        local.update(loadPrefabs(s["prefabs"], folder));
      } catch (const std::exception &) { // Reported by add() or by loading the scene
      }
      for (const auto &[name, def] : local.items())
        prefab(def, where + "prefabs." + name);
    }
    if (s.contains("entities") && s["entities"].is_object()) {
      bool done = false;
      try { // With prefabs applied and parts made entities: their assets ship too
        for (const auto &x : expandPrefabs(s["entities"], local))
          entity(x.json, where + "entities." + x.id);
        done = true;
      } catch (const std::exception &) {
      }
      if (!done)
        for (const auto &[id, e] : s["entities"].items())
          entity(e, where + "entities." + id);
    }
    if (s.contains("sky") && s["sky"].is_object() && s["sky"].contains("hdri"))
      add(s["sky"]["hdri"].get<std::string>(), where + "sky.hdri");
    if (s.contains("grade") && s["grade"].is_object() && s["grade"].contains("lut"))
      add(s["grade"]["lut"].get<std::string>(), where + "grade.lut");
  }
};
} // namespace

Json sceneFiles(const World &world) {
  Collector c{world.folder, {}, {}};
  if (!world.prefabs.is_null())
    c.prefabs = world.prefabs;
  // Scenes reached by goto actions ship too, with everything they use. The first scene is
  // shipped again under its own name when a later one goes back to it (builds rename it).
  std::set<std::string> seen;
  std::function<void(const Json &, const std::string &)> collect = [&](const Json &s,
                                                                       const std::string &prefix) {
    c.scene(s, prefix);
    if (s.contains("hud")) {
      const auto &h = s["hud"];
      auto font = [&](const Json &f, const std::string &why) {
        if (f.is_string() && f != "body" && f != "display")
          c.add(f.get<std::string>(), why);
      };
      if (h.contains("style") && h["style"].contains("font"))
        font(h["style"]["font"], prefix + "hud.style.font");
      const Json elements = h.value("elements", Json::object());
      for (const auto &[name, e] : elements.items()) {
        for (auto key : {"file", "icon"})
          if (e.contains(key))
            c.add(e[key].get<std::string>(), prefix + "hud.elements." + name + "." + key);
        if (e.contains("font"))
          font(e["font"], prefix + "hud.elements." + name + ".font");
      }
    }
    const Json triggers = s.value("triggers", Json::object());
    auto files = [&](Json actions, const std::string &where) { // Nested if/after lists too
      eachAction(actions, [&](Json &action) {
        if (action.contains("spawn"))
          c.entity(action["spawn"].value("entity", Json()), where + ".spawn");
        if (action.contains("patch") && action["patch"].is_object())
          c.scene(action["patch"], where + ".patch.");
        if (action.contains("goto") && action["goto"].is_object() &&
            action["goto"].value("scene", Json()).is_string()) {
          auto file = action["goto"]["scene"].get<std::string>();
          c.add(file, where + ".goto");
          if (seen.insert(file).second) {
            std::ifstream in(c.folder / file);
            Json linked = Json::parse(in, nullptr, false);
            if (linked.is_object())
              collect(linked, file + ": ");
          }
        }
      });
    };
    for (const auto &[name, t] : triggers.items())
      files(t.value("actions", Json::array()), prefix + "triggers." + name + ".actions");
    const Json timers = s.value("timers", Json::array());
    for (size_t i = 0; i < timers.size(); i++)
      files(timers[i].value("do", Json::array()), prefix + "timers[" + std::to_string(i) + "].do");
  };
  collect(world.snapshot(), "");
  if (!world.game.icon.empty())
    c.add(world.game.icon, "game.icon");
  // Credits beside the assets travel with them.
  std::set<std::string> credits;
  for (const auto &[file, why] : c.files)
    for (auto dir = fs::path(file).parent_path(); !dir.empty(); dir = dir.parent_path())
      if (fs::is_regular_file(c.folder / dir / "CREDITS.md"))
        credits.insert((dir / "CREDITS.md").generic_string());
  for (const auto &file : credits)
    c.files.emplace(file, "credits");
  auto list = Json::array();
  uint64_t bytes = 0;
  for (const auto &[file, why] : c.files) {
    auto size = fs::file_size(c.folder / file);
    bytes += size;
    list.push_back({{"file", file}, {"bytes", size}, {"used_by", why}});
  }
  return {{"files", list}, {"bytes", bytes}, {"missing", c.missing}};
}
} // namespace rylvo
