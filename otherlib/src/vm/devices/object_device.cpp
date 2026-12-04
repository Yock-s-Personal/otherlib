/**
 * \file vm/devices/object_device.cpp
 **/
#include "vm/devices/object_device.hpp"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "core/logger.hpp"
#include "core/profiler.hpp"

#include "scene/scene.hpp"

#include "scripting/component_reach.hpp"
#include "scripting/other_abi.hpp"
#include "scripting/script_messages.hpp"
#include "vm/device_utils.hpp"
#include "vm/vm_error.hpp"

namespace other {
  namespace {

    using dk = device_value_kind;

    scene* scene_or_fail(device_call& call) {
      scene* active = abi::oe_scene_or_none();
      if (active == nullptr) {
        call.fail(VM_NO_ACTIVE_SCENE);
      }
      return active;
    }

    /// the scene, when the value at the index is an object of it. none, with why in the
    ///  call's status, when there is no scene or no such object
    scene* scene_with_object(device_call& call, const size_t index = 0) {
      scene* active = scene_or_fail(call);
      if (active == nullptr) {
        return nullptr;
      }
      if (!active->has_object(call.id(index))) {
        CORE_LOG_ERROR("[VM] object {} was asked for, and the scene has no such object", call.id(index));
        call.fail(VM_STALE_HANDLE);
        return nullptr;
      }
      return active;
    }

    /// the component a row names, as a script writes it: "physics". none, and why in the
    ///  log, for a name no component has
    const component_binding_descriptor* component_named(device_call& call, const size_t index) {
      const component_binding_descriptor* described = component_reach::find_component(call.text(index));
      if (described == nullptr) {
        CORE_LOG_ERROR("[VM] there is no component '{}'", call.text(index));
        call.fail(VM_BAD_ARGUMENT);
      }
      return described;
    }

    ostd::vector<natural_t> objects_with_tag(const scene& in, const std::string_view tag) {
      ostd::vector<natural_t> found = {};
      for (const natural_t id : in.get_all_object_ids()) {
        if (in.object_has_tag(id, tag)) {
          found.push_back(id);
        }
      }
      return found;
    }

    void exists(command_device&, device_call& call) {
      const scene* active = abi::oe_scene_or_none();
      call.give_boolean(active != nullptr && call.id(0) != 0 && active->has_object(call.id(0)));
    }

    void name(command_device&, device_call& call) {
      call.give_text({});
      if (const scene* in = scene_with_object(call); in != nullptr) {
        call.give_text(in->get_object(call.id(0)).name);
      }
    }

    void set_name(command_device&, device_call& call) {
      scene* in = scene_with_object(call);
      if (in == nullptr) {
        return;
      }
      if (call.text(1).empty()) {
        CORE_LOG_ERROR("[VM] '{}' was given no name: an object has one", in->get_object(call.id(0)).name);
        call.fail(VM_BAD_ARGUMENT);
        return;
      }
      in->rename_object(call.id(0), call.text(1));
    }

    void has_tag(command_device&, device_call& call) {
      call.give_boolean(false);
      if (const scene* in = scene_with_object(call); in != nullptr) {
        call.give_boolean(in->object_has_tag(call.id(0), call.text(1)));
      }
    }

    void add_tag(command_device&, device_call& call) {
      /// refused by the tag's own rule: the scene says why in the log
      if (scene* in = scene_with_object(call); in != nullptr && !in->add_object_tag(call.id(0), call.text(1))) {
        call.fail(VM_BAD_ARGUMENT);
      }
    }

    void remove_tag(command_device&, device_call& call) {
      if (scene* in = scene_with_object(call); in != nullptr) {
        in->remove_object_tag(call.id(0), call.text(1));
      }
    }

    /// no object for one at the top of the scene
    void parent(command_device&, device_call& call) {
      call.give_object(0);
      if (scene* in = scene_with_object(call); in != nullptr) {
        const scene_object* above = in->get_parent(call.id(0));
        call.give_object(above != nullptr && above != &in->root_object() ? above->id : 0);
      }
    }

