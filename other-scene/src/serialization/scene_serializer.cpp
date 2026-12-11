/**
 * \file serialization/scene_serializer.cpp
 **/
#include "serialization/scene_serializer.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <mutex>

#include "core/logger.hpp"
#include "core/profiler.hpp"
#include "file/path_helpers.hpp"
#include "serialization/prefab_link.hpp"
#include "serialization/scene_field_codec.hpp"

#include "script/scripting_environment.hpp"

#include "scene/scene.hpp"

namespace other {
  namespace serialization {
    namespace {

      constexpr std::array<uint8_t, 4> kSceneBinaryMagic = { 'O', 'S', 'C', 'N' };
      /// 2: an object says which prefab it is the top of, and which object of a prefab it was made from
      /// 3: the byte that said whether an object is visible says in its second bit that it
      ///  is switched off. what an older reader wrote is 0 or 1, and reads as switched on
      /// 4: an object says the id it keeps in its scene's file
      constexpr uint16_t kSceneBinaryFormatVersion = 4;
      constexpr uint8_t kObjectVisibleBit = 1;
      constexpr uint8_t kObjectInactiveBit = 2;
      constexpr uint16_t kOldestSceneBinaryFormatVersion = 1;

      void capture_object_recursive(scene& s, natural_t object_id, natural_t parent_file_id, const codec_services& services, scene_document& doc) {
        scene_object* object = s.find_object(object_id);
        OTHER_ASSERT(object != nullptr, "scene tree yielded an id without an object ({})", object_id);

        object_record record = {
          .file_id = object->id,
          .parent_file_id = parent_file_id,
          .name = object->name,
          .visible = object->visible,
          .tags = s.get_object_tags(object->id),
          .components = {},
          .active = object->active,
          .prefab = object->prefab,
          .prefab_object = object->prefab_object,
          .kept_id = object->file_id,
        };

        for (const component_codec& codec : component_codecs()) {
          if (!codec.has(s, object)) {
            continue;
          }
          ostd::vector<uint8_t> payload = codec.capture(s, object, services);
          if (codec.implicit && payload.empty()) {
            continue;
          }
          record.components.push_back(component_record{ .key_hash = codec.key_hash, .payload = std::move(payload) });
        }

        doc.objects.push_back(std::move(record));

        for (const natural_t child_id : s.get_children_ids(object_id)) {
          capture_object_recursive(s, child_id, object->id, services, doc);
        }
      }

    }  // namespace

    scene_document capture_scene(scene& s, const codec_services& services) {
      PROFILE_SECTION("capture_scene");
      scene_document doc = {};
      doc.schema_version = scene_document::kCurrentSchemaVersion;
      doc.name = s.name;
      doc.script = s.script_source;
      doc.clear_color = s.get_storage().clear_color;

      const natural_t root_id = s.root_object().id;
      for (const natural_t child_id : s.get_children_ids(root_id)) {
        capture_object_recursive(s, child_id, /*parent_file_id=*/0, services, doc);
      }
      return doc;
    }

    ostd::map<natural_t, natural_t> number_by_kept_ids(scene_document& doc) {
      PROFILE_SECTION("number_by_kept_ids");
      ostd::map<natural_t, natural_t> ids = {};
      ostd::set<natural_t> kept = {};
      for (const object_record& record : doc.objects) {
        if (record.kept_id == 0 || record.linked || !kept.insert(record.kept_id).second) {
          return {};
        }
        ids[record.file_id] = record.kept_id;
      }
      for (object_record& record : doc.objects) {
        record.file_id = record.kept_id;
        if (const auto parent = ids.find(record.parent_file_id); parent != ids.end()) {
          record.parent_file_id = parent->second;
        }
        for (component_record& component : record.components) {
          const component_codec* codec = find_component_codec(component.key_hash);
          if (codec != nullptr && codec->remap_objects != nullptr) {
            /// every object of the scene is in the document: what names another is none's
            component.payload = codec->remap_objects(component.payload, ids, /*keep_others=*/false);
          }
        }
      }
      return ids;
    }

    namespace {

