/**
 * \file object/scene_object.hpp
 */
#ifndef OTHER_SCENE_OBJECT_SCENE_OBJECT_HPP
#define OTHER_SCENE_OBJECT_SCENE_OBJECT_HPP

#include "core/defines.hpp"
#include "serialization/reflection.hpp"

#include "renderer/render_stream_registry.hpp"

namespace other {

  class scene;

  struct scene_object {
    natural_t id = 0;
    uint32_t registry_id = 0;

    // incremented on reuse, helps detect stale references
    uint32_t generation = 0;
    std::string name = "SceneObject";
    /// off: it and what is under it are not drawn
    bool visible = true;
    /// off: nothing of it or of what is under it runs, is drawn, is heard or is in the
    ///  physics world. it is still found, or nothing could switch it on again
    bool active = true;
    /// worked out by the scene and not saved: it and everything above it are on
    bool active_in_scene = true;
    bool visible_in_scene = true;

    /// for the top of a prefab's instance: the prefab, as the path an asset is saved by.
    ///  empty for any other object
    std::string prefab = "";
    /// the object of its prefab this one was made from, by the id that object has in the
    ///  prefab's document. 0 for an object that is of no prefab. kept through a save, a
    ///  play and an undo: what an instance is saved as is worked out from it
    natural_t prefab_object = 0;
    /// the id the object has in its scene's file. no two objects of a scene have the same,
    ///  and it is kept through a save, a play and an undo, where id is not. 0 for the root
    natural_t file_id = 0;

    // each stream here must be configure to the other::vertex layout
    render_stream_registry geometry_streams;

    scene_object() = default;
  };

  struct scene_object_handle {
    natural_t scene_id = 0;
    natural_t object_id = 0;
    uint32_t generation = 0;
  };

  bool validate_handle(const scene* s, scene_object_handle h);

}  // namespace other

OTHER_REFLECT(
  other::scene_object,
  field(id, other::attr::serializable()),
  field(registry_id, other::attr::serializable()),
  field(name, other::attr::serializable()),
  field(visible, other::attr::serializable()),
  field(active, other::attr::serializable()))

#endif  // OTHER_SCENE_OBJECT_SCENE_OBJECT_HPP