    void set_parent(command_device&, device_call& call) {
      scene* in = scene_with_object(call);
      if (in == nullptr || scene_with_object(call, 1) == nullptr) {
        return;
      }
      const scene_object* above = in->get_parent(call.id(0));
      if (above != nullptr && above->id == call.id(1)) {
        return;
      }
      if (!in->reparent_object(call.id(0), call.id(1))) {
        CORE_LOG_ERROR("[VM] '{}' was not put under '{}': it is the scene's root, or itself, or one of what is under it", in->get_object(call.id(0)).name,
                       in->get_object(call.id(1)).name);
        call.fail(VM_BAD_ARGUMENT);
      }
    }

    void unparent(command_device&, device_call& call) {
      scene* in = scene_with_object(call);
      if (in == nullptr) {
        return;
      }
      const natural_t top = in->root_object().id;
      const scene_object* above = in->get_parent(call.id(0));
      if (call.id(0) == top) {
        call.fail(VM_BAD_ARGUMENT);
        return;
      }
      if (above != nullptr && above->id != top) {
        in->reparent_object(call.id(0), top);
      }
    }

    void children(command_device&, device_call& call) {
      call.give_objects({});
      if (const scene* in = scene_with_object(call); in != nullptr) {
        call.give_objects(in->get_children_ids(call.id(0)));
      }
    }

    void child_count(command_device&, device_call& call) {
      call.give_integer(0);
      if (const scene* in = scene_with_object(call); in != nullptr) {
        call.give_integer(static_cast<int64_t>(in->get_children_ids(call.id(0)).size()));
      }
    }

    /// counted from 0. no object for a number past the last
    void child(command_device&, device_call& call) {
      call.give_object(0);
      if (const scene* in = scene_with_object(call); in != nullptr) {
        const ostd::vector<natural_t> under = in->get_children_ids(call.id(0));
        const int64_t index = call.integer(1);
        if (index >= 0 && static_cast<size_t>(index) < under.size()) {
          call.give_object(under[static_cast<size_t>(index)]);
        }
      }
    }

    void with_tag(command_device&, device_call& call) {
      call.give_objects({});
      if (const scene* in = scene_or_fail(call); in != nullptr) {
        call.give_objects(objects_with_tag(*in, call.text(0)));
      }
    }

    void with_tag_count(command_device&, device_call& call) {
      call.give_integer(0);
      if (const scene* in = scene_or_fail(call); in != nullptr) {
        call.give_integer(static_cast<int64_t>(objects_with_tag(*in, call.text(0)).size()));
      }
    }

    void with_tag_at(command_device&, device_call& call) {
      call.give_object(0);
      if (const scene* in = scene_or_fail(call); in != nullptr) {
        const ostd::vector<natural_t> found = objects_with_tag(*in, call.text(0));
        const int64_t index = call.integer(1);
        if (index >= 0 && static_cast<size_t>(index) < found.size()) {
          call.give_object(found[static_cast<size_t>(index)]);
        }
      }
    }

    void active(command_device&, device_call& call) {
      call.give_boolean(false);
      if (const scene* in = scene_with_object(call); in != nullptr) {
        call.give_boolean(in->is_active(call.id(0)));
      }
    }

    void set_active(command_device&, device_call& call) {
      scene* in = scene_with_object(call);
      if (in == nullptr) {
        return;
      }
      if (call.id(0) == in->root_object().id) {
        call.fail(VM_BAD_ARGUMENT);
      }
      in->set_object_active(call.id(0), call.boolean(1));
    }

    void active_in_scene(command_device&, device_call& call) {
      call.give_boolean(false);
      if (const scene* in = scene_with_object(call); in != nullptr) {
        call.give_boolean(in->is_active_in_scene(call.id(0)));
      }
    }

    void visible(command_device&, device_call& call) {
      call.give_boolean(false);
      if (const scene* in = scene_with_object(call); in != nullptr) {
        call.give_boolean(in->is_visible(call.id(0)));
      }
    }

    void set_visible(command_device&, device_call& call) {
      if (scene* in = scene_with_object(call); in != nullptr) {
        in->set_object_visible(call.id(0), call.boolean(1));
      }
    }

    void has_component(command_device&, device_call& call) {
      call.give_boolean(false);
      if (scene_with_object(call) == nullptr) {
        return;
      }
      if (const component_binding_descriptor* described = component_named(call, 1); described != nullptr) {
        call.give_boolean(abi::oe_has_component(call.id(0), described->component_id));
      }
    }

