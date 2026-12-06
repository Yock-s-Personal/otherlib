/**
 * \file scripting/dotnet_bindings/scene_bindings.hpp
 **/
#ifndef OTHERLIB_SCRIPTING_DOTNET_BINDINGS_SCENE_BINDINGS_HPP
#define OTHERLIB_SCRIPTING_DOTNET_BINDINGS_SCENE_BINDINGS_HPP

#include "core/defines.hpp"

#include "dotnet/native_string.hpp"
#include "dotnet/types.hpp"

#include "scripting/scene_for_bindings.hpp"

namespace other {

  class scene;

  namespace detail {

    scene* get_active_scene_checked();
    /// the scene the bindings act on; null when there is none
    scene* get_active_scene();

  }  // namespace detail
  namespace bindings {

    natural_t native_scene_create_object(const char* name, float x, float y, float z);
    /// lays a prefab down under a parent (0 for the top of the scene). the top of what
    ///  was made; 0, and why in the log, when the prefab cannot be read
    natural_t native_scene_instantiate_prefab(const char* path, natural_t parent);
    /// a copy of an object and what is under it, beside it under another name. 0 for none
    natural_t native_scene_duplicate_object(natural_t id);
    /// the top of the prefab's instance an object is part of, and the path that top names
    ///  its prefab by. 0 and no text for an object of none. the text's size
    natural_t native_scene_object_prefab(natural_t id, char* out_path, int32_t capacity, int32_t* out_size);
    void native_scene_destroy_object(natural_t id);
    nbool32 native_scene_has_object(natural_t id);
    const char* native_scene_get_object_name(natural_t id);
    void native_scene_set_object_name(natural_t id, const char* name);
    void native_scene_get_object_ids(natural_t* out_ids, int32_t* out_count, int32_t max_count);
    natural_t native_scene_get_object_count();
    natural_t native_scene_find_object_by_name(const char* name);

    /// the runtime's handle to the object's own script object; null when there is no such
    ///  object, and for the root, which is not an object a script holds
    void* native_scene_object_instance(natural_t id);
    /// parent 0 is the scene itself. keep_world leaves the object where it is in the
    ///  world; without it, where it was under its old parent is where it is under the new.
    ///  false when the parent is the object or one under it, or either is no object
    nbool32 native_scene_set_parent(natural_t id, natural_t parent_id, nbool32 keep_world);
    nbool32 native_scene_move_among_siblings(natural_t id, int32_t by);
    /// 0 when no object has the tag
    natural_t native_scene_find_object_with_tag(const char* tag);
    void native_scene_find_objects_with_tag(const char* tag, natural_t* out_ids, int32_t* out_count, int32_t max_count);

    natural_t native_scene_get_parent_id(natural_t id);
    void native_scene_get_children_ids(natural_t id, natural_t* out_ids, int32_t* out_count, int32_t max_count);

    nbool32 native_scene_object_has_tag(natural_t id, const char* tag);
    /// false where the tag's rule does not let it be put there; the log says why
    nbool32 native_scene_add_object_tag(natural_t id, const char* tag);
    /// the tags the object has, a line each. their size in bytes, written only when it fits
    int32_t native_scene_object_tags(natural_t id, char* out_text, int32_t capacity);
    /// whether the tag can be put on the object: a tag_answer, with why not as a sentence
    ///  in out_why where there is room
    uint32_t native_scene_can_tag_object(natural_t id, const char* tag, char* out_why, int32_t capacity);
    /// the tags there are to choose from, a line each: its name, how many objects can have
    ///  it (0 for any number) and what it is for, with a tab between. the tags that have a
    ///  rule first, then those the scene uses. their size, written only when it fits
    int32_t native_scene_known_tags(char* out_text, int32_t capacity);
    void native_scene_remove_object_tag(natural_t id, const char* tag);

    /// goes up whenever what a list of the scene's objects would show changes, and when
    ///  another scene becomes the one in use. 0 while there is no scene
    uint64_t native_scene_revision();
    const char* native_scene_get_name();
    /// what the scene is cleared to before it is drawn, as four numbers: red, green, blue
    ///  and alpha. black while there is no scene
    void native_scene_get_clear_color(float* out_color);
    void native_scene_set_clear_color(float r, float g, float b, float a);
    /// the scene in use is being played, and not edited
    nbool32 native_scene_is_playing();
    /// the objects at the top of the scene, in its order
    void native_scene_get_top_ids(natural_t* out_ids, int32_t* out_count, int32_t max_count);

    /// asks for the project's scene of that name to become the active one. false when it
    ///  was refused, which the log says why
    nbool32 native_scene_change(const char* scene_name);
    /// asks for a scene an edge leads to from the active scene to be loaded. false when it
    ///  was refused, which the log says why
    nbool32 native_scene_load(const char* scene_name);
    /// a scene_load_state as its number. UNKNOWN when the project has no scene of that name
    int32_t native_scene_state_of(const char* scene_name);

    nbool32 native_scene_get_object_visible(natural_t id);
    void native_scene_set_object_visible(natural_t id, nbool32 visible);
    /// in_scene: whether it and everything above it are on, and not its own switch alone
    nbool32 native_scene_get_object_active(natural_t id, nbool32 in_scene);
    void native_scene_set_object_active(natural_t id, nbool32 active);
    /// how many of the object's scripts took the message, and -1 when there is no such
    ///  object. kind, data and count are a script value's
    int32_t native_scene_send_message(natural_t id, const char* name, int32_t kind, const void* data, int32_t count);
    /// the top put at a place and a turn in the world before any script of it wakes
    natural_t native_scene_instantiate_prefab_at(const char* path, natural_t parent, float x, float y, float z, float qx, float qy, float qz, float qw);

  }  // namespace bindings
}  // namespace other

#endif  // OTHERLIB_SCRIPTING_DOTNET_BINDINGS_SCENE_BINDINGS_HPP