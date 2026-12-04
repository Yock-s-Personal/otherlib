/**
 * \file scripting/other_abi.hpp
 **/
#ifndef OTHERLIB_SCRIPTING_OTHER_ABI_HPP
#define OTHERLIB_SCRIPTING_OTHER_ABI_HPP

#include <cstdint>
#include <unordered_map>

#include "dotnet/types.hpp"

#include "scripting/binding_descriptor.hpp"

namespace other {

  class driver;

  class binding_registry {
   public:
    void clear();
    void register_component(component_binding_descriptor desc);
    void register_service(service_binding_descriptor desc);
    const component_binding_descriptor* find_component(uint64_t id) const;
    const component_binding_descriptor* find_component(const std::string_view name) const;
    const service_binding_descriptor* find_service(uint64_t id) const;

    const ostd::unordered_map<uint64_t, component_binding_descriptor>& get_component_descriptors() const { return component_descriptors; }
    /// the components' ids in the order they were registered, which is the order a list shows
    const ostd::vector<uint64_t>& get_component_order() const { return component_order; }
    const ostd::unordered_map<uint64_t, service_binding_descriptor>& get_service_descriptors() const { return service_descriptors; }

    driver* get_driver() const { return driver_ptr; }
    void set_driver(driver* drv) { driver_ptr = drv; }

   private:
    driver* driver_ptr = nullptr;

    ostd::unordered_map<uint64_t, component_binding_descriptor> component_descriptors;
    ostd::vector<uint64_t> component_order;
    ostd::unordered_map<uint64_t, service_binding_descriptor> service_descriptors;
  };

  namespace abi {

    void oe_init_abi(driver* drv);
    void oe_cleanup_abi();
    binding_registry& oe_get_registry();
    /// the scene a script's object ids are of: the active one, or null when none is. what
    ///  is below asks for it too, and takes there being one for granted
    scene* oe_scene_or_none();

    nbool32 oe_validate_handle(uint64_t obj_id, uint32_t generation, uint32_t scene_id);

    /// the component types there are, in the order a list shows them. at gives the name an
    ///  inspector shows, and empty for an index that is none
    int32_t oe_component_type_count();
    const char* oe_component_type_at(int32_t index, uint64_t* out_id, nbool32* out_removable);
    /// the colour that kind's section has in an inspector, as four floats
    void oe_component_type_color(int32_t index, float* out_rgba);
    /// what the engine calls that kind: "script_component"
    const char* oe_component_type_native_name(int32_t index);
    nbool32 oe_has_component(uint64_t obj_id, uint64_t comp_id);
    nbool32 oe_add_component(uint64_t obj_id, uint64_t comp_id);
    nbool32 oe_remove_component(uint64_t obj_id, uint64_t comp_id);

    nbool32 oe_get_field_bool(uint64_t obj_id, uint64_t comp_id, uint64_t field_id, nbool32* out);
    nbool32 oe_set_field_bool(uint64_t obj_id, uint64_t comp_id, uint64_t field_id, nbool32 value);

    nbool32 oe_get_field_i32(uint64_t obj_id, uint64_t comp_id, uint64_t field_id, int32_t* out);
    nbool32 oe_set_field_i32(uint64_t obj_id, uint64_t comp_id, uint64_t field_id, int32_t value);

    nbool32 oe_get_field_u32(uint64_t obj_id, uint64_t comp_id, uint64_t field_id, uint32_t* out);
    nbool32 oe_set_field_u32(uint64_t obj_id, uint64_t comp_id, uint64_t field_id, uint32_t value);

    nbool32 oe_get_field_i64(uint64_t obj_id, uint64_t comp_id, uint64_t field_id, int64_t* out);
    nbool32 oe_set_field_i64(uint64_t obj_id, uint64_t comp_id, uint64_t field_id, int64_t value);

    nbool32 oe_get_field_u64(uint64_t obj_id, uint64_t comp_id, uint64_t field_id, uint64_t* out);
    nbool32 oe_set_field_u64(uint64_t obj_id, uint64_t comp_id, uint64_t field_id, uint64_t value);

    nbool32 oe_get_field_f32(uint64_t obj_id, uint64_t comp_id, uint64_t field_id, float* out);
    nbool32 oe_set_field_f32(uint64_t obj_id, uint64_t comp_id, uint64_t field_id, float value);

    nbool32 oe_get_field_f64(uint64_t obj_id, uint64_t comp_id, uint64_t field_id, double* out);
    nbool32 oe_set_field_f64(uint64_t obj_id, uint64_t comp_id, uint64_t field_id, double value);

    nbool32 oe_get_field_vec2(uint64_t obj_id, uint64_t comp_id, uint64_t field_id, float* x, float* y);
    nbool32 oe_set_field_vec2(uint64_t obj_id, uint64_t comp_id, uint64_t field_id, float x, float y);

    nbool32 oe_get_field_vec3(uint64_t obj_id, uint64_t comp_id, uint64_t field_id, float* x, float* y, float* z);
    nbool32 oe_set_field_vec3(uint64_t obj_id, uint64_t comp_id, uint64_t field_id, float x, float y, float z);

    nbool32 oe_get_field_vec4(uint64_t obj_id, uint64_t comp_id, uint64_t field_id, float* x, float* y, float* z, float* w);
    nbool32 oe_set_field_vec4(uint64_t obj_id, uint64_t comp_id, uint64_t field_id, float x, float y, float z, float w);

    nbool32 oe_get_field_quat(uint64_t obj_id, uint64_t comp_id, uint64_t field_id, float* x, float* y, float* z, float* w);
    nbool32 oe_set_field_quat(uint64_t obj_id, uint64_t comp_id, uint64_t field_id, float x, float y, float z, float w);

    nbool32 oe_get_field_mat4(uint64_t obj_id, uint64_t comp_id, uint64_t field_id, float* out_16);
    nbool32 oe_set_field_mat4(uint64_t obj_id, uint64_t comp_id, uint64_t field_id, const float* in_16);

    nbool32 oe_get_field_string(uint64_t obj_id, uint64_t comp_id, uint64_t field_id, const char** out);
    nbool32 oe_set_field_string(uint64_t obj_id, uint64_t comp_id, uint64_t field_id, const char* value);

  }  // namespace abi
}  // namespace other

#endif  // OTHERLIB_SCRIPTING_OTHER_ABI_HPP