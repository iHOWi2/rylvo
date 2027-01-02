#include "physics.hpp"
#include "mesh.hpp"
#include "model.hpp"

#include <Jolt/Jolt.h>

#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Body/BodyFilter.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/CylinderShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/OffsetCenterOfMassShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <mutex>

namespace rylvo {
namespace {
using namespace JPH;
namespace Layers {
constexpr ObjectLayer still = 0, moving = 1;
}
class BroadPhaseLayers final : public BroadPhaseLayerInterface {
public:
  uint GetNumBroadPhaseLayers() const override { return 2; }
  BroadPhaseLayer GetBroadPhaseLayer(ObjectLayer layer) const override {
    return BroadPhaseLayer(BroadPhaseLayer::Type(layer));
  }
#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
  const char *GetBroadPhaseLayerName(BroadPhaseLayer layer) const override {
    return layer.GetValue() ? "moving" : "still";
  }
#endif
};
class LayerVsBroadPhase final : public ObjectVsBroadPhaseLayerFilter {
public:
  bool ShouldCollide(ObjectLayer layer, BroadPhaseLayer other) const override {
    return layer == Layers::moving || other.GetValue() == Layers::moving;
  }
};
class LayerPairs final : public ObjectLayerPairFilter {
public:
  bool ShouldCollide(ObjectLayer a, ObjectLayer b) const override {
    return a == Layers::moving || b == Layers::moving;
  }
};

// User data of bodies that are not entities.
constexpr uint64 seabedTag = ~uint64(0), terrainTag = ~uint64(0) - 1;

struct Contact {
  uint64 a, b;
  int tick;
  Vec point;
  float speed;
};
class Contacts final : public ContactListener {
public:
  std::vector<Contact> added;
  int tick = 0;
  size_t total = 0;
  void OnContactAdded(const JPH::Body &a, const JPH::Body &b, const ContactManifold &manifold,
                      ContactSettings &) override {
    total++;
    if (added.size() >= 256)
      return;
    auto point = manifold.GetWorldSpaceContactPointOn1(0);
    auto relative = b.GetPointVelocity(point) - a.GetPointVelocity(point);
    added.push_back({a.GetUserData(), b.GetUserData(), tick,
                     Vec{float(point.GetX()), float(point.GetY()), float(point.GetZ())},
                     std::abs(relative.Dot(manifold.mWorldSpaceNormal))});
  }
};

// Density of each kind's collision volume in kg/m3. Boat hulls enclose air.
float defaultDensity(const std::string &kind) {
  static const std::map<std::string, float> table = {
      {"box", 600},    {"boat", 300},    {"pine", 550},      {"rock", 2500},
      {"tower", 1800}, {"island", 2000}, {"woodland", 2000}, {"model", 700}};
  auto found = table.find(kind);
  return found == table.end() ? 1000 : found->second;
}

void quiet(const char *, ...) {}
void initialize() {
  static std::once_flag once;
  std::call_once(once, [] {
    RegisterDefaultAllocator();
    Trace = quiet;
    Factory::sInstance = new Factory();
    RegisterTypes();
  });
}
Vec3 toJolt(Vec v) { return {v.x, v.y, v.z}; }
Vec fromJolt(Vec3 v) { return {v.GetX(), v.GetY(), v.GetZ()}; }
} // namespace

struct Physics::Impl {
  TempAllocatorImpl temp{32 << 20};
  JobSystemSingleThreaded jobs{cMaxPhysicsJobs};
  BroadPhaseLayers broadPhase;
  LayerVsBroadPhase layerVsBroadPhase;
  LayerPairs layerPairs;
  Contacts contacts;
  std::unique_ptr<PhysicsSystem> system;
  std::vector<std::string> names; // Entity id by body user data
  std::map<std::string, BodyID> bodies;
  std::map<std::string, float> buoyancy; // Water density / body density
  std::map<std::string, float> areas;    // Cross-section of dynamic bodies for wind drag
  std::map<std::string, RefConst<Shape>> shapes;
  // Model objects behind cached model shapes, kept alive so their address (part of the
  // key) stays unique; a reload makes a new object and therefore a new shape.
  std::map<std::string, std::shared_ptr<const Model>> owners;
  bool dirty = true;

