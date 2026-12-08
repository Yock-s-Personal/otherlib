/**
 * \file services/prefab_edits.cpp
 **/
#include "services/prefab_edits.hpp"

#include <algorithm>
#include <array>
#include <filesystem>
#include <format>
#include <functional>

#include "core/logger.hpp"
#include "core/profiler.hpp"
#include "file/filesystem.hpp"
#include "file/path_helpers.hpp"
#include "serialization/component_codec.hpp"
#include "serialization/prefab_library.hpp"
#include "serialization/prefab_link.hpp"
#include "serialization/scene_serializer.hpp"

#include "scene/scene.hpp"

#include "services/editor_services.hpp"

namespace other {
  namespace prefab_edits {
    namespace {

      using serialization::component_codec;
      using serialization::component_record;
      using serialization::object_record;
      using serialization::scene_document;

      constexpr std::string_view kNoScene = "There is no scene.";
      constexpr std::string_view kScriptKey = "script";
      /// which behaviors a script's payload names, as its codec calls that
      constexpr std::string_view kBehaviorLists = "behaviors";
      /// where the top of an instance is and how it is turned: its own, never a difference
      constexpr std::array<std::string_view, 2> kPlaceFields = { "local_position", "local_rotation_quat" };

      bool in_play(const scene& s) {
        return s.is_playing() || s.is_paused();
      }

      filepath file_of(const std::string_view path) {
        const asset_path found = find_asset_path(path);
        return found.found() ? found.resolved.lexically_normal() : filepath{};
      }

      std::string key_of(const filepath& file) {
        return file.lexically_normal().generic_string();
      }

      /// what a scene names a prefab's file by: through its mount, and for a file under
      ///  none, where it is
      std::string saved_path(const filepath& file) {
        const file_system* fs = subsystem<file_system>::get();
        if (fs == nullptr || !fs->deep_search_for_mount(file).is_valid()) {
          return file.generic_string();
        }
        return to_saved_asset_path(file);
      }

      const scene_document* prefab_of(const std::string& path) {
        const auto& ask = serialization::default_codec_services().prefab_of;
        return ask != nullptr ? ask(path) : nullptr;
      }

      template <typename Records>
      auto* component_of(Records& components, natural_t key_hash) {
        const auto found = std::ranges::find(components, key_hash, &component_record::key_hash);
        return found != components.end() ? &*found : nullptr;
      }

      bool is_place(const component_codec& codec, const std::string_view field) {
        return codec.key == "transform" && std::ranges::find(kPlaceFields, field) != kPlaceFields.end();
      }

      /// a payload with the objects it names called as another document calls them; one
      ///  that document has no name for is named no more
      ostd::vector<uint8_t> in_terms(std::span<const uint8_t> payload, natural_t key_hash, const ostd::map<natural_t, natural_t>& ids) {
        const component_codec* codec = serialization::find_component_codec(key_hash);
        if (codec == nullptr || codec->remap_objects == nullptr) {
          return ostd::vector<uint8_t>{ payload.begin(), payload.end() };
        }
        return codec->remap_objects(payload, ids, /*keep_others=*/false);
      }

      /// an instance as a whole document has it
      struct instance {
        size_t top = 0;
        const scene_document* prefab = nullptr;
        /// for each object of the prefab, where the record made from it is
        ostd::map<natural_t, size_t> members = {};
        /// what the document calls an object to what the prefab calls it, and back
        ostd::map<natural_t, natural_t> to_prefab = {};
        ostd::map<natural_t, natural_t> to_scene = {};
        bool shaped = false;
      };