      /// the shared instantiation loop: records with parent_file_id 0 land under
      /// @p root_parent (nullptr = scene root). file_ids says the document is a scene's
      ///  file, whose ids are the ones its objects keep
      void instantiate_records(scene& s, const scene_document& doc, scene_object* root_parent, const codec_services& services,
                               ostd::map<natural_t, natural_t>& id_remap, bool file_ids) {
        /// a capture says the id each object keeps. in a file the ids are those ids
        const bool captured = std::ranges::any_of(doc.objects, [](const object_record& record) -> bool { return record.kept_id != 0; });
        /// a behavior is told it is awake once every object of the document is made, not
        ///  while the ones after its own are still missing
        scripting_environment* script_env = subsystem<scripting_environment>::inert ? nullptr : subsystem<scripting_environment>::get();
        if (script_env != nullptr) {
          script_env->defer_behavior_awake(true);
        }

        for (const object_record& record : doc.objects) {
          scene_object* parent = root_parent;
          if (record.parent_file_id != 0) {
            const auto it = id_remap.find(record.parent_file_id);
            if (it == id_remap.end()) {
              CORE_LOG_ERROR("scene document object '{}' references unknown parent {:#x}; parenting to root", record.name, record.parent_file_id);
            } else {
              parent = s.find_object(it->second);
            }
          }

          /// a play-stop restore reads this to give the rebuilt object its managed instance back
          s.set_pending_object_source_id(record.file_id);
          scene_object& object = s.create_object(record.name, parent);
          id_remap[record.file_id] = object.id;
          /// kept where no object of the scene has it: a duplicate keeps the new one it has
          const natural_t in_a_file = file_ids ? record.file_id : 0;
          s.keep_object_file_id(object.id, captured ? record.kept_id : in_a_file);
          /// before its components: a body made for what is switched off is made out of the world
          s.set_object_visible(object.id, record.visible);
          s.set_object_active(object.id, record.active);
          /// a link is text the object keeps and a save writes back: one written before the
          ///  project's mount named its files would stay so through every save
          object.prefab = rename_from_working_directory(record.prefab);
          object.prefab_object = record.prefab_object;
          /// as the scene was saved: its components come after, so no rule can be asked yet
          for (const std::string& tag : record.tags) {
            s.restore_object_tag(object.id, tag);
          }

          for (const component_record& component : record.components) {
            const component_codec* codec = find_component_codec(component.key_hash);
            if (codec == nullptr) {
              CORE_LOG_WARN("scene document object '{}' carries unknown component {:#018x}; skipped", record.name, component.key_hash);
              continue;
            }
            codec->apply(s, &object, component.payload, services);
          }
        }

        /// what refers to another object of the document waits until all of them exist
        for (const object_record& record : doc.objects) {
          const auto made = id_remap.find(record.file_id);
          scene_object* object = made != id_remap.end() ? s.find_object(made->second) : nullptr;
          if (object == nullptr) {
            continue;
          }
          for (const component_record& component : record.components) {
            const component_codec* codec = find_component_codec(component.key_hash);
            if (codec != nullptr && codec->finish != nullptr) {
              codec->finish(s, object, component.payload, services, id_remap);
            }
          }
        }

        if (script_env != nullptr) {
          script_env->defer_behavior_awake(false);
        }
      }

    }  // namespace

    void instantiate_scene(scene& s, const scene_document& doc, const codec_services& services,
                           ostd::map<natural_t, natural_t>* out_id_remap) {
      PROFILE_SECTION("instantiate_scene");
      s.get_storage().clear_color = doc.clear_color;

      ostd::map<natural_t, natural_t> id_remap = {};
      if (has_linked_instances(doc)) {
        ostd::vector<std::string> warnings = {};
        const scene_document whole = expand_instances(doc, services.prefab_of, &warnings);
        for (const std::string& warning : warnings) {
          CORE_LOG_ERROR("scene '{}': {}", doc.name, warning);
        }
        instantiate_records(s, whole, nullptr, services, id_remap, /*file_ids=*/true);
      } else {
        instantiate_records(s, doc, nullptr, services, id_remap, /*file_ids=*/true);
      }
      if (out_id_remap != nullptr) {
        *out_id_remap = std::move(id_remap);
      }
    }

    scene_document capture_object_subtree(scene& s, natural_t root_object_id, const codec_services& services) {
      PROFILE_SECTION("capture_object_subtree");
      scene_document doc = {};
      doc.schema_version = scene_document::kCurrentSchemaVersion;
      scene_object* root = s.find_object(root_object_id);
      if (root == nullptr) {
        CORE_LOG_ERROR("capture_object_subtree: no object {}", root_object_id);
        return doc;
      }
      doc.name = root->name;
      capture_object_recursive(s, root_object_id, /*parent_file_id=*/0, services, doc);
      return doc;
    }

    void instantiate_subtree(scene& s, const scene_document& doc, scene_object* parent, const codec_services& services,
                             ostd::map<natural_t, natural_t>* out_id_remap) {
      PROFILE_SECTION("instantiate_subtree");
      ostd::map<natural_t, natural_t> id_remap = {};
      if (has_linked_instances(doc)) {
        ostd::vector<std::string> warnings = {};
        const scene_document whole = expand_instances(doc, services.prefab_of, &warnings);
        for (const std::string& warning : warnings) {
          CORE_LOG_ERROR("'{}': {}", doc.name, warning);
        }
        instantiate_records(s, whole, parent, services, id_remap, /*file_ids=*/false);
      } else {
        instantiate_records(s, doc, parent, services, id_remap, /*file_ids=*/false);
      }
      if (out_id_remap != nullptr) {
        *out_id_remap = std::move(id_remap);
      }
    }

    /// -- binary ------------------------------------------------------------

