/**
 * \file vm/devices/physics_device.cpp
 **/
#include "vm/devices/physics_device.hpp"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "core/logger.hpp"
#include "math/euler.hpp"

#include "physics_world/physics_body.hpp"
#include "physics_world/physics_world.hpp"

#include "scene/scene.hpp"

#include "scripting/other_abi.hpp"
#include "scripting/script_physics.hpp"
#include "vm/vm_error.hpp"

namespace other {
  namespace {

    using dk = device_value_kind;

    glm::vec3 vec3_of(const device_call& call, const size_t index) {
      const float* parts = call.arguments[index].components;
      return { parts[0], parts[1], parts[2] };
    }

    /// a turn of no length is no turn: what a script that never set one gives
    glm::quat quat_of(const device_call& call, const size_t index) {
      const float* parts = call.arguments[index].components;
      const glm::quat given{ parts[3], parts[0], parts[1], parts[2] };
      return glm::dot(given, given) > 1e-12f ? glm::normalize(given) : glm::quat(1.f, 0.f, 0.f, 0.f);
    }

    device_value vec3_value(const glm::vec3& value) {
      device_value made = { .kind = dk::VEC3 };
      made.components[0] = value.x;
      made.components[1] = value.y;
      made.components[2] = value.z;
      return made;
    }

    void give_vec3(device_call& call, const glm::vec3& value) {
      call.result = vec3_value(value);
    }

    /// a hit's values in the order kHitFields has them
    void push_hit(ostd::vector<device_value>& into, const raycast_hit& hit) {
      into.push_back({ .kind = dk::BOOLEAN, .integer = hit.hit ? 1 : 0 });
      into.push_back({ .kind = dk::OBJECT, .integer = static_cast<int64_t>(hit.hit ? hit.owner_object_id : 0) });
      into.push_back(vec3_value(hit.point));
      into.push_back(vec3_value(hit.normal));
      into.push_back({ .kind = dk::DECIMAL, .decimal = static_cast<double>(hit.distance) });
    }

    void give_hit(device_call& call, const raycast_hit& hit) {
      ostd::vector<device_value> values;
      values.reserve(5);
      push_hit(values, hit);
      call.give_struct(std::move(values));
    }

    /// what a query row answers with: the closest, every one, how many, or the nth
    enum class answer : uint8_t {
      CLOSEST,
      ALL,
      COUNT,
      AT,
    };

    struct asked {
      query_shape shape;
      query_filter filter;
      /// the value after these: the nth, for a row that takes one
      size_t next = 0;
    };

    /// a shape's own values, then the layers asked for and whether triggers count, read
    ///  from the value at: every query row has them in this order
    asked read_asked(const device_call& call, size_t at, const query_shape::kind kind) {
      asked what;
      what.shape.shape_kind = kind;
      switch (kind) {
        case query_shape::SPHERE: what.shape.radius = static_cast<float>(call.decimal(at++)); break;
        case query_shape::BOX:
          what.shape.half_extents = vec3_of(call, at++);
          /// in degrees, as an inspector shows a turn: a program has no way to make a quaternion
          what.shape.rotation = quat_from_euler(vec3_of(call, at++));
          break;
        case query_shape::CAPSULE:
          what.shape.radius = static_cast<float>(call.decimal(at++));
          what.shape.half_height = static_cast<float>(call.decimal(at++));
          break;
        default: break;
      }
      what.filter = { .layers = static_cast<uint32_t>(call.integer(at)), .triggers = call.boolean(at + 1) };
      what.next = at + 2;
      return what;
    }

    /// false, said in the call's status, where there is no scene with physics to ask
    bool world_or_fail(device_call& call) {
      if (script_physics::world() == nullptr) {
        call.fail(VM_NO_ACTIVE_SCENE);
        return false;
      }
      return true;
    }

    /// a point or a shape along a line: origin, direction, how far, then what read_asked reads
    template <query_shape::kind Kind, answer How>
    void cast_row(command_device&, device_call& call) {
      const glm::vec3 origin = vec3_of(call, 0);
      const glm::vec3 direction = vec3_of(call, 1);
      const float distance = static_cast<float>(call.decimal(2));
      const asked what = read_asked(call, 3, Kind);
      world_or_fail(call);

      if (How == answer::CLOSEST) {
        give_hit(call, script_physics::cast(what.shape, origin, direction, distance, what.filter));
        return;
      }

      const ostd::vector<raycast_hit> hits = script_physics::cast_all(what.shape, origin, direction, distance, what.filter);
      if (How == answer::COUNT) {
        call.give_integer(static_cast<int64_t>(hits.size()));
        return;
      }
      if (How == answer::AT) {
        const int64_t index = call.integer(what.next);
        give_hit(call, index >= 0 && static_cast<size_t>(index) < hits.size() ? hits[static_cast<size_t>(index)] : raycast_hit{});
        return;
      }
      ostd::vector<device_value> values;
      values.reserve(hits.size() * 5);
      for (const raycast_hit& hit : hits) {
        push_hit(values, hit);
      }
      call.give_structs(std::move(values));
    }