      opt<instance> find_instance(const scene_document& doc, natural_t top_id) {
        const auto top = std::ranges::find(doc.objects, top_id, &object_record::file_id);
        if (top == doc.objects.end() || top->prefab.empty()) {
          return std::nullopt;
        }
        const scene_document* prefab = prefab_of(top->prefab);
        if (prefab == nullptr || prefab->objects.empty()) {
          return std::nullopt;
        }
        instance found = { .top = static_cast<size_t>(top - doc.objects.begin()), .prefab = prefab };
        const ostd::map<natural_t, const object_record*> members = serialization::instance_members(doc, found.top, *prefab);
        found.shaped = serialization::instance_has_shape(*prefab, members);
        for (const auto& [of_prefab, made] : members) {
          found.members[of_prefab] = static_cast<size_t>(made - doc.objects.data());
          found.to_prefab[made->file_id] = of_prefab;
          found.to_scene[of_prefab] = made->file_id;
        }
        return found;
      }

      /// of a payload, the fields named, as a payload of them alone
      ostd::vector<uint8_t> fields_of(const component_codec& codec, std::span<const uint8_t> payload, std::span<const std::string_view> names) {
        ostd::vector<uint8_t> kept = {};
        if (codec.only_field == nullptr || codec.merge == nullptr) {
          return kept;
        }
        for (const std::string_view name : names) {
          ostd::vector<uint8_t> one = codec.only_field(payload, name);
          if (!one.empty()) {
            kept = kept.empty() ? std::move(one) : codec.merge(kept, one);
          }
        }
        return kept;
      }

      /// a base payload with those fields of what differs from it that keep says stay.
      ///  whole says nothing else of what differs is to stay either: for a script, which
      ///  behaviors there are
      ostd::vector<uint8_t> with_kept(const component_codec& codec, std::span<const uint8_t> base, std::span<const uint8_t> partial, bool whole,
                                      const std::function<bool(const std::string_view)>& keep) {
        ostd::vector<uint8_t> out{ base.begin(), base.end() };
        if (partial.empty() || codec.only_field == nullptr || codec.merge == nullptr || codec.name_fields == nullptr) {
          /// a codec that compares whole has nothing between all of it and none
          return whole || partial.empty() ? out : serialization::payload_merge(codec, base, partial);
        }
        ostd::vector<std::string> names = {};
        codec.name_fields(partial, names);
        ostd::vector<uint8_t> kept = {};
        if (!whole && codec.key == kScriptKey) {
          kept = codec.only_field(partial, kBehaviorLists);
        }
        for (const std::string& name : names) {
          if (name == kBehaviorLists || !keep(name)) {
            continue;
          }
          ostd::vector<uint8_t> one = codec.only_field(partial, name);
          if (!one.empty()) {
            kept = kept.empty() ? std::move(one) : codec.merge(kept, one);
          }
        }
        return kept.empty() ? out : codec.merge(base, kept);
      }

      void add_differences(const object_record& base, const object_record& mine, bool is_top, const instance& of, ostd::vector<difference>& out) {
        /// the top's own name, tags and whether it is shown are each instance's, as its place is
        if (!is_top) {
          if (mine.name != base.name) {
            out.push_back({ .object = mine.file_id, .field = "name" });
          }
          if (mine.visible != base.visible) {
            out.push_back({ .object = mine.file_id, .field = "visible" });
          }
          if (mine.tags != base.tags) {
            out.push_back({ .object = mine.file_id, .field = "tags" });
          }
        }
        for (const component_record& has : mine.components) {
          const component_codec* codec = serialization::find_component_codec(has.key_hash);
          if (codec == nullptr) {
            continue;
          }
          const std::string shown{ codec->display_name };
          const component_record* had = component_of(base.components, has.key_hash);
          if (had == nullptr) {
            out.push_back({ .object = mine.file_id, .component = shown, .added = true });
            continue;
          }
          const ostd::vector<uint8_t> partial = serialization::payload_differs(*codec, had->payload, has.payload, &of.to_prefab);
          if (partial.empty()) {
            continue;
          }
          ostd::vector<std::string> names = {};
          if (codec->name_fields != nullptr) {
            codec->name_fields(partial, names);
          }
          if (names.empty()) {
            out.push_back({ .object = mine.file_id, .component = shown });
            continue;
          }
          for (std::string& name : names) {
            if (!is_top || !is_place(*codec, name)) {
              out.push_back({ .object = mine.file_id, .component = shown, .field = std::move(name) });
            }
          }
        }
      }

