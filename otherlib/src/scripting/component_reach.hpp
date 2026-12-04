/**
 * \file scripting/component_reach.hpp
 * a component, a field and an enum by the name a script writes for it. Lua and the command
 * language's compiler both look them up here, so the two spell them alike
 **/
#ifndef OTHERLIB_SCRIPTING_COMPONENT_REACH_HPP
#define OTHERLIB_SCRIPTING_COMPONENT_REACH_HPP

#include <string>
#include <string_view>

#include "core/defines.hpp"
#include "data-structures/std_container.hpp"

#include "scripting/binding_descriptor.hpp"
#include "scripting/enum_description.hpp"

namespace other {
  namespace component_reach {

    /// a name of the code as a script's type is named: 'grid_plane' is GridPlane
    std::string type_name(std::string_view code_name);

    /// a component by the name it is registered under, with or without '_component', and
    ///  with '-' for '_': "physics" is "physics_component"
    const component_binding_descriptor* find_component(std::string_view written);
    /// a field of a component by its name, with '-' for '_'
    const field_binding_descriptor* find_field(const component_binding_descriptor& component, std::string_view written);
    /// a field of a struct by its name, with '-' for '_'
    const field_binding_descriptor* find_field(const field_binding_descriptor& inside, std::string_view written);
    /// "local_position, local_scale", for an error that says what there is
    std::string list_fields(const component_binding_descriptor& component);
    std::string list_fields(const field_binding_descriptor& inside);

    /// a field by the way down to it: one of a component's own, or one inside its structs
    struct field_path {
      const field_binding_descriptor* field = nullptr;
      /// from where the component is
      size_t offset = 0;
      /// it is, or a struct it is inside is
      bool read_only = false;
    };

    /// the number a way down is known by: a component's own field by its own id, and each
    ///  field further in mixed into the one it is inside. names would be compared a
    ///  thousand times a frame, and a place in the struct is another build's to change
    constexpr uint64_t path_id(const uint64_t outer, const uint64_t inner) {
      return outer ^ (inner + 0x9e3779b97f4a7c15ull + (outer << 6) + (outer >> 2));
    }
    /// the field a number names. none for a number no way down has. a list is not gone into
    opt<field_path> find_path(const component_binding_descriptor& component, uint64_t id);

    struct script_enum_value {
      std::string name;
      int64_t number = 0;
    };

    /// an enum as a script names it: 'grid_plane' with GRID_PLANE_XZ is GridPlane with XZ.
    ///  what every value begins with is left off, as it is where an inspector shows them,
    ///  and a count is no value
    struct script_enum {
      std::string name;
      const enum_description* described = nullptr;
      ostd::vector<script_enum_value> values;

      const script_enum_value* find(std::string_view value_name) const;
    };

    script_enum enum_for_scripts(const enum_description& described);
    /// the enum of that name that a field of a described component is of. none for no such
    opt<script_enum> find_enum(std::string_view script_name);

  }  // namespace component_reach
}  // namespace other

#endif  // OTHERLIB_SCRIPTING_COMPONENT_REACH_HPP