    ostd::vector<uint8_t> write_scene_binary(const scene_document& doc) {
      PROFILE_SECTION("write_scene_binary");
      using namespace field_codec;

      ostd::vector<uint8_t> out = {};
      out.insert(out.end(), kSceneBinaryMagic.begin(), kSceneBinaryMagic.end());
      write_raw<uint16_t>(kSceneBinaryFormatVersion, out);
      write_raw<uint16_t>(0, out);  /// flags
      write_raw<uint32_t>(doc.schema_version, out);
      write_sized_string(doc.name, out);
      write_sized_string(doc.script, out);
      write_raw(doc.clear_color, out);

      OTHER_ASSERT(doc.objects.size() <= std::numeric_limits<uint32_t>::max(), "scene document too large");
      write_raw<uint32_t>(static_cast<uint32_t>(doc.objects.size()), out);
      {
        PROFILE_SECTION("write_scene_binary--objects");
        for (const object_record& record : doc.objects) {
          OTHER_ASSERT(!record.linked, "'{}' is written as what differs from its prefab: a scene's bytes hold every object whole (expand_instances first).", record.name);
          write_raw<natural_t>(record.file_id, out);
          write_raw<natural_t>(record.parent_file_id, out);
          write_sized_string(record.name, out);
          write_raw<uint8_t>(static_cast<uint8_t>((record.visible ? kObjectVisibleBit : 0) | (record.active ? 0 : kObjectInactiveBit)), out);
          write_sized_string(record.prefab, out);
          write_raw<natural_t>(record.prefab_object, out);
          write_raw<natural_t>(record.kept_id, out);

          OTHER_ASSERT(record.tags.size() <= std::numeric_limits<uint16_t>::max(), "too many tags on object '{}'", record.name);
          write_raw<uint16_t>(static_cast<uint16_t>(record.tags.size()), out);
          for (const std::string& tag : record.tags) {
            write_sized_string(tag, out);
          }

          OTHER_ASSERT(record.components.size() <= std::numeric_limits<uint16_t>::max(), "too many components on object '{}'", record.name);
          write_raw<uint16_t>(static_cast<uint16_t>(record.components.size()), out);
          for (const component_record& component : record.components) {
            write_raw<natural_t>(component.key_hash, out);
            OTHER_ASSERT(component.payload.size() <= std::numeric_limits<uint32_t>::max(), "component payload too large on object '{}'", record.name);
            write_raw<uint32_t>(static_cast<uint32_t>(component.payload.size()), out);
            out.insert(out.end(), component.payload.begin(), component.payload.end());
          }
        }
      }
      return out;
    }

    scene_parse_result parse_scene_binary(std::span<const uint8_t> bytes) {
      PROFILE_SECTION("parse_scene_binary");
      using namespace field_codec;
      size_t offset = 0;

      std::array<uint8_t, 4> magic = {};
      for (uint8_t& b : magic) {
        if (!read_raw(bytes, offset, b)) {
          return scene_parse_result::fail("truncated scene binary (magic)");
        }
      }
      if (magic != kSceneBinaryMagic) {
        return scene_parse_result::fail("not a scene binary (bad magic)");
      }

      uint16_t format_version = 0;
      uint16_t flags = 0;
      scene_document doc = {};
      if (!read_raw(bytes, offset, format_version) || !read_raw(bytes, offset, flags) || !read_raw(bytes, offset, doc.schema_version)) {
        return scene_parse_result::fail("truncated scene binary (header)");
      }
      if (format_version < kOldestSceneBinaryFormatVersion || format_version > kSceneBinaryFormatVersion) {
        return scene_parse_result::fail(std::format("unsupported scene binary format version {} (expected {} to {})", format_version, kOldestSceneBinaryFormatVersion, kSceneBinaryFormatVersion));
      }

      if (!read_sized_string(bytes, offset, doc.name) || !read_sized_string(bytes, offset, doc.script) || !read_raw(bytes, offset, doc.clear_color)) {
        return scene_parse_result::fail("truncated scene binary (scene fields)");
      }

      uint32_t object_count = 0;
      if (!read_raw(bytes, offset, object_count)) {
        return scene_parse_result::fail("truncated scene binary (object count)");
      }

      ostd::vector<std::string> warnings = {};
      ostd::set<natural_t> seen_ids = {};
      {
        PROFILE_SECTION("parse_scene_binary--objects");
        for (uint32_t i = 0; i < object_count; ++i) {
          object_record record = {};
          uint8_t visible = 1;
          if (!read_raw(bytes, offset, record.file_id) || !read_raw(bytes, offset, record.parent_file_id) ||
              !read_sized_string(bytes, offset, record.name) || !read_raw(bytes, offset, visible)) {
            return scene_parse_result::fail(std::format("truncated scene binary (object {})", i));
          }
          record.visible = (visible & kObjectVisibleBit) != 0;
          record.active = (visible & kObjectInactiveBit) == 0;
          /// before version 2 no object was of a prefab
          if (format_version >= 2 && (!read_sized_string(bytes, offset, record.prefab) || !read_raw(bytes, offset, record.prefab_object))) {
            return scene_parse_result::fail(std::format("truncated scene binary (object '{}' prefab)", record.name));
          }
          /// before version 4 no object said the id it keeps
          if (format_version >= 4 && !read_raw(bytes, offset, record.kept_id)) {
            return scene_parse_result::fail(std::format("truncated scene binary (object '{}' kept id)", record.name));
          }

          if (record.file_id == 0 || !seen_ids.insert(record.file_id).second) {
            return scene_parse_result::fail(std::format("scene binary object {} has invalid or duplicate id {:#x}", i, record.file_id));
          }
          if (record.parent_file_id != 0 && !seen_ids.contains(record.parent_file_id)) {
            return scene_parse_result::fail(std::format("scene binary object '{}' references parent {:#x} that does not precede it", record.name, record.parent_file_id));
          }

          uint16_t tag_count = 0;
          if (!read_raw(bytes, offset, tag_count)) {
            return scene_parse_result::fail(std::format("truncated scene binary (object '{}' tags)", record.name));
          }
          for (uint16_t t = 0; t < tag_count; ++t) {
            std::string tag = "";
            if (!read_sized_string(bytes, offset, tag)) {
              return scene_parse_result::fail(std::format("truncated scene binary (object '{}' tag {})", record.name, t));
            }
            record.tags.push_back(std::move(tag));
          }

          uint16_t component_count = 0;
          if (!read_raw(bytes, offset, component_count)) {
            return scene_parse_result::fail(std::format("truncated scene binary (object '{}' components)", record.name));
          }
          for (uint16_t c = 0; c < component_count; ++c) {
            component_record component = {};
            uint32_t payload_size = 0;
            if (!read_raw(bytes, offset, component.key_hash) || !read_raw(bytes, offset, payload_size) || offset + payload_size > bytes.size()) {
              return scene_parse_result::fail(std::format("truncated scene binary (object '{}' component {})", record.name, c));
            }
            component.payload.assign(bytes.begin() + offset, bytes.begin() + offset + payload_size);
            offset += payload_size;
            record.components.push_back(std::move(component));
          }

          doc.objects.push_back(std::move(record));
        }
      }

      if (offset != bytes.size()) {
        warnings.push_back(std::format("{} trailing bytes after scene binary payload", bytes.size() - offset));
      }
      return scene_parse_result::ok(std::move(doc), std::move(warnings));
    }