      /// one record of an instance given back what the prefab's has. true when it changed
      bool put_record_back(const object_record& base, object_record& mine, bool is_top, const instance& of, const std::string_view component, const std::string_view field) {
        const bool all = component.empty() && field.empty();
        bool changed = false;
        if (component.empty()) {
          if (!is_top) {
            if ((all || field == "name") && mine.name != base.name) {
              mine.name = base.name;
              changed = true;
            }
            if ((all || field == "visible") && mine.visible != base.visible) {
              mine.visible = base.visible;
              changed = true;
            }
            if ((all || field == "tags") && mine.tags != base.tags) {
              mine.tags = base.tags;
              changed = true;
            }
          }
          if (!all) {
            return changed;
          }
        }

        for (auto has = mine.components.begin(); has != mine.components.end();) {
          const component_codec* codec = serialization::find_component_codec(has->key_hash);
          if (!all && (codec == nullptr || codec->display_name != component)) {
            ++has;
            continue;
          }
          const component_record* had = component_of(base.components, has->key_hash);
          if (had == nullptr) {
            /// one the prefab's object does not have goes, when all of it is put back
            if (field.empty()) {
              has = mine.components.erase(has);
              changed = true;
            } else {
              ++has;
            }
            continue;
          }

          ostd::vector<uint8_t> next = in_terms(had->payload, had->key_hash, of.to_scene);
          if (codec != nullptr) {
            const ostd::vector<uint8_t> partial = serialization::payload_differs(*codec, had->payload, has->payload, &of.to_prefab);
            next = with_kept(*codec, next, partial, field.empty(), [&](const std::string_view name) -> bool {
              return (is_top && is_place(*codec, name)) || (!field.empty() && name != field);
            });
          }
          if (!std::ranges::equal(next, has->payload)) {
            has->payload = std::move(next);
            changed = true;
          }
          ++has;
        }
        return changed;
      }

      /// one object of the prefab given what an instance's record has. true when it changed
      bool write_record(object_record& base, const object_record& mine, bool is_top, const instance& of, const std::string_view component, const std::string_view field) {
        bool changed = false;
        if (component.empty()) {
          if (is_top) {
            return false;
          }
          if (field == "name" && base.name != mine.name) {
            base.name = mine.name;
            changed = true;
          }
          if (field == "visible" && base.visible != mine.visible) {
            base.visible = mine.visible;
            changed = true;
          }
          if (field == "tags" && base.tags != mine.tags) {
            base.tags = mine.tags;
            changed = true;
          }
          return changed;
        }

        for (const component_record& has : mine.components) {
          const component_codec* codec = serialization::find_component_codec(has.key_hash);
          if (codec == nullptr || codec->display_name != component) {
            continue;
          }
          ostd::vector<uint8_t> mine_there = in_terms(has.payload, has.key_hash, of.to_prefab);
          component_record* had = component_of(base.components, has.key_hash);
          if (had == nullptr) {
            if (field.empty()) {
              base.components.push_back({ .key_hash = has.key_hash, .payload = std::move(mine_there) });
              changed = true;
            }
            continue;
          }

          ostd::vector<uint8_t> next = had->payload;
          if (field.empty()) {
            /// where the prefab's top is stays the prefab's
            const ostd::vector<uint8_t> place = is_top ? fields_of(*codec, had->payload, kPlaceFields) : ostd::vector<uint8_t>{};
            next = place.empty() ? std::move(mine_there) : codec->merge(mine_there, place);
          } else if (codec->only_field != nullptr && codec->merge != nullptr) {
            const ostd::vector<uint8_t> partial = serialization::payload_differs(*codec, had->payload, has.payload, &of.to_prefab);
            const ostd::vector<uint8_t> one = codec->only_field(partial, field);
            if (!one.empty()) {
              next = codec->merge(had->payload, in_terms(one, has.key_hash, of.to_prefab));
            }
          }
          if (!std::ranges::equal(next, had->payload)) {
            had->payload = std::move(next);
            changed = true;
          }
        }
        return changed;
      }