    /// what a shape at a place is in: the place, then what read_asked reads
    template <query_shape::kind Kind, answer How>
    void overlap_row(command_device&, device_call& call) {
      const asked what = read_asked(call, 1, Kind);
      world_or_fail(call);

      ostd::vector<natural_t> found = script_physics::overlap(what.shape, vec3_of(call, 0), what.filter);
      if (How == answer::COUNT) {
        call.give_integer(static_cast<int64_t>(found.size()));
        return;
      }
      if (How == answer::AT) {
        const int64_t index = call.integer(what.next);
        call.give_object(index >= 0 && static_cast<size_t>(index) < found.size() ? found[static_cast<size_t>(index)] : 0);
        return;
      }
      call.give_objects(std::move(found));
    }

    void mask(command_device&, device_call& call) {
      std::string why;
      call.give_integer(static_cast<int64_t>(script_physics::mask(call.text(0), &why)));
      if (!why.empty()) {
        CORE_LOG_ERROR("[VM] physics mask \"{}\": {}", call.text(0), why);
        call.fail(VM_BAD_ARGUMENT);
      }
    }

    void gravity(command_device&, device_call& call) {
      world_or_fail(call);
      give_vec3(call, script_physics::gravity());
    }

    void set_gravity(command_device&, device_call& call) {
      if (world_or_fail(call)) {
        script_physics::set_gravity(vec3_of(call, 0));
      }
    }

    /// the body of the row's first value and its world. none, with why in the call's
    ///  status: no scene, no such object, or an object with no body
    physics_body* body_or_fail(device_call& call, physics_world** in) {
      *in = nullptr;
      const scene* active = abi::oe_scene_or_none();
      if (active == nullptr) {
        call.fail(VM_NO_ACTIVE_SCENE);
        return nullptr;
      }
      if (!active->has_object(call.id(0))) {
        CORE_LOG_ERROR("[VM] a body was asked of object {}, and the scene has no such object", call.id(0));
        call.fail(VM_STALE_HANDLE);
        return nullptr;
      }
      physics_body* body = script_physics::body_of(call.id(0), in);
      if (body == nullptr) {
        call.fail(VM_BAD_ARGUMENT);
      }
      return body;
    }

    void teleport(command_device&, device_call& call) {
      physics_world* in = nullptr;
      if (body_or_fail(call, &in) != nullptr) {
        script_physics::teleport(call.id(0), vec3_of(call, 1), quat_of(call, 2), call.boolean(3));
      }
    }

    void move_kinematic(command_device&, device_call& call) {
      physics_world* in = nullptr;
      if (body_or_fail(call, &in) != nullptr && !script_physics::move_kinematic(call.id(0), vec3_of(call, 1), quat_of(call, 2))) {
        CORE_LOG_ERROR("[VM] object {} was asked to move as a kinematic body, and its body is of another type", call.id(0));
        call.fail(VM_BAD_ARGUMENT);
      }
    }

    template <glm::vec3 (physics_world::*Read)(physics_body*)>
    void read_of_body(command_device&, device_call& call) {
      give_vec3(call, glm::vec3(0.f));
      physics_world* in = nullptr;
      if (physics_body* body = body_or_fail(call, &in); body != nullptr) {
        give_vec3(call, (in->*Read)(body));
      }
    }

    template <void (physics_world::*Give)(physics_body*, const glm::vec3&)>
    void give_to_body(command_device&, device_call& call) {
      physics_world* in = nullptr;
      if (physics_body* body = body_or_fail(call, &in); body != nullptr) {
        (in->*Give)(body, vec3_of(call, 1));
      }
    }

    constexpr value_descriptor kHitFields[] = {
      { dk::BOOLEAN, "found" },
      { dk::OBJECT, "object" },
      { dk::VEC3, "point" },
      { dk::VEC3, "normal" },
      { dk::DECIMAL, "distance" },
    };
    constexpr struct_descriptor kHitShape = { "Hit", kHitFields };