    /// the two below go by the road a C# script's AddComponent and RemoveComponent do:
    ///  what a component needs comes with it, and one that is needed stays
    void add_component(command_device&, device_call& call) {
      if (scene_with_object(call) == nullptr) {
        return;
      }
      const component_binding_descriptor* described = component_named(call, 1);
      if (described != nullptr && !abi::oe_has_component(call.id(0), described->component_id) && !abi::oe_add_component(call.id(0), described->component_id)) {
        CORE_LOG_ERROR("[VM] a '{}' could not be added to object {}", described->name, call.id(0));
        call.fail(VM_BAD_ARGUMENT);
      }
    }

    void remove_component(command_device&, device_call& call) {
      if (scene_with_object(call) == nullptr) {
        return;
      }
      const component_binding_descriptor* described = component_named(call, 1);
      if (described != nullptr && !abi::oe_remove_component(call.id(0), described->component_id)) {
        call.fail(VM_BAD_ARGUMENT);
      }
    }

    void destroy(command_device&, device_call& call) {
      scene* in = scene_with_object(call);
      if (in == nullptr) {
        return;
      }
      if (call.id(0) == in->root_object().id) {
        CORE_LOG_ERROR("[VM] a scene's root is not destroyed");
        call.fail(VM_BAD_ARGUMENT);
        return;
      }
      in->destroy_object(call.id(0));
    }

    void lay_down(device_call& call, scene& in, scene_object* under) {
      PROFILE_SECTION("object_device::instantiate");
      const float* at = call.arguments[1].components;
      const float* turn = call.arguments[2].components;
      const scene::placement placed = { .position = { at[0], at[1], at[2] }, .rotation = glm::quat{ turn[3], turn[0], turn[1], turn[2] } };
      const scene_object* top = in.instantiate_prefab(std::string{ call.text(0) }, under, &placed);
      if (top == nullptr) {
        call.fail(VM_BAD_ARGUMENT);
        return;
      }
      call.give_object(top->id);
    }

    void instantiate(command_device&, device_call& call) {
      call.give_object(0);
      if (scene* in = scene_or_fail(call); in != nullptr) {
        lay_down(call, *in, nullptr);
      }
    }

    void instantiate_under(command_device&, device_call& call) {
      call.give_object(0);
      if (scene* in = scene_with_object(call, 3); in != nullptr) {
        lay_down(call, *in, in->find_object(call.id(3)));
      }
    }

    void duplicate(command_device&, device_call& call) {
      call.give_object(0);
      scene* in = scene_with_object(call);
      if (in == nullptr) {
        return;
      }
      const scene_object* copy = in->duplicate_object(call.id(0));
      if (copy == nullptr) {
        call.fail(VM_BAD_ARGUMENT);
        return;
      }
      call.give_object(copy->id);
    }

    /// how many of the object's scripts took it. the value sent is the third a row is
    ///  given, when it is given one
    void send_message(command_device&, device_call& call) {
      call.give_integer(0);
      if (scene_with_object(call) == nullptr) {
        return;
      }
      const value sent = call.arguments.size() > 2 ? detail::device_value_as_value(call.arguments[2]) : value{};
      const opt<size_t> took = script_messages::send(call.id(0), call.text(1), sent);
      if (!took.has_value()) {
        CORE_LOG_ERROR("[VM] a message with no name was sent to object {}", call.id(0));
        call.fail(VM_BAD_ARGUMENT);
        return;
      }
      call.give_integer(static_cast<int64_t>(*took));
    }