      /// the prefab made again of all an instance is: each object it had under the id it
      ///  had, each object added under the instance under a new one. out_ids gets, for
      ///  every record that went in, the id it has in the prefab
      scene_document rebuilt_prefab(const scene_document& doc, const instance& of, ostd::map<natural_t, natural_t>& out_ids) {
        scene_document next = *of.prefab;
        next.objects.clear();

        natural_t next_free = 1;
        for (const object_record& had : of.prefab->objects) {
          next_free = std::max(next_free, had.file_id + 1);
        }
        const natural_t top_id = doc.objects[of.top].file_id;
        ostd::vector<size_t> inside = {};
        out_ids[top_id] = of.to_prefab.at(top_id);
        inside.push_back(of.top);
        for (size_t i = of.top + 1; i < doc.objects.size(); ++i) {
          const object_record& record = doc.objects[i];
          if (!out_ids.contains(record.parent_file_id) || out_ids.contains(record.file_id)) {
            continue;
          }
          const auto known = of.to_prefab.find(record.file_id);
          out_ids[record.file_id] = known != of.to_prefab.end() ? known->second : next_free++;
          inside.push_back(i);
        }

        const object_record& old_top = of.prefab->objects.front();
        for (const size_t i : inside) {
          const bool is_top = i == of.top;
          object_record made = doc.objects[i];
          made.file_id = out_ids.at(made.file_id);
          made.parent_file_id = is_top ? 0 : out_ids.at(made.parent_file_id);
          made.prefab.clear();
          made.prefab_object = 0;
          made.linked = false;
          made.differs.clear();
          if (is_top) {
            made.name = old_top.name;
            made.visible = old_top.visible;
            made.tags = old_top.tags;
          }
          for (component_record& has : made.components) {
            has.payload = in_terms(has.payload, has.key_hash, out_ids);
            const component_codec* codec = serialization::find_component_codec(has.key_hash);
            const component_record* had = is_top ? component_of(old_top.components, has.key_hash) : nullptr;
            if (codec != nullptr && had != nullptr) {
              if (const ostd::vector<uint8_t> place = fields_of(*codec, had->payload, kPlaceFields); !place.empty()) {
                has.payload = codec->merge(has.payload, place);
              }
            }
          }
          next.objects.push_back(std::move(made));
        }
        return next;
      }

      /// a document in the place of the scene, with what is selected still selected
      void remake(editor_services& editor, scene& s, const scene_document& doc) {
        ostd::map<natural_t, natural_t> ids = {};
        s.restore_document(doc, &ids);
        if (editor.current_selection.scene_ptr != &s) {
          return;
        }
        ostd::vector<natural_t> selected = {};
        for (const natural_t was : editor.current_selection.objects) {
          if (const auto made = ids.find(was); made != ids.end()) {
            selected.push_back(made->second);
          }
        }
        editor.current_selection.objects = std::move(selected);
        editor.tick_selection();
      }

      /// an instance whose prefab was just written from it, all of it
      struct written_instance {
        natural_t top = 0;
        /// every object that went into the prefab, to the id it has there
        ostd::map<natural_t, natural_t> ids = {};
      };

