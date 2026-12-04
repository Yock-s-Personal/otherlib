/**
 * \file vm/devices/component_device.cpp
 **/
#include "vm/devices/component_device.hpp"

#include <cstring>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "core/logger.hpp"
#include "core/profiler.hpp"

#include "scene/scene.hpp"

#include "scripting/component_fields.hpp"
#include "scripting/component_reach.hpp"
#include "scripting/other_abi.hpp"
#include "scripting/script_assets.hpp"
#include "vm/vm_error.hpp"

namespace other {
  namespace {

    using field_kind = behavior_field_kind;

    struct reached {
      void* where = nullptr;
      const component_binding_descriptor* component = nullptr;
      const field_binding_descriptor* field = nullptr;
      field_kind kind = field_kind::NONE;
    };

    /// the field a row was asked for, where it is on the object. none when it is not
    ///  there, with why in the log and in the call's status
    opt<reached> reach(device_call& call, const bool to_write) {
      const natural_t object = call.id(0);
      const component_binding_descriptor* component = abi::oe_get_registry().find_component(static_cast<uint64_t>(call.integer(1)));
      const opt<component_reach::field_path> path =
        component != nullptr ? component_reach::find_path(*component, static_cast<uint64_t>(call.integer(2))) : std::nullopt;
      const field_binding_descriptor* field = path.has_value() ? path->field : nullptr;
      if (field == nullptr) {
        CORE_LOG_ERROR("[VM] a field was asked for that no component is described with: component {:#018x}, field {:#018x}", static_cast<uint64_t>(call.integer(1)),
                       static_cast<uint64_t>(call.integer(2)));
        call.fail(VM_BAD_ARGUMENT);
        return std::nullopt;
      }

      scene* active = abi::oe_scene_or_none();
      if (active == nullptr) {
        CORE_LOG_ERROR("[VM] '{}.{}' was asked for with no scene active", component->name, field->name);
        call.fail(VM_NO_ACTIVE_SCENE);
        return std::nullopt;
      }
      if (!active->has_object(object)) {
        CORE_LOG_ERROR("[VM] '{}.{}' was asked for of object {}, and the scene has no such object", component->name, field->name, object);
        call.fail(VM_STALE_HANDLE);
        return std::nullopt;
      }
      void* owner = component->try_get_fn != nullptr ? component->try_get_fn(active, object) : nullptr;
      if (owner == nullptr) {
        CORE_LOG_ERROR("[VM] '{}.{}' was asked for of '{}', which has no '{}'", component->name, field->name, active->get_object(object).name, component->name);
        call.fail(VM_BAD_ARGUMENT);
        return std::nullopt;
      }
      if (to_write && path->read_only) {
        CORE_LOG_ERROR("[VM] '{}.{}' is read and not written", component->name, field->name);
        call.fail(VM_BAD_ARGUMENT);
        return std::nullopt;
      }
      return reached{ .where = static_cast<uint8_t*>(owner) + path->offset, .component = component, .field = field, .kind = component_fields::kind_of(*field) };
    }

    /// the compiler holds a row to its field's kind, so this is a program built against
    ///  other descriptions than the ones here
    void refuse_kind(device_call& call, const reached& at, const std::string_view asked) {
      CORE_LOG_ERROR("[VM] '{}.{}' is not {}", at.component->name, at.field->name, asked);
      call.fail(VM_BAD_ARGUMENT);
    }

    void get_int(command_device&, device_call& call) {
      call.give_integer(0);
      const opt<reached> at = reach(call, false);
      if (!at.has_value()) {
        return;
      }
      switch (at->kind) {
        case field_kind::BOOL: call.give_integer(*static_cast<const bool*>(at->where) ? 1 : 0); break;
        case field_kind::INT32:
        case field_kind::UINT32:
        case field_kind::INT64:
        case field_kind::UINT64:
        case field_kind::ENUM: call.give_integer(component_fields::read_whole(*at->field, at->where)); break;
        case field_kind::OBJECT:
        case field_kind::ASSET: call.give_integer(static_cast<int64_t>(*static_cast<const natural_t*>(at->where))); break;
        default: refuse_kind(call, *at, "a whole number"); break;
      }
    }

