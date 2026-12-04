/**
 * \file scripting/component_fields.hpp
 * a native component's fields in the form a behaviour's are (script/behavior_fields.hpp):
 * what they are as a description, their values as one stream, and a stream of changes
 * taken back. made from the one description of a component, so that whoever draws a
 * script's fields draws a component's with the same rows, and whoever reaches a field
 * by its name reaches any component's
 **/
#ifndef OTHERLIB_SCRIPTING_COMPONENT_FIELDS_HPP
#define OTHERLIB_SCRIPTING_COMPONENT_FIELDS_HPP

#include <functional>
#include <span>
#include <string>

#include "core/defines.hpp"
#include "data-structures/std_container.hpp"

#include "script/behavior_fields.hpp"

#include "scripting/binding_descriptor.hpp"

namespace other {
  namespace component_fields {

    /// an asset's id as the path a stream holds, and back. either may be left empty: an
    ///  asset field is then an empty path going out, and is left as it is coming back
    struct asset_paths {
      std::function<std::string(natural_t asset_id)> path_of = nullptr;
      std::function<natural_t(const std::string& path)> id_of = nullptr;
    };

    /// the kind a field is in a stream. NONE for one the form has no kind for, which is
    ///  then in neither the description nor a stream
    behavior_field_kind kind_of(const field_binding_descriptor& field);

    /// a whole number of any width the field has, as 64 bits, with its sign kept. at is
    ///  where the field is
    int64_t read_whole(const field_binding_descriptor& field, const void* at);
    /// the low bytes of a number into a field of the width it has
    void store_whole(const field_binding_descriptor& field, void* at, int64_t value);

    /// what the fields are, as a behaviour's runtime says its own. beside what
    ///  behavior_field_description reads, a field may say: "shown" (the names an enum's
    ///  members are shown by, a line each, in the members' order), "flags" (an enum whose
    ///  members combine: its value is their names with ", " between), "names-object" (a
    ///  text that is an object's name), "layer-mask" (a number that is a mask of the project's
    ///  physics layers), "asset-kind" (the kind of asset a path is of), and "element" (what
    ///  one of a list is: a description of one field)
    ostd::vector<uint8_t> describe(const ostd::vector<field_binding_descriptor>& fields);

    /// the fields' values as a stream. owner is what they are fields of
    ostd::vector<uint8_t> capture(const ostd::vector<field_binding_descriptor>& fields, const void* owner, const asset_paths& assets);

    /// gives each field of the stream that the owner has, is not read only and is of the
    ///  kind the stream says, the value the stream has for it; the others are left. a
    ///  number is held to its field's range. true when a field was given a value
    bool apply(const ostd::vector<field_binding_descriptor>& fields, void* owner, std::span<const uint8_t> stream, const asset_paths& assets);

  }  // namespace component_fields
}  // namespace other

#endif  // OTHERLIB_SCRIPTING_COMPONENT_FIELDS_HPP
