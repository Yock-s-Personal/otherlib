/**
 * \file physics/backends/jolt_api.cpp
 **/
#include "physics/backends/jolt_api.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <format>
#include <mutex>

#define GLM_ENABLE_EXPERIMENTAL
#include <glm/glm.hpp>
#include <glm/gtx/quaternion.hpp>

/// JPH_* ABI defines come from other-physics/CMakeLists.txt; must match the prebuilt extern/jolt binaries
// clang-format off
#include <Jolt/Jolt.h>
#include <Jolt/RegisterTypes.h>
#include <Jolt/Core/Memory.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Core/Profiler.h>
#include <Jolt/Core/TickCounter.h>
#include <Jolt/Physics/PhysicsSettings.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Collision/Shape/Shape.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/MutableCompoundShape.h>
#include <Jolt/Physics/Collision/Shape/EmptyShape.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Body/BodyLockMulti.h>
#include <Jolt/Physics/Body/BodyFilter.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/ShapeCast.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/CollidePointResult.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/NarrowPhaseQuery.h>
#include <Jolt/Physics/Constraints/ContactConstraintManager.h>
#include <Jolt/Physics/Constraints/FixedConstraint.h>
#include <Jolt/Physics/Character/CharacterVirtual.h>
#include <Jolt/Renderer/DebugRenderer.h>
#include <Jolt/Renderer/DebugRendererSimple.h>
// clang-format on

#include "core/engine_stats.hpp"
#include "core/job_system.hpp"
#include "core/profiler.hpp"
#include "data-structures/std_container.hpp"
#include "math/matrix.hpp"

#include "physics_world/physics_world.hpp"

namespace other {
  namespace BroadPhaseLayers {

    static constexpr JPH::BroadPhaseLayer NON_MOVING(0);
    static constexpr JPH::BroadPhaseLayer MOVING(1);
    static constexpr JPH::uint NUM_LAYERS(2);

  };  // namespace BroadPhaseLayers

  struct shape_container {
    bool default_empty = false;
    JPH::ShapeRefC jolt_shape = nullptr;
  };

  /// what jolt's layer numbers stand for. jolt gives a body one number of 16 bits, and a
  ///  body is in any of 32 layers and collides with any of 32: so the number is a place
  ///  here, where the two masks are, and whether what has it moves
  class jolt_layer_table {
   public:
    struct entry {
      uint32_t in = 0;
      uint32_t collides = 0;
      bool moving = false;

      bool operator==(const entry&) const = default;
    };

    /// the place of what a body is, added when no body was that before. on the main thread
    ///  between steps only: jolt's workers read the table during a step
    JPH::ObjectLayer place_of(const entry& wanted) {
      const auto found = std::ranges::find(entries, wanted);
      if (found != entries.end()) {
        return static_cast<JPH::ObjectLayer>(found - entries.begin());
      }
      OTHER_ASSERT(entries.size() < JPH::cObjectLayerInvalid, "More kinds of body by their layers than jolt has numbers for.");
      entries.push_back(wanted);
      return static_cast<JPH::ObjectLayer>(entries.size() - 1);
    }

    const entry& at(const JPH::ObjectLayer place) const {
      OTHER_ASSERT(place < entries.size(), "Jolt asked about layer {}, which no body was given.", place);
      return entries[place];
    }

   private:
    ostd::vector<entry> entries;
  };

  /// two bodies collide when one of them moves and each is in a layer the other collides with
  class ObjectLayerPairFilterImpl : public JPH::ObjectLayerPairFilter {
   public:
    explicit ObjectLayerPairFilterImpl(const jolt_layer_table& table)
        : table(table) {}
    virtual bool ShouldCollide(JPH::ObjectLayer inObject1, JPH::ObjectLayer inObject2) const override;

   private:
    const jolt_layer_table& table;
  };

  // BroadPhaseLayerInterface implementation
  // This defines a mapping between object and broadphase layers.
  class BPLayerInterfaceImpl final : public JPH::BroadPhaseLayerInterface {
   public:
    explicit BPLayerInterfaceImpl(const jolt_layer_table& table)
        : table(table) {}

    virtual JPH::uint GetNumBroadPhaseLayers() const override;

    virtual JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer inLayer) const override;

#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
    virtual const char* GetBroadPhaseLayerName(JPH::BroadPhaseLayer inLayer) const override;
#endif  // JPH_EXTERNAL_PROFILE || JPH_PROFILE_ENABLED