  // Collision shape in the entity's own frame: origin at its base point, unrotated.
  RefConst<Shape> shape(const World &world, const std::string &id, const Entity &e, bool dynamic) {
    if (e.character) { // An upright capsule standing on the entity position
      char key[64];
      std::snprintf(key, sizeof(key), "character|%a|%a", e.character->height, e.character->radius);
      if (auto found = shapes.find(key); found != shapes.end())
        return found->second;
      float r = e.character->radius, h = e.character->height;
      auto made = RotatedTranslatedShapeSettings(Vec3(0, h / 2, 0), JPH::Quat::sIdentity(),
                                                 new CapsuleShape(std::max(h / 2 - r, .01f), r))
                      .Create()
                      .Get();
      shapes[key] = made;
      return made;
    }
    char scale[32];
    std::snprintf(scale, sizeof(scale), "%a", e.scale);
    bool unique = e.kind != "box" && e.kind != "pine" && e.kind != "model";
    std::shared_ptr<const Model> owner;
    char identity[32] = "";
    if (e.kind == "model") {
      owner = world.models.at(e.key);
      std::snprintf(identity, sizeof(identity), "%p", static_cast<const void *>(owner.get()));
    }
    auto key = std::string(dynamic ? "d|" : "s|") + e.kind + "|" + scale + "|" + e.asset + "|" +
               identity + "|" + (unique ? std::to_string(proceduralSeed(world, id, e)) : "");
    if (auto found = shapes.find(key); found != shapes.end())
      return found->second;
    RefConst<Shape> made;
    float s = e.scale;
    auto lifted = [&](ShapeSettings *inner, float height) -> RefConst<Shape> {
      auto result =
          RotatedTranslatedShapeSettings(Vec3(0, height, 0), JPH::Quat::sIdentity(), inner)
              .Create();
      return result.IsValid() ? result.Get() : nullptr;
    };
    if (e.kind == "box")
      made = lifted(new BoxShapeSettings(Vec3::sReplicate(s / 2), std::min(.05f, s / 10)), s / 2);
    else if (e.kind == "pine") // Drawn as a camera-facing card; collide with a trunk volume.
      made = lifted(new CylinderShapeSettings(s / 2, .12f * s, std::min(.05f, s / 20)), s / 2);
    else {
      std::vector<Vec3> points;
      TriangleList triangles;
      if (e.kind == "model") {
        const auto &model = *world.models.at(e.key);
        for (const auto &v : model.vertices)
          points.push_back(toJolt(v.position * s));
        for (const auto &part : model.parts)
          for (int i = part.first; i + 2 < part.first + part.count; i += 3)
            triangles.push_back(Triangle(points[model.indices[i]], points[model.indices[i + 1]],
                                         points[model.indices[i + 2]]));
      } else {
        auto local = e;
        local.position = {};
        local.rotation = {};
        auto mesh = entityMesh(world, id, local);
        for (size_t i = 0; i + 2 < mesh.size(); i += 3) {
          if (mesh[i].u >= 0)
            continue; // Foliage cards are not solid.
          // A floating boat is its hull: mast, rigging and sails carry no volume.
          if (dynamic && e.kind == "boat" &&
              std::max({mesh[i].p.y, mesh[i + 1].p.y, mesh[i + 2].p.y}) > .45f * s)
            continue;
          Vec3 a = toJolt(mesh[i].p), b = toJolt(mesh[i + 1].p), c = toJolt(mesh[i + 2].p);
          points.insert(points.end(), {a, b, c});
          triangles.push_back(Triangle(a, b, c));
        }
      }
      if (dynamic) {
        // Thin the point cloud deterministically; hulls need only the outline.
        Array<Vec3> hull;
        size_t stride = std::max<size_t>(1, points.size() / 4096);
        for (size_t i = 0; i < points.size(); i += stride)
          hull.push_back(points[i]);
        auto settings = new ConvexHullShapeSettings(hull);
        auto result =
            e.kind == "boat"
                // Ballast in the keel keeps the centre of mass low, as on a real boat.
                ? OffsetCenterOfMassShapeSettings(Vec3(0, -.12f * s, 0), settings).Create()
                : settings->Create();
        if (e.kind != "boat")
          delete settings;
        if (result.IsValid())
          made = result.Get();
      } else if (!triangles.empty()) {
        MeshShapeSettings settings(triangles);
        settings.Sanitize();
        auto result = settings.Create();
        if (result.IsValid())
          made = result.Get();
      }
      if (!made) // Degenerate geometry: fall back to a small box.
        made = lifted(new BoxShapeSettings(Vec3::sReplicate(s / 4), 0), s / 4);
    }
    shapes[key] = made;
    if (owner)
      owners[key] = owner;
    return made;
  }

