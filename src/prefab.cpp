#include "world.hpp"
#include <fstream>
#include <map>
#include <functional>

namespace rylvo {
namespace fs = std::filesystem;
namespace {
[[noreturn]] void bad(const std::string &path, const std::string &message) {
  throw Error("invalid_field", path + ": " + message);
}

// Ready-made prefabs, used as "builtin:NAME". Each can be overridden per entity or extended by
// a scene prefab ({"prefab": "builtin:crate", "scale": 2}); the prefabs op lists them.
const char *builtins = R"json({
  "crate": {"kind": "box", "color": [0.55, 0.38, 0.2], "body": {"density": 600}, "tags": ["crate"],
            "meta": {"about": "A wooden crate that falls, tumbles and floats"}},
  "buoy": {"kind": "box", "scale": 0.6, "color": [0.9, 0.2, 0.1], "body": {"density": 250},
           "tags": ["buoy"], "meta": {"about": "A light red float that bobs on the waves"}},
  "coin": {"kind": "box", "scale": 0.3, "color": [1, 0.8, 0.1], "tags": ["coin", "pickup"],
           "meta": {"value": 1, "about": "A pickup worth meta.value; pair it with a zone trigger"}},
  "rock_pile": {"kind": "rock", "scale": 0.8, "tags": ["rock"],
                "parts": {"left": {"kind": "rock", "position": [-0.9, -0.1, 0.3], "scale": 0.5},
                          "right": {"kind": "rock", "position": [0.8, -0.15, -0.2], "scale": 0.4}}},
  "campfire": {"kind": "effect", "effect": {"type": "fire"}, "tags": ["fire"],
               "parts": {"smoke": {"kind": "effect", "position": [0, 0.9, 0], "effect": {"type": "smoke"}},
                         "stones": {"kind": "rock", "position": [0, -0.35, 0], "scale": 0.45}}},
  "fountain": {"kind": "effect", "effect": {"type": "fountain"}, "tags": ["water"],
               "parts": {"basin": {"kind": "rock", "position": [0, -0.4, 0], "scale": 0.9}}},
  "lookout": {"kind": "tower", "tags": ["tower"],
              "parts": {"beacon": {"kind": "effect", "position": [0, 9, 0], "effect": {"type": "fire"}}}}
})json";

bool partName(const std::string &name) {
  if (name.empty() || name.size() > 32)
    return false;
  for (char c : name)
    if (!std::isalnum((unsigned char)c) && c != '_' && c != '-')
      return false;
  return true;
}
} // namespace

const Json &builtinPrefabs() {
  static const Json list = Json::parse(builtins);
  return list;
}

Json prefabDiff(const Json &base, const Json &full) {
  Json d = Json::object();
  for (const auto &[key, value] : full.items()) {
    auto it = base.find(key);
    if (it == base.end())
      d[key] = value;
    else if (*it != value)
      d[key] = it->is_object() && value.is_object() ? prefabDiff(*it, value) : value;
  }
  for (const auto &[key, value] : base.items())
    if (!full.contains(key))
      d[key] = nullptr;
  return d;
}

Json loadPrefabs(const Json &j, const fs::path &folder) {
  if (!j.is_object())
    bad("prefabs", "expected prefabs by name: an entity object, or a .json file with one");
  if (j.size() > 256)
    throw Error("limit", "prefabs: at most 256 prefabs");
  Json out = Json::object();
  for (const auto &[name, def] : j.items()) {
    auto path = "prefabs." + name;
    if (name.empty() || name.size() > 64 || name.rfind("builtin:", 0) == 0)
      bad(path, "expected a name of 1 to 64 bytes, not starting with builtin:");
    if (def.is_string()) { // A prefab file, shared by levels
      auto file = def.get<std::string>();
      std::ifstream in(confine(folder / file), std::ios::binary);
      if (!in)
        throw Error("not_found", path + ": cannot read " + file);
      Json loaded = Json::parse(in, nullptr, false);
      if (!loaded.is_object())
        bad(path, file + " is not a JSON object");
      // Paths inside a prefab file are relative to the file; the scene reads them from its folder.
      auto dir = fs::path(file).parent_path();
      std::function<void(Json &)> rebase = [&](Json &e) {
        if (!e.is_object())
          return;
        auto move = [&](Json &v) {
          if (v.is_string() && !v.get_ref<const std::string &>().empty() &&
              v.get<std::string>().rfind("builtin:", 0) != 0 &&
              fs::path(v.get<std::string>()).is_relative())
            v = (dir / v.get<std::string>()).lexically_normal().generic_string();
        };
        if (e.contains("asset"))
          move(e["asset"]);
        if (e.contains("material"))
          move(e["material"]);
        if (e.contains("sound") && e["sound"].is_object() && e["sound"].contains("file"))
          move(e["sound"]["file"]);
        if (e.contains("parts") && e["parts"].is_object())
          for (auto &[key, part] : e["parts"].items())
            rebase(part);
      };
      if (!dir.empty())
        rebase(loaded);
      out[name] = loaded;
    } else if (def.is_object())
      out[name] = def;
    else
      bad(path, "expected an entity object or a .json file name");
  }
  return out;
}

