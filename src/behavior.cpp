#include "world.hpp"
#include <algorithm>
#include <functional>

namespace rylvo {
namespace {
[[noreturn]] void bad(const std::string &path, const std::string &message) {
  throw Error("invalid_field", path + ": " + message);
}
Vec vector3(const Json &v, const std::string &path, float limit) {
  if (!v.is_array() || v.size() != 3 || !std::all_of(v.begin(), v.end(), [&](const Json &c) {
        return c.is_number() && std::abs(c.get<double>()) <= limit;
      }))
    bad(path, "expected [x, y, z] within +-" + std::to_string(int(limit)));
  return {v[0].get<float>(), v[1].get<float>(), v[2].get<float>()};
}
std::string text(const Json &v, const std::string &path) {
  if (!v.is_string() || v.get_ref<const std::string &>().empty())
    bad(path, "expected a non-empty string");
  return v.get<std::string>();
}
const std::vector<std::string> verbs = {"patch",  "impulse", "velocity", "color", "tag",  "meta",
                                        "remove", "spawn",   "effect",   "clip",  "sound"};
void checkAction(const Json &a, const std::string &path) {
  if (!a.is_object() || a.size() != 1)
    bad(path, "expected an object with one action: patch, impulse, velocity, color, tag, meta, "
              "remove, spawn, effect, sound or clip");
  auto first = a.begin();
  const std::string verb = first.key();
  const Json &v = first.value();
  auto at = path + "." + verb;
  if (std::find(verbs.begin(), verbs.end(), verb) == verbs.end())
    bad(at, "unknown action");
  auto fields = [&](std::initializer_list<const char *> allowed,
                    std::initializer_list<const char *> required) {
    if (!v.is_object())
      bad(at, "expected an object");
    for (const auto &[key, value] : v.items())
      if (std::none_of(allowed.begin(), allowed.end(), [&](const char *k) { return key == k; }))
        bad(at + "." + key, "unknown field");
    for (auto key : required)
      if (!v.contains(key))
        bad(at + "." + key, "required");
    if (v.contains("id"))
      text(v["id"], at + ".id");
  };
  if (verb == "patch") {
    if (!v.is_object())
      bad(at, "expected a JSON Merge Patch object");
  } else if (verb == "remove") {
    text(v, at);
  } else if (verb == "impulse" || verb == "velocity") {
    fields({"id", "velocity"}, {"id", "velocity"});
    vector3(v["velocity"], at + ".velocity", 100);
  } else if (verb == "color") {
    fields({"id", "color"}, {"id", "color"});
    auto c = vector3(v["color"], at + ".color", 1);
    if (c.x < 0 || c.y < 0 || c.z < 0)
      bad(at + ".color", "expected values from 0 to 1");
  } else if (verb == "tag") {
    fields({"id", "add", "remove"}, {"id"});
    for (auto key : {"add", "remove"})
      if (v.contains(key))
        text(v[key], at + "." + key);
  } else if (verb == "meta") {
    fields({"id", "set"}, {"id", "set"});
    if (!v["set"].is_object())
      bad(at + ".set", "expected an object merged into the entity's meta");
  } else if (verb == "spawn") {
    fields({"id", "entity"}, {"id", "entity"});
    if (!v["entity"].is_object())
      bad(at + ".entity", "expected an entity object");
  } else if (verb == "effect" || verb == "sound") {
    fields({"id", "duration"}, {"id"});
    if (v.contains("duration") &&
        (!v["duration"].is_number() || v["duration"] <= 0 || v["duration"] > 86400))
      bad(at + ".duration", "expected seconds from 0 to 86400");
  } else if (verb == "clip") {
    fields({"id", "name", "speed", "loop"}, {"id", "name"});
    text(v["name"], at + ".name");
  }
}
// $entity, $trigger and $n (times fired) in every string of an action.
Json substitute(const Json &value, const std::string &entity, const std::string &trigger, int n) {
  if (value.is_string()) {
    // One pass from left to right; inserted names are never searched again (an id may itself
    // contain "$entity").
    const auto &s = value.get<std::string>();
    std::string out;
    for (size_t i = 0; i < s.size();) {
      bool replaced = false;
      for (auto [key, with] : {std::pair<std::string, std::string>{"$entity", entity},
                               {"$trigger", trigger},
                               {"$n", std::to_string(n)}})
        if (s.compare(i, key.size(), key) == 0) {
          out += with;
          i += key.size();
          replaced = true;
          break;
        }
      if (!replaced)
        out += s[i++];
    }
    return out;
  }
  if (value.is_array() || value.is_object()) {
    Json out = value;
    for (auto &item : out)
      item = substitute(item, entity, trigger, n);
    return out;
  }
  return value;
}
} // namespace

void parseTriggers(const Json &j, World &w) {
  if (!j.is_object())
    bad("triggers", "expected triggers by name");
  if (j.size() > 64)
    throw Error("limit", "triggers: at most 64 triggers");
  for (const auto &[name, spec] : j.items()) {
    auto path = "triggers." + name;
    if (!spec.is_object())
      bad(path, "expected a trigger object");
    for (const auto &[key, value] : spec.items())
      if (key != "zone" && key != "who" && key != "on" && key != "once" && key != "cooldown" &&
          key != "actions" && key != "state" && key != "action")
        bad(path + "." + key,
            "unknown field; expected zone, who, on, action, once, cooldown, actions");
    Trigger t;
    if (auto action = spec.find("action"); action != spec.end())
      t.action = text(*action, path + ".action");
    t.hasZone = spec.contains("zone");
    const auto &zone = spec.contains("zone") ? spec["zone"]
                       : t.action.empty()    ? Json()
                                             : Json{{"center", {0, 0, 0}}, {"radius", 1}};
    if (!zone.is_object() || !zone.contains("center"))
      bad(path + ".zone", "expected {center, size} (a box) or {center, radius} (a sphere)");
    for (const auto &[key, value] : zone.items())
      if (key != "center" && key != "size" && key != "radius")
        bad(path + ".zone." + key, "unknown field");
    t.center = vector3(zone["center"], path + ".zone.center", 10000);
    if (zone.contains("radius") == zone.contains("size"))
      bad(path + ".zone", "give either size or radius");
    if (zone.contains("radius")) {
      if (!zone["radius"].is_number() || zone["radius"] <= 0 || zone["radius"] > 10000)
        bad(path + ".zone.radius", "expected metres from 0 to 10000");
      t.radius = zone["radius"].get<float>();
    } else {
      t.size = vector3(zone["size"], path + ".zone.size", 20000);
      if (t.size.x <= 0 || t.size.y <= 0 || t.size.z <= 0)
        bad(path + ".zone.size", "expected positive sizes");
    }
    if (auto who = spec.find("who"); who != spec.end()) {
      if (!who->is_object())
        bad(path + ".who", "expected {ids, tags, kinds}");
      for (const auto &[key, list] : who->items()) {
        auto &out = key == "ids"     ? t.ids
                    : key == "tags"  ? t.tags
                    : key == "kinds" ? t.kinds
                                     : t.ids;
        if (key != "ids" && key != "tags" && key != "kinds")
          bad(path + ".who." + key, "unknown field; expected ids, tags or kinds");
        if (!list.is_array() || list.empty() || list.size() > 64)
          bad(path + ".who." + key, "expected a list of 1 to 64 strings");
        for (const auto &item : list)
          out.push_back(text(item, path + ".who." + key));
      }
      for (const auto &id : t.ids)
        if (!w.entities.contains(id))
          bad(path + ".who.ids", "unknown entity " + id);
    }
    if (auto on = spec.find("on"); on != spec.end()) {
      if (*on == "enter")
        t.on = 0;
      else if (*on == "exit")
        t.on = 1;
      else if (*on == "inside")
        t.on = 2;
      else
        bad(path + ".on", "expected enter, exit or inside");
    }
    if (auto once = spec.find("once"); once != spec.end()) {
      if (!once->is_boolean())
        bad(path + ".once", "expected true or false");
      t.once = once->get<bool>();
    }
    if (auto cooldown = spec.find("cooldown"); cooldown != spec.end()) {
      if (!cooldown->is_number() || *cooldown < 0 || *cooldown > 86400)
        bad(path + ".cooldown", "expected seconds from 0 to 86400");
      t.cooldown = cooldown->get<double>();
    }
    const auto &actions = spec.contains("actions") ? spec["actions"] : Json();
    if (!actions.is_array() || actions.size() > 32)
      bad(path + ".actions", "expected a list of up to 32 actions (it may be empty)");
    for (size_t i = 0; i < actions.size(); i++)
      checkAction(actions[i], path + ".actions[" + std::to_string(i) + "]");
    t.actions = actions;
    if (auto state = spec.find("state"); state != spec.end()) {
      if (!state->is_object())
        bad(path + ".state", "expected the state a snapshot wrote");
      for (const auto &id : state->value("inside", Json::array()))
        if (id.is_string())
          t.inside.insert(id.get<std::string>());
      t.fired = state->value("fired", 0);
      t.last = state->value("last", -1);
    }
    t.source = spec;
    t.source.erase("state");
    w.triggers.emplace(name, std::move(t));
  }
}

Json triggerSnapshot(const World &w) {
  auto out = Json::object();
  for (const auto &[name, t] : w.triggers) {
    out[name] = t.source;
    if (!t.inside.empty() || t.fired)
      out[name]["state"] = {{"inside", t.inside}, {"fired", t.fired}, {"last", t.last}};
  }
  return out;
}

bool Trigger::contains(Vec p) const {
  Vec d = p - center;
  if (radius > 0)
    return d.x * d.x + d.y * d.y + d.z * d.z <= radius * radius;
  return std::abs(d.x) <= size.x / 2 && std::abs(d.y) <= size.y / 2 && std::abs(d.z) <= size.z / 2;
}

bool Trigger::accepts(const std::string &id, const Entity &e) const {
  if (e.effect && ids.empty())
    return false; // Particles pass through zones unless named
  if (!ids.empty() && std::find(ids.begin(), ids.end(), id) == ids.end())
    return false;
  if (!kinds.empty() && std::find(kinds.begin(), kinds.end(), e.kind) == kinds.end())
    return false;
  if (!tags.empty() && std::none_of(tags.begin(), tags.end(), [&](const std::string &tag) {
        return std::find(e.tags.begin(), e.tags.end(), tag) != e.tags.end();
      }))
    return false;
  return true;
}

void World::resolveParents() {
  // Parents before children: repeat until every child has a resolved parent (depth <= 16).
  std::set<std::string> done;
  for (int depth = 0; depth < 17; depth++) {
    bool pending = false;
    for (auto &[id, e] : entities) {
      if (e.parent.empty() || done.contains(id))
        continue;
      const auto &p = entities.at(e.parent);
      if (!p.parent.empty() && !done.contains(e.parent)) {
        pending = true;
        continue;
      }
      auto q = p.orientation();
      // An offset may carry a child past the edge; like splines it is clipped to the world.
      e.position = inWorld(p.position + q.rotate(e.local));
      e.rotation = q * e.localRotation;
      done.insert(id);
    }
    if (!pending)
      break;
  }
}

Json World::fire() {
  auto events = Json::array();
  if (triggers.empty())
    return events;
  double now = tick / 60.0;
  std::vector<std::string> names;
  for (const auto &[name, t] : triggers)
    names.push_back(name);
  for (const auto &name : names) {
    auto found = triggers.find(name);
    if (found == triggers.end())
      continue; // Removed by an earlier action's patch
    auto &t = found->second;
    std::set<std::string> inside;
    for (const auto &[id, e] : entities)
      if (t.accepts(id, e) && t.contains(e.position))
        inside.insert(id);
    std::vector<std::string> hits;
    if (!t.action.empty()) { // Input triggers: on a press, for whoever is in the zone
      if (controls.pressed.contains(t.action)) {
        if (!t.hasZone)
          hits.push_back(controls.player);
        else
          hits.assign(inside.begin(), inside.end());
      }
    } else {
      const auto &from = t.on == 1 ? t.inside : inside;
      const auto &other = t.on == 1 ? inside : t.inside;
      for (const auto &id : from)
        if (t.on == 2 || !other.contains(id))
          hits.push_back(id);
    }
    t.inside = inside;
    std::vector<std::pair<std::string, int>> runs;
    for (const auto &id : hits) {
      if (t.once && t.fired)
        break;
      if (t.cooldown > 0 && t.last >= 0 && tick - t.last < t.cooldown * 60 - 1e-9)
        continue;
      t.fired++;
      t.last = tick;
      runs.emplace_back(id, t.fired);
    }
    auto actions = t.actions;
    const char *event = !t.action.empty() ? "press"
                        : t.on == 0       ? "enter"
                        : t.on == 1       ? "exit"
                                          : "inside";
    for (const auto &[id, n] : runs) {
      Json record = {{"trigger", name}, {"event", event}, {"entity", id}, {"tick", tick}};
      auto errors = Json::array();
      for (const auto &raw : actions) {
        const Json action = substitute(raw, id, name, n);
        const std::string verb = action.begin().key();
        const Json v = action.begin().value();
        try {
          auto target = [&]() -> Entity & {
            auto it = entities.find(v["id"].get<std::string>());
            if (it == entities.end())
              throw Error("not_found", "unknown entity " + v["id"].get<std::string>());
            return it->second;
          };
          auto patchWith = [&](const Json &patch) {
            auto next = snapshot();
            next.merge_patch(patch);
            auto parsed = World::parse(next, folder, this);
            parsed.tick = tick;
            auto held = controls.held;
            auto down = controls.down, pressed = controls.pressed;
            auto move = controls.move;
            bool jumping = controls.jumping;
            *this = std::move(parsed);
            controls.held = held, controls.down = down, controls.pressed = pressed;
            controls.move = move, controls.jumping = jumping;
          };
          if (verb == "impulse" || verb == "velocity") {
            auto &e = target();
            if (e.animated || !e.parent.empty())
              throw Error("conflict",
                          "animated and parented entities follow their track or parent");
            Vec dv{v["velocity"][0].get<float>(), v["velocity"][1].get<float>(),
                   v["velocity"][2].get<float>()};
            e.velocity = verb == "impulse" ? e.velocity + dv : dv;
            e.velocity = {std::clamp(e.velocity.x, -100.f, 100.f),
                          std::clamp(e.velocity.y, -100.f, 100.f),
                          std::clamp(e.velocity.z, -100.f, 100.f)};
          } else if (verb == "color") {
            target().color = {v["color"][0].get<float>(), v["color"][1].get<float>(),
                              v["color"][2].get<float>()};
          } else if (verb == "tag") {
            auto &e = target();
            if (v.contains("remove"))
              std::erase(e.tags, v["remove"].get<std::string>());
            if (v.contains("add") && std::find(e.tags.begin(), e.tags.end(),
                                               v["add"].get<std::string>()) == e.tags.end()) {
              if (e.tags.size() >= 16)
                throw Error("limit", "at most 16 tags");
              e.tags.push_back(v["add"].get<std::string>());
            }
          } else if (verb == "meta") {
            auto &e = target();
            Json meta = e.meta.is_null() ? Json::object() : e.meta;
            meta.merge_patch(v["set"]);
            if (meta.dump().size() > 16384)
              throw Error("limit", "meta is limited to 16 KiB");
            e.meta = meta;
          } else if (verb == "remove") {
            patchWith({{"entities", {{v.get<std::string>(), nullptr}}}});
          } else if (verb == "spawn") {
            auto newId = v["id"].get<std::string>();
            if (entities.contains(newId))
              throw Error("conflict", "entity " + newId + " already exists; use $n in the id");
            patchWith({{"entities", {{newId, v["entity"]}}}});
          } else if (verb == "effect") {
            auto &e = target();
            if (!e.effect)
              throw Error("invalid_field", "not an effect entity");
            Json fx = e.effect->source;
            fx["start"] = now;
            if (v.contains("duration"))
              fx["end"] = now + v["duration"].get<double>();
            else
              fx.erase("end");
            patchWith({{"entities", {{v["id"].get<std::string>(), {{"effect", fx}}}}}});
          } else if (verb == "sound") {
            auto &e = target();
            if (!e.sound)
              throw Error("invalid_field", "not a sound entity");
            Json sound = e.sound->source;
            sound["start"] = now;
            if (v.contains("duration"))
              sound["end"] = now + v["duration"].get<double>();
            else
              sound.erase("end");
            patchWith({{"entities", {{v["id"].get<std::string>(), {{"sound", sound}}}}}});
          } else if (verb == "clip") {
            target();
            Json clip = {{"name", v["name"]}, {"start", now}};
            for (auto key : {"speed", "loop"})
              if (v.contains(key))
                clip[key] = v[key];
            patchWith(
                {{"entities", {{v["id"].get<std::string>(), {{"clips", Json::array({clip})}}}}}});
          } else if (verb == "patch") {
            patchWith(v);
          }
        } catch (const std::exception &error) {
          errors.push_back(std::string(verb) + ": " + error.what());
        }
      }
      touch(); // What the actions changed must be drawn again
      if (!errors.empty())
        record["errors"] = errors;
      events.push_back(record);
    }
  }
  resolveParents();
  return events;
}
} // namespace rylvo
