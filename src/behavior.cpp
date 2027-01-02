#include "world.hpp"
#include "expr.hpp"
#include "hud.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <functional>

namespace fs = std::filesystem;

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
const std::vector<std::string> verbs = {
    "patch", "impulse", "velocity", "color",     "tag",       "meta",       "remove",
    "spawn", "effect",  "clip",     "sound",     "set",       "log",        "if",
    "after", "restart", "goto",     "save_game", "load_game", "delete_save"};
// Saved-game slots: letters, digits, _ and - ($ allowed while checking, for $n and the like).
bool slotName(const std::string &slot, bool checking) {
  if (slot.empty() || slot.size() > 32)
    return false;
  return std::all_of(slot.begin(), slot.end(), [&](char c) {
    return std::isalnum((unsigned char)c) || c == '_' || c == '-' || (checking && c == '$');
  });
}
// A scene to go to: a .json file beside the current one (levels of a game share a folder).
bool sceneName(const std::string &name) {
  return name.size() > 5 && name.size() <= 128 && name.ends_with(".json") &&
         name.find_first_of("/\\:") == std::string::npos && name[0] != '.';
}
// The verb of an action: if and after are written with their companions (then/else, do).
std::string verbOf(const Json &a) {
  if (a.contains("if"))
    return "if";
  if (a.contains("after"))
    return "after";
  return a.begin().key();
}
// A set target: a declared variable, or id.meta.key (id may be $entity).
bool metaTarget(const std::string &target) {
  auto at = target.find(".meta.");
  return at != std::string::npos && at > 0 && at + 6 < target.size();
}
void checkActions(const Json &actions, const std::string &path, const World &w, int depth);
void checkAction(const Json &a, const std::string &path, const World &w, int depth) {
  if (!a.is_object() || a.empty())
    bad(path, "expected an object with one action: patch, impulse, velocity, color, tag, meta, "
              "remove, spawn, effect, sound, clip, set, log, if (with then/else) or after "
              "(with do)");
  const std::string verb = verbOf(a);
  auto at = path + "." + verb;
  if (std::find(verbs.begin(), verbs.end(), verb) == verbs.end())
    bad(at, "unknown action");
  if (verb == "if" || verb == "after") {
    if (depth >= 8)
      bad(at, "actions nest at most 8 deep");
    for (const auto &[key, value] : a.items())
      if (verb == "if" ? key != "if" && key != "then" && key != "else"
                       : key != "after" && key != "do")
        bad(path + "." + key, verb == "if" ? "unknown field; expected if, then and else"
                                           : "unknown field; expected after and do");
    if (verb == "if") {
      if (a["if"].is_string())
        checkExpr(a["if"].get<std::string>(), w, at);
      else if (!a["if"].is_boolean())
        bad(at, "expected a condition (an expression string)");
      if (!a.contains("then") && !a.contains("else"))
        bad(at, "give then, else or both");
      for (auto key : {"then", "else"})
        if (a.contains(key))
          checkActions(a[key], path + "." + key, w, depth + 1);
    } else {
      const auto &delay = a["after"];
      if (delay.is_string())
        checkExpr(delay.get<std::string>(), w, at);
      else if (!delay.is_number() || delay <= 0 || delay > 86400)
        bad(at, "expected seconds from 0 to 86400 (or an expression)");
      if (!a.contains("do"))
        bad(path + ".do", "required: the actions to run later");
      checkActions(a["do"], path + ".do", w, depth + 1);
    }
    return;
  }
  if (a.size() != 1)
    bad(path, "expected an object with one action");
  auto first = a.begin();
  const Json &v = first.value();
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
  } else if (verb == "set") {
    if (!v.is_object() || v.empty() || v.size() > 32)
      bad(at, "expected {target: value} with 1 to 32 targets (variables or id.meta.key)");
    for (const auto &[target, value] : v.items()) {
      auto where = at + "." + target;
      bool meta = metaTarget(target);
      if (!meta && !w.vars.contains(target))
        bad(where, "unknown variable; declare it in vars (or set id.meta.key)");
      if (value.is_string())
        checkExpr(value.get<std::string>(), w, where);
      else if (!value.is_number() && !value.is_boolean() && !(meta && value.is_null()))
        bad(where, "expected an expression string, a number or true/false" +
                       std::string(meta ? " (null removes the key)" : ""));
    }
  } else if (verb == "restart" || verb == "goto" || verb == "load_game") {
    if (verb == "restart" && v == true)
      return;
    if (verb == "load_game" && v.is_string()) {
      if (!slotName(v.get<std::string>(), true))
        bad(at, "expected a slot name: 1 to 32 letters, digits, _ or -");
      return;
    }
    if (!v.is_object())
      bad(at, verb == "restart" ? "expected true or {keep}"
              : verb == "goto"  ? "expected {scene, keep}"
                                : "expected a slot name or {slot, keep}");
    for (const auto &[key, value] : v.items())
      if (key != "keep" && !(verb == "goto" && key == "scene") &&
          !(verb == "load_game" && key == "slot"))
        bad(at + "." + key, "unknown field");
    if (verb == "goto" && (!v.contains("scene") || !v["scene"].is_string() ||
                           !sceneName(v["scene"].get<std::string>())))
      bad(at + ".scene", "expected a .json file name in the scene's folder (no folders)");
    if (verb == "load_game" && (!v.contains("slot") || !v["slot"].is_string() ||
                                !slotName(v["slot"].get<std::string>(), true)))
      bad(at + ".slot", "expected a slot name: 1 to 32 letters, digits, _ or -");
    if (v.contains("keep")) {
      const auto &keep = v["keep"];
      if (!keep.is_array() || keep.size() > 256)
        bad(at + ".keep", "expected a list of variable names carried over");
      for (const auto &name : keep)
        if (!name.is_string() || !w.vars.contains(name.get<std::string>()))
          bad(at + ".keep", "expected declared variables; " + name.dump() + " is not one");
    }
  } else if (verb == "save_game" || verb == "delete_save") {
    if (!v.is_string() || !slotName(v.get<std::string>(), true))
      bad(at, "expected a slot name: 1 to 32 letters, digits, _ or -");
  } else if (verb == "log") {
    if (!v.is_string() || v.get_ref<const std::string &>().empty() ||
        v.get<std::string>().size() > 1024)
      bad(at, "expected a message of 1 to 1024 bytes; {expression} parts are filled in");
  }
}
void checkActions(const Json &actions, const std::string &path, const World &w, int depth) {
  if (!actions.is_array() || actions.size() > 32)
    bad(path, "expected a list of up to 32 actions (it may be empty)");
  for (size_t i = 0; i < actions.size(); i++)
    checkAction(actions[i], path + "[" + std::to_string(i) + "]", w, depth);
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
  if (value.is_object()) { // Keys too: set targets such as $entity.meta.hp, spawned ids
    Json out = Json::object();
    for (const auto &[key, item] : value.items())
      out[substitute(Json(key), entity, trigger, n).get<std::string>()] =
          substitute(item, entity, trigger, n);
    return out;
  }
  if (value.is_array()) {
    Json out = value;
    for (auto &item : out)
      item = substitute(item, entity, trigger, n);
    return out;
  }
  return value;
}
// A set value: strings are expressions, numbers and true/false are themselves.
Json setValue(const Json &value, const World &w) {
  return value.is_string() ? evaluate(value.get<std::string>(), w) : value;
}
} // namespace