    constexpr value_descriptor kNothing = { dk::NOTHING, "nothing" };
    constexpr value_descriptor kHit = { dk::STRUCT, "hit", {}, &kHitShape };
    constexpr value_descriptor kHits = { dk::STRUCT_LIST, "hits", {}, &kHitShape };
    constexpr value_descriptor kCount = { dk::INTEGER, "count" };
    constexpr value_descriptor kAnObject = { dk::OBJECT, "object" };
    constexpr value_descriptor kObjects = { dk::OBJECT_LIST, "objects" };
    constexpr value_descriptor kMask = { dk::INTEGER, "mask", "Layers" };
    constexpr value_descriptor kVector = { dk::VEC3, "vector" };

    // clang-format off
    constexpr value_descriptor kNames[] = { { dk::TEXT, "names" } };

    #define OTHER_PHYSICS_LINE { dk::VEC3, "origin" }, { dk::VEC3, "direction" }, { dk::DECIMAL, "distance" }
    #define OTHER_PHYSICS_FILTER { dk::INTEGER, "mask", "Layers" }, { dk::BOOLEAN, "triggers" }
    #define OTHER_PHYSICS_SPHERE { dk::DECIMAL, "radius" }
    #define OTHER_PHYSICS_BOX { dk::VEC3, "half_extents" }, { dk::VEC3, "degrees" }
    #define OTHER_PHYSICS_CAPSULE { dk::DECIMAL, "radius" }, { dk::DECIMAL, "half_height" }
    #define OTHER_PHYSICS_NTH { dk::INTEGER, "index" }

    constexpr value_descriptor kRay[] = { OTHER_PHYSICS_LINE, OTHER_PHYSICS_FILTER };
    constexpr value_descriptor kRayAt[] = { OTHER_PHYSICS_LINE, OTHER_PHYSICS_FILTER, OTHER_PHYSICS_NTH };
    constexpr value_descriptor kSphereCast[] = { OTHER_PHYSICS_LINE, OTHER_PHYSICS_SPHERE, OTHER_PHYSICS_FILTER };
    constexpr value_descriptor kSphereCastAt[] = { OTHER_PHYSICS_LINE, OTHER_PHYSICS_SPHERE, OTHER_PHYSICS_FILTER, OTHER_PHYSICS_NTH };
    constexpr value_descriptor kBoxCast[] = { OTHER_PHYSICS_LINE, OTHER_PHYSICS_BOX, OTHER_PHYSICS_FILTER };
    constexpr value_descriptor kBoxCastAt[] = { OTHER_PHYSICS_LINE, OTHER_PHYSICS_BOX, OTHER_PHYSICS_FILTER, OTHER_PHYSICS_NTH };
    constexpr value_descriptor kCapsuleCast[] = { OTHER_PHYSICS_LINE, OTHER_PHYSICS_CAPSULE, OTHER_PHYSICS_FILTER };
    constexpr value_descriptor kCapsuleCastAt[] = { OTHER_PHYSICS_LINE, OTHER_PHYSICS_CAPSULE, OTHER_PHYSICS_FILTER, OTHER_PHYSICS_NTH };

    constexpr value_descriptor kInSphere[] = { { dk::VEC3, "center" }, OTHER_PHYSICS_SPHERE, OTHER_PHYSICS_FILTER };
    constexpr value_descriptor kInSphereAt[] = { { dk::VEC3, "center" }, OTHER_PHYSICS_SPHERE, OTHER_PHYSICS_FILTER, OTHER_PHYSICS_NTH };
    constexpr value_descriptor kInBox[] = { { dk::VEC3, "center" }, OTHER_PHYSICS_BOX, OTHER_PHYSICS_FILTER };
    constexpr value_descriptor kInBoxAt[] = { { dk::VEC3, "center" }, OTHER_PHYSICS_BOX, OTHER_PHYSICS_FILTER, OTHER_PHYSICS_NTH };
    constexpr value_descriptor kInCapsule[] = { { dk::VEC3, "center" }, OTHER_PHYSICS_CAPSULE, OTHER_PHYSICS_FILTER };
    constexpr value_descriptor kInCapsuleAt[] = { { dk::VEC3, "center" }, OTHER_PHYSICS_CAPSULE, OTHER_PHYSICS_FILTER, OTHER_PHYSICS_NTH };
    constexpr value_descriptor kAtPoint[] = { { dk::VEC3, "point" }, OTHER_PHYSICS_FILTER };
    constexpr value_descriptor kAtPointAt[] = { { dk::VEC3, "point" }, OTHER_PHYSICS_FILTER, OTHER_PHYSICS_NTH };