    /// -- toml --------------------------------------------------------------

    namespace {

      constexpr std::string_view kPrefabKey = "prefab";
      constexpr std::string_view kPrefabObjectKey = "prefab-object";
      constexpr std::string_view kPrefabObjectsKey = "prefab-objects";
      constexpr std::string_view kDiffersKey = "differs";

      void write_components(const ostd::vector<component_record>& components, toml_writer& w, const std::string_view under) {
        for (const component_record& component : components) {
          const component_codec* codec = find_component_codec(component.key_hash);
          if (codec == nullptr) {
            w.comment(std::format("unknown component {:#018x} omitted", component.key_hash));
            continue;
          }
          const std::string table_path = std::format("{}.{}", under, codec->key);
          w.table(table_path);
          codec->payload_to_toml(component.payload, w, table_path);
        }
      }

      /// iterates codecs in registration order for stable payload order, then flags unknowns
      void read_components(const toml::table& components, const std::string& of, ostd::vector<component_record>& out, ostd::vector<std::string>& warnings) {
        for (const component_codec& codec : component_codecs()) {
          const toml::table* component_table = components.get_as<toml::table>(codec.key);
          if (component_table == nullptr) {
            continue;
          }
          out.push_back(component_record{
            .key_hash = codec.key_hash,
            .payload = codec.payload_from_toml(*component_table, warnings),
          });
        }
        for (const auto& [key, node] : components) {
          if (find_component_codec(std::string_view{ key.str() }) == nullptr) {
            warnings.push_back(std::format("object '{}' has unknown component table '{}'; ignored", of, std::string{ key.str() }));
          }
        }
      }

    }  // namespace