void eachAction(Json &actions, const std::function<void(Json &)> &fn) {
  if (!actions.is_array())
    return;
  for (auto &action : actions) {
    if (!action.is_object())
      continue;
    fn(action);
    for (auto key : {"then", "else", "do"})
      if (action.contains(key) && (action.contains("if") || action.contains("after")))
        eachAction(action[key], fn);
  }
}

void parseVars(const Json &j, World &w) {
  if (!j.is_object())
    bad("vars", "expected variables by name with their values");
  if (j.size() > 256)
    throw Error("limit", "vars: at most 256 variables");
  for (const auto &[name, value] : j.items()) {
    if (!varName(name))
      bad("vars." + name, "a variable name is a letter or _ then letters, digits and _ (at most " +
                              std::string("64), and not tick, time, true, false or null"));
    if (!value.is_number() && !value.is_string() && !value.is_boolean())
      bad("vars." + name, "expected a number, text or true/false");
    if (value.is_string() && value.get_ref<const std::string &>().size() > 4096)
      bad("vars." + name, "text is limited to 4096 bytes");
    if (value.is_number() && !std::isfinite(value.get<double>()))
      bad("vars." + name, "expected a finite number");
    w.vars[name] = value;
  }
}

void parseTimers(const Json &j, World &w) {
  if (!j.is_array() || j.size() > 256)
    bad("timers", "expected the list a snapshot wrote (at most 256 timers)");
  for (size_t i = 0; i < j.size(); i++) {
    auto path = "timers[" + std::to_string(i) + "]";
    const auto &item = j[i];
    if (!item.is_object())
      bad(path, "expected {tick, trigger, entity, n, do}");
    for (const auto &[key, value] : item.items())
      if (key != "tick" && key != "trigger" && key != "entity" && key != "n" && key != "do")
        bad(path + "." + key, "unknown field; expected tick, trigger, entity, n and do");
    Timer t;
    t.at = integer(item.value("tick", Json()), 0, 200000000, path + ".tick");
    t.trigger = item.value("trigger", std::string());
    t.entity = item.value("entity", std::string());
    t.n = item.contains("n") ? integer(item["n"], 0, 1 << 30, path + ".n") : 0;
    t.actions = item.value("do", Json());
    checkActions(t.actions, path + ".do", w, 1);
    w.timers.push_back(std::move(t));
  }
}

