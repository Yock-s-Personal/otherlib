/**
 * \file vm/devices/transform_device.cpp
 **/
#include "vm/devices/transform_device.hpp"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "core/logger.hpp"

#include "scene/object_transforms.hpp"
#include "scene/scene.hpp"

#include "scripting/other_abi.hpp"
#include "vm/vm_error.hpp"

namespace other {
  namespace {

    using dk = device_value_kind;

    /// the scene, when the row's first value is an object of it. none, with why in the
    ///  call's status, when there is no scene or no such object
    scene* scene_with_object(device_call& call) {
      scene* active = abi::oe_scene_or_none();
      if (active == nullptr) {
        call.fail(VM_NO_ACTIVE_SCENE);
        return nullptr;
      }
      if (!active->has_object(call.id(0))) {
        CORE_LOG_ERROR("[VM] a transform was asked of object {}, and the scene has no such object", call.id(0));
        call.fail(VM_STALE_HANDLE);
        return nullptr;
      }
      return active;
    }

    glm::vec3 vec3_of(const device_call& call, const size_t index) {
      const float* parts = call.arguments[index].components;
      return { parts[0], parts[1], parts[2] };
    }

    void give_vec3(device_call& call, const glm::vec3& value) {
      call.result = { .kind = dk::VEC3 };
      call.result.components[0] = value.x;
      call.result.components[1] = value.y;
      call.result.components[2] = value.z;
    }

    void give_quat(device_call& call, const glm::quat& value) {
      call.result = { .kind = dk::QUAT };
      call.result.components[0] = value.x;
      call.result.components[1] = value.y;
      call.result.components[2] = value.z;
      call.result.components[3] = value.w;
    }

    /// a row that reads a vector of the object, by the function of object_transforms it is
    template <glm::vec3 (*Read)(const scene&, natural_t)>
    void read_vec3(command_device&, device_call& call) {
      give_vec3(call, glm::vec3(0.f));
      if (const scene* in = scene_with_object(call); in != nullptr) {
        give_vec3(call, Read(*in, call.id(0)));
      }
    }

    /// and one that carries a vector through the object
    template <glm::vec3 (*Carry)(const scene&, natural_t, const glm::vec3&)>
    void carry_vec3(command_device&, device_call& call) {
      give_vec3(call, glm::vec3(0.f));
      if (const scene* in = scene_with_object(call); in != nullptr) {
        give_vec3(call, Carry(*in, call.id(0), vec3_of(call, 1)));
      }
    }

    void world_rotation(command_device&, device_call& call) {
      give_quat(call, glm::quat(1.f, 0.f, 0.f, 0.f));
      if (const scene* in = scene_with_object(call); in != nullptr) {
        give_quat(call, object_transforms::world_rotation(*in, call.id(0)));
      }
    }

    void set_world_position(command_device&, device_call& call) {
      if (scene* in = scene_with_object(call); in != nullptr) {
        object_transforms::set_world_position(*in, call.id(0), vec3_of(call, 1));
      }
    }

    void set_world_rotation(command_device&, device_call& call) {
      if (scene* in = scene_with_object(call); in != nullptr) {
        const float* parts = call.arguments[1].components;
        object_transforms::set_world_rotation(*in, call.id(0), glm::quat{ parts[3], parts[0], parts[1], parts[2] });
      }
    }

    void look_at(command_device&, device_call& call) {
      if (scene* in = scene_with_object(call); in != nullptr) {
        object_transforms::look_at(*in, call.id(0), vec3_of(call, 1), glm::vec3(0.f, 1.f, 0.f));
      }
    }

    void look_at_with_up(command_device&, device_call& call) {
      if (scene* in = scene_with_object(call); in != nullptr) {
        object_transforms::look_at(*in, call.id(0), vec3_of(call, 1), vec3_of(call, 2));
      }
    }

    void move(command_device&, device_call& call) {
      if (scene* in = scene_with_object(call); in != nullptr) {
        object_transforms::move_by(*in, call.id(0), vec3_of(call, 1));
      }
    }

    void turn(command_device&, device_call& call) {
      if (scene* in = scene_with_object(call); in != nullptr) {
        object_transforms::turn_by(*in, call.id(0), vec3_of(call, 1), static_cast<float>(call.decimal(2)));
      }
    }