    std::string write_scene_toml(const scene_document& doc) {
      PROFILE_SECTION("write_scene_toml");
      toml_writer w;
      w.comment("other environment scene document");
      w.table("scene");
      w.key("schema-version", doc.schema_version);
      w.key("name", doc.name);
      if (!doc.script.empty()) {
        w.key("script", doc.script);
      }
      const std::array<float, 4> clear_color = { doc.clear_color.r, doc.clear_color.g, doc.clear_color.b, doc.clear_color.a };
      w.key_array("clear-color", clear_color);

      {
        PROFILE_SECTION("write_scene_toml--objects");
        for (const object_record& record : doc.objects) {
          w.blank();
          w.table_array("objects");
          w.key("id", record.file_id);
          if (record.parent_file_id != 0) {
            w.key("parent", record.parent_file_id);
          }
          w.key("name", record.name);
          if (!record.visible) {
            w.key("visible", false);
          }
          if (!record.active) {
            w.key("active", false);
          }
          if (!record.tags.empty()) {
            w.key_array("tags", record.tags);
          }
          if (!record.prefab.empty()) {
            w.key(kPrefabKey, record.prefab);
          }
          if (record.linked) {
            /// what is under the top is not records: each object of the prefab, and the
            ///  id the one made from it has in this scene, two numbers at a time
            ostd::vector<natural_t> made_as = {};
            for (const object_difference& differs : record.differs) {
              made_as.push_back(differs.prefab_object);
              made_as.push_back(differs.file_id);
            }
            if (!made_as.empty()) {
              w.key_array(kPrefabObjectsKey, made_as);
            }
          } else if (record.prefab_object != 0) {
            w.key(kPrefabObjectKey, record.prefab_object);
          }

          write_components(record.components, w, "objects.components");

          if (record.linked) {
            for (const object_difference& differs : record.differs) {
              if (!differs.name.has_value() && !differs.visible.has_value() && !differs.active.has_value() && !differs.tags.has_value() && differs.components.empty()) {
                continue;
              }
              w.table_array("objects.differs");
              w.key("object", differs.prefab_object);
              if (differs.name.has_value()) {
                w.key("name", *differs.name);
              }
              if (differs.visible.has_value()) {
                w.key("visible", *differs.visible);
              }
              if (differs.active.has_value()) {
                w.key("active", *differs.active);
              }
              if (differs.tags.has_value()) {
                w.key_array("tags", *differs.tags);
              }
              write_components(differs.components, w, "objects.differs.components");
            }
          }
        }
      }
      return w.str();
    }