   private:
    const jolt_layer_table& table;
  };

  /// Class that determines if an object layer can collide with a broadphase layer
  class ObjectVsBroadPhaseLayerFilterImpl : public JPH::ObjectVsBroadPhaseLayerFilter {
   public:
    explicit ObjectVsBroadPhaseLayerFilterImpl(const jolt_layer_table& table)
        : table(table) {}
    virtual bool ShouldCollide(JPH::ObjectLayer inLayer1, JPH::BroadPhaseLayer inLayer2) const override;

   private:
    const jolt_layer_table& table;
  };

  /// what a jolt body is to the engine, at the index of its BodyID. jolt's workers read it
  ///  in a step (a contact that ends names its bodies by id alone), and it is written on
  ///  the main thread between steps only
  struct jolt_body_table {
    struct entry {
      integer_t engine_id = -1;
      uint32_t bits = JPH::BodyID::cInvalidBodyID;
      bool heard = false;
    };

    ostd::vector<entry> entries;
    /// every contact is gathered, whoever its bodies are: something listens to them all
    bool every = false;

    /// nothing for a body that is gone, or whose index another body has since
    entry* find(const JPH::BodyID id) {
      const uint32_t index = id.GetIndex();
      if (index >= entries.size() || entries[index].bits != id.GetIndexAndSequenceNumber()) {
        return nullptr;
      }
      return &entries[index];
    }

    const entry* find(const JPH::BodyID id) const {
      const uint32_t index = id.GetIndex();
      if (index >= entries.size() || entries[index].bits != id.GetIndexAndSequenceNumber()) {
        return nullptr;
      }
      return &entries[index];
    }
  };

  /// queues contact transitions from jolt's worker threads for the main-thread drain, with
  ///  the engine's body ids. a contact neither of whose bodies is heard is not queued, and
  ///  one with a body that is gone is dropped by contract
  class contact_listener final : public JPH::ContactListener {
   public:
    explicit contact_listener(const jolt_body_table& table)
        : table(table) {}

    void OnContactAdded(const JPH::Body& body_a, const JPH::Body& body_b, const JPH::ContactManifold& manifold, JPH::ContactSettings&) override {
      const jolt_body_table::entry* a = table.find(body_a.GetID());
      const jolt_body_table::entry* b = table.find(body_b.GetID());
      if (!gathered(a, b)) {
        return;
      }
      contact_event ev;
      ev.type = (body_a.IsSensor() || body_b.IsSensor()) ? contact_event::kTriggerBegin : contact_event::kBegin;
      ev.body_a = a->engine_id;
      ev.body_b = b->engine_id;
      JPH::RVec3 p = manifold.GetWorldSpaceContactPointOn1(0);
      ev.point = { static_cast<float>(p.GetX()), static_cast<float>(p.GetY()), static_cast<float>(p.GetZ()) };
      ev.normal = { manifold.mWorldSpaceNormal.GetX(), manifold.mWorldSpaceNormal.GetY(), manifold.mWorldSpaceNormal.GetZ() };
      queue& mine = queue_of_this_thread();
      std::lock_guard lock(mine.mutex);
      mine.added.push_back(ev);
    }

    void OnContactRemoved(const JPH::SubShapeIDPair& pair) override {
      const jolt_body_table::entry* a = table.find(pair.GetBody1ID());
      const jolt_body_table::entry* b = table.find(pair.GetBody2ID());
      if (!gathered(a, b)) {
        return;
      }
      contact_event ev;
      ev.type = contact_event::kEnd;
      ev.body_a = a->engine_id;
      ev.body_b = b->engine_id;
      queue& mine = queue_of_this_thread();
      std::lock_guard lock(mine.mutex);
      mine.removed.push_back(ev);
    }

    /// the meetings before the partings, as jolt tells them in a step
    void drain_into(ostd::vector<contact_event>& out) {
      for (queue& from : queues) {
        std::lock_guard lock(from.mutex);
        out.insert(out.end(), from.added.begin(), from.added.end());
        from.added.clear();
      }
      for (queue& from : queues) {
        std::lock_guard lock(from.mutex);
        out.insert(out.end(), from.removed.begin(), from.removed.end());
        from.removed.clear();
      }
    }

   private:
    /// more than jolt has workers: a thread has a queue to itself, and its lock is never waited on
    static constexpr size_t kQueues = 32;

    struct alignas(64) queue {
      std::mutex mutex;
      ostd::vector<contact_event> added;
      ostd::vector<contact_event> removed;
    };

    bool gathered(const jolt_body_table::entry* a, const jolt_body_table::entry* b) const {
      return a != nullptr && b != nullptr && (table.every || a->heard || b->heard);
    }

    queue& queue_of_this_thread() {
      static std::atomic<size_t> threads_seen = 0;
      thread_local const size_t mine = threads_seen.fetch_add(1, std::memory_order_relaxed) % kQueues;
      return queues[mine];
    }

    const jolt_body_table& table;
    std::array<queue, kQueues> queues;
  };

  /// what walks for a body: jolt's character that is no body, and what it was made as
  struct jolt_walker {
    JPH::Ref<JPH::CharacterVirtual> character = nullptr;
    character_shape made_as = {};
  };

  /// per-world backend state; owns the jolt system, its listener, and this world's body/shape/joint maps
  /// two bodies that fell asleep touching, and the jolt bodies they were then
  struct held_pair {
    integer_t a = -1;
    integer_t b = -1;
    uint32_t bits_a = 0;
    uint32_t bits_b = 0;
  };

  /// a meeting in a step's events, by its pair with the lower id first
  struct begun_contact {
    integer_t low = -1;
    integer_t high = -1;
    size_t at = 0;

    auto operator<=>(const begun_contact&) const = default;
  };

  namespace {

    std::atomic<uint64_t> profiles_made = 0;
    /// what a sample's place is named until a section ends in it
    constexpr const char* kNoSection = "(none yet)";
    /// the profile that keeps this thread's samples, by its number; 0 for none
    thread_local uint64_t stepping_under = 0;

  }  // namespace

  /// jolt's own profiler, read after each step. jolt keeps a thread's samples where they
  ///  can be read and hands them over no other way: each is a section that ended, by name
  struct jolt_profile {
    struct section {
      engine_stats::stat_id time = engine_stats::kNone;
      engine_stats::stat_id calls = engine_stats::kNone;
      uint64_t ticks = 0;
      uint64_t ended = 0;
    };

    uint64_t serial = 0;
    /// held while a thread is added or the samples are read: a worker adds itself
    std::mutex adding;
    ostd::vector<JPH::ProfileThread*> threads;
    /// the ones made here, for a thread that steps. jolt makes and ends its workers' own
    ostd::vector<JPH::ProfileThread*> made;
    /// a section's numbers by its name, which jolt keeps at one place
    ostd::unordered_map<const char*, section> sections;
    /// a sample is in the processor's ticks: these two say how long a tick is
    uint64_t first_tick = 0;
    std::chrono::steady_clock::time_point first_time;

    void add_thread(JPH::ProfileThread* thread) {
      if (thread == nullptr) {
        return;
      }
      /// a sample's place is taken when its section begins and written when it ends, so one
      ///  may be read between the two: it must then be a sample, and not what the memory
      ///  held. jolt's chart reads them too, so it is a whole one of no length
      const uint64_t tick = JPH::GetProcessorTickCount();
      for (JPH::uint i = 0; i < JPH::ProfileThread::cMaxSamples; ++i) {
        JPH::ProfileSample& sample = thread->mSamples[i];
        sample.mName = kNoSection;
        sample.mColor = 0;
        sample.mDepth = 0;
        sample.mStartCycle = tick;
        sample.mEndCycle = tick;
      }
      std::lock_guard lock(adding);
      threads.push_back(thread);
    }

    /// the thread that steps is not one of jolt's, and has no samples until it is given room
    void begin_step() {
      if (stepping_under == serial) {
        return;
      }
      JPH::ProfileThread* mine = new JPH::ProfileThread("Step");
      JPH::ProfileThread::sSetInstance(mine);
      stepping_under = serial;
      made.push_back(mine);
      add_thread(mine);
    }

    /// every thread's sections of the step are added up by name, in time and in how many.
    ///  a section's time has in it what it called, and is over all the threads. a worker
    ///  may still be leaving its last section: its place then has an earlier step's sample
    ///  of it, which is counted in its stead. the samples are left as they are for the chart
    void end_step() {
      const uint64_t tick = JPH::GetProcessorTickCount();
      const double passed = std::chrono::duration<double>(std::chrono::steady_clock::now() - first_time).count();
      const double tick_seconds = passed > 0.001 && tick > first_tick ? passed / static_cast<double>(tick - first_tick) : 0.0;

      std::lock_guard lock(adding);
      for (JPH::ProfileThread* thread : threads) {
        const JPH::uint most = JPH::ProfileThread::cMaxSamples;
        const JPH::uint count = thread->mCurrentSample < most ? thread->mCurrentSample : most;
        for (JPH::uint i = 0; i < count; ++i) {
          const JPH::ProfileSample& sample = thread->mSamples[i];
          if (sample.mName == kNoSection || sample.mEndCycle < sample.mStartCycle) {
            continue;
          }
          section& one = sections[sample.mName];
          one.ticks += sample.mEndCycle - sample.mStartCycle;
          ++one.ended;
        }
      }

      engine_stats& stats = engine_stats::get();
      for (auto& [name, one] : sections) {
        if (one.ended == 0) {
          continue;
        }
        if (one.time == engine_stats::kNone) {
          one.time = stats.find_or_add(std::format("jolt.{}", name), engine_stats::kind::TIME);
          one.calls = stats.find_or_add(std::format("jolt-calls.{}", name), engine_stats::kind::COUNT);
        }
        stats.add_seconds(one.time, static_cast<double>(one.ticks) * tick_seconds);
        stats.add_count(one.calls, one.ended);
        one.ticks = 0;
        one.ended = 0;
      }

      /// jolt's samples begin again, and its chart is written here when it was asked for
      JPH::Profiler::sInstance->NextFrame();
    }
  };

  struct jolt_world {
    JPH::PhysicsSystem* system = nullptr;
    contact_listener* listener = nullptr;
    ostd::map<integer_t, uint32_t> bodies;         ///< physics_body::id -> jolt BodyID bits
    ostd::map<integer_t, shape_container> shapes;  ///< physics_body::id -> that body's jolt shape
    ostd::map<integer_t, jolt_walker> walkers;     ///< physics_body::id -> what walks for it, made when it first walks
    ostd::map<integer_t, JPH::Ref<JPH::TwoBodyConstraint>> joints;
    integer_t next_joint_id = 0;
    jolt_body_table table;
    /// pairs whose contact jolt took away because they fell asleep touching (drain_contacts)
    ostd::vector<held_pair> asleep_touching;
    /// the bodies awake after a step, as jolt lists them (update_active_transforms)
    JPH::BodyIDVector awake;
    /// and the engine's body for each of them, in the same order
    ostd::vector<physics_body*> posed;
    /// the drain's own: a step's meetings by their pair, and which of them were dropped
    ostd::vector<begun_contact> begun;
    ostd::vector<uint8_t> dropped;
    /// the limits a step has said it ran out of, each said once (JPH::EPhysicsUpdateError bits)
    uint32_t limits_told = 0;
  };

  namespace {

    constexpr float kMinShapeExtent = 0.001f;

    float max_axis(const glm::vec3& v) {
      return std::max({ std::abs(v.x), std::abs(v.y), std::abs(v.z) });
    }

    /// what a body is to the layer table
    jolt_layer_table::entry layers_of(const physics_body& body) {
      return { .in = body.layers_in, .collides = body.layers_collide, .moving = body.body_type != physics_body::STATIC };
    }

  }  // namespace

  class MyDebugRenderer : public JPH::DebugRendererSimple {
   public:
    virtual void DrawLine(JPH::RVec3Arg inFrom, JPH::RVec3Arg inTo, JPH::ColorArg inColor) override {
      debug_lines.push_back(physics_api::line{
        .start = glm::vec3(inFrom.GetX(), inFrom.GetY(), inFrom.GetZ()),
        .end = glm::vec3(inTo.GetX(), inTo.GetY(), inTo.GetZ()),
      });
      // clang-format off
      debug_line_colors.push_back(glm::vec4(
        static_cast<float>(inColor.r) / 255.0f,
        static_cast<float>(inColor.g) / 255.0f,
        static_cast<float>(inColor.b) / 255.0f,
        static_cast<float>(inColor.a) / 255.0f
      ));
      // clang-format on
    }

    virtual void DrawTriangle(JPH::RVec3Arg inV1, JPH::RVec3Arg inV2, JPH::RVec3Arg inV3, JPH::ColorArg inColor, ECastShadow inCastShadow) override {
      debug_triangles.push_back(physics_api::triangle{
        .v0 = glm::vec3(inV1.GetX(), inV1.GetY(), inV1.GetZ()),
        .v1 = glm::vec3(inV2.GetX(), inV2.GetY(), inV2.GetZ()),
        .v2 = glm::vec3(inV3.GetX(), inV3.GetY(), inV3.GetZ()),
      });
      // clang-format off
      debug_triangle_colors.push_back(glm::vec4(
        static_cast<float>(inColor.r) / 255.0f,
        static_cast<float>(inColor.g) / 255.0f,
        static_cast<float>(inColor.b) / 255.0f,
        static_cast<float>(inColor.a) / 255.0f
      ));
      // clang-format on
    }

    virtual void DrawText3D(JPH::RVec3Arg inPosition, const std::string_view& inString, JPH::ColorArg inColor, float inHeight) override {
    }

    ostd::vector<physics_api::line> debug_lines;
    ostd::vector<glm::vec4> debug_line_colors;

    ostd::vector<physics_api::triangle> debug_triangles;
    ostd::vector<glm::vec4> debug_triangle_colors;
  };

  static void trace_impl(const char* inFMT, ...) {
    // Format the message
    va_list list;
    va_start(list, inFMT);
    char buffer[1024];
    std::ranges::fill(std::span(buffer), 0);
    vsnprintf(buffer, sizeof(buffer), inFMT, list);
    va_end(list);

    CORE_LOG_TRACE("[JOLT] {}", buffer);
  }

  jolt_world& jolt_api::world_state(natural_t world_id) {
    auto itr = jolt_worlds.find(world_id);
    OTHER_ASSERT(itr != jolt_worlds.end(), "Jolt physics world with id '{}' does not exist.", world_id);
    return *itr->second;
  }

  const jolt_world& jolt_api::world_state(natural_t world_id) const {
    auto itr = jolt_worlds.find(world_id);
    OTHER_ASSERT(itr != jolt_worlds.end(), "Jolt physics world with id '{}' does not exist.", world_id);
    return *itr->second;
  }

  physics_api::physics_render_debug_data jolt_api::get_debug_render_data(natural_t id, const physics_world* world) const {
    OTHER_ASSERT(world != nullptr, "Physics world is null during Jolt debug render data retrieval.");
    PROFILE_SECTION("jolt_api::get_debug_render_data");

    const jolt_world& jw = world_state(id);

    MyDebugRenderer debug_renderer;
    JPH::BodyManager::DrawSettings body_draw_settings;
    body_draw_settings.mDrawShape = true;
    body_draw_settings.mDrawShapeWireframe = true;  /// overlay stays readable over scene geometry
    jw.system->DrawBodies(body_draw_settings, &debug_renderer);
    jw.system->DrawConstraints(&debug_renderer);

    physics_api::physics_render_debug_data debug_data;
    debug_data.debug_lines = ostd::vector<line>(debug_renderer.debug_lines.begin(), debug_renderer.debug_lines.end());
    debug_data.debug_line_colors = ostd::vector<glm::vec4>(debug_renderer.debug_line_colors.begin(), debug_renderer.debug_line_colors.end());
    debug_data.debug_triangles = ostd::vector<triangle>(debug_renderer.debug_triangles.begin(), debug_renderer.debug_triangles.end());
    debug_data.debug_triangle_colors = ostd::vector<glm::vec4>(debug_renderer.debug_triangle_colors.begin(), debug_renderer.debug_triangle_colors.end());

    return debug_data;
  }

  void jolt_api::initialize_world(natural_t id, physics_world* world, const physics_world_config& config) {
    PROFILE_SECTION("jolt_api::initialize_world");
    if (jolt_worlds.find(id) != jolt_worlds.end()) {
      CORE_LOG_WARN("Jolt physics world with id '{}' already exists.", id);
      return;
    }

    JPH::PhysicsSystem* physics_system = new JPH::PhysicsSystem();
    physics_system->Init(config.max_bodies, /*num body mutexes (0 = default)*/ 0, config.max_body_pairs, config.max_contact_constraints,
                         *bp_layer_interface, *object_vs_broadphase_layer_filter, *object_layer_pair_filter);
    physics_system->SetGravity(JPH::Vec3(config.gravity.x, config.gravity.y, config.gravity.z));

    jolt_world* jw = new jolt_world();
    jw->system = physics_system;
    jw->table.entries.resize(config.max_bodies);
    jw->listener = new contact_listener(jw->table);
    physics_system->SetContactListener(jw->listener);

    jolt_worlds.emplace(id, jw);
  }

  void jolt_api::shutdown_world(physics_world* world) {
    OTHER_ASSERT(world != nullptr, "Physics world is null during Jolt shutdown.");
    PROFILE_SECTION("jolt_api::shutdown_world");

    auto itr = jolt_worlds.find(world->world_id);
    if (itr == jolt_worlds.end()) {
      CORE_LOG_ERROR("Jolt physics world with id '{}' does not exist during shutdown.", world->world_id);
      return;
    }

    jolt_world* jw = itr->second;
    for (auto& [joint_id, constraint] : jw->joints) {
      jw->system->RemoveConstraint(constraint);
    }
    jw->joints.clear();
    jw->walkers.clear();
    if (!jw->bodies.empty()) {
      /// scene teardown drains bodies through the entt destroy hooks; anything left here leaked
      CORE_LOG_WARN("Jolt world '{}' shutting down with {} live bodies, force-destroying them.", world->world_id, jw->bodies.size());
      JPH::BodyInterface& body_interface = jw->system->GetBodyInterface();
      for (auto& [body_id, jolt_id] : jw->bodies) {
        body_interface.RemoveBody(JPH::BodyID(jolt_id));
        body_interface.DestroyBody(JPH::BodyID(jolt_id));
      }
      jw->bodies.clear();
    }
    jw->table.entries.clear();

    delete jw->listener;
    delete jw->system;
    delete jw;
    jolt_worlds.erase(itr);
  }

  void jolt_api::on_scene_start(natural_t world_id, physics_world* world) {
    OTHER_ASSERT(world != nullptr, "Physics world is null during Jolt scene start.");
    PROFILE_SECTION("jolt_api::on_scene_start");
    world_state(world_id).system->OptimizeBroadPhase();
  }

  void jolt_api::register_physics_body(natural_t world_id, physics_world* world, physics_body* body) {
    OTHER_ASSERT(world != nullptr, "Physics world is null during Jolt physics body registration.");
    OTHER_ASSERT(body != nullptr, "Physics body is null during Jolt physics body registration.");
    PROFILE_SECTION("jolt_api::register_physics_body");

    jolt_world& jw = world_state(world_id);

    shape_container& container = jw.shapes[body->id];

    /// by default attach an empty shape, this will register as no shape in the UI
    JPH::EmptyShapeSettings shape_settings;
    shape_settings.SetEmbedded();

    JPH::ShapeSettings::ShapeResult shape_result = shape_settings.Create();
    container.jolt_shape = shape_result.Get();
    container.default_empty = true;

    JPH::BodyInterface& body_interface = jw.system->GetBodyInterface();

    glm::vec3 position = body->get_current_position();
    glm::quat rotation = body->get_current_rotation();

    JPH::EMotionType type;
    switch (body->body_type) {
      case physics_body::STATIC: type = JPH::EMotionType::Static; break;
      case physics_body::KINEMATIC: type = JPH::EMotionType::Kinematic; break;
      case physics_body::DYNAMIC: type = JPH::EMotionType::Dynamic; break;
      default: type = JPH::EMotionType::Static; break;
    }

    const physics_body::settings& authored = body->applied_settings;
    JPH::BodyCreationSettings body_settings(container.jolt_shape,
                                            JPH::RVec3(position.x, position.y, position.z),
                                            JPH::Quat(rotation.x, rotation.y, rotation.z, rotation.w),
                                            type,
                                            layer_table->place_of(layers_of(*body)));
    body_settings.mUserData = static_cast<JPH::uint64>(body->id);
    body_settings.mFriction = authored.friction;
    body_settings.mRestitution = authored.restitution;
    body_settings.mLinearDamping = authored.linear_damping;
    body_settings.mAngularDamping = authored.angular_damping;
    body_settings.mGravityFactor = authored.gravity_factor;
    body_settings.mIsSensor = authored.is_trigger;
    body_settings.mMotionQuality = authored.continuous_cd ? JPH::EMotionQuality::LinearCast : JPH::EMotionQuality::Discrete;
    if (body->body_type == physics_body::DYNAMIC) {
      body_settings.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
      body_settings.mMassPropertiesOverride.mMass = body->mass;
    }

    JPH::Body* jolt_body = body_interface.CreateBody(body_settings);
    OTHER_ASSERT(jolt_body != nullptr, "Failed to create Jolt body for physics body registration.");

    JPH::BodyID body_id = jolt_body->GetID();
    body_interface.AddBody(body_id, body->body_type == physics_body::STATIC ? JPH::EActivation::DontActivate : JPH::EActivation::Activate);

    body->backend_id = body_id.GetIndexAndSequenceNumber();
    auto [bitr, success2] = jw.bodies.emplace(body->id, body_id.GetIndexAndSequenceNumber());
    OTHER_ASSERT(success2 && bitr != jw.bodies.end(), "Failed to store Jolt body info during physics body registration.");
    OTHER_ASSERT(body_id.GetIndex() < jw.table.entries.size(), "Jolt made body {} past the {} it was asked to hold.", body_id.GetIndex(), jw.table.entries.size());
    jw.table.entries[body_id.GetIndex()] = { .engine_id = body->id, .bits = body_id.GetIndexAndSequenceNumber(), .heard = body->contacts_heard };
  }

  void jolt_api::unregister_physics_body(natural_t world_id, physics_world* world, physics_body* body) {
    OTHER_ASSERT(world != nullptr, "Physics world is null during Jolt physics body unregistration.");
    OTHER_ASSERT(body != nullptr, "Physics body is null during Jolt physics body unregistration.");
    PROFILE_SECTION("jolt_api::unregister_physics_body");

    jolt_world& jw = world_state(world_id);

    /// welds referencing a dying body must go first or jolt is left holding a dangling constraint
    for (auto itr = jw.joints.begin(); itr != jw.joints.end();) {
      JPH::TwoBodyConstraint* constraint = itr->second;
      const uint32_t bits = static_cast<uint32_t>(body->backend_id);
      if (constraint->GetBody1()->GetID().GetIndexAndSequenceNumber() == bits ||
          constraint->GetBody2()->GetID().GetIndexAndSequenceNumber() == bits) {
        jw.system->RemoveConstraint(constraint);
        itr = jw.joints.erase(itr);
      } else {
        ++itr;
      }
    }

    JPH::BodyInterface& body_interface = jw.system->GetBodyInterface();
    JPH::BodyID jolt_id(static_cast<uint32_t>(body->backend_id));
    /// one whose object is switched off is out of the world already
    if (body_interface.IsAdded(jolt_id)) {
      body_interface.RemoveBody(jolt_id);
    }
    body_interface.DestroyBody(jolt_id);
    if (jolt_body_table::entry* known = jw.table.find(jolt_id); known != nullptr) {
      *known = {};
    }

    auto bitr = jw.bodies.find(body->id);
    if (bitr != jw.bodies.end()) {
      jw.bodies.erase(bitr);
    } else {
      CORE_LOG_ERROR("Jolt body info for physics body id '{}' does not exist during physics body unregistration.", body->id);
    }

    jw.shapes.erase(body->id);
    jw.walkers.erase(body->id);
  }

  void jolt_api::set_body_in_world(natural_t world_id, physics_world* world, physics_body* body, const bool in_world) {
    OTHER_ASSERT(world != nullptr, "Physics world is null while a Jolt body is taken out of the world or put back.");
    OTHER_ASSERT(body != nullptr, "Physics body is null while a Jolt body is taken out of the world or put back.");
    PROFILE_SECTION("jolt_api::set_body_in_world");

    jolt_world& jw = world_state(world_id);
    JPH::BodyInterface& body_interface = jw.system->GetBodyInterface();
    const JPH::BodyID jolt_id(static_cast<uint32_t>(body->backend_id));
    if (body_interface.IsAdded(jolt_id) == in_world) {
      return;
    }

    if (in_world) {
      body_interface.AddBody(jolt_id, body->body_type == physics_body::STATIC ? JPH::EActivation::DontActivate : JPH::EActivation::Activate);
    } else {
      /// jolt leaves what rested on a body asleep in the air when the body goes: wake
      ///  what is about it
      JPH::AABox about = body_interface.GetTransformedShape(jolt_id).GetWorldSpaceBounds();
      about.ExpandBy(JPH::Vec3::sReplicate(0.1f));
      body_interface.RemoveBody(jolt_id);
      body_interface.ActivateBodiesInAABox(about, JPH::BroadPhaseLayerFilter{}, JPH::ObjectLayerFilter{});
    }

    /// a weld holds only while both its bodies are in the world
    const uint32_t bits = static_cast<uint32_t>(body->backend_id);
    for (auto& [joint_id, constraint] : jw.joints) {
      const JPH::BodyID one = constraint->GetBody1()->GetID();
      const JPH::BodyID two = constraint->GetBody2()->GetID();
      if (one.GetIndexAndSequenceNumber() == bits || two.GetIndexAndSequenceNumber() == bits) {
        constraint->SetEnabled(body_interface.IsAdded(one) && body_interface.IsAdded(two));
      }
    }
  }

  bool jolt_api::apply_body_settings(natural_t world_id, physics_world* world, physics_body* body) {
    OTHER_ASSERT(world != nullptr, "Physics world is null while a Jolt body is given its settings.");
    OTHER_ASSERT(body != nullptr, "Physics body is null while a Jolt body is given its settings.");
    PROFILE_SECTION("jolt_api::apply_body_settings");

    jolt_world& jw = world_state(world_id);
    JPH::BodyInterface& body_interface = jw.system->GetBodyInterface();
    const JPH::BodyID jolt_id(static_cast<uint32_t>(body->backend_id));
    const physics_body::settings& authored = body->applied_settings;

    body_interface.SetFriction(jolt_id, authored.friction);
    body_interface.SetRestitution(jolt_id, authored.restitution);
    body_interface.SetIsSensor(jolt_id, authored.is_trigger);
    body_interface.SetObjectLayer(jolt_id, layer_table->place_of(layers_of(*body)));
    if (body->body_type != physics_body::STATIC) {
      body_interface.SetGravityFactor(jolt_id, authored.gravity_factor);
      body_interface.SetMotionQuality(jolt_id, authored.continuous_cd ? JPH::EMotionQuality::LinearCast : JPH::EMotionQuality::Discrete);
      {
        JPH::BodyLockWrite lock(jw.system->GetBodyLockInterface(), jolt_id);
        if (lock.Succeeded()) {
          JPH::MotionProperties* motion = lock.GetBody().GetMotionProperties();
          motion->SetLinearDamping(std::max(authored.linear_damping, 0.f));
          motion->SetAngularDamping(std::max(authored.angular_damping, 0.f));
          if (body->body_type == physics_body::DYNAMIC && body->mass > 0.f) {
            motion->ScaleToMass(body->mass);
          }
        }
      }
      /// what was at rest may not be now: a floor it lay on may be one it falls through
      if (body->in_world) {
        body_interface.ActivateBody(jolt_id);
      }
    }
    return true;
  }

  void jolt_api::set_gravity(natural_t world_id, physics_world* world, const glm::vec3& gravity) {
    PROFILE_SECTION("jolt_api::set_gravity");
    jolt_world& jw = world_state(world_id);
    jw.system->SetGravity(JPH::Vec3(gravity.x, gravity.y, gravity.z));
    JPH::BodyInterface& body_interface = jw.system->GetBodyInterface();
    for (const auto& [id, bits] : jw.bodies) {
      const JPH::BodyID jolt_id(bits);
      if (body_interface.IsAdded(jolt_id) && body_interface.GetMotionType(jolt_id) == JPH::EMotionType::Dynamic) {
        body_interface.ActivateBody(jolt_id);
      }
    }
  }

  glm::vec3 jolt_api::get_gravity(natural_t world_id, const physics_world* world) const {
    const JPH::Vec3 gravity = world_state(world_id).system->GetGravity();
    return { gravity.GetX(), gravity.GetY(), gravity.GetZ() };
  }

  size_t jolt_api::awake_body_count(natural_t world_id, const physics_world* world) const {
    return world_state(world_id).system->GetNumActiveBodies(JPH::EBodyType::RigidBody);
  }

  void jolt_api::set_body_heard(natural_t world_id, physics_world* world, physics_body* body, const bool heard) {
    OTHER_ASSERT(body != nullptr, "Physics body is null when its contacts were asked for.");
    jolt_world& jw = world_state(world_id);
    /// one jolt has no body for yet is given what the body carries when it is made
    if (jolt_body_table::entry* known = jw.table.find(JPH::BodyID(static_cast<uint32_t>(body->backend_id))); known != nullptr && known->engine_id == body->id) {
      known->heard = heard;
    }
  }

  void jolt_api::hear_every_contact(natural_t world_id, physics_world* world, const bool every) {
    world_state(world_id).table.every = every;
  }

  void jolt_api::teleport_body(natural_t world_id, physics_world* world, physics_body* body, const glm::mat4& world_transform,
                               const teleport_options& how) {
    OTHER_ASSERT(world != nullptr, "Physics world is null during Jolt body teleport.");
    OTHER_ASSERT(body != nullptr, "Physics body is null during Jolt body teleport.");
    PROFILE_SECTION("jolt_api::teleport_body");

    jolt_world& jw = world_state(world_id);

    glm::vec3 position, scale;
    glm::quat rotation;
    decompose_mat4(world_transform, position, rotation, scale);

    JPH::BodyInterface& body_interface = jw.system->GetBodyInterface();
    JPH::BodyID jolt_id(static_cast<uint32_t>(body->backend_id));
    body_interface.SetPositionAndRotation(jolt_id,
                                          JPH::RVec3(position.x, position.y, position.z),
                                          JPH::Quat(rotation.x, rotation.y, rotation.z, rotation.w),
                                          how.wake && body->in_world && body->body_type != physics_body::STATIC ? JPH::EActivation::Activate : JPH::EActivation::DontActivate);
    if (body->body_type != physics_body::STATIC && !how.keep_velocity) {
      body_interface.SetLinearAndAngularVelocity(jolt_id, JPH::Vec3::sZero(), JPH::Vec3::sZero());
    }

    /// keep the presentation buffer coherent so nothing blends from the stale pose
    body->older_transform = world_transform;
    body->previous_transform = world_transform;
    body->current_transform = world_transform;
    body->interpolated_transform = world_transform;
  }

  void jolt_api::move_kinematic(natural_t world_id, physics_world* world, physics_body* body, const glm::mat4& world_transform, double step) {
    OTHER_ASSERT(world != nullptr, "Physics world is null during Jolt kinematic move.");
    OTHER_ASSERT(body != nullptr, "Physics body is null during Jolt kinematic move.");

    jolt_world& jw = world_state(world_id);

    glm::vec3 position, scale;
    glm::quat rotation;
    decompose_mat4(world_transform, position, rotation, scale);

    jw.system->GetBodyInterface().MoveKinematic(JPH::BodyID(static_cast<uint32_t>(body->backend_id)),
                                                JPH::RVec3(position.x, position.y, position.z),
                                                JPH::Quat(rotation.x, rotation.y, rotation.z, rotation.w),
                                                static_cast<float>(step));
  }

  bool jolt_api::set_body_shape(natural_t world_id, physics_world* world, physics_body* body,
                                const physics_shape_desc& desc, const glm::vec3& world_scale,
                                const shape_geometry* geometry) {
    OTHER_ASSERT(world != nullptr, "Physics world is null during Jolt shape build.");
    OTHER_ASSERT(body != nullptr, "Physics body is null during Jolt shape build.");
    PROFILE_SECTION("jolt_api::set_body_shape");

    jolt_world& jw = world_state(world_id);

    JPH::ShapeSettings::ShapeResult result;
    switch (desc.shape_kind) {
      case PHYSICS_SHAPE_NONE: {
        JPH::EmptyShapeSettings s;
        s.SetEmbedded();
        result = s.Create();
      } break;
      case PHYSICS_SHAPE_BOX: {
        glm::vec3 he = glm::max(desc.half_extents * glm::abs(world_scale), glm::vec3(kMinShapeExtent));
        JPH::BoxShapeSettings s(JPH::Vec3(he.x, he.y, he.z));
        s.SetEmbedded();
        result = s.Create();
      } break;
      case PHYSICS_SHAPE_SPHERE: {
        /// non-uniform scale cannot apply to a sphere; the largest axis wins
        JPH::SphereShapeSettings s(std::max(desc.radius * max_axis(world_scale), kMinShapeExtent));
        s.SetEmbedded();
        result = s.Create();
      } break;
      case PHYSICS_SHAPE_CAPSULE: {
        float r = std::max(desc.radius * std::max(std::abs(world_scale.x), std::abs(world_scale.z)), kMinShapeExtent);
        float hh = std::max(desc.half_height * std::abs(world_scale.y), kMinShapeExtent);
        JPH::CapsuleShapeSettings s(hh, r);
        s.SetEmbedded();
        result = s.Create();
      } break;
      case PHYSICS_SHAPE_CONVEX_HULL: {
        PROFILE_SECTION("jolt_api::set_body_shape--convex_hull");
        if (geometry == nullptr || geometry->positions.empty()) {
          CORE_LOG_ERROR("Convex hull for body {} requires geometry.", body->id);
          return false;
        }
        JPH::Array<JPH::Vec3> points;
        points.reserve(geometry->positions.size());
        for (const glm::vec3& p : geometry->positions) {
          glm::vec3 sp = p * world_scale;
          points.push_back(JPH::Vec3(sp.x, sp.y, sp.z));
        }
        JPH::ConvexHullShapeSettings s(points);
        s.SetEmbedded();
        result = s.Create();
      } break;
      case PHYSICS_SHAPE_TRIANGLE_MESH: {
        PROFILE_SECTION("jolt_api::set_body_shape--triangle_mesh");
        if (geometry == nullptr || geometry->positions.empty() || geometry->indices.size() < 3) {
          CORE_LOG_ERROR("Triangle mesh for body {} requires indexed geometry.", body->id);
          return false;
        }
        JPH::VertexList vertices;
        vertices.reserve(geometry->positions.size());
        for (const glm::vec3& p : geometry->positions) {
          glm::vec3 sp = p * world_scale;
          vertices.push_back(JPH::Float3(sp.x, sp.y, sp.z));
        }
        JPH::IndexedTriangleList triangles;
        triangles.reserve(geometry->indices.size() / 3);
        for (size_t i = 0; i + 2 < geometry->indices.size(); i += 3) {
          triangles.push_back(JPH::IndexedTriangle(geometry->indices[i], geometry->indices[i + 1], geometry->indices[i + 2], 0));
        }
        JPH::MeshShapeSettings s(vertices, triangles);
        s.SetEmbedded();
        result = s.Create();
      } break;
      default:
        CORE_LOG_ERROR("Unknown physics shape kind {} for body {}.", desc.shape_kind, body->id);
        return false;
    }

    if (!result.IsValid()) {
      /// authored data failed to build (degenerate hull, ...) - data error, never an assert
      CORE_LOG_ERROR("Shape build failed for body {}: {}", body->id, result.GetError().c_str());
      return false;
    }

    shape_container& container = jw.shapes[body->id];
    container.jolt_shape = result.Get();
    container.default_empty = (desc.shape_kind == PHYSICS_SHAPE_NONE);

    JPH::BodyID jolt_id(static_cast<uint32_t>(body->backend_id));
    /// a body that is out of the world is not woken: it is not there to be
    jw.system->GetBodyInterface().SetShape(jolt_id, container.jolt_shape,
                                           /*inUpdateMassProperties=*/body->body_type == physics_body::DYNAMIC,
                                           body->body_type == physics_body::STATIC || !body->in_world ? JPH::EActivation::DontActivate : JPH::EActivation::Activate);

    if (body->body_type == physics_body::DYNAMIC && body->mass > 0.f) {
      /// SetShape recomputed mass from the shape's density; rescale to the AUTHORED mass
      ///  (keeps the shape-derived inertia tensor's proportions)
      JPH::BodyLockWrite lock(jw.system->GetBodyLockInterface(), jolt_id);
      if (lock.Succeeded()) {
        lock.GetBody().GetMotionProperties()->ScaleToMass(body->mass);
      }
    }
    return true;
  }

  bool jolt_api::write_profile_chart() {
    if (profile == nullptr) {
      return false;
    }
    /// jolt writes it when its samples next begin again: after the next step
    JPH::Profiler::sInstance->Dump("jolt");
    return true;
  }

  void jolt_api::step_simulation(natural_t world_id, physics_world* world, double delta_time) {
    OTHER_ASSERT(world != nullptr, "Physics world is null during Jolt step simulation.");
    PROFILE_SECTION("jolt_api::step_simulation");

    const JPH::uint cCollisionSteps = 1;
    jolt_world& jw = world_state(world_id);
    if (profile != nullptr) {
      profile->begin_step();
    }
    const JPH::EPhysicsUpdateError ran_out = jw.system->Update(delta_time, cCollisionSteps, temp_allocator, job_system);
    if (profile != nullptr) {
      profile->end_step();
    }

    /// a step that runs out of room leaves contacts unsolved, and what they held apart
    ///  goes through each other: said once a limit, since it is every step from then on
    const uint32_t fresh = static_cast<uint32_t>(ran_out) & ~jw.limits_told;
    jw.limits_told |= static_cast<uint32_t>(ran_out);
    if ((fresh & static_cast<uint32_t>(JPH::EPhysicsUpdateError::ContactConstraintsFull)) != 0) {
      CORE_LOG_ERROR("Physics world {} has more contacts than it can solve: bodies will pass through each other. Raise physics.max-contact-constraints.", world_id);
    }
    if ((fresh & static_cast<uint32_t>(JPH::EPhysicsUpdateError::BodyPairCacheFull)) != 0) {
      CORE_LOG_ERROR("Physics world {} has more pairs of bodies near each other than it can hold: bodies will pass through each other. Raise physics.max-body-pairs.", world_id);
    }
    if ((fresh & static_cast<uint32_t>(JPH::EPhysicsUpdateError::ManifoldCacheFull)) != 0) {
      CORE_LOG_ERROR("Physics world {} has more contact points than it can hold: bodies will pass through each other. Raise physics.max-contact-constraints.", world_id);
    }
  }

  namespace {

    /// where jolt has a body, as the engine keeps a pose
    glm::mat4 pose_of(const JPH::BodyInterface& bodies, const JPH::BodyID id) {
      const JPH::RMat44 t = bodies.GetWorldTransform(id);
      const JPH::RVec3 position = t.GetTranslation();
      const JPH::Quat rotation = t.GetQuaternion();

      const glm::vec3 jolt_position(static_cast<float>(position.GetX()), static_cast<float>(position.GetY()), static_cast<float>(position.GetZ()));
      /// glm takes w first. given x first, every number of the rotation went one place
      ///  round, which is still a rotation, and not the body's
      const glm::quat jolt_rotation(static_cast<float>(rotation.GetW()), static_cast<float>(rotation.GetX()), static_cast<float>(rotation.GetY()), static_cast<float>(rotation.GetZ()));
      return compose_mat4(jolt_position, jolt_rotation, glm::vec3(1.f));
    }

  }  // namespace

  void jolt_api::update_active_transforms(natural_t world_id, physics_world* world, double delta_time) {
    OTHER_ASSERT(world != nullptr, "Physics world is null during Jolt update active transforms.");
    PROFILE_SECTION("jolt_api::update_active_transforms");

    jolt_world& jw = world_state(world_id);

    /// jolt knows which are awake: a pile at rest is not gone through. nothing else has
    ///  the bodies between steps, so none of them is locked to be asked
    jw.awake.clear();
    jw.system->GetActiveBodies(JPH::EBodyType::RigidBody, jw.awake);
    const JPH::BodyInterface& bodies = jw.system->GetBodyInterfaceNoLock();
    /// each body's pose is asked and written over the workers: it is the body's own. the
    ///  world's list of what moves is one thread's, after
    jw.posed.assign(jw.awake.size(), nullptr);
    const jolt_body_table& table = jw.table;
    constexpr static size_t kBodiesAPiece = 256;
    parallel_for(jw.awake.size(), kBodiesAPiece, [&](const size_t first, const size_t last, uint32_t) {
      for (size_t i = first; i < last; ++i) {
        const JPH::BodyID id = jw.awake[i];
        const jolt_body_table::entry* known = table.find(id);
        if (known == nullptr) {
          continue;  /// one of jolt's own, that the engine has no body for
        }
        physics_body* b = world->body_by_id(known->engine_id);
        OTHER_ASSERT(b != nullptr, "Physics body {} in jolt world {} has no engine-side body.", known->engine_id, world_id);
        world->pose_body(b, pose_of(bodies, id));
        jw.posed[i] = b;
      }
    });
    for (physics_body* b : jw.posed) {
      if (b != nullptr) {
        world->keep_moving(b);
      }
    }
  }

  glm::mat4 jolt_api::body_pose(natural_t world_id, const physics_world* world, const physics_body* body) const {
    OTHER_ASSERT(body != nullptr, "Physics body is null when its pose was asked for.");
    return pose_of(world_state(world_id).system->GetBodyInterfaceNoLock(), JPH::BodyID(static_cast<uint32_t>(body->backend_id)));
  }

  void jolt_api::drain_contacts(natural_t world_id, physics_world* world, ostd::vector<contact_event>& out) {
    OTHER_ASSERT(world != nullptr, "Physics world is null during contact drain.");
    PROFILE_SECTION("jolt_api::drain_contacts");
    jolt_world& jw = world_state(world_id);

    scratch_events.clear();
    jw.listener->drain_into(scratch_events);
    if (scratch_events.empty() && jw.asleep_touching.empty()) {
      return;
    }

    /// nothing else has the bodies between steps, so none of them is locked to be asked
    const JPH::BodyInterface& bodies = jw.system->GetBodyInterfaceNoLock();
    const auto resting = [&bodies](const uint32_t bits) -> bool {
      const JPH::BodyID id{ bits };
      return bodies.IsAdded(id) && !bodies.IsActive(id);
    };

    /// the step's meetings sorted by their pair, made when the first held pair wakes: a
    ///  pile that wakes at once looks each of its pairs up, and does not go through them all
    bool sorted = false;
    const auto given_back = [&](const integer_t a, const integer_t b) -> bool {
      if (!sorted) {
        sorted = true;
        jw.begun.clear();
        jw.dropped.assign(scratch_events.size(), 0);
        for (size_t i = 0; i < scratch_events.size(); ++i) {
          const contact_event& ev = scratch_events[i];
          if (ev.type != contact_event::kEnd) {
            jw.begun.push_back({ .low = std::min(ev.body_a, ev.body_b), .high = std::max(ev.body_a, ev.body_b), .at = i });
          }
        }
        std::ranges::sort(jw.begun);
      }
      const begun_contact first = { .low = std::min(a, b), .high = std::max(a, b), .at = 0 };
      for (auto found = std::ranges::lower_bound(jw.begun, first); found != jw.begun.end() && found->low == first.low && found->high == first.high; ++found) {
        if (jw.dropped[found->at] == 0) {
          jw.dropped[found->at] = 1;
          return true;
        }
      }
      return false;
    };

    /// jolt takes a contact away when its bodies fall asleep and gives it back when they
    ///  wake, and neither is a parting or a meeting. a pair that slept touching is held:
    ///  when one of them wakes, the contact given back is dropped, and if none is given
    ///  back they have parted and that is told now
    std::erase_if(jw.asleep_touching, [&](const held_pair& held) -> bool {
      if (resting(held.bits_a) && resting(held.bits_b)) {
        return false;
      }
      if (!given_back(held.a, held.b) && jw.bodies.contains(held.a) && jw.bodies.contains(held.b)) {
        out.push_back({ .type = contact_event::kEnd, .body_a = held.a, .body_b = held.b });
      }
      return true;
    });

    for (size_t i = 0; i < scratch_events.size(); ++i) {
      if (sorted && jw.dropped[i] != 0) {
        continue;
      }
      const contact_event& ev = scratch_events[i];
      if (ev.type == contact_event::kEnd) {
        const auto a = jw.bodies.find(ev.body_a);
        const auto b = jw.bodies.find(ev.body_b);
        if (a == jw.bodies.end() || b == jw.bodies.end()) {
          continue;  /// a side died the same step - dropped by contract
        }
        if (resting(a->second) && resting(b->second)) {
          jw.asleep_touching.push_back({ .a = ev.body_a, .b = ev.body_b, .bits_a = a->second, .bits_b = b->second });
          continue;
        }
      }
      out.push_back(ev);
    }
  }

  namespace {

    /// a sensor is a trigger, not a surface: a query goes through it unless it asks for them
    class sensors_filter final : public JPH::BodyFilter {
     public:
      explicit sensors_filter(const bool triggers)
          : triggers(triggers) {}
      bool ShouldCollideLocked(const JPH::Body& body) const override {
        return triggers || !body.IsSensor();
      }

     private:
      bool triggers = false;
    };

    /// a query looks at the bodies that are in a layer it asks for
    class asked_layers_filter final : public JPH::ObjectLayerFilter {
     public:
      asked_layers_filter(const jolt_layer_table& table, const uint32_t layers)
          : table(table), layers(layers) {}
      bool ShouldCollide(JPH::ObjectLayer layer) const override {
        return (table.at(layer).in & layers) != 0;
      }

     private:
      const jolt_layer_table& table;
      uint32_t layers = 0;
    };

    glm::vec3 to_glm(const JPH::Vec3 v) {
      return { v.GetX(), v.GetY(), v.GetZ() };
    }

    /// the shape a query asks with; nothing for a point, which is no shape
    JPH::ShapeRefC shape_of_query(const query_shape& shape) {
      JPH::ShapeSettings::ShapeResult made;
      switch (shape.shape_kind) {
        case query_shape::SPHERE: {
          JPH::SphereShapeSettings s(std::max(shape.radius, kMinShapeExtent));
          s.SetEmbedded();
          made = s.Create();
        } break;

        case query_shape::BOX: {
          const glm::vec3 he = glm::max(glm::abs(shape.half_extents), glm::vec3(kMinShapeExtent));
          /// jolt rounds a box's edges by a radius, which a small box has no room for
          JPH::BoxShapeSettings s(JPH::Vec3(he.x, he.y, he.z), std::min(JPH::cDefaultConvexRadius, std::min({ he.x, he.y, he.z }) * 0.5f));
          s.SetEmbedded();
          made = s.Create();
        } break;

        case query_shape::CAPSULE: {
          JPH::CapsuleShapeSettings s(std::max(shape.half_height, kMinShapeExtent), std::max(shape.radius, kMinShapeExtent));
          s.SetEmbedded();
          made = s.Create();
        } break;

        default:
          return nullptr;
      }
      if (!made.IsValid()) {
        CORE_LOG_ERROR("The shape of a physics query could not be made: {}", made.GetError().c_str());
        return nullptr;
      }
      return made.Get();
    }

    JPH::RMat44 placed(const query_shape& shape, const glm::vec3& at) {
      const glm::quat turned = glm::normalize(shape.rotation);
      return JPH::RMat44::sRotationTranslation(JPH::Quat(turned.x, turned.y, turned.z, turned.w), JPH::RVec3(at.x, at.y, at.z));
    }

    /// nearest first, and a body once: a body of many parts is met at each of them
    void once_a_body(ostd::vector<raycast_hit>& hits) {
      std::ranges::stable_sort(hits, {}, &raycast_hit::distance);
      ostd::vector<raycast_hit> kept;
      kept.reserve(hits.size());
      for (const raycast_hit& hit : hits) {
        if (!std::ranges::contains(kept, hit.body_id, &raycast_hit::body_id)) {
          kept.push_back(hit);
        }
      }
      hits = std::move(kept);
    }

    opt<raycast_hit> ray_hit(const JPH::PhysicsSystem& system, const JPH::RRayCast& ray, const JPH::RayCastResult& result, const float max_distance) {
      JPH::BodyLockRead lock(system.GetBodyLockInterface(), result.mBodyID);
      if (!lock.Succeeded()) {
        return std::nullopt;
      }
      raycast_hit hit;
      hit.hit = true;
      hit.body_id = static_cast<integer_t>(lock.GetBody().GetUserData());
      hit.distance = result.mFraction * max_distance;
      const JPH::RVec3 p = ray.GetPointOnRay(result.mFraction);
      hit.point = { static_cast<float>(p.GetX()), static_cast<float>(p.GetY()), static_cast<float>(p.GetZ()) };
      hit.normal = to_glm(lock.GetBody().GetWorldSpaceSurfaceNormal(result.mSubShapeID2, p));
      return hit;
    }

    raycast_hit shape_hit(const JPH::PhysicsSystem& system, const JPH::ShapeCastResult& result, const float max_distance) {
      raycast_hit hit;
      hit.hit = true;
      hit.body_id = static_cast<integer_t>(system.GetBodyInterface().GetUserData(result.mBodyID2));
      hit.distance = std::max(result.mFraction, 0.f) * max_distance;
      hit.point = to_glm(result.mContactPointOn2);
      /// the axis goes from the shape into what it met: the way back out is the other way
      const JPH::Vec3 out_of_it = -result.mPenetrationAxis.NormalizedOr(JPH::Vec3::sAxisY());
      hit.normal = to_glm(out_of_it);
      return hit;
    }

  }  // namespace

  raycast_hit jolt_api::cast_ray(natural_t world_id, physics_world* world, const glm::vec3& origin,
                                 const glm::vec3& direction, float max_distance, const query_filter& filter) {
    OTHER_ASSERT(world != nullptr, "Physics world is null during raycast.");
    PROFILE_SECTION("jolt_api::cast_ray");
    jolt_world& jw = world_state(world_id);

    const glm::vec3 d = glm::normalize(direction) * max_distance;
    const JPH::RRayCast ray{ JPH::RVec3(origin.x, origin.y, origin.z), JPH::Vec3(d.x, d.y, d.z) };
    JPH::RayCastResult result;

    const sensors_filter bodies(filter.triggers);
    const asked_layers_filter layers(*layer_table, filter.layers);
    if (!jw.system->GetNarrowPhaseQuery().CastRay(ray, result, JPH::BroadPhaseLayerFilter{}, layers, bodies)) {
      return {};
    }
    return ray_hit(*jw.system, ray, result, max_distance).value_or(raycast_hit{});
  }

  void jolt_api::cast_ray_all(natural_t world_id, physics_world* world, const glm::vec3& origin, const glm::vec3& direction,
                              float max_distance, const query_filter& filter, ostd::vector<raycast_hit>& out) {
    OTHER_ASSERT(world != nullptr, "Physics world is null during raycast.");
    PROFILE_SECTION("jolt_api::cast_ray_all");
    jolt_world& jw = world_state(world_id);

    const glm::vec3 d = glm::normalize(direction) * max_distance;
    const JPH::RRayCast ray{ JPH::RVec3(origin.x, origin.y, origin.z), JPH::Vec3(d.x, d.y, d.z) };

    const sensors_filter bodies(filter.triggers);
    const asked_layers_filter layers(*layer_table, filter.layers);
    JPH::AllHitCollisionCollector<JPH::CastRayCollector> found;
    jw.system->GetNarrowPhaseQuery().CastRay(ray, JPH::RayCastSettings{}, found, JPH::BroadPhaseLayerFilter{}, layers, bodies);
    for (const JPH::RayCastResult& result : found.mHits) {
      if (const opt<raycast_hit> hit = ray_hit(*jw.system, ray, result, max_distance); hit.has_value()) {
        out.push_back(*hit);
      }
    }
    once_a_body(out);
  }

  raycast_hit jolt_api::cast_shape(natural_t world_id, physics_world* world, const query_shape& shape, const glm::vec3& origin,
                                   const glm::vec3& direction, float max_distance, const query_filter& filter) {
    OTHER_ASSERT(world != nullptr, "Physics world is null during a shape cast.");
    PROFILE_SECTION("jolt_api::cast_shape");
    jolt_world& jw = world_state(world_id);

    const JPH::ShapeRefC swept = shape_of_query(shape);
    if (swept == nullptr) {
      return {};
    }
    const glm::vec3 d = glm::normalize(direction) * max_distance;
    const JPH::RShapeCast cast = JPH::RShapeCast::sFromWorldTransform(swept, JPH::Vec3::sReplicate(1.f), placed(shape, origin), JPH::Vec3(d.x, d.y, d.z));

    const sensors_filter bodies(filter.triggers);
    const asked_layers_filter layers(*layer_table, filter.layers);
    JPH::ClosestHitCollisionCollector<JPH::CastShapeCollector> found;
    jw.system->GetNarrowPhaseQuery().CastShape(cast, JPH::ShapeCastSettings{}, JPH::RVec3::sZero(), found, JPH::BroadPhaseLayerFilter{}, layers, bodies);
    return found.HadHit() ? shape_hit(*jw.system, found.mHit, max_distance) : raycast_hit{};
  }

  void jolt_api::cast_shape_all(natural_t world_id, physics_world* world, const query_shape& shape, const glm::vec3& origin,
                                const glm::vec3& direction, float max_distance, const query_filter& filter,
                                ostd::vector<raycast_hit>& out) {
    OTHER_ASSERT(world != nullptr, "Physics world is null during a shape cast.");
    PROFILE_SECTION("jolt_api::cast_shape_all");
    jolt_world& jw = world_state(world_id);

    const JPH::ShapeRefC swept = shape_of_query(shape);
    if (swept == nullptr) {
      return;
    }
    const glm::vec3 d = glm::normalize(direction) * max_distance;
    const JPH::RShapeCast cast = JPH::RShapeCast::sFromWorldTransform(swept, JPH::Vec3::sReplicate(1.f), placed(shape, origin), JPH::Vec3(d.x, d.y, d.z));

    const sensors_filter bodies(filter.triggers);
    const asked_layers_filter layers(*layer_table, filter.layers);
    JPH::AllHitCollisionCollector<JPH::CastShapeCollector> found;
    jw.system->GetNarrowPhaseQuery().CastShape(cast, JPH::ShapeCastSettings{}, JPH::RVec3::sZero(), found, JPH::BroadPhaseLayerFilter{}, layers, bodies);
    for (const JPH::ShapeCastResult& result : found.mHits) {
      out.push_back(shape_hit(*jw.system, result, max_distance));
    }
    once_a_body(out);
  }

  void jolt_api::overlap_shape(natural_t world_id, physics_world* world, const query_shape& shape, const glm::vec3& at,
                               const query_filter& filter, ostd::vector<integer_t>& out) {
    OTHER_ASSERT(world != nullptr, "Physics world is null during an overlap query.");
    PROFILE_SECTION("jolt_api::overlap_shape");
    jolt_world& jw = world_state(world_id);

    const sensors_filter bodies(filter.triggers);
    const asked_layers_filter layers(*layer_table, filter.layers);
    const JPH::BodyInterface& body_interface = jw.system->GetBodyInterface();
    const auto take = [&out, &body_interface](const JPH::BodyID& jolt_id) -> void {
      const integer_t id = static_cast<integer_t>(body_interface.GetUserData(jolt_id));
      if (!std::ranges::contains(out, id)) {
        out.push_back(id);
      }
    };

    if (shape.shape_kind == query_shape::POINT) {
      JPH::AllHitCollisionCollector<JPH::CollidePointCollector> found;
      jw.system->GetNarrowPhaseQuery().CollidePoint(JPH::RVec3(at.x, at.y, at.z), found, JPH::BroadPhaseLayerFilter{}, layers, bodies);
      for (const JPH::CollidePointResult& result : found.mHits) {
        take(result.mBodyID);
      }
    } else {
      const JPH::ShapeRefC asked = shape_of_query(shape);
      if (asked == nullptr) {
        return;
      }
      JPH::AllHitCollisionCollector<JPH::CollideShapeCollector> found;
      jw.system->GetNarrowPhaseQuery().CollideShape(asked, JPH::Vec3::sReplicate(1.f), placed(shape, at), JPH::CollideShapeSettings{}, JPH::RVec3::sZero(), found,
                                                    JPH::BroadPhaseLayerFilter{}, layers, bodies);
      for (const JPH::CollideShapeResult& result : found.mHits) {
        take(result.mBodyID2);
      }
    }
    std::ranges::sort(out);
  }

  character_walk jolt_api::walk_character(natural_t world_id, physics_world* world, physics_body* body, const character_shape& shape,
                                          const glm::vec3& from, const glm::vec3& velocity, double step) {
    OTHER_ASSERT(world != nullptr, "Physics world is null during a walk.");
    OTHER_ASSERT(body != nullptr, "Physics body is null during a walk.");
    PROFILE_SECTION("jolt_api::walk_character");
    jolt_world& jw = world_state(world_id);

    const JPH::RVec3 start(from.x, from.y, from.z);
    jolt_walker& walker = jw.walkers[body->id];
    if (walker.character == nullptr || !(walker.made_as == shape)) {
      JPH::CapsuleShapeSettings capsule(std::max(shape.half_height, kMinShapeExtent), std::max(shape.radius, kMinShapeExtent));
      capsule.SetEmbedded();
      const JPH::ShapeSettings::ShapeResult made = capsule.Create();
      if (!made.IsValid()) {
        CORE_LOG_ERROR("The capsule body {} walks as could not be made: {}", body->id, made.GetError().c_str());
        return { .position = from };
      }

      JPH::CharacterVirtualSettings settings;
      settings.SetEmbedded();
      settings.mShape = made.Get();
      settings.mMaxSlopeAngle = shape.max_slope;
      settings.mCharacterPadding = std::max(shape.skin, kMinShapeExtent);
      /// only what is under the middle of its lower end holds it up: a wall beside it does not
      settings.mSupportingVolume = JPH::Plane(JPH::Vec3::sAxisY(), std::max(shape.half_height, kMinShapeExtent));
      walker.character = new JPH::CharacterVirtual(&settings, start, JPH::Quat::sIdentity(), static_cast<JPH::uint64>(body->id), jw.system);
      walker.made_as = shape;
    }

    JPH::CharacterVirtual& character = *walker.character;
    /// where it is, is for whoever asks to say: put somewhere else since its last step, it is there
    character.SetPosition(start);
    character.SetLinearVelocity(JPH::Vec3(velocity.x, velocity.y, velocity.z));

    JPH::CharacterVirtual::ExtendedUpdateSettings how;
    how.mWalkStairsStepUp = JPH::Vec3(0.f, std::max(shape.max_step, 0.f), 0.f);
    how.mStickToFloorStepDown = JPH::Vec3(0.f, -std::max(shape.max_step, 0.f), 0.f);

    /// its own body is where it was a step ago, and is not a thing in its way. what is
    ///  in its way is what its body collides with
    const JPH::IgnoreSingleBodyFilter not_itself(JPH::BodyID(static_cast<uint32_t>(body->backend_id)));
    const JPH::ObjectLayer as_its_body = layer_table->place_of({ .in = body->layers_in, .collides = body->layers_collide, .moving = true });
    character.ExtendedUpdate(static_cast<float>(step), jw.system->GetGravity(), how, jw.system->GetDefaultBroadPhaseLayerFilter(as_its_body),
                             jw.system->GetDefaultLayerFilter(as_its_body), not_itself, JPH::ShapeFilter{}, *temp_allocator);

    character_walk walk;
    const JPH::RVec3 at = character.GetPosition();
    walk.position = { static_cast<float>(at.GetX()), static_cast<float>(at.GetY()), static_cast<float>(at.GetZ()) };
    walk.velocity = (walk.position - from) / static_cast<float>(step);
    walk.grounded = character.GetGroundState() == JPH::CharacterBase::EGroundState::OnGround;
    if (character.IsSupported()) {
      const JPH::Vec3 normal = character.GetGroundNormal();
      const JPH::Vec3 moving = character.GetGroundVelocity();
      walk.ground_normal = { normal.GetX(), normal.GetY(), normal.GetZ() };
      walk.ground_velocity = { moving.GetX(), moving.GetY(), moving.GetZ() };
      if (const JPH::BodyID under = character.GetGroundBodyID(); walk.grounded && !under.IsInvalid()) {
        walk.ground_body = static_cast<integer_t>(jw.system->GetBodyInterface().GetUserData(under));
      }
    }
    return walk;
  }

  integer_t jolt_api::create_fixed_joint(natural_t world_id, physics_world* world, physics_body* body_a, physics_body* body_b) {
    OTHER_ASSERT(world != nullptr, "Physics world is null during weld creation.");
    OTHER_ASSERT(body_a != nullptr && body_b != nullptr, "Cannot weld a null physics body.");
    PROFILE_SECTION("jolt_api::create_fixed_joint");
    jolt_world& jw = world_state(world_id);

    JPH::BodyID ids[2] = { JPH::BodyID(static_cast<uint32_t>(body_a->backend_id)),
                           JPH::BodyID(static_cast<uint32_t>(body_b->backend_id)) };
    JPH::BodyLockMultiWrite lock(jw.system->GetBodyLockInterface(), ids, 2);
    JPH::Body* a = lock.GetBody(0);
    JPH::Body* b = lock.GetBody(1);
    if (a == nullptr || b == nullptr) {
      CORE_LOG_ERROR("Cannot weld bodies {} and {}: a jolt body is missing.", body_a->id, body_b->id);
      return -1;
    }

    JPH::FixedConstraintSettings settings;
    settings.SetEmbedded();
    settings.mAutoDetectPoint = true;
    JPH::TwoBodyConstraint* constraint = settings.Create(*a, *b);
    jw.system->AddConstraint(constraint);

    integer_t joint_id = jw.next_joint_id++;
    jw.joints.emplace(joint_id, constraint);
    return joint_id;
  }

  void jolt_api::destroy_joint(natural_t world_id, physics_world* world, integer_t joint_id) {
    PROFILE_SECTION("jolt_api::destroy_joint");
    jolt_world& jw = world_state(world_id);
    auto itr = jw.joints.find(joint_id);
    if (itr == jw.joints.end()) {
      CORE_LOG_ERROR("Joint {} does not exist in jolt world {}.", joint_id, world_id);
      return;
    }
    jw.system->RemoveConstraint(itr->second);
    jw.joints.erase(itr);
  }

  float jolt_api::joint_reaction_force(natural_t world_id, physics_world* world, integer_t joint_id, double step) {
    OTHER_ASSERT(step > 0.0, "Joint reaction force requires a positive step.");
    jolt_world& jw = world_state(world_id);
    auto itr = jw.joints.find(joint_id);
    if (itr == jw.joints.end()) {
      return 0.f;
    }
    JPH::FixedConstraint* fixed = static_cast<JPH::FixedConstraint*>(itr->second.GetPtr());
    /// position impulse accumulated over the step / dt = force sustained through the weld
    return fixed->GetTotalLambdaPosition().Length() / static_cast<float>(step);
  }

  void jolt_api::set_linear_velocity(natural_t world_id, physics_world* world, physics_body* body, const glm::vec3& velocity) {
    OTHER_ASSERT(body != nullptr, "Physics body is null during velocity write.");
    if (body->body_type == physics_body::STATIC) {
      CORE_LOG_WARN("Ignoring velocity write on static physics body {}.", body->id);
      return;
    }
    world_state(world_id).system->GetBodyInterface().SetLinearVelocity(JPH::BodyID(static_cast<uint32_t>(body->backend_id)),
                                                                       JPH::Vec3(velocity.x, velocity.y, velocity.z));
  }

  glm::vec3 jolt_api::get_linear_velocity(natural_t world_id, physics_world* world, physics_body* body) {
    OTHER_ASSERT(body != nullptr, "Physics body is null during velocity read.");
    if (body->body_type == physics_body::STATIC) {
      return glm::vec3(0.f);
    }
    JPH::Vec3 v = world_state(world_id).system->GetBodyInterface().GetLinearVelocity(JPH::BodyID(static_cast<uint32_t>(body->backend_id)));
    return { v.GetX(), v.GetY(), v.GetZ() };
  }

  void jolt_api::set_angular_velocity(natural_t world_id, physics_world* world, physics_body* body, const glm::vec3& velocity) {
    OTHER_ASSERT(body != nullptr, "Physics body is null during velocity write.");
    if (body->body_type == physics_body::STATIC) {
      CORE_LOG_WARN("Ignoring velocity write on static physics body {}.", body->id);
      return;
    }
    world_state(world_id).system->GetBodyInterface().SetAngularVelocity(JPH::BodyID(static_cast<uint32_t>(body->backend_id)),
                                                                        JPH::Vec3(velocity.x, velocity.y, velocity.z));
  }

  glm::vec3 jolt_api::get_angular_velocity(natural_t world_id, physics_world* world, physics_body* body) {
    OTHER_ASSERT(body != nullptr, "Physics body is null during velocity read.");
    if (body->body_type == physics_body::STATIC) {
      return glm::vec3(0.f);
    }
    JPH::Vec3 v = world_state(world_id).system->GetBodyInterface().GetAngularVelocity(JPH::BodyID(static_cast<uint32_t>(body->backend_id)));
    return { v.GetX(), v.GetY(), v.GetZ() };
  }

  void jolt_api::add_force(natural_t world_id, physics_world* world, physics_body* body, const glm::vec3& force) {
    OTHER_ASSERT(body != nullptr, "Physics body is null during force application.");
    if (body->body_type != physics_body::DYNAMIC) {
      CORE_LOG_WARN("Ignoring force on non-dynamic physics body {}.", body->id);
      return;
    }
    world_state(world_id).system->GetBodyInterface().AddForce(JPH::BodyID(static_cast<uint32_t>(body->backend_id)),
                                                              JPH::Vec3(force.x, force.y, force.z));
  }

  void jolt_api::add_impulse(natural_t world_id, physics_world* world, physics_body* body, const glm::vec3& impulse) {
    OTHER_ASSERT(body != nullptr, "Physics body is null during impulse application.");
    if (body->body_type != physics_body::DYNAMIC) {
      CORE_LOG_WARN("Ignoring impulse on non-dynamic physics body {}.", body->id);
      return;
    }
    world_state(world_id).system->GetBodyInterface().AddImpulse(JPH::BodyID(static_cast<uint32_t>(body->backend_id)),
                                                                JPH::Vec3(impulse.x, impulse.y, impulse.z));
  }

  void jolt_api::add_torque(natural_t world_id, physics_world* world, physics_body* body, const glm::vec3& torque) {
    OTHER_ASSERT(body != nullptr, "Physics body is null during torque application.");
    if (body->body_type != physics_body::DYNAMIC) {
      CORE_LOG_WARN("Ignoring torque on non-dynamic physics body {}.", body->id);
      return;
    }
    world_state(world_id).system->GetBodyInterface().AddTorque(JPH::BodyID(static_cast<uint32_t>(body->backend_id)),
                                                               JPH::Vec3(torque.x, torque.y, torque.z));
  }

  void jolt_api::on_initialize(const config_table& configuration) {
    PROFILE_SECTION("jolt_api::on_initialize");
    JPH::RegisterDefaultAllocator();

    JPH::Trace = trace_impl;
    JPH::Factory::sInstance = new JPH::Factory();

    JPH::RegisterTypes();

    /// a step takes room for every contact it may solve, whatever it then solves: the block
    ///  holds that and the rest of what a step takes. a world made with larger limits than
    ///  the configuration's goes to the heap past it, which is slower and does not end the process
    constexpr uint32_t kStepScratchBytes = 16 * 1024 * 1024;
    const uint32_t most_contacts = configuration.get_value<uint32_t>("physics.max-contact-constraints", physics_world_config{}.max_contact_constraints);
    const uint32_t contact_bytes = most_contacts * (JPH::ContactConstraintManager::cMaxConstraintSize + static_cast<uint32_t>(sizeof(uint32_t)));
    temp_allocator = new JPH::TempAllocatorImplWithMallocFallback(kStepScratchBytes + contact_bytes);
    CORE_LOG_DEBUG("jolt: {} MB set aside for a step ({} contacts of {} bytes)", (kStepScratchBytes + contact_bytes) / (1024 * 1024), most_contacts, JPH::ContactConstraintManager::cMaxConstraintSize);

    /// dedicated jolt worker pool; capped by default because the engine's asio job pool
    ///  already claims most cores (physics.worker-threads overrides, 0 = default)
    uint32_t worker_threads = configuration.get_value<uint32_t>("physics.worker-threads", 0);
    if (worker_threads == 0) {
      worker_threads = std::min(4u, std::max(1u, std::thread::hardware_concurrency() - 1));
    }
    /// jolt's profiler is made before its workers: each takes room for its samples as it
    ///  starts, and only when the profiler is there. off, a section of jolt's costs a look
    if (configuration.get_value<bool>("physics.jolt-profiler", false)) {
      profile = new jolt_profile();
      profile->serial = ++profiles_made;
      profile->first_tick = JPH::GetProcessorTickCount();
      profile->first_time = std::chrono::steady_clock::now();
      JPH::Profiler::sInstance = new JPH::Profiler;
      CORE_LOG_INFO("jolt: its profiler is on (physics.jolt-profiler)");
    }
    job_system = new JPH::JobSystemThreadPool();
    if (profile != nullptr) {
      job_system->SetThreadInitFunction([kept = profile](int) -> void { kept->add_thread(JPH::ProfileThread::sGetInstance()); });
    }
    job_system->Init(JPH::cMaxPhysicsJobs, JPH::cMaxPhysicsBarriers, static_cast<int>(worker_threads));
    engine_stats::get().set_value(engine_stats::get().find_or_add("physics.worker-threads", engine_stats::kind::VALUE), static_cast<double>(worker_threads));
    engine_stats::get().set_value(engine_stats::get().find_or_add("physics.jolt-profiler", engine_stats::kind::VALUE), profile != nullptr ? 1.0 : 0.0);

    layer_table = new jolt_layer_table();

    // maps object layers to broadphase layers; PhysicsSystem keeps a reference, so this
    //  instance must stay alive (see BroadPhaseLayerInterfaceTable/Mask for alternatives)
    bp_layer_interface = new BPLayerInterfaceImpl(*layer_table);

    // filters object vs broadphase layers; PhysicsSystem keeps a reference, so this instance
    //  must stay alive (see ObjectVsBroadPhaseLayerFilterTable/Mask for alternatives)
    object_vs_broadphase_layer_filter = new ObjectVsBroadPhaseLayerFilterImpl(*layer_table);

    // filters object vs object layers; PhysicsSystem keeps a reference, so this instance
    //  must stay alive (see ObjectLayerPairFilterTable/Mask for alternatives)
    object_layer_pair_filter = new ObjectLayerPairFilterImpl(*layer_table);
  }

  void jolt_api::on_shutdown() {
    PROFILE_SECTION("jolt_api::on_shutdown");
    if (!jolt_worlds.empty()) {
      CORE_LOG_WARN("Jolt backend shutting down with {} live worlds.", jolt_worlds.size());
      while (!jolt_worlds.empty()) {
        jolt_world* jw = jolt_worlds.begin()->second;
        delete jw->listener;
        delete jw->system;
        delete jw;
        jolt_worlds.erase(jolt_worlds.begin());
      }
    }

    delete object_layer_pair_filter;
    delete object_vs_broadphase_layer_filter;
    delete bp_layer_interface;
    delete layer_table;

    layer_table = nullptr;
    object_layer_pair_filter = nullptr;
    object_vs_broadphase_layer_filter = nullptr;
    bp_layer_interface = nullptr;

    delete job_system;
    delete temp_allocator;

    /// after the workers, which take their samples out of jolt's profiler as they end
    if (profile != nullptr) {
      for (JPH::ProfileThread* mine : profile->made) {
        delete mine;
      }
      if (stepping_under == profile->serial) {
        JPH::ProfileThread::sSetInstance(nullptr);
        stepping_under = 0;
      }
      delete JPH::Profiler::sInstance;
      JPH::Profiler::sInstance = nullptr;
      delete profile;
      profile = nullptr;
    }

    JPH::UnregisterTypes();
    delete JPH::Factory::sInstance;
    JPH::Factory::sInstance = nullptr;
  }

  bool ObjectLayerPairFilterImpl::ShouldCollide(JPH::ObjectLayer inObject1, JPH::ObjectLayer inObject2) const {
    const jolt_layer_table::entry& one = table.at(inObject1);
    const jolt_layer_table::entry& two = table.at(inObject2);
    /// two that never move never meet
    if (!one.moving && !two.moving) {
      return false;
    }
    return (one.in & two.collides) != 0 && (two.in & one.collides) != 0;
  }

  JPH::uint BPLayerInterfaceImpl::GetNumBroadPhaseLayers() const {
    return BroadPhaseLayers::NUM_LAYERS;
  }

  JPH::BroadPhaseLayer BPLayerInterfaceImpl::GetBroadPhaseLayer(JPH::ObjectLayer inLayer) const {
    return table.at(inLayer).moving ? BroadPhaseLayers::MOVING : BroadPhaseLayers::NON_MOVING;
  }

#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
  const char* BPLayerInterfaceImpl::GetBroadPhaseLayerName(JPH::BroadPhaseLayer inLayer) const {
    switch ((JPH::BroadPhaseLayer::Type)inLayer) {
      case (JPH::BroadPhaseLayer::Type)BroadPhaseLayers::NON_MOVING: return "NON_MOVING";
      case (JPH::BroadPhaseLayer::Type)BroadPhaseLayers::MOVING: return "MOVING";
      default: JPH_ASSERT(false); return "INVALID";
    }
  }
#endif  // JPH_EXTERNAL_PROFILE || JPH_PROFILE_ENABLED

  bool ObjectVsBroadPhaseLayerFilterImpl::ShouldCollide(JPH::ObjectLayer inLayer1, JPH::BroadPhaseLayer inLayer2) const {
    /// what does not move is looked for among what does; what moves, among everything
    return table.at(inLayer1).moving || inLayer2 == BroadPhaseLayers::MOVING;
  }

}  // namespace other
