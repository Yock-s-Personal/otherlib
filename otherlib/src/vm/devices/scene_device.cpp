/**
 * \file vm/devices/scene_device.cpp
 **/
#include "vm/devices/scene_device.hpp"

#include "core/profiler.hpp"

#include "driver/driver.hpp"
#include "driver/systems/scene_system.hpp"
#include "vm/vm_error.hpp"

namespace other {
  namespace {

    scene_system& scenes_of(device_call& call) {
      return call.host->get_kernel().get_core_system<scene_system>();
    }

    /// the object of that name in the active scene. none when there is no such scene or object
    scene_object* find_in_active_scene(device_call& call, const std::string_view name) {
      scene* active = scenes_of(call).get_active_scene();
      return active == nullptr ? nullptr : active->find_object(name);
    }

    /// yes when the change was taken. a refusal, which the scene system says in the log,
    ///  gives no and a status that makes '&&' skip what follows
    void answer_request(device_call& call, const bool taken) {
      call.give_boolean(taken);
      if (!taken) {
        call.fail(VM_BAD_ARGUMENT);
      }
    }

    void load_scene(command_device&, device_call& call) {
      scenes_of(call).add_scene_to_scene_graph(call.text(0));
    }

    void get_active_scene_id(command_device&, device_call& call) {
      call.give_integer(static_cast<int64_t>(scenes_of(call).active_scene_id()));
    }

    void find_object(command_device&, device_call& call) {
      const scene_object* object = find_in_active_scene(call, call.text(0));
      call.give_object(object == nullptr ? 0 : object->id);
    }

    void create_object(command_device&, device_call& call) {
      scene* active = scenes_of(call).get_active_scene();
      call.give_object(active == nullptr ? 0 : active->create_object(std::string{ call.text(0) }).id);
    }

    void destroy_object(command_device&, device_call& call) {
      const scene_object* object = find_in_active_scene(call, call.text(0));
      if (object != nullptr) {
        scenes_of(call).get_active_scene()->destroy_object(object->id);
      }
      call.give_boolean(object != nullptr);
    }

    void set_object_visible(command_device&, device_call& call) {
      const scene_object* object = find_in_active_scene(call, call.text(0));
      if (object != nullptr) {
        scenes_of(call).get_active_scene()->set_object_visible(object->id, call.boolean(1));
      }
      call.give_boolean(object != nullptr);
    }

    void get_scene_id(command_device&, device_call& call) {
      call.give_integer(static_cast<int64_t>(scenes_of(call).id_of_project_scene(call.text(0))));
    }

    void change(command_device&, device_call& call) {
      answer_request(call, scenes_of(call).request_scene_change(call.text(0)) == scene_change_answer::ACCEPTED);
    }

    void follow(command_device&, device_call& call) {
      answer_request(call, scenes_of(call).request_scene_change_along(call.text(0), call.text(1)) == scene_change_answer::ACCEPTED);
    }

    void load(command_device&, device_call& call) {
      answer_request(call, scenes_of(call).request_scene_load(call.text(0)));
    }

    void state(command_device&, device_call& call) {
      call.give_integer(static_cast<int64_t>(scenes_of(call).load_state_of(call.text(0))));
    }

    constexpr value_descriptor kPathParams[] = {
      { device_value_kind::TEXT, "path" },
    };
    constexpr value_descriptor kObjectNameParams[] = {
      { device_value_kind::TEXT, "name" },
    };
    constexpr value_descriptor kSetVisibleParams[] = {
      { device_value_kind::TEXT, "name" },
      { device_value_kind::BOOLEAN, "visible" },
    };
    constexpr value_descriptor kSceneParams[] = {
      { device_value_kind::TEXT, "scene" },
    };
    constexpr value_descriptor kFollowParams[] = {
      { device_value_kind::TEXT, "from" },
      { device_value_kind::TEXT, "to" },
    };
    constexpr value_descriptor kNothing = { device_value_kind::NOTHING, "nothing" };
    constexpr value_descriptor kSceneId = { device_value_kind::INTEGER, "scene-id" };
    constexpr value_descriptor kObject = { device_value_kind::OBJECT, "object" };
    constexpr value_descriptor kDone = { device_value_kind::BOOLEAN, "done" };
    constexpr value_descriptor kTaken = { device_value_kind::BOOLEAN, "taken" };
    constexpr value_descriptor kState = { device_value_kind::INTEGER, "state", "SceneState" };

    constexpr function_descriptor kFunctions[] = {
      { scene_device::LOAD_SCENE, "load_scene", kPathParams, kNothing, &load_scene, VM_SE_WRITES_HOST | VM_SE_MAY_BLOCK },
      { scene_device::GET_ACTIVE_SCENE_ID, "get_active_scene_id", {}, kSceneId, &get_active_scene_id, VM_SE_PURE },
      { scene_device::FIND_OBJECT, "find_object", kObjectNameParams, kObject, &find_object, VM_SE_WRITES_HOST },
      { scene_device::CREATE_OBJECT, "create_object", kObjectNameParams, kObject, &create_object, VM_SE_WRITES_HOST },
      { scene_device::DESTROY_OBJECT, "destroy_object", kObjectNameParams, kDone, &destroy_object, VM_SE_WRITES_HOST },
      { scene_device::SET_OBJECT_VISIBLE, "set_object_visible", kSetVisibleParams, kDone, &set_object_visible, VM_SE_WRITES_HOST },
      { scene_device::GET_SCENE_ID, "get_scene_id", kSceneParams, kSceneId, &get_scene_id, VM_SE_PURE },
      { scene_device::CHANGE, "change", kSceneParams, kTaken, &change, VM_SE_WRITES_HOST },
      { scene_device::FOLLOW, "follow", kFollowParams, kTaken, &follow, VM_SE_WRITES_HOST },
      { scene_device::LOAD, "load", kSceneParams, kTaken, &load, VM_SE_WRITES_HOST },
      { scene_device::STATE, "state", kSceneParams, kState, &state, VM_SE_READS_HOST },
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

  }  // namespace

  bool scene_device::serves(driver* host) const {
    return host != nullptr && host->get_kernel().has_core_system<scene_system>();
  }

  std::span<const function_descriptor> scene_device::functions() const {
    return kFunctions;
  }

  std::span<const enum_descriptor> scene_device::enums() const {
    return kEnums;
  }

}  // namespace other
