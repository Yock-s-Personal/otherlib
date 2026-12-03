/**
 * \file services/prefab_edits.hpp
 * what the editor does with prefabs: makes one of an object, lays one down, says what an
 * instance has that its prefab does not, puts that back or writes it into the prefab, and
 * makes a scene's instances again when a prefab is not what they were made of
 **/
#ifndef OTHER_EDITOR_SERVICES_PREFAB_EDITS_HPP
#define OTHER_EDITOR_SERVICES_PREFAB_EDITS_HPP

#include <string>
#include <string_view>

#include <glm/glm.hpp>

#include "core/defines.hpp"
#include "serialization/scene_document.hpp"

namespace other {

  class scene;
  struct editor_services;

  namespace prefab_edits {

    /// what an object is to a prefab: nothing, the object made from its top, or one made
    ///  from an object under that
    enum class part : uint8_t {
      NONE,
      TOP,
      PART,
    };

    /// one thing an object of an instance has that the prefab's object does not
    struct difference {
      natural_t object = 0;
      /// the component, by the name the editor shows it by. empty for the object's own
      ///  name, tags or whether it is shown, which field then says
      std::string component = "";
      /// the field: one of a struct inside as "settings.mass", a behavior's as
      ///  "Mover.speed". empty for the whole of a component
      std::string field = "";
      /// the prefab's object has no such component
      bool added = false;
    };

    struct instance_state {
      part what = part::NONE;
      /// the object made from the prefab's top, and the path it names the prefab by
      natural_t top = 0;
      std::string prefab = "";
      bool readable = false;
      /// it still has every object and component the prefab has, where the prefab has
      ///  them. one that does not is cut loose when its scene is saved
      bool same_shape = true;
      /// where the top is and how it is turned are its own, and are not among these
      ostd::vector<difference> differs = {};
    };

    /// the prefabs that changed and the open scenes that are still made of what they were
    struct pending {
      /// for a scene, by its id: the documents its instances are made of, by their files
      ostd::map<natural_t, ostd::map<std::string, serialization::scene_document>> owed = {};
      uint32_t frames = 0;
    };

    instance_state state_of(editor_services& editor, natural_t object);

    /// writes a prefab of an object and what is under it into a folder, named for the
    ///  object, and the object is an instance of it from then on: one undo step in the
    ///  scene. empty when it was made, and otherwise why it was not
    std::string make(editor_services& editor, natural_t object, const filepath& folder, filepath* out_file = nullptr);

    /// lays a prefab down under an object (0 for the top of the scene), under a name of
    ///  its own, as one undo step, and selects it. 0 when it cannot be read
    natural_t place(editor_services& editor, const std::string_view path, natural_t parent, const opt<glm::vec3>& at = std::nullopt);
    /// the same where the ray from a place of the screen meets the scene, as a model is put
    natural_t place_in_view(editor_services& editor, const std::string_view path, const glm::vec2& screen_place);

    /// gives an instance back what its prefab has, as one undo step: one field of one
    ///  component of one object, a whole component (no field), one of the object's own
    ///  (no component: "name", "visible", "tags"), or everything of the whole instance
    ///  (neither). empty when it was done, and otherwise why it was not
    std::string put_back(editor_services& editor, natural_t object, const std::string_view component, const std::string_view field);
    /// the other way: the prefab's file is given what the instance has, said the same
    ///  way, and every instance in the open scenes is made again from it, each keeping
    ///  what it differs in. with neither, the prefab also gains the objects that were
    ///  added under the instance. this is not undone: a file was written
    std::string write_into_prefab(editor_services& editor, natural_t object, const std::string_view component, const std::string_view field);
    /// the instance an object is part of is plain objects from here on, as one undo step
    void cut_loose(editor_services& editor, natural_t object);

    /// once a frame: a prefab whose file was written is read again, and the active scene's
    ///  instances of it are made again, each keeping what it differs in. not while it
    ///  plays, nor in the middle of an edit
    void tick(editor_services& editor);

    /// the scene as its file is to hold it: its instances as what differs from their
    ///  prefabs. one that is no longer its prefab's shape is cut loose here, in the scene
    ///  too, and the log says which
    serialization::scene_document document_to_save(editor_services& editor, scene& s);

  }  // namespace prefab_edits
}  // namespace other

#endif  // OTHER_EDITOR_SERVICES_PREFAB_EDITS_HPP