    scene_parse_result parse_scene_toml(std::string_view text) {
      PROFILE_SECTION("parse_scene_toml");
      toml::table root;
      {
        PROFILE_SECTION("parse_scene_toml--toml-parse");
        try {
          root = toml::parse(text);
        } catch (const toml::parse_error& e) {
          return scene_parse_result::fail(std::format("toml parse error: {}", std::string{ e.description() }));
        } catch (const std::exception& e) {
          return scene_parse_result::fail(std::format("toml parse error: {}", e.what()));
        }
      }

      const toml::table* scene_table = root.get_as<toml::table>("scene");
      if (scene_table == nullptr) {
        return scene_parse_result::fail("scene document missing [scene] table");
      }

      scene_document doc = {};
      ostd::vector<std::string> warnings = {};

      doc.schema_version = static_cast<uint32_t>(scene_table->get("schema-version") != nullptr ? scene_table->get("schema-version")->value_or<int64_t>(scene_document::kCurrentSchemaVersion) : scene_document::kCurrentSchemaVersion);
      if (doc.schema_version > scene_document::kCurrentSchemaVersion) {
        warnings.push_back(std::format("scene schema-version {} is newer than supported {}; unknown data will be skipped", doc.schema_version, scene_document::kCurrentSchemaVersion));
      }
      doc.name = scene_table->get("name") != nullptr ? scene_table->get("name")->value_or<std::string>("") : "";
      doc.script = scene_table->get("script") != nullptr ? scene_table->get("script")->value_or<std::string>("") : "";

      if (const toml::array* color = scene_table->get_as<toml::array>("clear-color"); color != nullptr && color->size() == 4) {
        for (size_t i = 0; i < 4; ++i) {
          doc.clear_color[static_cast<glm::length_t>(i)] = static_cast<float>(color->get(i)->value_or<double>(0.0));
        }
      }

      ostd::set<natural_t> seen_ids = {};
      natural_t next_synthetic_id = 1;
      if (const toml::array* objects = root.get_as<toml::array>("objects"); objects != nullptr) {
        PROFILE_SECTION("parse_scene_toml--objects");
        for (size_t i = 0; i < objects->size(); ++i) {
          const toml::table* object_table = objects->get(i)->as_table();
          if (object_table == nullptr) {
            return scene_parse_result::fail(std::format("[[objects]] entry {} is not a table", i));
          }

          object_record record = {};
          record.file_id = static_cast<natural_t>(object_table->get("id") != nullptr ? object_table->get("id")->value_or<int64_t>(0) : 0);
          if (record.file_id == 0) {
            /// ids are optional in hand-authored files; synthesize document-unique ones
            while (seen_ids.contains(next_synthetic_id)) {
              ++next_synthetic_id;
            }
            record.file_id = next_synthetic_id;
          }
          if (!seen_ids.insert(record.file_id).second) {
            return scene_parse_result::fail(std::format("[[objects]] entry {} has duplicate id {}", i, record.file_id));
          }

          record.parent_file_id = static_cast<natural_t>(object_table->get("parent") != nullptr ? object_table->get("parent")->value_or<int64_t>(0) : 0);
          if (record.parent_file_id != 0 && !seen_ids.contains(record.parent_file_id)) {
            return scene_parse_result::fail(std::format("[[objects]] entry '{}' references parent {} that does not precede it", record.name, record.parent_file_id));
          }

          record.name = object_table->get("name") != nullptr ? object_table->get("name")->value_or<std::string>("") : "";
          if (record.name.empty()) {
            return scene_parse_result::fail(std::format("[[objects]] entry {} is missing a name", i));
          }
          record.visible = object_table->get("visible") != nullptr ? object_table->get("visible")->value_or<bool>(true) : true;
          record.active = object_table->get("active") != nullptr ? object_table->get("active")->value_or<bool>(true) : true;

          if (const toml::array* tags = object_table->get_as<toml::array>("tags"); tags != nullptr) {
            for (size_t t = 0; t < tags->size(); ++t) {
              if (const auto tag = tags->get(t)->value<std::string>(); tag.has_value()) {
                record.tags.push_back(*tag);
              } else {
                warnings.push_back(std::format("object '{}' has a non-string tag; ignored", record.name));
              }
            }
          }

          if (const toml::table* components = object_table->get_as<toml::table>("components"); components != nullptr) {
            read_components(*components, record.name, record.components, warnings);
          }

          /// of a prefab: whole, where it says which object of the prefab it was made from,
          ///  and otherwise the top of an instance written as what differs
          record.prefab = object_table->get(kPrefabKey) != nullptr ? object_table->get(kPrefabKey)->value_or<std::string>("") : "";
          record.prefab_object = static_cast<natural_t>(object_table->get(kPrefabObjectKey) != nullptr ? object_table->get(kPrefabObjectKey)->value_or<int64_t>(0) : 0);
          record.linked = !record.prefab.empty() && record.prefab_object == 0;
          if (record.linked) {
            if (const toml::array* made_as = object_table->get_as<toml::array>(kPrefabObjectsKey); made_as != nullptr) {
              for (size_t pair = 0; pair + 1 < made_as->size(); pair += 2) {
                object_difference differs = {
                  .prefab_object = static_cast<natural_t>(made_as->get(pair)->value_or<int64_t>(0)),
                  .file_id = static_cast<natural_t>(made_as->get(pair + 1)->value_or<int64_t>(0)),
                };
                if (differs.prefab_object == 0 || differs.file_id == 0 || !seen_ids.insert(differs.file_id).second) {
                  return scene_parse_result::fail(std::format("[[objects]] entry '{}' has an object of its prefab with no id, or with one that is taken ({})", record.name, differs.file_id));
                }
                record.differs.push_back(std::move(differs));
              }
            }
            if (const toml::array* said = object_table->get_as<toml::array>(kDiffersKey); said != nullptr) {
              for (size_t d = 0; d < said->size(); ++d) {
                const toml::table* differs_table = said->get(d)->as_table();
                if (differs_table == nullptr) {
                  continue;
                }
                const natural_t of_prefab = static_cast<natural_t>(differs_table->get("object") != nullptr ? differs_table->get("object")->value_or<int64_t>(0) : 0);
                auto differs = std::ranges::find(record.differs, of_prefab, &object_difference::prefab_object);
                if (differs == record.differs.end()) {
                  warnings.push_back(std::format("object '{}' says what differs for object {} of its prefab, which it does not name in '{}'; ignored", record.name, of_prefab, kPrefabObjectsKey));
                  continue;
                }
                if (const auto name = differs_table->get("name") != nullptr ? differs_table->get("name")->value<std::string>() : std::nullopt; name.has_value()) {
                  differs->name = *name;
                }
                if (const auto visible = differs_table->get("visible") != nullptr ? differs_table->get("visible")->value<bool>() : std::nullopt; visible.has_value()) {
                  differs->visible = *visible;
                }
                if (const auto active = differs_table->get("active") != nullptr ? differs_table->get("active")->value<bool>() : std::nullopt; active.has_value()) {
                  differs->active = *active;
                }
                if (const toml::array* tags = differs_table->get_as<toml::array>("tags"); tags != nullptr) {
                  differs->tags = ostd::vector<std::string>{};
                  for (size_t t = 0; t < tags->size(); ++t) {
                    if (const auto tag = tags->get(t)->value<std::string>(); tag.has_value()) {
                      differs->tags->push_back(*tag);
                    }
                  }
                }
                if (const toml::table* components = differs_table->get_as<toml::table>("components"); components != nullptr) {
                  read_components(*components, record.name, differs->components, warnings);
                }
              }
            }
          }

          doc.objects.push_back(std::move(record));
        }
      }

      return scene_parse_result::ok(std::move(doc), std::move(warnings));
    }

    /// -- files -------------------------------------------------------------

    namespace {

      bool names_memory_asset(const scene_document& doc) {
        return std::ranges::any_of(collect_scene_asset_refs(doc), [](const component_asset_ref& ref) -> bool { return asset::is_memory_path(ref.path); });
      }