    void set_int(command_device&, device_call& call) {
      const opt<reached> at = reach(call, true);
      if (!at.has_value()) {
        return;
      }
      switch (at->kind) {
        case field_kind::BOOL: *static_cast<bool*>(at->where) = call.integer(3) != 0; break;
        case field_kind::INT32:
        case field_kind::UINT32:
        case field_kind::INT64:
        case field_kind::UINT64:
        case field_kind::ENUM: component_fields::store_whole(*at->field, at->where, call.integer(3)); break;
        case field_kind::OBJECT: *static_cast<natural_t*>(at->where) = static_cast<natural_t>(call.integer(3)); break;
        case field_kind::ASSET: {
          /// the compiler knows the value is an asset, and only here what kind of one
          std::string why;
          if (!script_assets::fits(static_cast<natural_t>(call.integer(3)), at->field->asset_kind, &why)) {
            CORE_LOG_ERROR("[VM] '{}.{}' was not set: {}", at->component->name, at->field->name, why);
            call.fail(VM_BAD_ARGUMENT);
            break;
          }
          *static_cast<natural_t*>(at->where) = static_cast<natural_t>(call.integer(3));
        } break;

        default: refuse_kind(call, *at, "a whole number"); break;
      }
    }

    void get_float(command_device&, device_call& call) {
      call.give_decimal(0.0);
      const opt<reached> at = reach(call, false);
      if (!at.has_value()) {
        return;
      }
      switch (at->kind) {
        case field_kind::FLOAT: call.give_decimal(static_cast<double>(*static_cast<const float*>(at->where))); break;
        case field_kind::DOUBLE: call.give_decimal(*static_cast<const double*>(at->where)); break;
        default: refuse_kind(call, *at, "a float"); break;
      }
    }

    void set_float(command_device&, device_call& call) {
      const opt<reached> at = reach(call, true);
      if (!at.has_value()) {
        return;
      }
      switch (at->kind) {
        case field_kind::FLOAT: *static_cast<float*>(at->where) = static_cast<float>(call.decimal(3)); break;
        case field_kind::DOUBLE: *static_cast<double*>(at->where) = call.decimal(3); break;
        default: refuse_kind(call, *at, "a float"); break;
      }
    }

    void get_text(command_device&, device_call& call) {
      call.give_text({});
      const opt<reached> at = reach(call, false);
      if (!at.has_value()) {
        return;
      }
      if (at->kind != field_kind::TEXT) {
        refuse_kind(call, *at, "a text");
        return;
      }
      call.give_text(*static_cast<const std::string*>(at->where));
    }

    void set_text(command_device&, device_call& call) {
      const opt<reached> at = reach(call, true);
      if (!at.has_value()) {
        return;
      }
      if (at->kind != field_kind::TEXT) {
        refuse_kind(call, *at, "a text");
        return;
      }
      static_cast<std::string*>(at->where)->assign(call.text(3));
    }

    /// a vector's numbers are its floats, one after the other
    template <field_kind Kind, device_value_kind Given, size_t Parts>
    void get_vector(command_device&, device_call& call) {
      call.result = { .kind = Given };
      const opt<reached> at = reach(call, false);
      if (!at.has_value()) {
        return;
      }
      if (at->kind != Kind) {
        refuse_kind(call, *at, device_value_kind_name(Given));
        return;
      }
      std::memcpy(call.result.components, at->where, sizeof(float) * Parts);
    }

    template <field_kind Kind, device_value_kind Given, size_t Parts>
    void set_vector(command_device&, device_call& call) {
      const opt<reached> at = reach(call, true);
      if (!at.has_value()) {
        return;
      }
      if (at->kind != Kind) {
        refuse_kind(call, *at, device_value_kind_name(Given));
        return;
      }
      std::memcpy(at->where, call.arguments[3].components, sizeof(float) * Parts);
    }

    /// by its names: where a quaternion keeps w is glm's to say
    void get_quat(command_device&, device_call& call) {
      call.result = { .kind = device_value_kind::QUAT };
      const opt<reached> at = reach(call, false);
      if (!at.has_value()) {
        return;
      }
      if (at->kind != field_kind::QUAT) {
        refuse_kind(call, *at, "a quaternion");
        return;
      }
      const glm::quat& turn = *static_cast<const glm::quat*>(at->where);
      call.result.components[0] = turn.x;
      call.result.components[1] = turn.y;
      call.result.components[2] = turn.z;
      call.result.components[3] = turn.w;
    }

