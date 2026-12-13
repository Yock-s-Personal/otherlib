/**
 * \file scripting/dotnet_bindings/material_bindings.hpp
 * a loaded material as a script sees it: its values read and set by name. a value that is
 * set is the material's while it is loaded, for every object that has it, and is not in
 * its file. and what a pipeline has its materials say
 **/
#ifndef OTHERLIB_SCRIPTING_DOTNET_BINDINGS_MATERIAL_BINDINGS_HPP
#define OTHERLIB_SCRIPTING_DOTNET_BINDINGS_MATERIAL_BINDINGS_HPP

#include "core/defines.hpp"

#include "dotnet/types.hpp"
#include "gpu_resource/material.hpp"

namespace other {
  namespace bindings {

    /// a value crosses as four floats and its kind. whole numbers and truths, which a
    ///  material keeps as their bits, cross as numbers
    void material_value_floats(const material_value& value, float* out_four);
    opt<material_value> material_value_of(int32_t kind, const float* four);

    /// what a loaded material is known by: 0 when the path leads to none that is loaded
    natural_t native_material_find(const char* path);
    /// the material an object is drawn with in place of its model's own. 0 for none
    natural_t native_material_of_object(natural_t object_id);
    /// the loaded material of an asset. 0 for an asset that is no material, or not loaded
    natural_t native_material_of_asset(natural_t asset_id);
    const char* native_material_name(natural_t material);
    /// false when the material is not loaded, or says nothing of that name
    nbool32 native_material_get(natural_t material, const char* name, int32_t* out_kind, float* out_four);
    /// false when the material is not loaded, or the kind is none a material has
    nbool32 native_material_set(natural_t material, const char* name, int32_t kind, const float* four);

    /// a material of a script's own under that name, with no values or with a loaded one's.
    ///  what it is known by; 0 where there is no renderer, or the one to copy is not loaded
    natural_t native_material_make(const char* name);
    natural_t native_material_copy(natural_t material, const char* name);
    /// the path a scene or a component names it by. empty when it is not loaded
    const char* native_material_path(natural_t material);
    /// the texture a slot carries, by a path read as any asset path is or the path of one a
    ///  script made; an empty path takes it out. false when the path leads to no texture
    nbool32 native_material_set_texture(natural_t material, const char* slot, const char* path);
    /// the path the slot was given. empty for a slot with nothing in it
    const char* native_material_get_texture(natural_t material, const char* slot);
    /// its own shader, by a path read as any asset path is. an empty path: none
    nbool32 native_material_set_surface(natural_t material, const char* path);
    const char* native_material_get_surface(natural_t material);
    /// what its own shader has a material give it: its numbers and then its pictures.
    ///  kind is a material_value::kind, or -1 for a picture
    int32_t native_material_surface_param_count(natural_t material);
    const char* native_material_surface_param_at(natural_t material, int32_t index, int32_t* out_kind, float* out_default);
    /// false for a material that is no script's own: a file's is let go by what holds it
    nbool32 native_material_release(natural_t material);
    /// the material as it is now, written as a file of declarations (.oass) at a path a
    ///  script's file is written by, a slot's file named from the written file's folder.
    ///  empty when it was written; otherwise why it was not
    const char* native_material_save(natural_t material, const char* path);

    /// what a pipeline has its materials say, in its order. 0 for a pipeline that is not
    ///  there or declares nothing of materials
    int32_t native_material_layout_param_count(const char* pipeline);
    const char* native_material_layout_param_at(const char* pipeline, int32_t index, int32_t* out_kind, float* out_default);
    int32_t native_material_layout_slot_count(const char* pipeline);
    const char* native_material_layout_slot_at(const char* pipeline, int32_t index);

  }  // namespace bindings
}  // namespace other

#endif  // OTHERLIB_SCRIPTING_DOTNET_BINDINGS_MATERIAL_BINDINGS_HPP