      /// the scene's instances of the prefabs that changed, made again from the prefabs
      ///  as they are, each keeping what it had that the old one did not. true when the
      ///  scene was made again
      bool settle_scene(editor_services& editor, scene& s, const ostd::map<std::string, scene_document>& olds, const written_instance* written = nullptr) {
        PROFILE_SECTION("prefab_edits::settle_scene");
        const serialization::codec_services& services = serialization::default_codec_services();
        const scene_document doc = serialization::capture_scene(s, services);

        ostd::set<natural_t> only = {};
        for (const object_record& record : doc.objects) {
          if (record.prefab.empty() || (written != nullptr && written->ids.contains(record.file_id))) {
            continue;
          }
          /// one whose prefab cannot be read now is left as it is: nothing of it is lost
          const filepath file = file_of(record.prefab);
          if (!file.empty() && olds.contains(key_of(file)) && prefab_of(record.prefab) != nullptr) {
            only.insert(record.file_id);
          }
        }
        if (only.empty() && written == nullptr) {
          return false;
        }

        const auto old_of = [&olds](const std::string& path) -> const scene_document* {
          const auto found = olds.find(key_of(file_of(path)));
          return found != olds.end() ? &found->second : nullptr;
        };
        scene_document linked = serialization::link_instances(doc, old_of, nullptr, { .only = &only, .keep_misshapen = true });
        if (written != nullptr) {
          /// it is the prefab now, object for object: nothing of it differs
          for (object_record& record : linked.objects) {
            if (const auto id = written->ids.find(record.file_id); id != written->ids.end()) {
              record.prefab_object = id->second;
              if (record.file_id != written->top) {
                record.prefab.clear();
              }
            }
          }
        }
        ostd::vector<std::string> warnings = {};
        const scene_document whole = serialization::expand_instances(linked, services.prefab_of, &warnings);
        for (const std::string& warning : warnings) {
          CORE_LOG_WARN("scene '{}': {}", s.name, warning);
        }
        remake(editor, s, whole);
        return true;
      }

      /// what the library replaced becomes what each open scene is owed
      void gather(editor_services& editor) {
        serialization::prefab_library& library = serialization::prefabs();
        const ostd::vector<filepath> files = library.replaced_files();
        if (files.empty()) {
          return;
        }
        ostd::vector<natural_t> scenes = {};
        if (editor.list_scenes != nullptr) {
          ostd::vector<editor_services::scene_listing> listed = {};
          editor.list_scenes(listed);
          for (const editor_services::scene_listing& one : listed) {
            /// one that is not loaded is made from its file, and the file's prefabs, when it is
            if (one.loaded) {
              scenes.push_back(one.id);
            }
          }
          /// a scene that is no longer open is owed nothing
          std::erase_if(editor.prefab_changes.owed, [&scenes](const auto& owed) -> bool {
            return std::ranges::find(scenes, owed.first) == scenes.end();
          });
        }
        if (const scene* s = editor.current_selection.scene_ptr; s != nullptr && std::ranges::find(scenes, s->id) == scenes.end()) {
          scenes.push_back(s->id);
        }
        for (const filepath& file : files) {
          if (const scene_document* before = library.replaced(file); before != nullptr) {
            for (const natural_t id : scenes) {
              /// the oldest is what the scene is made of
              editor.prefab_changes.owed[id].try_emplace(key_of(file), *before);
            }
          }
          library.settle(file);
        }
      }

      /// the scene made again from what it is owed. true when it was
      bool settle_owed(editor_services& editor, scene& s, const written_instance* written = nullptr) {
        gather(editor);
        const auto owed = editor.prefab_changes.owed.find(s.id);
        if (owed == editor.prefab_changes.owed.end()) {
          return written != nullptr && settle_scene(editor, s, {}, written);
        }
        const ostd::map<std::string, scene_document> olds = std::move(owed->second);
        editor.prefab_changes.owed.erase(owed);
        return settle_scene(editor, s, olds, written);
      }

      /// a name a file can have, from one an object has
      std::string file_stem(const std::string_view name) {
        constexpr std::string_view kNotInAName = "<>:\"/\\|?*";
        std::string stem{ name };
        for (char& c : stem) {
          if (kNotInAName.contains(c) || static_cast<unsigned char>(c) < 32) {
            c = '-';
          }
        }
        while (!stem.empty() && (stem.back() == ' ' || stem.back() == '.')) {
          stem.pop_back();
        }
        return stem.empty() ? std::string{ "prefab" } : stem;
      }

    }  // namespace