      /// takes out of a document every reference to an asset made in memory, which no file
      ///  can name. each is told an object that had any, and their paths. returns how many
      size_t drop_memory_asset_refs(scene_document& doc, const std::function<void(const object_record&, const std::string&)>& each) {
        size_t dropped = 0;
        for (object_record& object : doc.objects) {
          std::string paths = "";
          const asset_path_rewrite_fn rewrite = [&dropped, &paths](const std::string& path) -> std::string {
            if (!asset::is_memory_path(path)) {
              return path;
            }
            ++dropped;
            paths += std::format("{}'{}'", paths.empty() ? "" : ", ", path);
            return "";
          };
          const auto rewrite_in = [&rewrite](ostd::vector<component_record>& components) {
            for (component_record& component : components) {
              const component_codec* codec = find_component_codec(component.key_hash);
              if (codec != nullptr && codec->rewrite_asset_refs != nullptr) {
                component.payload = codec->rewrite_asset_refs(component.payload, rewrite);
              }
            }
          };
          rewrite_in(object.components);
          for (object_difference& differs : object.differs) {
            rewrite_in(differs.components);
          }
          if (!paths.empty() && each != nullptr) {
            each(object, paths);
          }
        }
        return dropped;
      }

    }  // namespace

    scene_parse_result load_scene_document(const filepath& path) {
      PROFILE_SECTION("load_scene_document");
      std::ifstream in(path, std::ios::binary);
      if (!in.is_open()) {
        return scene_parse_result::fail(std::format("failed to open scene file '{}'", path.string()));
      }
      ostd::vector<char> contents{ std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };

      const std::string extension = path.extension().string();
      const bool text = extension == kSceneTomlExtension || extension == kPrefabTomlExtension;
      if (!text && extension != kSceneBinaryExtension && extension != kPrefabBinaryExtension) {
        return scene_parse_result::fail(std::format("'{}' is not a scene document ({}/{} expected)", path.string(), kSceneTomlExtension, kSceneBinaryExtension));
      }
      scene_parse_result parsed = text ? parse_scene_toml(std::string_view{ contents.data(), contents.size() }) : parse_scene_binary(std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(contents.data()), contents.size()));
      /// a file written before these were kept out of files may name an asset a script made:
      ///  there is no such file to look for, so it is read as no asset
      if (parsed.document.has_value() && names_memory_asset(*parsed.document)) {
        const size_t dropped = drop_memory_asset_refs(*parsed.document, nullptr);
        CORE_LOG_DEBUG("'{}' names {} asset(s) made in memory, which no file can name: read as none.", path.string(), dropped);
      }
      return parsed;
    }

    namespace {

      struct good_file {
        std::filesystem::file_time_type written = {};
        ostd::vector<std::string> warnings = {};
      };

      /// a scene's pipeline can read off the main thread
      std::mutex good_files_lock;

      ostd::unordered_map<std::string, good_file>& good_files() {
        static ostd::unordered_map<std::string, good_file> files;
        return files;
      }

      struct kept_file {
        std::filesystem::file_time_type written = {};
        scene_parse_result parsed = {};
      };

      /// under good_files_lock
      ostd::unordered_map<std::string, kept_file>& kept_files() {
        static ostd::unordered_map<std::string, kept_file> files;
        return files;
      }

    }  // namespace

    void note_good_scene_file(const filepath& path, const ostd::vector<std::string>& warnings) {
      std::error_code failed;
      const std::filesystem::file_time_type written = std::filesystem::last_write_time(path, failed);
      if (failed) {
        return;
      }
      std::lock_guard lock(good_files_lock);
      good_files().insert_or_assign(normalize_lexical(std::filesystem::absolute(path)), good_file{ .written = written, .warnings = warnings });
    }

    opt<ostd::vector<std::string>> good_scene_file(const filepath& path) {
      std::error_code failed;
      const std::filesystem::file_time_type written = std::filesystem::last_write_time(path, failed);
      if (failed) {
        return std::nullopt;
      }
      std::lock_guard lock(good_files_lock);
      const auto noted = good_files().find(normalize_lexical(std::filesystem::absolute(path)));
      if (noted == good_files().end() || noted->second.written != written) {
        return std::nullopt;
      }
      return noted->second.warnings;
    }

    void keep_scene_document(const filepath& path, scene_parse_result&& parsed) {
      std::error_code failed;
      const std::filesystem::file_time_type written = std::filesystem::last_write_time(path, failed);
      if (failed || !parsed.success()) {
        return;
      }
      std::lock_guard lock(good_files_lock);
      kept_files().insert_or_assign(normalize_lexical(std::filesystem::absolute(path)), kept_file{ .written = written, .parsed = std::move(parsed) });
    }

    opt<scene_parse_result> take_scene_document(const filepath& path) {
      std::error_code failed;
      const std::filesystem::file_time_type written = std::filesystem::last_write_time(path, failed);
      std::lock_guard lock(good_files_lock);
      const auto kept = kept_files().find(normalize_lexical(std::filesystem::absolute(path)));
      if (kept == kept_files().end()) {
        return std::nullopt;
      }
      opt<scene_parse_result> parsed = std::nullopt;
      if (!failed && kept->second.written == written) {
        parsed = std::move(kept->second.parsed);
      }
      kept_files().erase(kept);
      return parsed;
    }