    constexpr value_descriptor kNothing = { dk::NOTHING, "nothing" };
    constexpr value_descriptor kObject[] = { { dk::OBJECT, "object" } };
    constexpr value_descriptor kObjectPosition[] = { { dk::OBJECT, "object" }, { dk::VEC3, "position" } };
    constexpr value_descriptor kObjectRotation[] = { { dk::OBJECT, "object" }, { dk::QUAT, "rotation" } };
    constexpr value_descriptor kObjectPoint[] = { { dk::OBJECT, "object" }, { dk::VEC3, "point" } };
    constexpr value_descriptor kObjectDirection[] = { { dk::OBJECT, "object" }, { dk::VEC3, "direction" } };
    constexpr value_descriptor kLookAt[] = { { dk::OBJECT, "object" }, { dk::VEC3, "target" } };
    constexpr value_descriptor kLookAtWithUp[] = { { dk::OBJECT, "object" }, { dk::VEC3, "target" }, { dk::VEC3, "up" } };
    constexpr value_descriptor kMove[] = { { dk::OBJECT, "object" }, { dk::VEC3, "by" } };
    constexpr value_descriptor kTurn[] = { { dk::OBJECT, "object" }, { dk::VEC3, "axis" }, { dk::DECIMAL, "degrees" } };
    constexpr value_descriptor kPosition = { dk::VEC3, "position" };
    constexpr value_descriptor kRotation = { dk::QUAT, "rotation" };
    constexpr value_descriptor kScale = { dk::VEC3, "scale" };
    constexpr value_descriptor kDirection = { dk::VEC3, "direction" };
    constexpr value_descriptor kPoint = { dk::VEC3, "point" };

    // clang-format off
    constexpr function_descriptor kFunctions[] = {
      { transform_device::WORLD_POSITION,     "world_position",     kObject, kPosition,  &read_vec3<&object_transforms::world_position>, VM_SE_READS_HOST },
      { transform_device::SET_WORLD_POSITION, "set_world_position", kObjectPosition, kNothing, &set_world_position, VM_SE_WRITES_HOST },
      { transform_device::WORLD_ROTATION,     "world_rotation",     kObject, kRotation,  &world_rotation, VM_SE_READS_HOST },
      { transform_device::SET_WORLD_ROTATION, "set_world_rotation", kObjectRotation, kNothing, &set_world_rotation, VM_SE_WRITES_HOST },
      { transform_device::WORLD_SCALE,        "world_scale",        kObject, kScale,     &read_vec3<&object_transforms::world_scale>, VM_SE_READS_HOST },
      { transform_device::FORWARD,            "forward",            kObject, kDirection, &read_vec3<&object_transforms::forward>, VM_SE_READS_HOST },
      { transform_device::RIGHT,              "right",              kObject, kDirection, &read_vec3<&object_transforms::right>, VM_SE_READS_HOST },
      { transform_device::UP,                 "up",                 kObject, kDirection, &read_vec3<&object_transforms::up>, VM_SE_READS_HOST },
      { transform_device::POINT_TO_WORLD,     "point_to_world",     kObjectPoint, kPoint, &carry_vec3<&object_transforms::point_to_world>, VM_SE_READS_HOST },
      { transform_device::POINT_TO_LOCAL,     "point_to_local",     kObjectPoint, kPoint, &carry_vec3<&object_transforms::point_to_local>, VM_SE_READS_HOST },
      { transform_device::DIRECTION_TO_WORLD, "direction_to_world", kObjectDirection, kDirection, &carry_vec3<&object_transforms::direction_to_world>, VM_SE_READS_HOST },
      { transform_device::DIRECTION_TO_LOCAL, "direction_to_local", kObjectDirection, kDirection, &carry_vec3<&object_transforms::direction_to_local>, VM_SE_READS_HOST },
      { transform_device::LOOK_AT,            "look_at",            kLookAt, kNothing, &look_at, VM_SE_WRITES_HOST },
      { transform_device::LOOK_AT_WITH_UP,    "look_at_with_up",    kLookAtWithUp, kNothing, &look_at_with_up, VM_SE_WRITES_HOST },
      { transform_device::MOVE,               "move",               kMove, kNothing, &move, VM_SE_WRITES_HOST },
      { transform_device::TURN,               "turn",               kTurn, kNothing, &turn, VM_SE_WRITES_HOST },
    };
    // clang-format on

  }  // namespace

  std::span<const function_descriptor> transform_device::functions() const {
    return kFunctions;
  }

}  // namespace other