    instance_state state_of(editor_services& editor, natural_t object) {
      PROFILE_SECTION("prefab_edits::state_of");
      instance_state state = {};
      scene* s = editor.current_selection.scene_ptr;
      const scene_object* top = s != nullptr ? s->prefab_instance_of(object) : nullptr;
      if (top == nullptr) {
        return state;
      }
      state.what = top->id == object ? part::TOP : part::PART;
      state.top = top->id;
      state.prefab = top->prefab;

      const scene_document subtree = serialization::capture_object_subtree(*s, top->id, serialization::default_codec_services());
      const opt<instance> of = find_instance(subtree, top->id);
      state.readable = of.has_value();
      if (!of.has_value()) {
        return state;
      }
      state.same_shape = of->shaped;
      if (!of->shaped) {
        return state;
      }
      for (const auto& [of_prefab, index] : of->members) {
        const object_record* base = serialization::find_prefab_object(*of->prefab, of_prefab);
        add_differences(*base, subtree.objects[index], index == of->top, *of, state.differs);
      }
      return state;
    }

    std::string make(editor_services& editor, natural_t object, const filepath& folder, filepath* out_file) {
      PROFILE_SECTION("prefab_edits::make");
      scene* s = editor.current_selection.scene_ptr;
      if (s == nullptr) {
        return std::string{ kNoScene };
      }
      if (in_play(*s)) {
        return "A prefab is not made while the scene plays.";
      }
      const scene_object* from = s->find_object(object);
      if (from == nullptr || object == s->root_object().id) {
        return "There is no such object to make a prefab of.";
      }
      if (const scene_object* top = s->prefab_instance_of(object); top != nullptr && top->id != object) {
        return std::format("'{}' is part of an instance of '{}'. Cut that loose first, or make the prefab of its top.", from->name, top->prefab);
      }
      std::error_code failed;
      if (!std::filesystem::is_directory(folder, failed)) {
        return std::format("'{}' is not a folder to put a prefab in.", folder.string());
      }

      const std::string stem = file_stem(from->name);
      filepath file = folder / std::format("{}{}", stem, serialization::kPrefabTomlExtension);
      for (uint32_t number = 2; std::filesystem::exists(file, failed); ++number) {
        file = folder / std::format("{} {}{}", stem, number, serialization::kPrefabTomlExtension);
      }
      file = std::filesystem::absolute(file, failed).lexically_normal();

      const scene_document subtree = serialization::capture_object_subtree(*s, object, serialization::default_codec_services());
      ostd::map<natural_t, natural_t> ids = {};
      scene_document prefab = serialization::make_prefab_document(subtree, &ids);
      prefab.name = from->name;
      if (prefab.objects.empty() || !serialization::save_scene_document(prefab, file)) {
        return std::format("The prefab could not be written to '{}'.", file.string());
      }
      serialization::prefabs().put(file, std::move(prefab));

      editor.begin_edit("Make Prefab");
      s->link_to_prefab(object, saved_path(file), ids);
      editor.end_edit();
      if (out_file != nullptr) {
        *out_file = file;
      }
      CORE_LOG_INFO("Made the prefab '{}' of '{}', which is an instance of it now.", file.string(), from->name);
      return {};
    }

    natural_t place(editor_services& editor, const std::string_view path, natural_t parent, const opt<glm::vec3>& at) {
      PROFILE_SECTION("prefab_edits::place");
      scene* s = editor.current_selection.scene_ptr;
      if (s == nullptr || path.empty()) {
        return 0;
      }
      const filepath file = file_of(path);
      if (file.empty()) {
        CORE_LOG_ERROR("The prefab '{}' was not put in the scene: there is no such file.", path);
        return 0;
      }
      const std::string saved = saved_path(file);
      const scene_document* prefab = prefab_of(saved);
      if (prefab == nullptr) {
        CORE_LOG_ERROR("The prefab '{}' was not put in the scene: it cannot be read.", path);
        return 0;
      }
      scene_object* under = parent != 0 ? s->find_object(parent) : nullptr;
      /// under a name of its own: the editor, and much of the engine, finds an object by its name
      const std::string name = s->free_object_name(prefab->objects.front().name);

      editor.begin_edit(std::format("Add {}", name));
      const scene_object* top = s->instantiate_prefab(saved, *prefab, under);
      const natural_t id = top != nullptr ? top->id : 0;
      if (id != 0) {
        if (top->name != name) {
          s->rename_object(id, name);
        }
        if (at.has_value()) {
          s->get_transform(id).local_position = *at;
        }
      }
      editor.end_edit();
      if (id != 0) {
        editor.set_selection(id);
      }
      return id;
    }