namespace {
struct Expander {
  const Json &prefabs; // Loaded scene prefabs
  std::vector<Expanded> &out;

  // A prefab with the prefabs it builds on merged in (parts included).
  Json resolve(const std::string &name, const std::string &path, int depth) const {
    if (depth > 8)
      bad(path, "prefabs build on each other more than 8 deep (or in a circle)");
    const Json *def = nullptr;
    if (name.rfind("builtin:", 0) == 0) {
      auto it = builtinPrefabs().find(name.substr(8));
      if (it == builtinPrefabs().end()) {
        std::string names;
        for (const auto &[key, value] : builtinPrefabs().items())
          names += (names.empty() ? "" : ", ") + std::string("builtin:") + key;
        bad(path, "unknown prefab " + name + "; ready-made ones are " + names);
      }
      def = &*it;
    } else {
      auto it = prefabs.find(name);
      if (it == prefabs.end())
        bad(path, "unknown prefab " + name + "; declare it in prefabs or use a builtin: one");
      def = &*it;
    }
    if (!def->contains("prefab"))
      return *def;
    const auto &parent = (*def)["prefab"];
    if (!parent.is_string())
      bad("prefabs." + name + ".prefab", "expected the name of the prefab it builds on");
    Json merged = resolve(parent.get<std::string>(), "prefabs." + name + ".prefab", depth + 1);
    Json own = *def;
    own.erase("prefab");
    merged.merge_patch(own);
    return merged;
  }
  // An entity object with its prefab applied (still with parts).
  Json apply(const Json &obj, const std::string &path, std::string &prefab) const {
    if (!obj.is_object() || !obj.contains("prefab"))
      return obj;
    if (!obj["prefab"].is_string() || obj["prefab"].get_ref<const std::string &>().empty())
      bad(path + ".prefab", "expected a prefab name");
    prefab = obj["prefab"].get<std::string>();
    Json merged = resolve(prefab, path + ".prefab", 0);
    Json own = obj;
    own.erase("prefab");
    merged.merge_patch(own);
    return merged;
  }
  void expand(const std::string &id, const Json &obj, const Json &baseSource,
              const std::string &path, const std::string &owner, const std::string &part,
              int depth) {
    if (depth > 4)
      bad(path, "parts nest at most 4 deep");
    if (!obj.is_object())
      bad(path, "expected an entity object");
    Expanded e{id, path, {}, owner, part, {}, Json(), {}};
    Json merged = apply(obj, path, e.prefab);
    Json parts = merged.value("parts", Json::object());
    merged.erase("parts");
    if (!parts.is_object())
      bad(path + ".parts", "expected parts by name (null removes one)");
    // What the entity would be without its own changes: the base saved scenes are compared with.
    Json templateParts = Json::object();
    if (!baseSource.is_null()) {
      std::string ignored;
      e.base = apply(baseSource, path, ignored);
      if (e.base.is_object()) {
        templateParts = e.base.value("parts", Json::object());
        for (const auto &[name, p] : templateParts.items())
          if (!p.is_null())
            e.templateParts.push_back(name);
        e.base.erase("parts");
      }
    }
    if (!owner.empty())
      merged["parent"] = owner; // Parts ride on their owner
    e.json = merged;
    out.push_back(e);
    for (const auto &[name, p] : parts.items()) {
      if (p.is_null())
        continue;
      if (!partName(name))
        bad(path + ".parts." + name, "part names are 1 to 32 letters, digits, _ or -");
      Json partBase = templateParts.contains(name) && !templateParts[name].is_null()
                          ? templateParts[name]
                          : Json();
      if (partBase.is_object())
        partBase["parent"] = id;
      expand(id + "." + name, p, partBase, path + ".parts." + name, id, name, depth + 1);
    }
  }
};
} // namespace

std::vector<Expanded> expandPrefabs(const Json &entities, const Json &prefabs) {
  std::vector<Expanded> out;
  Expander x{prefabs, out};
  for (const auto &[id, obj] : entities.items()) {
    Json base =
        obj.is_object() && obj.contains("prefab") ? Json{{"prefab", obj["prefab"]}} : Json();
    x.expand(id, obj, base, "entities." + id, "", "", 0);
  }
  // A plain entity whose id is also a part's (OWNER.PART): say which owner has that part.
  std::map<std::string, const Expanded *> seen;
  for (const auto &e : out) {
    auto [it, fresh] = seen.emplace(e.id, &e);
    if (fresh)
      continue;
    const auto *part = e.owner.empty() ? it->second : &e;
    const auto *plain = e.owner.empty() ? &e : it->second;
    bad(plain->path, "the id " + e.id + " is a part of " + part->owner + " (" + part->path +
                         "); change that part there, or give this entity another id");
  }
  return out;
}
} // namespace rylvo
