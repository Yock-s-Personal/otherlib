/**
 * \file vm/devices/scene_device.cpp
 **/
#include "vm/devices/scene_device.hpp"

#include <filesystem>

#include "core/profiler.hpp"

#include "driver/driver.hpp"
#include "driver/systems/scene_system.hpp"
#include "vm/device_utils.hpp"
#include "vm/other_device.hpp"
#include "vm/vm_error.hpp"

namespace other {
  namespace {

    constexpr type_descriptor kLoadSceneParams[] = {
      { VM_TYPE_PTR, "path-ptr" },
      { VM_TYPE_U64, "path-len" },
    };
    constexpr type_descriptor kGetActiveSceneIdParams[] = {
      { VM_TYPE_VOID, "void" }
    };
    constexpr type_descriptor kObjectManipParams[] = {
      { VM_TYPE_PTR, "name-ptr" },
      { VM_TYPE_U64, "name-len" },
    };
    constexpr type_descriptor kGetSceneIdFromNameParams[] = {
      { VM_TYPE_PTR, "name-ptr" },
      { VM_TYPE_U64, "name-len" }
    };
    constexpr type_descriptor kChangeParams[] = {
      { VM_TYPE_PTR, "scene-ptr" },
      { VM_TYPE_U64, "scene-len" }
    };
    constexpr type_descriptor kFollowParams[] = {
      { VM_TYPE_PTR, "from-ptr" },
      { VM_TYPE_U64, "from-len" },
      { VM_TYPE_PTR, "to-ptr" },
      { VM_TYPE_U64, "to-len" }
    };
    constexpr type_descriptor kVoidRet = { VM_TYPE_VOID, "void" };
    constexpr type_descriptor kU64Ret = { VM_TYPE_U64, "value" };

    constexpr function_descriptor kFunctions[] = {
      { scene_device::LOAD_SCENE, "load_scene", kLoadSceneParams, kU64Ret, VM_SE_WRITES_HOST | VM_SE_MAY_BLOCK },
      { scene_device::GET_ACTIVE_SCENE_ID, "get_active_scene_id", kGetActiveSceneIdParams, kU64Ret, VM_SE_PURE },
      { scene_device::FIND_OBJECT, "find_object", kObjectManipParams, kU64Ret, VM_SE_WRITES_HOST },
      { scene_device::CREATE_OBJECT, "create_object", kObjectManipParams, kU64Ret, VM_SE_WRITES_HOST },
      { scene_device::DESTROY_OBJECT, "destroy_object", kObjectManipParams, kU64Ret, VM_SE_WRITES_HOST },
      { scene_device::SET_OBJECT_VISIBLE, "set_object_visible", kObjectManipParams, kU64Ret, VM_SE_WRITES_HOST },
      { scene_device::GET_SCENE_ID, "get_scene_id", kGetSceneIdFromNameParams, kU64Ret, VM_SE_PURE },
      { scene_device::CHANGE, "change", kChangeParams, kU64Ret, VM_SE_WRITES_HOST },
      { scene_device::FOLLOW, "follow", kFollowParams, kU64Ret, VM_SE_WRITES_HOST },
      { scene_device::LOAD, "load", kChangeParams, kU64Ret, VM_SE_WRITES_HOST },
      { scene_device::STATE, "state", kChangeParams, kU64Ret, VM_SE_READS_HOST },
    };

    constexpr enum_value_descriptor kSceneStates[] = {
      { "NOT_LOADED", static_cast<uint64_t>(scene_load_state::NOT_LOADED) },
      { "LOADING", static_cast<uint64_t>(scene_load_state::LOADING) },
      { "LOADED", static_cast<uint64_t>(scene_load_state::LOADED) },
      { "UNLOADING", static_cast<uint64_t>(scene_load_state::UNLOADING) },
      { "FAILED", static_cast<uint64_t>(scene_load_state::FAILED) },
      { "UNKNOWN", static_cast<uint64_t>(scene_load_state::UNKNOWN) },
    };
    constexpr enum_descriptor kEnums[] = {
      { "SceneState", kSceneStates },
    };

    /// 1 when the change was taken. a refusal, which the scene system says in the log,
    ///  leaves 0 and a status that makes '&&' skip what follows
    void answer_change(other_command_device* device, scene_change_answer answer) {
      const bool accepted = answer == scene_change_answer::ACCEPTED;
      device->write_return_register(accepted ? 1 : 0);
      if (!accepted) {
        device->write_flag_register(vm_error::VM_BAD_ARGUMENT);
      }
    }

  }  // namespace

  std::span<const function_descriptor> scene_device::functions() const {
    return kFunctions;
  }

  std::span<const enum_descriptor> scene_device::enums() const {
    return kEnums;
  }

