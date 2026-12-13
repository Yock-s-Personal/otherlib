/**
 * \file serialization/scene_serializer.hpp
 **/
#ifndef OTHER_SCENE_SERIALIZATION_SCENE_SERIALIZER_HPP
#define OTHER_SCENE_SERIALIZATION_SCENE_SERIALIZER_HPP

#include "core/defines.hpp"
#include "serialization/component_codec.hpp"
#include "serialization/scene_document.hpp"

namespace other {

  class scene;
  struct scene_object;

  namespace serialization {

    /// \note a prefab's file (.oprefab, prefab_link.hpp) is a scene document of one object
    ///  and what is under it, in the same text and bytes
    constexpr inline std::string_view kSceneTomlExtension = ".oscn";
    constexpr inline std::string_view kSceneBinaryExtension = ".oscnb";

    inline bool is_scene_file_extension(const std::string_view extension) {
      return extension == kSceneTomlExtension || extension == kSceneBinaryExtension;
    }

    /// -- live scene <-> document -------------------------------------------

    /// walks the scene tree depth-first (parents before children); the root object is
    /// not captured - scenes construct their own root
    scene_document capture_scene(scene& s, const codec_services& services);

    /// numbers a document captured from a scene by the ids its objects keep in the scene's
    ///  file (kept_id), which is what a file has, and not by the ids they had when it was
    ///  captured. what a component names is renumbered with it. gives, for each id the
    ///  document had, the one it has now. empty, with nothing done, for a document that is
    ///  not such a capture: an object of it keeps no id, or it has linked instances
    ostd::map<natural_t, natural_t> number_by_kept_ids(scene_document& doc);

    /// instantiates the document's objects into @p s via normal creation APIs (entt construct signals
    /// rebuild scripts/physics); file ids remap to fresh runtime ids, written to @p out_id_remap for join snapshots.
    /// a document whose instances are written as what differs is made whole first, from services.prefab_of
    void instantiate_scene(scene& s, const scene_document& doc, const codec_services& services,
                           ostd::map<natural_t, natural_t>* out_id_remap = nullptr);

    /// -- object subtrees (spawn templates, duplicate-object, prefabs) ------

    /// one object and its descendants through the same codecs; the subtree root's
    /// record carries parent_file_id 0
    scene_document capture_object_subtree(scene& s, natural_t root_object_id, const codec_services& services);

    /// instantiates the document's records under @p parent (nullptr = scene root)
    void instantiate_subtree(scene& s, const scene_document& doc, scene_object* parent, const codec_services& services,
                             ostd::map<natural_t, natural_t>* out_id_remap = nullptr);

    /// -- document <-> bytes (.oscnb + snapshots) ---------------------------

    ostd::vector<uint8_t> write_scene_binary(const scene_document& doc);
    scene_parse_result parse_scene_binary(std::span<const uint8_t> bytes);

    /// -- document <-> toml (.oscn) -----------------------------------------

    std::string write_scene_toml(const scene_document& doc);
    scene_parse_result parse_scene_toml(std::string_view text);

    /// -- file helpers (dispatch on extension) ------------------------------

    scene_parse_result load_scene_document(const filepath& path);
    bool save_scene_document(const scene_document& doc, const filepath& path);

    /// a scene file that was read whole and found good is noted, with what the reading
    ///  warned of. who only needs to know a file is a good scene asks before reading it
    ///  again: nothing when it was not noted or has been written since
    void note_good_scene_file(const filepath& path, const ostd::vector<std::string>& warnings);
    opt<ostd::vector<std::string>> good_scene_file(const filepath& path);

    /// a scene file is read whole to find what it names, and read again to be laid down:
    ///  the first reading is kept for the second, which takes it. nothing when none is
    ///  kept or the file has been written since. what nobody took goes with the drop
    void keep_scene_document(const filepath& path, scene_parse_result&& parsed);
    opt<scene_parse_result> take_scene_document(const filepath& path);
    void drop_kept_scene_documents();

    /// every asset reference the document's component payloads carry, as stored (hook script is
    /// separate: scene_document::script); engine-free - this is what manifest parsing rides
    ostd::vector<component_asset_ref> collect_scene_asset_refs(const scene_document& doc);

    /// passes every one of those references through rewrite and stores what it returns.
    /// returns how many changed; engine-free
    size_t rewrite_scene_asset_refs(scene_document& doc, const asset_path_rewrite_fn& rewrite);

    /// how many script components of the document name a behaviour, written exactly so:
    ///  an instance's differences from its prefab count too. engine-free
    size_t count_behavior_uses(const scene_document& doc, std::string_view name);
    /// that behaviour written another way wherever the document names it. returns how
    ///  many components did; engine-free
    size_t rename_behavior(scene_document& doc, std::string_view from, std::string_view to);

  }  // namespace serialization
}  // namespace other

#endif  // OTHER_SCENE_SERIALIZATION_SCENE_SERIALIZER_HPP
