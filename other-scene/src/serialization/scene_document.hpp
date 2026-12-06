/**
 * \file serialization/scene_document.hpp
 *
 * plain-data intermediate every scene persistence path converts through (live scenes, .oscn, .oscnb,
 * snapshots, cli); component state rides field-tagged binary payloads (scene_field_codec.hpp) - one canonical encoding
 */
#ifndef OTHER_SCENE_SERIALIZATION_SCENE_DOCUMENT_HPP
#define OTHER_SCENE_SERIALIZATION_SCENE_DOCUMENT_HPP

#include <glm/glm.hpp>

#include "core/defines.hpp"

namespace other {
  namespace serialization {

    struct component_record {
      /// FNV of the component codec key ("transform", "render", ...)
      natural_t key_hash = 0;
      /// field stream, see scene_field_codec.hpp
      ostd::vector<uint8_t> payload = {};
    };

    /// what an object under the top of a prefab's instance has that the prefab's own does
    ///  not, in a document where the instance is linked (prefab_link.hpp)
    struct object_difference {
      /// which object of the prefab, by its id in the prefab's document
      natural_t prefab_object = 0;
      /// the id the object has in this document, for what names it
      natural_t file_id = 0;
      /// as object_record::kept_id
      natural_t kept_id = 0;
      opt<std::string> name = std::nullopt;
      opt<bool> visible = std::nullopt;
      opt<bool> active = std::nullopt;
      opt<ostd::vector<std::string>> tags = std::nullopt;
      /// of a component the prefab's object has, the fields that differ; one it lacks, whole
      ostd::vector<component_record> components = {};
    };

    struct object_record {
      /// unique within the document; instantiation remaps to freshly allocated runtime ids
      natural_t file_id = 0;
      /// file_id of the parent record, 0 = scene root
      natural_t parent_file_id = 0;
      std::string name = "";
      bool visible = true;
      ostd::vector<std::string> tags = {};
      ostd::vector<component_record> components = {};
      /// the object's own switch (scene_object::active)
      bool active = true;

      /// for the top of a prefab's instance: the prefab, as an asset's path. empty otherwise
      std::string prefab = "";
      /// the object of its prefab this one was made from; 0 for an object of no prefab
      natural_t prefab_object = 0;
      /// in a document captured from a scene: the id the object has in the scene's file
      ///  (scene_object::file_id), where file_id is the id it had when it was captured. 0
      ///  in a document read from a file, whose file_id is that id (number_by_kept_ids)
      natural_t kept_id = 0;
      /// the top of an instance written as what differs: its components are only what it
      ///  has that the prefab's top does not, and what is under it is in differs and not
      ///  records of their own. such a document is made whole before a scene is made
      ///  from it (expand_instances)
      bool linked = false;
      ostd::vector<object_difference> differs = {};
    };

    struct scene_document {
      /// 3: an enum is written as the name of its value, and read as that or as its number
      /// 4: an object may be of a prefab, and an instance may be written as what differs
      constexpr static uint32_t kCurrentSchemaVersion = 4;

      uint32_t schema_version = kCurrentSchemaVersion;
      std::string name = "";
      /// optional behavior-hooks lua script, relative to the scene file's directory
      std::string script = "";
      glm::vec4 clear_color = glm::vec4(0.2f, 0.22f, 0.233f, 1.0f);
      /// parent records always precede their children
      ostd::vector<object_record> objects = {};
    };

    /// parse results never assert on malformed input - scene files and snapshots are data,
    ///  not programmer contracts; hosts (loader, cli, editor) decide how to surface errors
    struct scene_parse_result {
      opt<scene_document> document = std::nullopt;
      std::string error = "";
      ostd::vector<std::string> warnings = {};

      inline bool success() const { return document.has_value(); }

      static inline scene_parse_result ok(scene_document doc, ostd::vector<std::string> warnings = {}) {
        return { .document = std::move(doc), .error = "", .warnings = std::move(warnings) };
      }
      static inline scene_parse_result fail(std::string message) {
        return { .document = std::nullopt, .error = std::move(message), .warnings = {} };
      }
    };

  }  // namespace serialization
}  // namespace other

#endif  // OTHER_SCENE_SERIALIZATION_SCENE_DOCUMENT_HPP
