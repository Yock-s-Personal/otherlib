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
    /// "local_position, local_scale", for an error that says what there is
    std::string list_fields(const component_binding_descriptor& component);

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