Json timerSnapshot(const World &w) {
  auto out = Json::array();
  for (const auto &t : w.timers)
    out.push_back({{"tick", t.at},
                   {"trigger", t.trigger},
                   {"entity", t.entity},
                   {"n", t.n},
                   {"do", t.actions}});
  return out;
}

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
          key != "actions" && key != "state" && key != "action" && key != "when" &&
          key != "every" && key != "if")
        bad(path + "." + key, "unknown field; expected zone, who, on, action, when, every, if, "
                              "once, cooldown, actions");
    Trigger t;
    if (auto when = spec.find("when"); when != spec.end()) {
      t.when = text(*when, path + ".when");
      checkExpr(t.when, w, path + ".when");
    }
    if (auto every = spec.find("every"); every != spec.end()) {
      if (!every->is_number() || *every <= 0 || *every > 86400)
        bad(path + ".every", "expected seconds from 0 to 86400 (rounded to ticks, at least one)");
      t.every = std::max(1, int(std::lround(every->get<double>() * 60)));
    }
    if (auto guard = spec.find("if"); guard != spec.end()) {
      t.guard = text(*guard, path + ".if");
      checkExpr(t.guard, w, path + ".if");
    }
    bool timed = !t.when.empty() || t.every;
    if (timed)
      for (auto key : {"zone", "who", "action", "every", "when"})
        if (spec.contains(key) && key != std::string(t.every ? "every" : "when"))
          bad(path + "." + key, std::string(t.every ? "every" : "when") + " triggers have no " +
                                    key + "; use if for an extra condition");
    if (t.every && spec.contains("on"))
      bad(path + ".on", "every triggers fire on their period; use when for edges");
    if (auto action = spec.find("action"); action != spec.end())
      t.action = text(*action, path + ".action");
    t.hasZone = spec.contains("zone");
    if (!timed) {
      const auto &zone = spec.contains("zone") ? spec["zone"]
                         : t.action.empty()    ? Json()
                                               : Json{{"center", {0, 0, 0}}, {"radius", 1}};
      if (!zone.is_object() || !zone.contains("center"))
        bad(path + ".zone", "expected {center, size} (a box) or {center, radius} (a sphere); or "
                            "use action, when or every instead");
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
    checkActions(actions, path + ".actions", w, 0);
    t.actions = actions;
    if (auto state = spec.find("state"); state != spec.end()) {
      if (!state->is_object())
        bad(path + ".state", "expected the state a snapshot wrote");
      for (const auto &id : state->value("inside", Json::array()))
        if (id.is_string())
          t.inside.insert(id.get<std::string>());
      t.fired = state->value("fired", 0);
      t.last = state->value("last", -1);
      t.was = state->value("was", false);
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
    if (!t.inside.empty() || t.fired || t.was) {
      out[name]["state"] = {{"inside", t.inside}, {"fired", t.fired}, {"last", t.last}};
      if (t.was)
        out[name]["state"]["was"] = true;
    }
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

void World::patchScene(const Json &patch) {
  auto next = snapshot();
  next.merge_patch(patch);
  auto parsed = World::parse(next, folder, this);
  parsed.tick = tick;
  parsed.draws = draws;
  parsed.change = change; // A restart or goto asked for earlier in the list still happens
  auto held = controls.held;
  auto down = controls.down, pressed = controls.pressed;
  auto move = controls.move;
  bool jumping = controls.jumping;
  std::map<std::string, std::string> failures;
  for (const auto &[name, t] : triggers)
    failures[name] = t.failure;
  *this = std::move(parsed);
  controls.held = held, controls.down = down, controls.pressed = pressed;
  controls.move = move, controls.jumping = jumping;
  for (auto &[name, t] : triggers)
    if (failures.contains(name))
      t.failure = failures[name];
}

// Actions are taken by value: a patch rebuilds the world, triggers and their lists included.
void World::runActions(Json actions, const std::string &entity, const std::string &trigger, int n,
                       Json &errors, Json &logs, int depth) {
  double now = tick / 60.0;
  for (const auto &action : actions) {
    const std::string verb = verbOf(action);
    const Json v = action.begin().value();
    try {
      auto target = [&]() -> Entity & {
        auto it = entities.find(v["id"].get<std::string>());
        if (it == entities.end())
          throw Error("not_found", "unknown entity " + v["id"].get<std::string>());
        return it->second;
      };
      if (verb == "if") {
        const auto &condition = action["if"];
        bool yes = condition.is_boolean()
                       ? condition.get<bool>()
                       : truthyValue(evaluate(condition.get<std::string>(), *this));
        const char *branch = yes ? "then" : "else";
        if (action.contains(branch))
          runActions(action[branch], entity, trigger, n, errors, logs, depth + 1);
      } else if (verb == "after") {
        const auto &delay = action["after"];
        double seconds = delay.is_number() ? delay.get<double>() : [&] {
          auto value = evaluate(delay.get<std::string>(), *this);
          if (!value.is_number())
            throw Error("invalid_field", "expected a number of seconds, got " + value.dump());
          return value.get<double>();
        }();
        if (!(seconds > 0 && seconds <= 86400))
          throw Error("invalid_field",
                      "expected seconds from 0 to 86400, got " + display(Json(seconds)));
        if (timers.size() >= 256)
          throw Error("limit", "at most 256 timers wait at once");
        timers.push_back(
            {tick + std::max(1, int(std::lround(seconds * 60))), trigger, entity, n, action["do"]});
      } else if (verb == "set") {
        // Every value is worked out and every target found first, then all are assigned:
        // targets do not see each other, and a failing one changes nothing.
        struct Assignment {
          std::string key;
          Json value;
          Entity *entity = nullptr;
          std::string rest; // Path in the entity's meta
        };
        std::vector<Assignment> plan;
        for (const auto &[key, value] : v.items()) {
          Assignment a{key, setValue(value, *this), nullptr, {}};
          if (vars.contains(key)) {
            if (!a.value.is_number() && !a.value.is_string() && !a.value.is_boolean())
              throw Error("invalid_field", key +
                                               ": variables hold numbers, text or true/false, "
                                               "not " +
                                               a.value.dump());
            if (a.value.is_string() && a.value.get_ref<const std::string &>().size() > 4096)
              throw Error("limit", key + ": text is limited to 4096 bytes");
          } else {
            // id.meta.a.b: the longest id that exists (ids may contain dots).
            for (auto at = key.find(".meta."); at != std::string::npos;
                 at = key.find(".meta.", at + 1))
              if (auto it = entities.find(key.substr(0, at)); it != entities.end())
                a.entity = &it->second, a.rest = key.substr(at + 6);
            if (!a.entity)
              throw Error("not_found", key + ": " +
                                           (metaTarget(key) ? "unknown entity " +
                                                                  key.substr(0, key.find(".meta."))
                                                            : "unknown variable"));
            if (a.rest.empty() || a.rest.front() == '.' || a.rest.back() == '.' ||
                a.rest.find("..") != std::string::npos)
              throw Error("invalid_field", key + ": empty key");
          }
          plan.push_back(std::move(a));
        }
        for (auto &a : plan) {
          if (!a.entity) {
            vars[a.key] = a.value;
            continue;
          }
          Json meta = a.entity->meta.is_object() ? a.entity->meta : Json::object();
          Json *node = &meta;
          for (size_t start = 0;;) {
            auto dot = a.rest.find('.', start);
            auto part =
                a.rest.substr(start, dot == std::string::npos ? std::string::npos : dot - start);
            if (dot == std::string::npos) {
              if (a.value.is_null())
                node->erase(part);
              else
                (*node)[part] = a.value;
              break;
            }
            if (!node->contains(part) || !(*node)[part].is_object())
              (*node)[part] = Json::object();
            node = &(*node)[part];
            start = dot + 1;
          }
          if (meta.dump().size() > 16384)
            throw Error("limit", a.key + ": meta is limited to 16 KiB");
          a.entity->meta = meta;
        }
      } else if (verb == "restart" || verb == "goto" || verb == "load_game") {
        if (!change.is_null())
          throw Error("conflict", "another scene change is already on its way this tick");
        Json c = {{"kind", verb}, {"trigger", trigger}, {"keep", Json::array()}};
        if (v.is_object() && v.contains("keep"))
          c["keep"] = v["keep"];
        if (verb == "restart") {
          if (origin.empty())
            throw Error("unavailable", "the scene was not loaded from a file");
          c["scene"] = origin;
        } else if (verb == "goto") {
          auto scene = v["scene"].get<std::string>();
          if (!fs::is_regular_file(confine(folder / scene)))
            throw Error("not_found", "no scene " + scene + " beside this one");
          c["scene"] = scene;
        } else {
          auto slot = v.is_string() ? v.get<std::string>() : v["slot"].get<std::string>();
          if (!slotName(slot, false))
            throw Error("invalid_field", "bad slot name " + slot);
          if (saves.empty())
            throw Error("unavailable", "saved games are not available here");
          if (!fs::is_regular_file(saves / (slot + ".json")))
            throw Error("not_found", "no saved game " + slot);
          c["slot"] = slot;
        }
        change = c;
      } else if (verb == "save_game" || verb == "delete_save") {
        auto slot = v.get<std::string>();
        if (!slotName(slot, false))
          throw Error("invalid_field", "bad slot name " + slot);
        if (saves.empty())
          throw Error("unavailable", "saved games are not available here");
        auto file = saves / (slot + ".json");
        if (verb == "delete_save") {
          fs::remove(file);
        } else {
          // Written beside and renamed over, so a crash never leaves half a save. The folder
          // is chosen by the runtime, not by the scene, so it may lie outside --root.
          fs::create_directories(saves);
          auto text = Json({{"format", "rylvo-save"},
                            {"version", 1},
                            {"scene", origin},
                            {"state", snapshot()}})
                          .dump();
          auto temporary = file;
          temporary += ".part";
          {
            std::ofstream out(temporary, std::ios::binary);
            out << text;
            if (!out.flush())
              throw Error("io_error", "cannot write " + file.string());
          }
          fs::rename(temporary, file);
        }
      } else if (verb == "log") {
        auto line = resolveText(*this, v.get<std::string>());
        if (line.size() > 1024)
          line = line.substr(0, 1024);
        if (logs.size() < 64)
          logs.push_back(line);
      } else if (verb == "impulse" || verb == "velocity") {
        auto &e = target();
        if (e.animated || !e.parent.empty())
          throw Error("conflict", "animated and parented entities follow their track or parent");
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
        if (v.contains("add") &&
            std::find(e.tags.begin(), e.tags.end(), v["add"].get<std::string>()) == e.tags.end()) {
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
        auto id = v.get<std::string>();
        if (!entities.contains(id))
          throw Error("not_found", "unknown entity " + id);
        // A JSON Merge Patch: null for the entity, or null in its owner's parts for a part.
        Json removal = {{"entities", Json::object()}};
        if (entities.at(id).owner.empty())
          removal["entities"][id] = nullptr;
        else
          removeFrom(removal, id);
        patchScene(removal);
      } else if (verb == "spawn") {
        auto newId = v["id"].get<std::string>();
        if (entities.contains(newId))
          throw Error("conflict", "entity " + newId + " already exists; use $n in the id");
        patchScene({{"entities", {{newId, v["entity"]}}}});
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
        patchScene({{"entities", {{v["id"].get<std::string>(), {{"effect", fx}}}}}});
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
        patchScene({{"entities", {{v["id"].get<std::string>(), {{"sound", sound}}}}}});
      } else if (verb == "clip") {
        target();
        Json clip = {{"name", v["name"]}, {"start", now}};
        for (auto key : {"speed", "loop"})
          if (v.contains(key))
            clip[key] = v[key];
        patchScene(
            {{"entities", {{v["id"].get<std::string>(), {{"clips", Json::array({clip})}}}}}});
      } else if (verb == "patch") {
        patchScene(v);
      }
    } catch (const std::exception &error) {
      errors.push_back(verb + ": " + error.what());
    }
  }
}

Json World::fire() {
  auto events = Json::array();
  draws = 0;
  if (triggers.empty() && timers.empty())
    return events;
  auto run = [&](Json record, const Json &actions, const std::string &entity,
                 const std::string &trigger, int n) {
    auto errors = Json::array(), logs = Json::array();
    runActions(actions, entity, trigger, n, errors, logs);
    touch(); // What the actions changed must be drawn again
    if (!errors.empty())
      record["errors"] = errors;
    if (!logs.empty())
      record["log"] = logs;
    events.push_back(record);
  };
  // Timers first, in the order they were started; they leave the list before running.
  std::vector<Timer> due;
  for (auto it = timers.begin(); it != timers.end();)
    if (it->at <= tick)
      due.push_back(std::move(*it)), it = timers.erase(it);
    else
      ++it;
  std::stable_sort(due.begin(), due.end(),
                   [](const Timer &a, const Timer &b) { return a.at < b.at; });
  for (const auto &t : due)
    if (change.is_null()) // A new scene drops what the old one still had planned
      run({{"trigger", t.trigger}, {"event", "timer"}, {"entity", t.entity}, {"tick", tick}},
          t.actions, t.entity, t.trigger, t.n);
  std::vector<std::string> names;
  for (const auto &[name, t] : triggers)
    names.push_back(name);
  for (const auto &name : names) {
    if (!change.is_null())
      break; // The scene is about to change: its other triggers do not fire this tick
    auto found = triggers.find(name);
    if (found == triggers.end())
      continue; // Removed by an earlier action's patch
    auto &t = found->second;
    std::vector<std::string> hits;
    const std::string subject = controls.player; // Who when/every triggers fire for
    if (t.every) {
      if (tick > 0 && tick % t.every == 0)
        hits.push_back(subject);
    } else if (!t.when.empty()) {
      bool now = false;
      try {
        now = truthyValue(evaluate(t.when, *this));
        t.failure.clear();
      } catch (const std::exception &error) {
        if (t.failure != error.what()) { // Reported once until it changes or recovers
          t.failure = error.what();
          events.push_back({{"trigger", name},
                            {"event", "error"},
                            {"entity", subject},
                            {"tick", tick},
                            {"errors", {std::string("when: ") + error.what()}}});
        }
      }
      if (t.on == 2 ? now : t.on == 1 ? (!now && t.was) : (now && !t.was))
        hits.push_back(subject);
      t.was = now;
    } else {
      std::set<std::string> inside;
      for (const auto &[id, e] : entities)
        if (t.accepts(id, e) && t.contains(e.position))
          inside.insert(id);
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
    }
    const char *event = t.every             ? "every"
                        : !t.when.empty()   ? "when"
                        : !t.action.empty() ? "press"
                        : t.on == 0         ? "enter"
                        : t.on == 1         ? "exit"
                                            : "inside";
    std::vector<std::pair<std::string, int>> runs;
    for (const auto &id : hits) {
      if (t.once && t.fired)
        break;
      if (t.cooldown > 0 && t.last >= 0 && tick - t.last < t.cooldown * 60 - 1e-9)
        continue;
      if (!t.guard.empty())
        try {
          if (!truthyValue(evaluate(
                  substitute(Json(t.guard), id, name, t.fired + 1).get<std::string>(), *this)))
            continue;
        } catch (const std::exception &error) {
          events.push_back({{"trigger", name},
                            {"event", event},
                            {"entity", id},
                            {"tick", tick},
                            {"errors", {std::string("if: ") + error.what()}}});
          continue;
        }
      t.fired++;
      t.last = tick;
      runs.emplace_back(id, t.fired);
    }
    auto actions = t.actions;
    for (const auto &[id, n] : runs)
      run({{"trigger", name}, {"event", event}, {"entity", id}, {"tick", tick}},
          substitute(actions, id, name, n), id, name, n);
  }
  applyChange(events);
  resolveParents();
  return events;
}

void World::applyChange(Json &events) {
  if (change.is_null())
    return;
  Json c = std::move(change);
  change = nullptr;
  auto kind = c["kind"].get<std::string>();
  Json record = {{"trigger", c["trigger"]},
                 {"event", "scene"},
                 {"entity", ""},
                 {"tick", tick},
                 {"kind", kind}};
  try {
    Json next;
    std::string scene;
    if (kind == "load_game") {
      auto file = saves / (c["slot"].get<std::string>() + ".json");
      std::ifstream in(file, std::ios::binary);
      Json doc = Json::parse(in, nullptr, false);
      if (!doc.is_object() || doc.value("format", std::string()) != "rylvo-save" ||
          !doc.contains("state"))
        throw Error("invalid_field",
                    "saved game " + c["slot"].get<std::string>() + " is not a Rylvo saved game");
      next = doc["state"];
      scene = doc.value("scene", origin);
      record["slot"] = c["slot"];
    } else {
      scene = c["scene"].get<std::string>();
      next = load(confine(folder / scene).string());
    }
    auto parsed = World::parse(next, folder, this);
    for (const auto &name : c["keep"]) { // Kept when both scenes declare the variable
      auto key = name.get<std::string>();
      if (vars.contains(key) && parsed.vars.contains(key))
        parsed.vars[key] = vars[key];
    }
    parsed.origin = scene;
    parsed.draws = draws;
    *this = std::move(parsed);
    record["scene"] = scene;
    record["tick"] = tick;
    touch();
  } catch (const std::exception &error) {
    record["errors"] = Json::array({kind + ": " + error.what()});
  }
  events.push_back(record);
}
} // namespace rylvo