    constexpr value_descriptor kNothing = { dk::NOTHING, "nothing" };
    constexpr value_descriptor kYes = { dk::BOOLEAN, "yes" };
    constexpr value_descriptor kAnObject = { dk::OBJECT, "object" };
    constexpr value_descriptor kObjects = { dk::OBJECT_LIST, "objects" };
    constexpr value_descriptor kCount = { dk::INTEGER, "count" };
    constexpr value_descriptor kObject[] = { { dk::OBJECT, "object" } };
    constexpr value_descriptor kObjectName[] = { { dk::OBJECT, "object" }, { dk::TEXT, "name" } };
    constexpr value_descriptor kObjectTag[] = { { dk::OBJECT, "object" }, { dk::TEXT, "tag" } };
    constexpr value_descriptor kObjectParent[] = { { dk::OBJECT, "object" }, { dk::OBJECT, "parent" } };
    constexpr value_descriptor kObjectIndex[] = { { dk::OBJECT, "object" }, { dk::INTEGER, "index" } };
    constexpr value_descriptor kTag[] = { { dk::TEXT, "tag" } };
    constexpr value_descriptor kTagIndex[] = { { dk::TEXT, "tag" }, { dk::INTEGER, "index" } };
    constexpr value_descriptor kObjectActive[] = { { dk::OBJECT, "object" }, { dk::BOOLEAN, "active" } };
    constexpr value_descriptor kObjectVisible[] = { { dk::OBJECT, "object" }, { dk::BOOLEAN, "visible" } };
    constexpr value_descriptor kObjectComponent[] = { { dk::OBJECT, "object" }, { dk::TEXT, "component" } };
    constexpr value_descriptor kPrefabPlaced[] = { { dk::TEXT, "prefab" }, { dk::VEC3, "position" }, { dk::QUAT, "rotation" } };
    constexpr value_descriptor kPrefabPlacedUnder[] = { { dk::TEXT, "prefab" }, { dk::VEC3, "position" }, { dk::QUAT, "rotation" }, { dk::OBJECT, "parent" } };
    constexpr value_descriptor kTook = { dk::INTEGER, "took" };
    constexpr value_descriptor kMessage[] = { { dk::OBJECT, "object" }, { dk::TEXT, "message" } };
    constexpr value_descriptor kMessageInt[] = { { dk::OBJECT, "object" }, { dk::TEXT, "message" }, { dk::INTEGER, "value" } };
    constexpr value_descriptor kMessageFloat[] = { { dk::OBJECT, "object" }, { dk::TEXT, "message" }, { dk::DECIMAL, "value" } };
    constexpr value_descriptor kMessageBool[] = { { dk::OBJECT, "object" }, { dk::TEXT, "message" }, { dk::BOOLEAN, "value" } };
    constexpr value_descriptor kMessageText[] = { { dk::OBJECT, "object" }, { dk::TEXT, "message" }, { dk::TEXT, "value" } };
    constexpr value_descriptor kMessageVec2[] = { { dk::OBJECT, "object" }, { dk::TEXT, "message" }, { dk::VEC2, "value" } };
    constexpr value_descriptor kMessageVec3[] = { { dk::OBJECT, "object" }, { dk::TEXT, "message" }, { dk::VEC3, "value" } };
    constexpr value_descriptor kMessageVec4[] = { { dk::OBJECT, "object" }, { dk::TEXT, "message" }, { dk::VEC4, "value" } };
    constexpr value_descriptor kMessageQuat[] = { { dk::OBJECT, "object" }, { dk::TEXT, "message" }, { dk::QUAT, "value" } };
    constexpr value_descriptor kMessageObject[] = { { dk::OBJECT, "object" }, { dk::TEXT, "message" }, { dk::OBJECT, "value" } };