    natural_t place_in_view(editor_services& editor, const std::string_view path, const glm::vec2& screen_place) {
      const opt<glm::vec3> at = editor.drop_place(screen_place);
      return at.has_value() ? place(editor, path, 0, at) : 0;
    }

    std::string put_back(editor_services& editor, natural_t object, const std::string_view component, const std::string_view field) {
      PROFILE_SECTION("prefab_edits::put_back");
      scene* s = editor.current_selection.scene_ptr;
      if (s == nullptr) {
        return std::string{ kNoScene };
      }
      if (in_play(*s)) {
        return "Nothing is put back from a prefab while the scene plays.";
      }
      const scene_object* top = s->prefab_instance_of(object);
      if (top == nullptr) {
        return "It is of no prefab.";
      }
      const natural_t top_id = top->id;
      const std::string prefab_path = top->prefab;
      scene_document doc = serialization::capture_scene(*s, serialization::default_codec_services());
      const opt<instance> of = find_instance(doc, top_id);
      if (!of.has_value()) {
        return std::format("The prefab '{}' cannot be read.", prefab_path);
      }
      if (!of->shaped) {
        return "It no longer has every object and component its prefab has, where the prefab has them: it can be cut loose, and not put back.";
      }

      const bool all = component.empty() && field.empty();
      bool changed = false;
      for (const auto& [of_prefab, index] : of->members) {
        object_record& mine = doc.objects[index];
        if (!all && mine.file_id != object) {
          continue;
        }
        changed |= put_record_back(*serialization::find_prefab_object(*of->prefab, of_prefab), mine, index == of->top, *of, component, field);
      }
      if (!changed) {
        return "It is as its prefab has it already.";
      }
      editor.begin_edit("Put Back From Prefab");
      remake(editor, *s, doc);
      editor.end_edit();
      return {};
    }

    std::string write_into_prefab(editor_services& editor, natural_t object, const std::string_view component, const std::string_view field) {
      PROFILE_SECTION("prefab_edits::write_into_prefab");
      scene* s = editor.current_selection.scene_ptr;
      if (s == nullptr) {
        return std::string{ kNoScene };
      }
      if (in_play(*s)) {
        return "A prefab is not written while the scene plays.";
      }
      const scene_object* top = s->prefab_instance_of(object);
      if (top == nullptr) {
        return "It is of no prefab.";
      }
      const natural_t top_id = top->id;
      const std::string prefab_path = top->prefab;
      const filepath file = file_of(prefab_path);
      /// a value still being dragged is its own step, closed before the scene is made again
      if (editor.edit_tracker.session_active) {
        editor.edit_tracker.idle_frames = editor_services::scene_edit_tracker::kIdleFramesToCommit;
        editor.tick_edit_tracker();
      }
      /// what another prefab was changed to is in the scene before this one is compared
      settle_owed(editor, *s);

      const scene_document doc = serialization::capture_scene(*s, serialization::default_codec_services());
      const opt<instance> of = find_instance(doc, top_id);
      if (!of.has_value() || file.empty()) {
        return std::format("The prefab '{}' cannot be read.", prefab_path);
      }

      const bool all = component.empty() && field.empty();
      scene_document next = *of->prefab;
      written_instance written = { .top = top_id };
      if (all) {
        next = rebuilt_prefab(doc, *of, written.ids);
      } else {
        const auto of_prefab = of->to_prefab.find(object);
        const auto base = of_prefab != of->to_prefab.end() ? std::ranges::find(next.objects, of_prefab->second, &object_record::file_id) : next.objects.end();
        if (base == next.objects.end()) {
          return "The prefab has no such object to write it into.";
        }
        const size_t index = of->members.at(of_prefab->second);
        if (!write_record(*base, doc.objects[index], index == of->top, *of, component, field)) {
          return "The prefab has it so already.";
        }
      }

      if (!serialization::save_scene_document(next, file)) {
        return std::format("The prefab could not be written to '{}'.", file.string());
      }
      serialization::prefab_library& library = serialization::prefabs();
      library.keep_replaced(true);
      library.put(file, std::move(next));
      settle_owed(editor, *s, all ? &written : nullptr);
      /// the file is written: no step before this one leads back to what the scene was made of
      editor.forget_edit_history(/*now_unsaved=*/true);
      CORE_LOG_INFO("Wrote the prefab '{}' from its instance.", file.string());
      return {};
    }