  void scene_device::dispatch(uint8_t function_id, other_command_device* device) {
    OTHER_ASSERT(device != nullptr, "device must not be null");
    PROFILE_SECTION("scene_device::dispatch");
    switch (function_id) {
      case scene_device::LOAD_SCENE: {
        std::string path = detail::read_device_string(device, vm_register_idx::VM_R0, vm_register_idx::VM_R1);
        if (device->read_flag_register() != VM_OK) {
          return;
        }

        auto& kernel = device->host_driver->get_kernel();
        kernel.get_core_system<scene_system>().add_scene_to_scene_graph(path);
      } break;
      case scene_device::GET_ACTIVE_SCENE_ID: {
        auto& kernel = device->host_driver->get_kernel();
        device->write_return_register(kernel.get_core_system<scene_system>().active_scene_id());
      } break;
      case scene_device::FIND_OBJECT: {
        std::string object_name = detail::read_device_string(device, vm_register_idx::VM_R0, vm_register_idx::VM_R1);
        if (device->read_flag_register() != VM_OK) {
          return;
        }

        auto& kernel = device->host_driver->get_kernel();
        auto& scene_sys = kernel.get_core_system<scene_system>();
        auto* active_scene = scene_sys.get_active_scene();
        if (active_scene == nullptr) {
          device->write_return_register(0);
        } else {
          auto* obj = active_scene->find_object(object_name);
          if (obj == nullptr) {
            device->write_return_register(0);
          } else {
            device->write_return_register(obj->id);
          }
        }
      } break;
      case scene_device::CREATE_OBJECT: {
        std::string object_name = detail::read_device_string(device, vm_register_idx::VM_R0, vm_register_idx::VM_R1);
        if (device->read_flag_register() != VM_OK) {
          return;
        }

        auto& kernel = device->host_driver->get_kernel();
        auto& scene_sys = kernel.get_core_system<scene_system>();
        auto* active_scene = scene_sys.get_active_scene();
        if (active_scene == nullptr) {
          device->write_return_register(0);
        } else {
          scene_object& obj = active_scene->create_object(object_name);
          device->write_return_register(obj.id);
        }
      } break;
      case scene_device::DESTROY_OBJECT: {
        std::string object_name = detail::read_device_string(device, vm_register_idx::VM_R0, vm_register_idx::VM_R1);
        if (device->read_flag_register() != VM_OK) {
          return;
        }

        auto& kernel = device->host_driver->get_kernel();
        auto& scene_sys = kernel.get_core_system<scene_system>();
        auto* active_scene = scene_sys.get_active_scene();
        if (active_scene == nullptr) {
          device->write_return_register(0);
        } else {
          auto* obj = active_scene->find_object(object_name);
          if (obj == nullptr) {
            device->write_return_register(0);
          } else {
            active_scene->destroy_object(obj->id);
            device->write_return_register(1);
          }
        }
      } break;
      case scene_device::SET_OBJECT_VISIBLE: {
        std::string object_name = detail::read_device_string(device, vm_register_idx::VM_R0, vm_register_idx::VM_R1);
        if (device->read_flag_register() != VM_OK) {
          return;
        }

        bool visible = device->read_register_as<bool>(vm_register_idx::VM_R2);
        auto& kernel = device->host_driver->get_kernel();
        auto& scene_sys = kernel.get_core_system<scene_system>();
        auto* active_scene = scene_sys.get_active_scene();
        if (active_scene == nullptr) {
          device->write_return_register(0);
        } else {
          auto* obj = active_scene->find_object(object_name);
          if (obj == nullptr) {
            device->write_return_register(0);
          } else {
            active_scene->set_object_visible(obj->id, visible);
            device->write_return_register(1);
          }
        }
      } break;
      case scene_device::GET_SCENE_ID: {
        std::string scene_name = detail::read_device_string(device, vm_register_idx::VM_R0, vm_register_idx::VM_R1);
        if (device->read_flag_register() != VM_OK) {
          return;
        }

        auto& kernel = device->host_driver->get_kernel();
        device->write_return_register(kernel.get_core_system<scene_system>().id_of_project_scene(scene_name));
      } break;
      case scene_device::CHANGE: {
        const std::string scene_name = detail::read_device_string(device, vm_register_idx::VM_R0, vm_register_idx::VM_R1);
        if (device->read_flag_register() != VM_OK) {
          return;
        }

        auto& kernel = device->host_driver->get_kernel();
        answer_change(device, kernel.get_core_system<scene_system>().request_scene_change(scene_name));
      } break;
      case scene_device::FOLLOW: {
        const std::string from = detail::read_device_string(device, vm_register_idx::VM_R0, vm_register_idx::VM_R1);
        if (device->read_flag_register() != VM_OK) {
          return;
        }
        const std::string to = detail::read_device_string(device, vm_register_idx::VM_R2, vm_register_idx::VM_R3);
        if (device->read_flag_register() != VM_OK) {
          return;
        }

        auto& kernel = device->host_driver->get_kernel();
        answer_change(device, kernel.get_core_system<scene_system>().request_scene_change_along(from, to));
      } break;
      case scene_device::LOAD: {
        const std::string scene_name = detail::read_device_string(device, vm_register_idx::VM_R0, vm_register_idx::VM_R1);
        if (device->read_flag_register() != VM_OK) {
          return;
        }

        auto& kernel = device->host_driver->get_kernel();
        const bool taken = kernel.get_core_system<scene_system>().request_scene_load(scene_name);
        device->write_return_register(taken ? 1 : 0);
        if (!taken) {
          device->write_flag_register(vm_error::VM_BAD_ARGUMENT);
        }
      } break;
      case scene_device::STATE: {
        const std::string scene_name = detail::read_device_string(device, vm_register_idx::VM_R0, vm_register_idx::VM_R1);
        if (device->read_flag_register() != VM_OK) {
          return;
        }

        auto& kernel = device->host_driver->get_kernel();
        device->write_return_register(static_cast<uint64_t>(kernel.get_core_system<scene_system>().load_state_of(scene_name)));
      } break;
      default:
        OTHER_ASSERT(false, "Unknown function id");
    }
  }

}  // namespace other