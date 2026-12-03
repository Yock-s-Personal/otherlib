/**
 * \file serialization/prefab_link.hpp
 *
 * an instance of a prefab in a scene's document, in its two forms. a prefab is a document
 * of one object and what is under it. an object made from one remembers which object of
 * the prefab it was (object_record::prefab_object), and the top of an instance names the
 * prefab (object_record::prefab).
 *
 *   whole  : every object of the instance is a record with all it has. what a live scene
 *            is captured as and made from, and what a snapshot's bytes hold
 *   linked : the top of the instance is a record of what it has that the prefab's top does
 *            not, and what is under it is not records but object_record::differs: for each,
 *            the id it has in this document and what it has that the prefab's does not.
 *            what a scene's text holds, so that a prefab changed is changed in its instances
 *
 * both ways are engine-free: they need the prefab's document, and the codecs
 **/
#ifndef OTHER_SCENE_SERIALIZATION_PREFAB_LINK_HPP
#define OTHER_SCENE_SERIALIZATION_PREFAB_LINK_HPP

#include <functional>
#include <string>

#include "core/defines.hpp"
#include "serialization/scene_document.hpp"

namespace other {
  namespace serialization {

    constexpr inline std::string_view kPrefabTomlExtension = ".oprefab";
    constexpr inline std::string_view kPrefabBinaryExtension = ".oprefabb";

    inline bool is_prefab_file_extension(const std::string_view extension) {
      return extension == kPrefabTomlExtension || extension == kPrefabBinaryExtension;
    }

    /// a prefab's document, for the path an object names it by. null where there is none
    using prefab_source_fn = std::function<const scene_document*(const std::string& path)>;

    /// what linking found that is to be told
    struct link_report {
      /// the ids of the tops of instances that are no longer the shape their prefab is (an
      ///  object or a component of the prefab gone, an object under another parent): they
      ///  are written as plain objects, and whoever holds the live scene cuts them loose
      ostd::vector<natural_t> cut_loose = {};
      ostd::vector<std::string> notes = {};
    };

    /// how linking is done where it is not for a save
    struct link_options {
      /// the tops, by their id in the document, that are linked: the others are left
      ///  whole, their link kept. null for every one
      const ostd::set<natural_t>* only = nullptr;
      /// an instance that is no longer the shape its prefab is is left whole, its link
      ///  kept, and not cut loose: for an editor at work on a scene that is not being saved
      bool keep_misshapen = false;
    };

    bool has_linked_instances(const scene_document& doc);

    /// whole to linked. an instance whose prefab cannot be had is left whole, its link kept
    scene_document link_instances(const scene_document& whole, const prefab_source_fn& prefab_of, link_report* report = nullptr, const link_options& options = {});

    /// the records of a whole document that were made from a prefab's objects, for the
    ///  instance whose top is the record at top_index: by the id each has in the prefab
    ostd::map<natural_t, const object_record*> instance_members(const scene_document& whole, size_t top_index, const scene_document& prefab);
    /// whether those are still the shape the prefab is: one for each of its objects, under
    ///  the one made from that object's parent, with every component the prefab's has
    bool instance_has_shape(const scene_document& prefab, const ostd::map<natural_t, const object_record*>& members);

    /// linked to whole. an instance whose prefab cannot be had is made its top alone, with
    ///  what the document has for it and no link: the warning says which. an object the
    ///  prefab has gained since the document was written is given an id of its own
    scene_document expand_instances(const scene_document& linked, const prefab_source_fn& prefab_of, ostd::vector<std::string>* warnings = nullptr);

    /// no object of the document is of a prefab any more. for a prefab's own file, where
    ///  a prefab inside it is laid down as part of it, and for a package
    void strip_prefab_links(scene_document& doc);

    /// a prefab's document from one object and what is under it, as capture_object_subtree
    ///  gives them: ids from 1 in order, no link, and what names an object outside it
    ///  naming none. out_ids gets, for each id the subtree had, the id it has in the prefab
    scene_document make_prefab_document(const scene_document& subtree, ostd::map<natural_t, natural_t>* out_ids = nullptr);

    /// the object of the prefab's document that has the id; null for none
    const object_record* find_prefab_object(const scene_document& prefab, natural_t prefab_object);

  }  // namespace serialization
}  // namespace other

#endif  // OTHER_SCENE_SERIALIZATION_PREFAB_LINK_HPP