  void build(const World &world) {
    initialize();
    // Drop shapes of model objects the world no longer uses (reloaded or removed assets).
    for (auto it = owners.begin(); it != owners.end();) {
      bool used = false;
      for (const auto &[name, model] : world.models)
        used |= model == it->second;
      if (used)
        ++it;
      else {
        shapes.erase(it->first);
        it = owners.erase(it);
      }
    }
    system = std::make_unique<PhysicsSystem>();
    system->Init(1024, 0, 65536, 16384, broadPhase, layerVsBroadPhase, layerPairs);
    system->SetGravity(Vec3(0, -world.physics.gravity, 0));
    system->SetContactListener(&contacts);
    names.clear();
    bodies.clear();
    buoyancy.clear();
    areas.clear();
    auto &api = system->GetBodyInterface();
    // The seabed: a broad slab whose top is at physics.seabed.
    BodyCreationSettings floor(new BoxShape(Vec3(10000, 1, 10000)),
                               RVec3(0, world.physics.seabed - 1, 0), JPH::Quat::sIdentity(),
                               EMotionType::Static, Layers::still);
    floor.mUserData = seabedTag;
    floor.mFriction = .8f;
    api.CreateAndAddBody(floor, EActivation::DontActivate);
    if (world.landscape) {
      auto key = "terrain|" + std::to_string(world.seed);
      if (!shapes.contains(key)) {
        auto mesh = landscapeMesh(world);
        TriangleList triangles;
        for (size_t i = 0; i + 2 < mesh.size(); i += 3)
          if (mesh[i].u < 0)
            triangles.push_back(
                Triangle(toJolt(mesh[i].p), toJolt(mesh[i + 1].p), toJolt(mesh[i + 2].p)));
        MeshShapeSettings settings(triangles);
        settings.Sanitize();
        auto result = settings.Create();
        shapes[key] = result.IsValid() && !triangles.empty() ? result.Get() : nullptr;
      }
      if (auto terrain = shapes.at(key)) {
        BodyCreationSettings land(terrain, RVec3::sZero(), JPH::Quat::sIdentity(),
                                  EMotionType::Static, Layers::still);
        land.mUserData = terrainTag;
        api.CreateAndAddBody(land, EActivation::DontActivate);
      }
    }
    for (const auto &[id, e] : world.entities) {
      if (e.effect || e.sound)
        continue; // Particles and sounds are not solid.
      bool dynamic = bool(e.body), kinematic = !dynamic && e.moving();
      auto shape = this->shape(world, id, e, dynamic);
      auto q = e.orientation();
      BodyCreationSettings settings(shape, RVec3(e.position.x, e.position.y, e.position.z),
                                    JPH::Quat(q.x, q.y, q.z, q.w).Normalized(),
                                    dynamic     ? EMotionType::Dynamic
                                    : kinematic ? EMotionType::Kinematic
                                                : EMotionType::Static,
                                    dynamic || kinematic ? Layers::moving : Layers::still);
      settings.mUserData = names.size();
      names.push_back(id);
      if (kinematic) {
        // Kinematic bodies have infinite effective mass, but Jolt still needs valid mass
        // properties; triangle-mesh shapes (islands, boats, models) have none of their own.
        settings.mOverrideMassProperties = EOverrideMassProperties::MassAndInertiaProvided;
        settings.mMassPropertiesOverride.mMass = 1;
        settings.mMassPropertiesOverride.mInertia = Mat44::sIdentity();
      }
      if (dynamic) {
        const auto &b = *e.body;
        float volume = std::max(shape->GetVolume(), 1e-6f);
        float mass = b.mass ? b.mass : (b.density ? b.density : defaultDensity(e.kind)) * volume;
        settings.mOverrideMassProperties = EOverrideMassProperties::CalculateInertia;
        settings.mMassPropertiesOverride.mMass = mass;
        settings.mFriction = b.friction;
        settings.mRestitution = b.restitution;
        settings.mLinearVelocity = toJolt(e.velocity);
        settings.mAngularVelocity = toJolt(e.spin);
        settings.mMotionQuality = EMotionQuality::LinearCast;
        settings.mMaxLinearVelocity = 100;
        settings.mMaxAngularVelocity = 100;
        // No artificial air drag: free fall follows g t^2 / 2. Water drag comes from buoyancy.
        settings.mLinearDamping = 0;
        settings.mAngularDamping = .05f;
        buoyancy[id] = world.physics.waterDensity * volume / mass;
        areas[id] = std::pow(volume, 2.f / 3.f);
        if (e.character) { // Stays upright; floats about like a swimmer
          settings.mAllowedDOFs =
              EAllowedDOFs::TranslationX | EAllowedDOFs::TranslationY | EAllowedDOFs::TranslationZ;
          settings.mAngularDamping = 1;
          buoyancy[id] = .98f * world.physics.waterDensity / 1000;
        }
      }
      bodies[id] = api.CreateAndAddBody(settings, dynamic ? EActivation::Activate
                                                          : EActivation::DontActivate);
    }
    system->OptimizeBroadPhase();
    dirty = false;
  }
};

Physics::Physics() = default;
Physics::~Physics() = default;
void Physics::invalidate() {
  if (impl)
    impl->dirty = true;
}

Json Physics::step(World &world, int frames) {
  if (frames < 0 || frames > 36000 || world.tick > 100000000 - frames)
    throw Error("limit", "tick limit exceeded (at most 100000000)");
  if (!impl) { // Jolt is set up on first use; scenes without bodies never pay for it.
    initialize();
    impl = std::make_unique<Impl>();
  }
  auto &s = *impl;
  if (s.dirty || !s.system)
    s.build(world);
  auto &api = s.system->GetBodyInterface();
  s.contacts.added.clear();
  s.contacts.total = 0;
  constexpr float dt = 1.f / 60;
  // Kinematic entities follow exactly the same per-tick sums as World::step.
  std::map<std::string, Vec> paths;
  std::map<std::string, Quat> turns;
  std::vector<std::string> children; // Attached movers, parents first
  for (const auto &[id, e] : world.entities)
    if (!e.body && !e.effect && !e.sound && e.moving()) {
      paths[id] = e.position;
      turns[id] = e.orientation();
    }
  for (int depth = 0; depth < 17; depth++)
    for (const auto &[id, e] : world.entities) {
      int d = 0;
      for (auto at = e.parent; !at.empty(); at = world.entities.at(at).parent)
        d++;
      if (d == depth + 1 && paths.contains(id))
        children.push_back(id);
    }
  auto gravity = s.system->GetGravity();
  for (int n = 0; n < frames; n++) {
    for (auto &[id, p] : paths) {
      const auto &e = world.entities.at(id);
      if (!e.parent.empty())
        continue;
      auto q = e.orientation();
      if (e.animated) // Tracks drive animated entities; they push bodies like any mover.
        world.pose(id, (world.tick + n + 1) / 60.0, p, q);
      else
        p = p + e.velocity * (1.f / 60.f);
      turns[id] = q;
      api.MoveKinematic(s.bodies.at(id), RVec3(p.x, p.y, p.z),
                        JPH::Quat(q.x, q.y, q.z, q.w).Normalized(), dt);
    }
    for (const auto &id : children) { // Attached entities ride on their parent, body or not
      const auto &e = world.entities.at(id);
      const auto &parent = world.entities.at(e.parent);
      Vec pp = parent.position;
      Quat pq = parent.orientation();
      if (auto path = paths.find(e.parent); path != paths.end()) {
        pp = path->second;
        pq = turns.at(e.parent);
      } else if (parent.body) {
        auto body = s.bodies.at(e.parent);
        auto bp = api.GetPosition(body);
        auto bq = api.GetRotation(body);
        pp = {float(bp.GetX()), float(bp.GetY()), float(bp.GetZ())};
        pq = {bq.GetX(), bq.GetY(), bq.GetZ(), bq.GetW()};
      }
      Quat q = pq * e.localRotation;
      Vec p = inWorld(pp + pq.rotate(e.local)); // Clipped exactly as resolveParents does
      paths[id] = p;
      turns[id] = q;
      Quat shown = e.kind == "model" ? q * yawQuat(e.yaw) : q;
      api.MoveKinematic(s.bodies.at(id), RVec3(p.x, p.y, p.z),
                        JPH::Quat(shown.x, shown.y, shown.z, shown.w).Normalized(), dt);
    }
    if (const auto &c = world.controls; c.active() && !c.player.empty())
      if (auto found = s.bodies.find(c.player); found != s.bodies.end()) {
        // The player: horizontal velocity eases toward the intended one (less in the air), a
        // press of jump leaves the ground, and the capsule faces the controls' heading.
        auto body = found->second;
        const auto &e = world.entities.at(c.player);
        float r = e.character ? e.character->radius : .3f;
        auto position = api.GetPosition(body);
        RRayCast ray{position + Vec3(0, r, 0), Vec3(0, -(r + .12f), 0)};
        RayCastResult hit;
        IgnoreSingleBodyFilter self(body);
        bool grounded = s.system->GetNarrowPhaseQuery().CastRay(ray, hit, {}, {}, self);
        auto v = api.GetLinearVelocity(body);
        float k = 1 - std::pow(c.smoothing, dt * 10) * 1.f;
        if (!grounded)
          k *= .25f;
        float vx = v.GetX() + (c.move.x - v.GetX()) * k, vz = v.GetZ() + (c.move.z - v.GetZ()) * k;
        float vy = c.jumping && grounded && n == 0 ? c.jump : v.GetY();
        if (c.scheme == "vehicle" && grounded) // Cars do not slide sideways
          vx = c.move.x, vz = c.move.z;
        api.SetLinearVelocity(body, Vec3(vx, vy, vz));
        auto q = c.facing();
        api.SetRotation(body, JPH::Quat(q.x, q.y, q.z, q.w), EActivation::Activate);
      }
    if (world.physics.wind > 0 && (world.weather.wind.x || world.weather.wind.z))
      for (const auto &[id, area] : s.areas) { // Quadratic air drag toward the wind
        auto body = s.bodies.at(id);
        auto v = api.GetLinearVelocity(body);
        Vec3 relative(world.weather.wind.x - v.GetX(), -v.GetY(), world.weather.wind.z - v.GetZ());
        float speed = relative.Length();
        if (speed > 1e-4f)
          api.AddForce(body, relative * (.5f * 1.2f * world.physics.wind * area * speed));
      }
    if (world.physics.waterDensity > 0)
      for (const auto &[id, factor] : s.buoyancy) {
        auto body = s.bodies.at(id);
        auto bounds = api.GetTransformedShape(body).GetWorldSpaceBounds();
        if (bounds.mMin.GetY() >= 0)
          continue;
        api.ApplyBuoyancyImpulse(body, RVec3::sZero(), Vec3::sAxisY(), factor, .5f, .1f,
                                 Vec3::sZero(), gravity, dt);
        // Floating bodies lose energy by making waves: linear damping of heave, drift and
        // roll in proportion to how deep they sit (about 0.2 of critical for a crate).
        float depth =
            std::clamp(-bounds.mMin.GetY() / std::max(bounds.GetSize().GetY(), 1e-3f), 0.f, 1.f);
        auto v = api.GetLinearVelocity(body), w = api.GetAngularVelocity(body);
        api.SetLinearVelocity(body, v - Vec3(.8f * v.GetX(), 1.6f * v.GetY(), .8f * v.GetZ()) *
                                            (dt * depth));
        api.SetAngularVelocity(body, w * (1 - 1.2f * dt * depth));
      }
    s.contacts.tick = world.tick + n + 1;
    s.system->Update(dt, 1, &s.temp, &s.jobs);
  }
  auto next = world.entities;
  for (auto &[id, e] : next) {
    if (auto path = paths.find(id); path != paths.end())
      e.position = path->second;
    if (!e.body)
      continue;
    auto body = s.bodies.at(id);
    auto p = api.GetPosition(body);
    auto q = api.GetRotation(body);
    e.position = {float(p.GetX()), float(p.GetY()), float(p.GetZ())};
    e.rotation = {q.GetX(), q.GetY(), q.GetZ(), q.GetW()};
    e.yaw = 0; // A simulated model's heading is folded into its rotation.
    auto clamp = [](Vec v) {
      return Vec{std::clamp(v.x, -100.f, 100.f), std::clamp(v.y, -100.f, 100.f),
                 std::clamp(v.z, -100.f, 100.f)};
    };
    e.velocity = clamp(fromJolt(api.GetLinearVelocity(body)));
    e.spin = clamp(fromJolt(api.GetAngularVelocity(body)));
  }
  for (const auto &[id, e] : next)
    if (std::max({std::abs(e.position.x), std::abs(e.position.y), std::abs(e.position.z)}) >
        10000) {
      s.dirty = true;
      throw Error("out_of_bounds", "entity '" + id + "' would leave the world (|x|, |y|, |z| <= " +
                                       "10000); the step was not applied");
    }
  world.entities = std::move(next);
  world.tick += frames;
  world.animate(world.tick / 60.0);
  auto contacts = Json::array();
  auto name = [&](uint64 tag) -> Json {
    if (tag == seabedTag)
      return "seabed";
    if (tag == terrainTag)
      return "terrain";
    return s.names.at(size_t(tag));
  };
  for (const auto &c : s.contacts.added)
    contacts.push_back({{"a", name(c.a)},
                        {"b", name(c.b)},
                        {"tick", c.tick},
                        {"point", c.point},
                        {"speed", c.speed}});
  return {{"contacts", contacts}, {"contacts_total", s.contacts.total}};
}

// The one way time moves: tick by tick when triggers or controls need every tick (actions
// change the world between ticks and the physics engine is rebuilt after them), otherwise in one
// go; Jolt for scenes with bodies, kinematics and tracks otherwise.
Json advanceWorld(Physics &engine, World &w, int frames) {
  if (w.triggers.empty() && w.timers.empty() && !w.controls.active()) {
    if (w.dynamic())
      return engine.step(w, frames);
    w.step(frames);
    return Json::object();
  }
  if (frames < 0 || frames > 36000 || w.tick > 100000000 - frames)
    throw Error("limit", "tick limit exceeded (at most 100000000)");
  auto contacts = Json::array(), fired = Json::array();
  size_t contactsTotal = 0, firedTotal = 0;
  for (int n = 0; n < frames; n++) {
    w.controlTick(); // Held inputs drive this tick
    if (w.dynamic()) {
      auto events = engine.step(w, 1);
      contactsTotal += events["contacts_total"].get<size_t>();
      for (auto &c : events["contacts"])
        if (contacts.size() < 256)
          contacts.push_back(c);
    } else
      w.step(1);
    auto events = w.fire();
    if (!events.empty())
      engine.invalidate();
    firedTotal += events.size();
    for (auto &e : events)
      if (fired.size() < 256)
        fired.push_back(e);
  }
  Json out = {{"triggers", fired}, {"triggers_total", firedTotal}};
  if (w.dynamic() || contactsTotal)
    out.update({{"contacts", contacts}, {"contacts_total", contactsTotal}});
  return out;
}
} // namespace rylvo