    #undef OTHER_PHYSICS_LINE
    #undef OTHER_PHYSICS_FILTER
    #undef OTHER_PHYSICS_SPHERE
    #undef OTHER_PHYSICS_BOX
    #undef OTHER_PHYSICS_CAPSULE
    #undef OTHER_PHYSICS_NTH

    constexpr value_descriptor kGravity[] = { { dk::VEC3, "gravity" } };
    constexpr value_descriptor kObject[] = { { dk::OBJECT, "object" } };
    constexpr value_descriptor kObjectVector[] = { { dk::OBJECT, "object" }, { dk::VEC3, "vector" } };
    constexpr value_descriptor kTeleport[] = { { dk::OBJECT, "object" }, { dk::VEC3, "position" }, { dk::QUAT, "rotation" }, { dk::BOOLEAN, "keep_velocity" } };
    constexpr value_descriptor kMoveKinematic[] = { { dk::OBJECT, "object" }, { dk::VEC3, "position" }, { dk::QUAT, "rotation" } };

    using pd = physics_device;
    using qs = query_shape;
    constexpr uint8_t kAsks = VM_SE_READS_HOST | VM_SE_MAY_BLOCK;

    constexpr function_descriptor kFunctions[] = {
      { pd::MASK,                  "mask",                  kNames,         kMask,   &mask, VM_SE_READS_HOST },
      { pd::RAY,                   "ray",                   kRay,           kHit,    &cast_row<qs::POINT, answer::CLOSEST>, kAsks },
      { pd::RAY_ALL,               "ray_all",               kRay,           kHits,   &cast_row<qs::POINT, answer::ALL>, kAsks },
      { pd::RAY_ALL_COUNT,         "ray_all_count",         kRay,           kCount,  &cast_row<qs::POINT, answer::COUNT>, kAsks },
      { pd::RAY_ALL_AT,            "ray_all_at",            kRayAt,         kHit,    &cast_row<qs::POINT, answer::AT>, kAsks },
      { pd::SPHERE_CAST,           "sphere_cast",           kSphereCast,    kHit,    &cast_row<qs::SPHERE, answer::CLOSEST>, kAsks },
      { pd::SPHERE_CAST_ALL,       "sphere_cast_all",       kSphereCast,    kHits,   &cast_row<qs::SPHERE, answer::ALL>, kAsks },
      { pd::SPHERE_CAST_ALL_COUNT, "sphere_cast_all_count", kSphereCast,    kCount,  &cast_row<qs::SPHERE, answer::COUNT>, kAsks },
      { pd::SPHERE_CAST_ALL_AT,    "sphere_cast_all_at",    kSphereCastAt,  kHit,    &cast_row<qs::SPHERE, answer::AT>, kAsks },
      { pd::BOX_CAST,              "box_cast",              kBoxCast,       kHit,    &cast_row<qs::BOX, answer::CLOSEST>, kAsks },
      { pd::BOX_CAST_ALL,          "box_cast_all",          kBoxCast,       kHits,   &cast_row<qs::BOX, answer::ALL>, kAsks },
      { pd::BOX_CAST_ALL_COUNT,    "box_cast_all_count",    kBoxCast,       kCount,  &cast_row<qs::BOX, answer::COUNT>, kAsks },
      { pd::BOX_CAST_ALL_AT,       "box_cast_all_at",       kBoxCastAt,     kHit,    &cast_row<qs::BOX, answer::AT>, kAsks },
      { pd::CAPSULE_CAST,           "capsule_cast",           kCapsuleCast,   kHit,   &cast_row<qs::CAPSULE, answer::CLOSEST>, kAsks },
      { pd::CAPSULE_CAST_ALL,       "capsule_cast_all",       kCapsuleCast,   kHits,  &cast_row<qs::CAPSULE, answer::ALL>, kAsks },
      { pd::CAPSULE_CAST_ALL_COUNT, "capsule_cast_all_count", kCapsuleCast,   kCount, &cast_row<qs::CAPSULE, answer::COUNT>, kAsks },
      { pd::CAPSULE_CAST_ALL_AT,    "capsule_cast_all_at",    kCapsuleCastAt, kHit,   &cast_row<qs::CAPSULE, answer::AT>, kAsks },
      { pd::OVERLAP_SPHERE,        "overlap_sphere",        kInSphere,      kObjects,  &overlap_row<qs::SPHERE, answer::ALL>, kAsks },
      { pd::OVERLAP_SPHERE_COUNT,  "overlap_sphere_count",  kInSphere,      kCount,    &overlap_row<qs::SPHERE, answer::COUNT>, kAsks },
      { pd::OVERLAP_SPHERE_AT,     "overlap_sphere_at",     kInSphereAt,    kAnObject, &overlap_row<qs::SPHERE, answer::AT>, kAsks },
      { pd::OVERLAP_BOX,           "overlap_box",           kInBox,         kObjects,  &overlap_row<qs::BOX, answer::ALL>, kAsks },
      { pd::OVERLAP_BOX_COUNT,     "overlap_box_count",     kInBox,         kCount,    &overlap_row<qs::BOX, answer::COUNT>, kAsks },
      { pd::OVERLAP_BOX_AT,        "overlap_box_at",        kInBoxAt,       kAnObject, &overlap_row<qs::BOX, answer::AT>, kAsks },
      { pd::OVERLAP_CAPSULE,       "overlap_capsule",       kInCapsule,     kObjects,  &overlap_row<qs::CAPSULE, answer::ALL>, kAsks },
      { pd::OVERLAP_CAPSULE_COUNT, "overlap_capsule_count", kInCapsule,     kCount,    &overlap_row<qs::CAPSULE, answer::COUNT>, kAsks },
      { pd::OVERLAP_CAPSULE_AT,    "overlap_capsule_at",    kInCapsuleAt,   kAnObject, &overlap_row<qs::CAPSULE, answer::AT>, kAsks },
      { pd::OVERLAP_POINT,         "overlap_point",         kAtPoint,       kObjects,  &overlap_row<qs::POINT, answer::ALL>, kAsks },
      { pd::OVERLAP_POINT_COUNT,   "overlap_point_count",   kAtPoint,       kCount,    &overlap_row<qs::POINT, answer::COUNT>, kAsks },
      { pd::OVERLAP_POINT_AT,      "overlap_point_at",      kAtPointAt,     kAnObject, &overlap_row<qs::POINT, answer::AT>, kAsks },
      { pd::GRAVITY,               "gravity",               {},             kVector,   &gravity, VM_SE_READS_HOST },
      { pd::SET_GRAVITY,           "set_gravity",           kGravity,       kNothing,  &set_gravity, VM_SE_WRITES_HOST },
      { pd::TELEPORT,              "teleport",              kTeleport,      kNothing,  &teleport, VM_SE_WRITES_HOST },
      { pd::MOVE_KINEMATIC,        "move_kinematic",        kMoveKinematic, kNothing,  &move_kinematic, VM_SE_WRITES_HOST },
      { pd::LINEAR_VELOCITY,       "linear_velocity",       kObject,        kVector,   &read_of_body<&physics_world::get_linear_velocity>, VM_SE_READS_HOST },
      { pd::SET_LINEAR_VELOCITY,   "set_linear_velocity",   kObjectVector,  kNothing,  &give_to_body<&physics_world::set_linear_velocity>, VM_SE_WRITES_HOST },
      { pd::ANGULAR_VELOCITY,      "angular_velocity",      kObject,        kVector,   &read_of_body<&physics_world::get_angular_velocity>, VM_SE_READS_HOST },
      { pd::SET_ANGULAR_VELOCITY,  "set_angular_velocity",  kObjectVector,  kNothing,  &give_to_body<&physics_world::set_angular_velocity>, VM_SE_WRITES_HOST },
      { pd::ADD_FORCE,             "add_force",             kObjectVector,  kNothing,  &give_to_body<&physics_world::add_force>, VM_SE_WRITES_HOST },
      { pd::ADD_IMPULSE,           "add_impulse",           kObjectVector,  kNothing,  &give_to_body<&physics_world::add_impulse>, VM_SE_WRITES_HOST },
      { pd::ADD_TORQUE,            "add_torque",            kObjectVector,  kNothing,  &give_to_body<&physics_world::add_torque>, VM_SE_WRITES_HOST },
    };

    constexpr enum_value_descriptor kLayerValues[] = {
      { "NONE", 0 },
      { "ALL",  0xFFFFFFFFull },
    };
    // clang-format on
    constexpr enum_descriptor kEnums[] = {
      { "Layers", kLayerValues },
    };

  }  // namespace

  std::span<const function_descriptor> physics_device::functions() const {
    return kFunctions;
  }

  std::span<const enum_descriptor> physics_device::enums() const {
    return kEnums;
  }

}  // namespace other