    void drop_kept_scene_documents() {
      std::lock_guard lock(good_files_lock);
      kept_files().clear();
    }

    bool save_scene_document(const scene_document& doc, const filepath& path) {
      PROFILE_SECTION("save_scene_document");
      /// a file never names what is not a file: an asset a script made is saved as none,
      ///  and the script gives it again when it runs
      if (names_memory_asset(doc)) {
        scene_document kept = doc;
        drop_memory_asset_refs(kept, [&path](const object_record& object, const std::string& paths) {
          CORE_LOG_INFO("'{}' has what a script made in memory ({}), which no file can name: '{}' is saved with none in its place.", object.name, paths, path.filename().string());
        });
        return save_scene_document(kept, path);
      }
      const std::string extension = path.extension().string();
      std::ofstream out(path, std::ios::binary | std::ios::trunc);
      if (!out.is_open()) {
        CORE_LOG_ERROR("failed to open '{}' for writing", path.string());
        return false;
      }

      if (extension == kSceneTomlExtension || extension == kPrefabTomlExtension) {
        const std::string text = write_scene_toml(doc);
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
        return out.good();
      }
      if (extension == kSceneBinaryExtension || extension == kPrefabBinaryExtension) {
        const ostd::vector<uint8_t> bytes = write_scene_binary(doc);
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        return out.good();
      }

      CORE_LOG_ERROR("'{}' is not a scene document extension ({}/{} expected)", path.string(), kSceneTomlExtension, kSceneBinaryExtension);
      return false;
    }

    ostd::vector<component_asset_ref> collect_scene_asset_refs(const scene_document& doc) {
      PROFILE_SECTION("collect_scene_asset_refs");
      ostd::vector<component_asset_ref> refs = {};
      const auto collect = [&refs](const ostd::vector<component_record>& components) {
        for (const component_record& component : components) {
          const component_codec* codec = find_component_codec(component.key_hash);
          if (codec != nullptr && codec->collect_asset_refs != nullptr) {
            codec->collect_asset_refs(component.payload, refs);
          }
        }
      };
      for (const object_record& object : doc.objects) {
        /// the prefab an instance is of is reached too, and through it what the prefab reaches
        if (!object.prefab.empty()) {
          refs.push_back({ .path = object.prefab, .type = asset::PREFAB });
        }
        collect(object.components);
        for (const object_difference& differs : object.differs) {
          collect(differs.components);
        }
      }
      return refs;
    }

    size_t rewrite_scene_asset_refs(scene_document& doc, const asset_path_rewrite_fn& rewrite) {
      PROFILE_SECTION("rewrite_scene_asset_refs");
      OTHER_ASSERT(rewrite != nullptr, "rewrite_scene_asset_refs needs a function to rewrite with");
      size_t changed = 0;
      const asset_path_rewrite_fn counted = [&](const std::string& path) -> std::string {
        std::string replacement = rewrite(path);
        changed += replacement != path ? 1 : 0;
        return replacement;
      };
      const auto rewrite_in = [&counted](ostd::vector<component_record>& components) {
        for (component_record& component : components) {
          const component_codec* codec = find_component_codec(component.key_hash);
          if (codec != nullptr && codec->rewrite_asset_refs != nullptr) {
            component.payload = codec->rewrite_asset_refs(component.payload, counted);
          }
        }
      };
      for (object_record& object : doc.objects) {
        if (!object.prefab.empty()) {
          object.prefab = counted(object.prefab);
        }
        rewrite_in(object.components);
        for (object_difference& differs : object.differs) {
          rewrite_in(differs.components);
        }
      }
      return changed;
    }

    size_t count_behavior_uses(const scene_document& doc, std::string_view name) {
      PROFILE_SECTION("count_behavior_uses");
      size_t uses = 0;
      const natural_t script_key = find_component_codec("script")->key_hash;
      const auto count_in = [&](const ostd::vector<component_record>& components) {
        for (const component_record& component : components) {
          uses += component.key_hash == script_key && script_payload_names_behavior(component.payload, name) ? 1 : 0;
        }
      };
      for (const object_record& object : doc.objects) {
        count_in(object.components);
        for (const object_difference& differs : object.differs) {
          count_in(differs.components);
        }
      }
      return uses;
    }

    size_t rename_behavior(scene_document& doc, std::string_view from, std::string_view to) {
      PROFILE_SECTION("rename_behavior");
      size_t renamed = 0;
      const natural_t script_key = find_component_codec("script")->key_hash;
      const auto rename_in = [&](ostd::vector<component_record>& components) {
        for (component_record& component : components) {
          if (component.key_hash == script_key && script_payload_names_behavior(component.payload, from)) {
            component.payload = rename_script_behavior(component.payload, from, to);
            ++renamed;
          }
        }
      };
      for (object_record& object : doc.objects) {
        rename_in(object.components);
        for (object_difference& differs : object.differs) {
          rename_in(differs.components);
        }
      }
      return renamed;
    }

  }  // namespace serialization
}  // namespace other
