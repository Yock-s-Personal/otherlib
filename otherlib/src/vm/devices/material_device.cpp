/**
 * \file vm/devices/material_device.cpp
 **/
#include "vm/devices/material_device.hpp"

#include <string>

#include "core/logger.hpp"
#include "core/profiler.hpp"

#include "object/render_component.hpp"
#include "scene/scene.hpp"

#include "scripting/dotnet_bindings/material_bindings.hpp"
#include "scripting/other_abi.hpp"
#include "scripting/script_assets.hpp"
#include "vm/vm_error.hpp"

namespace other {
  namespace {

    using dk = device_value_kind;
    using value_kind = material_value::kind;

    /// what the renderer knows the row's material by. 0 with no assets to ask
    natural_t handle_of(const device_call& call) {
      const asset_handler* assets = script_assets::handler();
      return assets != nullptr && call.id(0) != 0 ? assets->get_asset_hash(call.id(0)) : 0;
    }

    struct read_value {
      bool material_loaded = false;
      bool said = false;
      value_kind kind = value_kind::F32;
      float four[4] = {};
    };

    /// the value of the row's name on the row's material. a material that is not loaded
    ///  fails the call; one that says nothing of the name does not: its pipeline decides it
    read_value read(device_call& call) {
      read_value value;
      const natural_t handle = handle_of(call);
      /// the name of a loaded material is never empty
      value.material_loaded = handle != 0 && bindings::native_material_name(handle)[0] != '\0';
      if (!value.material_loaded) {
        CORE_LOG_ERROR("[VM] asset {} is no material that is loaded: '{}' was not read or set", call.id(0), call.text(1));
        call.fail(VM_BAD_ARGUMENT);
        return value;
      }
      int32_t kind = 0;
      value.said = bindings::native_material_get(handle, std::string{ call.text(1) }.c_str(), &kind, value.four);
      value.kind = value.said ? static_cast<value_kind>(kind) : value_kind::F32;
      return value;
    }

    void store(device_call& call, const value_kind kind, const float* four) {
      if (call.text(1).empty() || !bindings::native_material_set(handle_of(call), std::string{ call.text(1) }.c_str(), static_cast<int32_t>(kind), four)) {
        CORE_LOG_ERROR("[VM] '{}' was not set on the material of asset {}", call.text(1), call.id(0));
        call.fail(VM_BAD_ARGUMENT);
      }
    }

    /// the material an object is drawn with in place of its model's own. none for none
    void of_object(command_device&, device_call& call) {
      call.give_asset(0);
      const scene* active = abi::oe_scene_or_none();
      if (active == nullptr) {
        call.fail(VM_NO_ACTIVE_SCENE);
        return;
      }
      if (!active->has_object(call.id(0))) {
        call.fail(VM_STALE_HANDLE);
        return;
      }
      if (!active->has_component<render_component>(call.id(0))) {
        return;
      }
      call.give_asset(active->get_component<render_component>(call.id(0))->material_asset_id);
    }

    void has(command_device&, device_call& call) {
      call.give_boolean(read(call).said);
    }

    void number(command_device&, device_call& call) {
      call.give_decimal(static_cast<double>(read(call).four[0]));
    }

    void vector(command_device&, device_call& call) {
      const read_value value = read(call);
      call.result = { .kind = dk::VEC4 };
      for (size_t i = 0; i < 4; ++i) {
        call.result.components[i] = value.four[i];
      }
    }

    /// a whole number or a truth the material has stays one; anything else is a number
    void set_number(command_device&, device_call& call) {
      PROFILE_SECTION("material_device::set_number");
      const read_value now = read(call);
      if (!now.material_loaded) {
        return;
      }
      const bool keeps = now.said && (now.kind == value_kind::I32 || now.kind == value_kind::B32);
      const float four[4] = { static_cast<float>(call.decimal(2)), 0.f, 0.f, 0.f };
      store(call, keeps ? now.kind : value_kind::F32, four);
    }

    /// as many parts as the material has under the name; all four when it has none
    void set_vector(command_device&, device_call& call) {
      PROFILE_SECTION("material_device::set_vector");
      const read_value now = read(call);
      if (!now.material_loaded) {
        return;
      }
      const bool keeps = now.said && (now.kind == value_kind::VEC2 || now.kind == value_kind::VEC3);
      store(call, keeps ? now.kind : value_kind::VEC4, call.arguments[2].components);
    }

    constexpr value_descriptor kObject[] = {
      { dk::OBJECT, "object" },
    };
    constexpr value_descriptor kNamed[] = {
      { dk::ASSET, "material" },
      { dk::TEXT, "name" },
    };
    constexpr value_descriptor kNamedNumber[] = {
      { dk::ASSET, "material" },
      { dk::TEXT, "name" },
      { dk::DECIMAL, "value" },
    };
    constexpr value_descriptor kNamedVector[] = {
      { dk::ASSET, "material" },
      { dk::TEXT, "name" },
      { dk::VEC4, "value" },
    };
    constexpr value_descriptor kNothing = { dk::NOTHING, "nothing" };
    constexpr value_descriptor kMaterial = { dk::ASSET, "material" };
    constexpr value_descriptor kYes = { dk::BOOLEAN, "yes" };
    constexpr value_descriptor kNumber = { dk::DECIMAL, "value" };
    constexpr value_descriptor kVector = { dk::VEC4, "value" };

    // clang-format off
    constexpr function_descriptor kFunctions[] = {
      { material_device::OF,         "of",         kObject,      kMaterial, &of_object,  VM_SE_READS_HOST },
      { material_device::HAS,        "has",        kNamed,       kYes,      &has,        VM_SE_READS_HOST },
      { material_device::NUMBER,     "number",     kNamed,       kNumber,   &number,     VM_SE_READS_HOST },
      { material_device::VECTOR,     "vector",     kNamed,       kVector,   &vector,     VM_SE_READS_HOST },
      { material_device::SET_NUMBER, "set_number", kNamedNumber, kNothing,  &set_number, VM_SE_WRITES_HOST },
      { material_device::SET_VECTOR, "set_vector", kNamedVector, kNothing,  &set_vector, VM_SE_WRITES_HOST },
    };
    // clang-format on

  }  // namespace

  std::span<const function_descriptor> material_device::functions() const {
    return kFunctions;
  }

}  // namespace other