    void cut_loose(editor_services& editor, natural_t object) {
      scene* s = editor.current_selection.scene_ptr;
      if (s == nullptr || s->prefab_instance_of(object) == nullptr) {
        return;
      }
      editor.begin_edit("Cut Loose From Prefab");
      s->cut_loose_from_prefab(object);
      editor.end_edit();
    }

    void tick(editor_services& editor) {
      PROFILE_SECTION("prefab_edits::tick");
      /// how many frames go by between two looks at the prefabs' files
      constexpr uint32_t kFramesBetween = 30;
      serialization::prefab_library& library = serialization::prefabs();
      library.keep_replaced(true);
      if (++editor.prefab_changes.frames < kFramesBetween) {
        return;
      }
      editor.prefab_changes.frames = 0;
      library.read_stale();
      gather(editor);

      scene* s = editor.current_selection.scene_ptr;
      if (s == nullptr || in_play(*s) || editor.edit_tracker.open_edits > 0 || editor.edit_tracker.session_active || !editor.prefab_changes.owed.contains(s->id)) {
        return;
      }
      if (settle_owed(editor, *s)) {
        editor.forget_edit_history(/*now_unsaved=*/false);
        CORE_LOG_INFO("A prefab was changed: its instances in '{}' were made again, each keeping what it differs in.", s->name);
      }
    }

    serialization::scene_document document_to_save(editor_services& editor, scene& s) {
      PROFILE_SECTION("prefab_edits::document_to_save");
      const serialization::codec_services& services = serialization::default_codec_services();
      /// what a prefab was changed to is in its instances before they are compared with it
      if (!in_play(s)) {
        serialization::prefabs().read_stale();
        if (settle_owed(editor, s)) {
          editor.forget_edit_history(/*now_unsaved=*/true);
        }
      }
      scene_document whole = serialization::capture_scene(s, services);
      /// a file has the ids its objects keep, and not the ones they have since the last
      ///  play or undo: saved again with nothing changed, it is the same file
      const ostd::map<natural_t, natural_t> kept = serialization::number_by_kept_ids(whole);
      serialization::link_report report = {};
      scene_document linked = serialization::link_instances(whole, services.prefab_of, &report);
      for (const std::string& note : report.notes) {
        CORE_LOG_WARN("scene '{}': {}", s.name, note);
      }
      for (const natural_t top : report.cut_loose) {
        /// the report names an object as the document does
        const scene_object* loose = kept.empty() ? s.find_object(top) : s.find_object_by_file_id(top);
        if (loose != nullptr) {
          s.cut_loose_from_prefab(loose->id);
        }
      }
      if (!report.cut_loose.empty() && editor.current_selection.scene_ptr == &s && !in_play(s)) {
        /// the scene is not what the last step left: the next one starts from what it is
        editor.edit_tracker.baseline = s.capture_snapshot();
      }
      return linked;
    }

  }  // namespace prefab_edits
}  // namespace other
