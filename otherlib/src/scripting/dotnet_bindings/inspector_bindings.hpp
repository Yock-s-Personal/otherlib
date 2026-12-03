/**
 * \file scripting/dotnet_bindings/inspector_bindings.hpp
 * the inspector's own widgets, for a window written in C# that inspects an object: the
 * header, a component's section and its fields, and a row for each kind of value
 **/
#ifndef OTHERLIB_SCRIPTING_DOTNET_BINDINGS_INSPECTOR_BINDINGS_HPP
#define OTHERLIB_SCRIPTING_DOTNET_BINDINGS_INSPECTOR_BINDINGS_HPP

#include "core/defines.hpp"

#include "dotnet/types.hpp"

namespace other {
  namespace bindings {

    /// the object's header with its name to edit. true when a new name was entered, which
    ///  is then in the buffer
    nbool32 native_ui_object_header(char* name_buffer, int32_t buffer_size, natural_t object_id);

    /// a component's section. true while it is open; the end is called either way.
    ///  out_remove is set when its remove button was clicked
    nbool32 native_ui_begin_component_section(const char* name, float r, float g, float b, float a, nbool32 removable, nbool32* out_remove);
    void native_ui_end_component_section();
    /// what the fields of a kind of component are, as a behaviour's are said
    ///  (component_fields::describe). its size, written only when it fits; 0 for a kind
    ///  there is none of
    int32_t native_component_describe(natural_t component_id, uint8_t* out_bytes, int32_t capacity);
    /// the values the object's component of that kind has, as one stream, with an asset as
    ///  the path a scene saves it by. 0 when the object has none
    int32_t native_component_capture(natural_t object_id, natural_t component_id, uint8_t* out_bytes, int32_t capacity);
    /// gives the object's component each field the stream has. true when one was given
    nbool32 native_component_apply(natural_t object_id, natural_t component_id, const uint8_t* bytes, int32_t size);
    nbool32 native_ui_add_component_button(const char* label);

    /// a row for a value: the label, and the field that edits it. true when it was changed
    nbool32 native_ui_property_bool(const char* label, nbool32* value);
    /// the rows drawn next write their labels in this colour; off puts the usual one back
    void native_ui_property_label_color(nbool32 on, float r, float g, float b, float a);
    nbool32 native_ui_property_float(const char* label, float* value, float speed);
    nbool32 native_ui_property_int32(const char* label, int32_t* value);
    nbool32 native_ui_property_uint32(const char* label, uint32_t* value);
    nbool32 native_ui_property_int64(const char* label, int64_t* value);
    nbool32 native_ui_property_uint64(const char* label, uint64_t* value);
    nbool32 native_ui_property_vec2(const char* label, float* xy, float speed);
    nbool32 native_ui_property_vec3(const char* label, float* xyz, float speed);
    nbool32 native_ui_property_vec4(const char* label, float* xyzw, float speed);
    nbool32 native_ui_property_text(const char* label, char* buffer, int32_t buffer_size);
    /// a row for an asset held as its path: the slot that names it, takes one dropped on
    ///  it and opens the list of those there are. kind is an asset::type, EMPTY for any.
    ///  true when another, or none, was chosen: its path is then in out_path
    nbool32 native_ui_property_asset(const char* label, int32_t kind, const char* path, char* out_path, int32_t capacity);

    /// after an item: the path of the asset the asset browser's drag dropped on it this
    ///  frame. false when none was, or its path does not fit
    nbool32 native_ui_asset_drop_target(char* out_path, int32_t capacity);
    /// the same for an asset whose kind is one of kinds (a bit for each kind; 0 for any),
    ///  and says which it was
    nbool32 native_ui_asset_drop_target_of(uint32_t kinds, char* out_path, int32_t capacity, int32_t* out_kind);
    /// after an item: a file is dragged from it as an asset of that kind
    nbool32 native_ui_asset_drag_source(const char* file, int32_t kind);

  }  // namespace bindings
}  // namespace other

#endif  // OTHERLIB_SCRIPTING_DOTNET_BINDINGS_INSPECTOR_BINDINGS_HPP