    void set_quat(command_device&, device_call& call) {
      const opt<reached> at = reach(call, true);
      if (!at.has_value()) {
        return;
      }
      if (at->kind != field_kind::QUAT) {
        refuse_kind(call, *at, "a quaternion");
        return;
      }
      const float* parts = call.arguments[3].components;
      *static_cast<glm::quat*>(at->where) = glm::quat{ parts[3], parts[0], parts[1], parts[2] };
    }

    constexpr value_descriptor kNothing = { device_value_kind::NOTHING, "nothing" };

    /// 'field' is the number of the way down to it (component_reach::path_id), which for a
    ///  field of the component's own is the field's id
    constexpr value_descriptor kField[] = {
      { device_value_kind::OBJECT, "object" },
      { device_value_kind::INTEGER, "component" },
      { device_value_kind::INTEGER, "field" },
    };

    /// the same three, and the value the field is given
    template <device_value_kind Kind>
    constexpr value_descriptor kFieldAnd[] = {
      { device_value_kind::OBJECT, "object" },
      { device_value_kind::INTEGER, "component" },
      { device_value_kind::INTEGER, "field" },
      { Kind, "value" },
    };

    using dk = device_value_kind;
    using fk = field_kind;

    /// a program's alone: Lua reaches a component's fields by their names
    // clang-format off
    constexpr function_descriptor kFunctions[] = {
      { component_device::GET_INT,   "get_int",   kField, { dk::INTEGER, "value" }, &get_int,   VM_SE_READS_HOST, true },
      { component_device::GET_FLOAT, "get_float", kField, { dk::DECIMAL, "value" }, &get_float, VM_SE_READS_HOST, true },
      { component_device::GET_TEXT,  "get_text",  kField, { dk::TEXT, "value" },    &get_text,  VM_SE_READS_HOST, true },
      { component_device::GET_VEC2,  "get_vec2",  kField, { dk::VEC2, "value" },    &get_vector<fk::VEC2, dk::VEC2, 2>, VM_SE_READS_HOST, true },
      { component_device::GET_VEC3,  "get_vec3",  kField, { dk::VEC3, "value" },    &get_vector<fk::VEC3, dk::VEC3, 3>, VM_SE_READS_HOST, true },
      { component_device::GET_VEC4,  "get_vec4",  kField, { dk::VEC4, "value" },    &get_vector<fk::VEC4, dk::VEC4, 4>, VM_SE_READS_HOST, true },
      { component_device::GET_QUAT,  "get_quat",  kField, { dk::QUAT, "value" },    &get_quat,  VM_SE_READS_HOST, true },
      { component_device::SET_INT,   "set_int",   kFieldAnd<dk::INTEGER>, kNothing, &set_int,   VM_SE_WRITES_HOST, true },
      { component_device::SET_FLOAT, "set_float", kFieldAnd<dk::DECIMAL>, kNothing, &set_float, VM_SE_WRITES_HOST, true },
      { component_device::SET_TEXT,  "set_text",  kFieldAnd<dk::TEXT>,    kNothing, &set_text,  VM_SE_WRITES_HOST, true },
      { component_device::SET_VEC2,  "set_vec2",  kFieldAnd<dk::VEC2>,    kNothing, &set_vector<fk::VEC2, dk::VEC2, 2>, VM_SE_WRITES_HOST, true },
      { component_device::SET_VEC3,  "set_vec3",  kFieldAnd<dk::VEC3>,    kNothing, &set_vector<fk::VEC3, dk::VEC3, 3>, VM_SE_WRITES_HOST, true },
      { component_device::SET_VEC4,  "set_vec4",  kFieldAnd<dk::VEC4>,    kNothing, &set_vector<fk::VEC4, dk::VEC4, 4>, VM_SE_WRITES_HOST, true },
      { component_device::SET_QUAT,  "set_quat",  kFieldAnd<dk::QUAT>,    kNothing, &set_quat,  VM_SE_WRITES_HOST, true },
    };
    // clang-format on

  }  // namespace

  std::span<const function_descriptor> component_device::functions() const {
    return kFunctions;
  }

}  // namespace other