    // clang-format off
    constexpr function_descriptor kFunctions[] = {
      { object_device::EXISTS,            "exists",            kObject, kYes, &exists, VM_SE_READS_HOST },
      { object_device::NAME,              "name",              kObject, { dk::TEXT, "name" }, &name, VM_SE_READS_HOST },
      { object_device::SET_NAME,          "set_name",          kObjectName, kNothing, &set_name, VM_SE_WRITES_HOST },
      { object_device::HAS_TAG,           "has_tag",           kObjectTag, kYes, &has_tag, VM_SE_READS_HOST },
      { object_device::ADD_TAG,           "add_tag",           kObjectTag, kNothing, &add_tag, VM_SE_WRITES_HOST },
      { object_device::REMOVE_TAG,        "remove_tag",        kObjectTag, kNothing, &remove_tag, VM_SE_WRITES_HOST },
      { object_device::PARENT,            "parent",            kObject, kAnObject, &parent, VM_SE_READS_HOST },
      { object_device::SET_PARENT,        "set_parent",        kObjectParent, kNothing, &set_parent, VM_SE_WRITES_HOST },
      { object_device::UNPARENT,          "unparent",          kObject, kNothing, &unparent, VM_SE_WRITES_HOST },
      { object_device::CHILDREN,          "children",          kObject, kObjects, &children, VM_SE_READS_HOST },
      { object_device::CHILD_COUNT,       "child_count",       kObject, kCount, &child_count, VM_SE_READS_HOST },
      { object_device::CHILD,             "child",             kObjectIndex, kAnObject, &child, VM_SE_READS_HOST },
      { object_device::WITH_TAG,          "with_tag",          kTag, kObjects, &with_tag, VM_SE_READS_HOST },
      { object_device::WITH_TAG_COUNT,    "with_tag_count",    kTag, kCount, &with_tag_count, VM_SE_READS_HOST },
      { object_device::WITH_TAG_AT,       "with_tag_at",       kTagIndex, kAnObject, &with_tag_at, VM_SE_READS_HOST },
      { object_device::ACTIVE,            "active",            kObject, kYes, &active, VM_SE_READS_HOST },
      { object_device::SET_ACTIVE,        "set_active",        kObjectActive, kNothing, &set_active, VM_SE_WRITES_HOST },
      { object_device::ACTIVE_IN_SCENE,   "active_in_scene",   kObject, kYes, &active_in_scene, VM_SE_READS_HOST },
      { object_device::VISIBLE,           "visible",           kObject, kYes, &visible, VM_SE_READS_HOST },
      { object_device::SET_VISIBLE,       "set_visible",       kObjectVisible, kNothing, &set_visible, VM_SE_WRITES_HOST },
      { object_device::HAS_COMPONENT,     "has_component",     kObjectComponent, kYes, &has_component, VM_SE_READS_HOST },
      { object_device::ADD_COMPONENT,     "add_component",     kObjectComponent, kNothing, &add_component, VM_SE_WRITES_HOST },
      { object_device::REMOVE_COMPONENT,  "remove_component",  kObjectComponent, kNothing, &remove_component, VM_SE_WRITES_HOST },
      { object_device::DESTROY,           "destroy",           kObject, kNothing, &destroy, VM_SE_WRITES_HOST },
      { object_device::INSTANTIATE,       "instantiate",       kPrefabPlaced, kAnObject, &instantiate, VM_SE_WRITES_HOST | VM_SE_MAY_BLOCK },
      { object_device::INSTANTIATE_UNDER, "instantiate_under", kPrefabPlacedUnder, kAnObject, &instantiate_under, VM_SE_WRITES_HOST | VM_SE_MAY_BLOCK },
      { object_device::DUPLICATE,         "duplicate",         kObject, kAnObject, &duplicate, VM_SE_WRITES_HOST },
      { object_device::SEND_MESSAGE,        "send_message",        kMessage,       kTook, &send_message, VM_SE_ANYTHING_POSSIBLE },
      { object_device::SEND_MESSAGE_INT,    "send_message_int",    kMessageInt,    kTook, &send_message, VM_SE_ANYTHING_POSSIBLE },
      { object_device::SEND_MESSAGE_FLOAT,  "send_message_float",  kMessageFloat,  kTook, &send_message, VM_SE_ANYTHING_POSSIBLE },
      { object_device::SEND_MESSAGE_BOOL,   "send_message_bool",   kMessageBool,   kTook, &send_message, VM_SE_ANYTHING_POSSIBLE },
      { object_device::SEND_MESSAGE_TEXT,   "send_message_text",   kMessageText,   kTook, &send_message, VM_SE_ANYTHING_POSSIBLE },
      { object_device::SEND_MESSAGE_VEC2,   "send_message_vec2",   kMessageVec2,   kTook, &send_message, VM_SE_ANYTHING_POSSIBLE },
      { object_device::SEND_MESSAGE_VEC3,   "send_message_vec3",   kMessageVec3,   kTook, &send_message, VM_SE_ANYTHING_POSSIBLE },
      { object_device::SEND_MESSAGE_VEC4,   "send_message_vec4",   kMessageVec4,   kTook, &send_message, VM_SE_ANYTHING_POSSIBLE },
      { object_device::SEND_MESSAGE_QUAT,   "send_message_quat",   kMessageQuat,   kTook, &send_message, VM_SE_ANYTHING_POSSIBLE },
      { object_device::SEND_MESSAGE_OBJECT, "send_message_object", kMessageObject, kTook, &send_message, VM_SE_ANYTHING_POSSIBLE },
    };
    // clang-format on

  }  // namespace

  std::span<const function_descriptor> object_device::functions() const {
    return kFunctions;
  }

}  // namespace other
