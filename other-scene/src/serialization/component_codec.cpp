/**
 * \file serialization/component_codec.cpp
 **/
#include "serialization/component_codec.hpp"

#include <algorithm>

#include "script/behavior_fields.hpp"
#include "script/script_object.hpp"
#include "script/scripting_environment.hpp"

#include "object/animation_component.hpp"
#include "object/audio_listener_component.hpp"
#include "object/audio_source_component.hpp"
#include "object/camera_component.hpp"
#include "object/character_controller_component.hpp"
#include "object/fog_component.hpp"
#include "object/grid_component.hpp"
#include "object/light_component.hpp"
#include "object/network_component.hpp"
#include "object/network_settings_component.hpp"
#include "object/physics_component.hpp"
#include "object/physics_joint_component.hpp"
#include "object/post_effects_component.hpp"
#include "object/post_volume_component.hpp"
#include "object/probe_grid_component.hpp"
#include "object/reflection_probe_component.hpp"
#include "object/render_component.hpp"
#include "object/script_component.hpp"
#include "object/sky_component.hpp"
#include "object/transform.hpp"
#include "object/ui_button_component.hpp"
#include "object/ui_canvas_component.hpp"
#include "object/ui_image_component.hpp"
#include "object/ui_rect_component.hpp"
#include "object/ui_text_component.hpp"

#include "audio/audio_environment.hpp"

namespace other {
  namespace serialization {
    namespace {

      constexpr std::string_view kBehaviorsFieldName = "behaviors";
      constexpr std::string_view kDisabledFieldName = "disabled";
      constexpr std::string_view kFieldsFieldName = "fields";
      /// a field that names another object, or an asset, is a table of one key in a text scene
      constexpr std::string_view kObjectKey = "object";
      constexpr std::string_view kAssetKey = "asset";

      /// what a script component's payload holds
      struct script_payload {
        ostd::vector<std::string> behaviors = {};
        /// the behaviors whose switch is off
        ostd::vector<std::string> disabled = {};
        /// a behavior's name and its saved fields (script/behavior_fields.hpp), for each
        ///  behavior that has any
        ostd::vector<std::pair<std::string, ostd::vector<uint8_t>>> fields = {};
      };

      script_payload decode_script_payload(std::span<const uint8_t> payload) {
        script_payload contents = {};
        ostd::map<natural_t, detail::payload_field> fields = {};
        if (!detail::index_payload(payload, fields)) {
          CORE_LOG_ERROR("truncated script component payload");
          return contents;
        }

        if (const auto it = fields.find(FNV(std::string{ kBehaviorsFieldName })); it != fields.end()) {
          (void)field_codec::decode_body(it->second.tag, it->second.body, contents.behaviors);
        }
        if (const auto it = fields.find(FNV(std::string{ kDisabledFieldName })); it != fields.end()) {
          (void)field_codec::decode_body(it->second.tag, it->second.body, contents.disabled);
        }

        const auto it = fields.find(FNV(std::string{ kFieldsFieldName }));
        if (it == fields.end()) {
          return contents;
        }
        const std::span<const uint8_t> body = it->second.body;
        size_t offset = 0;
        uint32_t count = 0;
        if (!field_codec::read_raw(body, offset, count)) {
          return contents;
        }
        for (uint32_t i = 0; i < count; ++i) {
          std::string name = "";
          uint32_t size = 0;
          if (!field_codec::read_sized_string(body, offset, name) || !field_codec::read_raw(body, offset, size) || offset + size > body.size()) {
            CORE_LOG_ERROR("truncated script component fields");
            break;
          }
          contents.fields.emplace_back(std::move(name), ostd::vector<uint8_t>{ body.begin() + offset, body.begin() + offset + size });
          offset += size;
        }
        return contents;
      }

      ostd::vector<uint8_t> encode_script_payload(const script_payload& contents) {
        ostd::vector<uint8_t> payload = {};
        if (contents.behaviors.empty()) {
          return payload;  /// empty payload -> implicit component record is omitted
        }
        field_codec::write_raw<natural_t>(FNV(std::string{ kBehaviorsFieldName }), payload);
        field_codec::encode_value(contents.behaviors, payload);
        if (!contents.disabled.empty()) {
          field_codec::write_raw<natural_t>(FNV(std::string{ kDisabledFieldName }), payload);
          field_codec::encode_value(contents.disabled, payload);
        }
        if (contents.fields.empty()) {
          return payload;
        }

        ostd::vector<uint8_t> body = {};
        field_codec::write_raw<uint32_t>(static_cast<uint32_t>(contents.fields.size()), body);
        for (const auto& [name, stream] : contents.fields) {
          field_codec::write_sized_string(name, body);
          field_codec::write_raw<uint32_t>(static_cast<uint32_t>(stream.size()), body);
          body.insert(body.end(), stream.begin(), stream.end());
        }
        /// one frame an older reader skips by its size
        field_codec::write_raw<natural_t>(FNV(std::string{ kFieldsFieldName }), payload);
        field_codec::write_raw<uint8_t>(static_cast<uint8_t>(value_type::USER_TYPE), payload);
        field_codec::write_raw<uint32_t>(static_cast<uint32_t>(body.size()), payload);
        payload.insert(payload.end(), body.begin(), body.end());
        return payload;
      }

      bool has_fields(std::span<const uint8_t> stream) {
        uint32_t count = 0;
        size_t offset = 0;
        return field_codec::read_raw(stream, offset, count) && count > 0;
      }

      /// what one of a list is said to be, where it is a table of one key: one value, or
      ///  a struct's fields, or a list's own
      constexpr std::string_view kValueKey = "value";
      constexpr std::string_view kFieldsKey = "fields";
      constexpr std::string_view kListKey = "list";

      /// a field that is one value, as a key of w: the writer, or a table on one line.
      ///  false for a field that is more than a value, which is written by who asked
      template <typename W>
      bool value_to_toml(const behavior_fields::field& f, const std::string_view key, W& w) {
        switch (f.kind) {
          case behavior_field_kind::BOOL: {
            uint8_t v = 0;
            if (f.value(v)) {
              w.key(key, v != 0);
            }
            return true;
          }

          case behavior_field_kind::INT32: {
            int32_t v = 0;
            if (f.value(v)) {
              w.key(key, static_cast<int64_t>(v));
            }
            return true;
          }

          case behavior_field_kind::UINT32: {
            uint32_t v = 0;
            if (f.value(v)) {
              w.key(key, static_cast<int64_t>(v));
            }
            return true;
          }

          case behavior_field_kind::INT64: {
            int64_t v = 0;
            if (f.value(v)) {
              w.key(key, v);
            }
            return true;
          }

          case behavior_field_kind::UINT64: {
            /// toml has no unsigned 64 bit integer: the same bits, read back the same way
            uint64_t v = 0;
            if (f.value(v)) {
              w.key(key, static_cast<int64_t>(v));
            }
            return true;
          }

          case behavior_field_kind::FLOAT: {
            float v = 0.f;
            if (f.value(v)) {
              w.key(key, v);
            }
            return true;
          }

          case behavior_field_kind::DOUBLE: {
            double v = 0.0;
            if (f.value(v)) {
              w.key(key, v);
            }
            return true;
          }

          case behavior_field_kind::TEXT:
          case behavior_field_kind::ENUM: w.key(key, f.text()); return true;

          case behavior_field_kind::VEC2:
          case behavior_field_kind::VEC3:
          case behavior_field_kind::VEC4:
          case behavior_field_kind::QUAT: {
            ostd::vector<float> components(f.body.size() / sizeof(float));
            std::memcpy(components.data(), f.body.data(), components.size() * sizeof(float));
            w.key_array(key, components);
            return true;
          }

          default: return false;
        }
      }

      void fields_to_inline(std::span<const uint8_t> stream, toml_writer::inline_table& table);
      ostd::vector<toml_writer::inline_table> list_to_inline(std::span<const uint8_t> body);

      /// a field as a table of one key that says what it is: one of a list, which has no
      ///  name, and an asset or an object wherever it is
      toml_writer::inline_table tagged_to_inline(const behavior_fields::field& f) {
        toml_writer::inline_table table;
        if (value_to_toml(f, kValueKey, table)) {
          return table;
        }

        switch (f.kind) {
          case behavior_field_kind::ASSET: table.key(kAssetKey, f.text()); break;
          case behavior_field_kind::OBJECT: {
            natural_t id = 0;
            if (f.value(id)) {
              table.key(kObjectKey, id);
            }
          } break;

          case behavior_field_kind::STRUCT: {
            toml_writer::inline_table inside;
            fields_to_inline(f.body, inside);
            table.key_table(kFieldsKey, std::move(inside));
          } break;

          case behavior_field_kind::LIST: {
            ostd::vector<toml_writer::inline_table> held = list_to_inline(f.body);
            table.key_table_array(kListKey, held);
          } break;

          default: break;
        }
        return table;
      }

      ostd::vector<toml_writer::inline_table> list_to_inline(std::span<const uint8_t> body) {
        ostd::vector<behavior_fields::field> held = {};
        ostd::vector<toml_writer::inline_table> tables = {};
        if (!behavior_fields::read_list(body, held)) {
          return tables;
        }
        tables.reserve(held.size());
        for (const behavior_fields::field& one : held) {
          tables.push_back(tagged_to_inline(one));
        }
        return tables;
      }

      /// a struct that is one of a list: its fields on the one line the list's table has
      void fields_to_inline(std::span<const uint8_t> stream, toml_writer::inline_table& table) {
        ostd::vector<behavior_fields::field> fields = {};
        if (!behavior_fields::read(stream, fields)) {
          return;
        }

        for (const behavior_fields::field& f : fields) {
          if (value_to_toml(f, f.name, table)) {
            continue;
          }
          switch (f.kind) {
            case behavior_field_kind::ASSET:
            case behavior_field_kind::OBJECT: table.key_table(f.name, tagged_to_inline(f)); break;
            case behavior_field_kind::STRUCT: {
              toml_writer::inline_table inside;
              fields_to_inline(f.body, inside);
              table.key_table(f.name, std::move(inside));
            } break;

            case behavior_field_kind::LIST: {
              ostd::vector<toml_writer::inline_table> held = list_to_inline(f.body);
              table.key_table_array(f.name, held);
            } break;

            default: break;
          }
        }
      }

      /// a behavior's fields as the keys of the table the writer is in. a struct is a table
      ///  under it, written after the keys as toml wants. a list is an array of tables, a
      ///  line each, and each says what it holds by its one key
      void fields_to_toml(std::span<const uint8_t> stream, toml_writer& w, const std::string& table_path) {
        ostd::vector<behavior_fields::field> fields = {};
        if (!behavior_fields::read(stream, fields)) {
          return;
        }

        for (const behavior_fields::field& f : fields) {
          const std::string key{ f.name };
          if (value_to_toml(f, key, w)) {
            continue;
          }
          switch (f.kind) {
            case behavior_field_kind::ASSET: {
              const std::string_view path = f.text();
              w.key_inline_table(key, [&path](toml_writer::inline_table& table) {
                table.key(kAssetKey, path);
              });
            } break;

            case behavior_field_kind::OBJECT: {
              natural_t id = 0;
              if (f.value(id)) {
                w.key_inline_table(key, [id](toml_writer::inline_table& table) {
                  table.key(kObjectKey, id);
                });
              }
            } break;

            case behavior_field_kind::LIST: {
              ostd::vector<toml_writer::inline_table> held = list_to_inline(f.body);
              w.key_inline_table_array(key, held.size(), [&held](toml_writer::inline_table& one, size_t index) {
                one = std::move(held[index]);
              });
            } break;

            default: break;
          }
        }

        for (const behavior_fields::field& f : fields) {
          if (f.kind != behavior_field_kind::STRUCT) {
            continue;
          }
          const std::string nested_path = std::format("{}.{}", table_path, toml_writer::path_segment(f.name));
          w.table(nested_path);
          fields_to_toml(f.body, w, nested_path);
        }
      }

      template <typename T>
      void put_raw(ostd::vector<uint8_t>& out, const T& value) {
        const auto* bytes = reinterpret_cast<const uint8_t*>(&value);
        out.insert(out.end(), bytes, bytes + sizeof(T));
      }

      ostd::vector<uint8_t> fields_from_toml(const toml::table& table, const std::string& where, ostd::vector<std::string>& warnings);
      bool list_from_toml(const toml::array& array, const std::string& where, const std::string_view name, ostd::vector<std::string>& warnings, ostd::vector<uint8_t>& body);

      /// what a node of a text scene is as a field: its kind and its body. false, and a
      ///  warning, for what a field cannot be. a text scene does not say what kind a number
      ///  is, so one read from it is the widest of its sort and the script takes it as the
      ///  kind its field is
      bool value_from_toml(const toml::node& node, const std::string& where, const std::string_view name, ostd::vector<std::string>& warnings, behavior_field_kind& kind,
                           ostd::vector<uint8_t>& body) {
        body.clear();
        if (node.is_boolean()) {
          kind = behavior_field_kind::BOOL;
          put_raw<uint8_t>(body, node.value_or(false) ? 1 : 0);
          return true;
        }
        if (node.is_integer()) {
          kind = behavior_field_kind::INT64;
          put_raw<int64_t>(body, node.value_or<int64_t>(0));
          return true;
        }
        if (node.is_floating_point()) {
          kind = behavior_field_kind::DOUBLE;
          put_raw<double>(body, node.value_or(0.0));
          return true;
        }
        if (node.is_string()) {
          const std::string text = node.value_or<std::string>("");
          kind = behavior_field_kind::TEXT;
          body.insert(body.end(), text.begin(), text.end());
          return true;
        }

        if (const toml::array* array = node.as_array(); array != nullptr) {
          /// tables, or nothing at all, are a list; numbers are a vector
          const bool tables = std::ranges::all_of(*array, [](const toml::node& one) -> bool { return one.is_table(); });
          if (tables) {
            kind = behavior_field_kind::LIST;
            return list_from_toml(*array, where, name, warnings, body);
          }

          ostd::vector<float> components = {};
          for (const toml::node& element : *array) {
            if (element.is_number()) {
              components.push_back(static_cast<float>(element.value_or(0.0)));
            }
          }
          if (components.size() != array->size() || components.size() < 2 || components.size() > 4) {
            warnings.push_back(std::format("script field '{}.{}' is an array that is not two to four numbers; ignored", where, name));
            return false;
          }
          constexpr behavior_field_kind kKinds[] = { behavior_field_kind::VEC2, behavior_field_kind::VEC3, behavior_field_kind::VEC4 };
          kind = kKinds[components.size() - 2];
          const auto* bytes = reinterpret_cast<const uint8_t*>(components.data());
          body.insert(body.end(), bytes, bytes + components.size() * sizeof(float));
          return true;
        }

        if (const toml::table* nested = node.as_table(); nested != nullptr) {
          const toml::node* object = nested->size() == 1 ? nested->get(kObjectKey) : nullptr;
          const toml::node* asset = nested->size() == 1 ? nested->get(kAssetKey) : nullptr;
          if (object != nullptr && object->is_integer()) {
            kind = behavior_field_kind::OBJECT;
            put_raw<natural_t>(body, static_cast<natural_t>(object->value_or<int64_t>(0)));
          } else if (asset != nullptr && asset->is_string()) {
            const std::string path = asset->value_or<std::string>("");
            kind = behavior_field_kind::ASSET;
            body.insert(body.end(), path.begin(), path.end());
          } else {
            kind = behavior_field_kind::STRUCT;
            body = fields_from_toml(*nested, std::format("{}.{}", where, name), warnings);
          }
          return true;
        }

        warnings.push_back(std::format("script field '{}.{}' is of a kind a script field cannot be; ignored", where, name));
        return false;
      }

      /// an array of tables as a list's body. each table has the one key that says what
      ///  it holds; one that does not is left out with a warning
      bool list_from_toml(const toml::array& array, const std::string& where, const std::string_view name, ostd::vector<std::string>& warnings, ostd::vector<uint8_t>& body) {
        body.clear();
        put_raw<uint32_t>(body, 0);
        uint32_t count = 0;
        ostd::vector<uint8_t> one_body = {};
        for (const toml::node& element : array) {
          const toml::table* one = element.as_table();
          behavior_field_kind kind = behavior_field_kind::NONE;
          bool read = false;
          if (one != nullptr && one->size() == 1) {
            const std::string_view key = one->begin()->first.str();
            const toml::node& held = one->begin()->second;
            if (key == kValueKey && !held.is_table()) {
              read = value_from_toml(held, where, name, warnings, kind, one_body);
            } else if (key == kAssetKey || key == kObjectKey) {
              read = value_from_toml(element, where, name, warnings, kind, one_body) && kind != behavior_field_kind::STRUCT;
            } else if (const toml::table* fields = held.as_table(); key == kFieldsKey && fields != nullptr) {
              kind = behavior_field_kind::STRUCT;
              one_body = fields_from_toml(*fields, std::format("{}.{}", where, name), warnings);
              read = true;
            } else if (const toml::array* list = held.as_array(); key == kListKey && list != nullptr) {
              kind = behavior_field_kind::LIST;
              read = std::ranges::all_of(*list, [](const toml::node& inside) -> bool { return inside.is_table(); }) && list_from_toml(*list, where, name, warnings, one_body);
            }
          }
          if (!read) {
            warnings.push_back(std::format("one of the list '{}.{}' does not say what it holds; left out", where, name));
            continue;
          }
          put_raw<uint8_t>(body, static_cast<uint8_t>(kind));
          put_raw<uint32_t>(body, static_cast<uint32_t>(one_body.size()));
          body.insert(body.end(), one_body.begin(), one_body.end());
          ++count;
        }
        std::memcpy(body.data(), &count, sizeof(count));
        return true;
      }

      ostd::vector<uint8_t> fields_from_toml(const toml::table& table, const std::string& where, ostd::vector<std::string>& warnings) {
        behavior_fields::writer out = {};
        ostd::vector<uint8_t> body = {};
        for (const auto& [key, node] : table) {
          behavior_field_kind kind = behavior_field_kind::NONE;
          if (value_from_toml(node, where, key.str(), warnings, kind, body)) {
            out.add(key.str(), kind, body);
          }
        }
        return out.take();
      }

      /// a behavior's fields with every object they name passed through ids, and one ids
      ///  does not have left as it is
      ostd::vector<uint8_t> remap_kept(std::span<const uint8_t> stream, const ostd::map<natural_t, natural_t>& ids) {
        return behavior_fields::rewrite(stream, [&ids](const behavior_fields::field& f, ostd::vector<uint8_t>& out_body) -> bool {
          natural_t id = 0;
          if (f.kind != behavior_field_kind::OBJECT || !f.value(id)) {
            return false;
          }
          const auto found = ids.find(id);
          if (found == ids.end()) {
            return false;
          }
          put_raw<natural_t>(out_body, found->second);
          return true;
        });
      }

    }  // namespace

    bool script_payload_names_behavior(std::span<const uint8_t> payload, std::string_view name) {
      return !payload.empty() && std::ranges::contains(decode_script_payload(payload).behaviors, name);
    }

    ostd::vector<uint8_t> rename_script_behavior(std::span<const uint8_t> payload, std::string_view from, std::string_view to) {
      if (!script_payload_names_behavior(payload, from)) {
        return ostd::vector<uint8_t>{ payload.begin(), payload.end() };
      }

      script_payload contents = decode_script_payload(payload);
      std::ranges::replace(contents.behaviors, std::string{ from }, std::string{ to });
      std::ranges::replace(contents.disabled, std::string{ from }, std::string{ to });
      for (auto& [name, stream] : contents.fields) {
        if (name == from) {
          name = std::string{ to };
        }
      }
      return encode_script_payload(contents);
    }

    namespace {

      /// script_component's persistent state (which behaviors it has, which are switched off
      ///  and what their fields hold) lives in the scripting environment's script_object, not
      ///  the component struct - hence a custom codec, same payload discipline
      component_codec make_script_codec() {
        component_codec codec = {
          .key = "script",
          .display_name = "Script",
          .key_hash = FNV(std::string{ "script" }),
          .implicit = true,
        };

        codec.has = [](scene& s, scene_object* object) -> bool {
          return s.has_component<script_component>(object);
        };

        codec.capture = [](scene& s, scene_object* object, const codec_services&) -> ostd::vector<uint8_t> {
          const script_component* component = s.get_component<script_component>(object);
          OTHER_ASSERT(component != nullptr, "script capture called for an object without a script component");
          if (component->script_object_id < 0) {
            return {};
          }

          auto* script_env = subsystem<scripting_environment>::get();
          OTHER_ASSERT(script_env != nullptr, "scripting environment unavailable during scene capture");
          script_object* script_obj = script_env->get_object(component->script_object_id);
          if (script_obj == nullptr) {
            return {};
          }

          script_payload contents = {};
          for (const auto& handle : script_obj->behavior_handles) {
            contents.behaviors.push_back(handle.type_name);
            if (!handle.enabled) {
              contents.disabled.push_back(handle.type_name);
            }
            ostd::vector<uint8_t> stream = script_env->capture_behavior_fields(component->script_object_id, handle.type_name);
            if (has_fields(stream)) {
              contents.fields.emplace_back(handle.type_name, std::move(stream));
            }
          }
          return encode_script_payload(contents);
        };

        codec.apply = [](scene& s, scene_object* object, std::span<const uint8_t> payload, const codec_services&) {
          script_component* component = s.get_component<script_component>(object);
          OTHER_ASSERT(component != nullptr, "script apply called for an object without a script component");
          const script_payload contents = decode_script_payload(payload);
          for (const std::string& name : contents.behaviors) {
            /// attach is idempotent,  behaviors surviving a play-stop restore are kept as-is
            component->add_behavior(name);
          }

          /// reconcile: behaviors on the live object absent from the document are genuine removals
          ///  (e.g. added during play); objects with an empty captured list emit no record, so those escape this prune
          auto* script_env = subsystem<scripting_environment>::get();
          if (script_env == nullptr || component->script_object_id < 0) {
            return;
          }
          script_object* script_obj = script_env->get_object(component->script_object_id);
          if (script_obj == nullptr) {
            return;
          }
          ostd::vector<std::string> extras = {};
          for (const auto& handle : script_obj->behavior_handles) {
            if (std::find(contents.behaviors.begin(), contents.behaviors.end(), handle.type_name) == contents.behaviors.end()) {
              extras.push_back(handle.type_name);
            }
          }
          for (const std::string& extra : extras) {
            component->remove_behavior(extra);
          }

          /// the switch is the document's: one that play, or a throw, switched off is on again
          for (const std::string& name : contents.behaviors) {
            const auto handle = std::ranges::find(script_obj->behavior_handles, name, &script_object::behavior_handle::type_name);
            const bool enabled = !std::ranges::contains(contents.disabled, name);
            if (handle != script_obj->behavior_handles.end() && handle->enabled != enabled) {
              script_env->set_behavior_enabled(component->script_object_id, name, enabled);
            }
          }
        };

        /// fields wait for every object of the document: one may name an object after its own
        codec.finish = [](scene& s, scene_object* object, std::span<const uint8_t> payload, const codec_services&, const ostd::map<natural_t, natural_t>& ids) {
          const script_component* component = s.get_component<script_component>(object);
          auto* script_env = subsystem<scripting_environment>::get();
          if (component == nullptr || script_env == nullptr || component->script_object_id < 0) {
            return;
          }
          const script_payload contents = decode_script_payload(payload);
          if (contents.fields.empty()) {
            return;
          }

          const behavior_object_resolver resolve = [&s, script_env](natural_t object_id) -> void* {
            scene_object* named = s.find_object(object_id);
            if (named == nullptr || !s.has_component<script_component>(named)) {
              return nullptr;
            }
            return script_env->get_object_instance(s.get_component<script_component>(named)->script_object_id);
          };
          for (const auto& [name, stream] : contents.fields) {
            script_env->apply_behavior_fields(component->script_object_id, name, behavior_fields::remap_objects(stream, ids), resolve);
          }
        };

        codec.payload_to_toml = [](std::span<const uint8_t> payload, toml_writer& w, const std::string& table_path) {
          const script_payload contents = decode_script_payload(payload);
          if (contents.behaviors.empty()) {
            return;
          }
          w.key_array(kBehaviorsFieldName, contents.behaviors);
          if (!contents.disabled.empty()) {
            w.key_array(kDisabledFieldName, contents.disabled);
          }
          for (const auto& [name, stream] : contents.fields) {
            const std::string fields_path = std::format("{}.{}.{}", table_path, kFieldsFieldName, toml_writer::path_segment(name));
            w.table(fields_path);
            fields_to_toml(stream, w, fields_path);
          }
        };

        codec.payload_from_toml = [](const toml::table& table, ostd::vector<std::string>& warnings) -> ostd::vector<uint8_t> {
          script_payload contents = {};
          if (const toml::node* node = table.get(kBehaviorsFieldName); node != nullptr) {
            if (!detail::read_toml_value(*node, contents.behaviors, warnings)) {
              warnings.push_back("script component 'behaviors' must be an array of strings");
            }
          }
          if (const toml::node* node = table.get(kDisabledFieldName); node != nullptr) {
            if (!detail::read_toml_value(*node, contents.disabled, warnings)) {
              warnings.push_back("script component 'disabled' must be an array of strings");
            }
          }
          if (const toml::table* fields = table.get_as<toml::table>(kFieldsFieldName); fields != nullptr) {
            for (const auto& [key, node] : *fields) {
              const toml::table* behavior_fields_table = node.as_table();
              if (behavior_fields_table == nullptr) {
                warnings.push_back(std::format("script component 'fields.{}' must be a table", std::string{ key.str() }));
                continue;
              }
              ostd::vector<uint8_t> stream = fields_from_toml(*behavior_fields_table, std::string{ key.str() }, warnings);
              if (has_fields(stream)) {
                contents.fields.emplace_back(std::string{ key.str() }, std::move(stream));
              }
            }
          }
          return encode_script_payload(contents);
        };

        /// which behaviors there are and which are off is always said, whole: the lists are
        ///  short, and what reads a payload takes off every behavior it does not name. of
        ///  their fields, only those that are not as base has them
        /// \todo an instance that takes every behavior off cannot say so: a payload that
        ///  names no behavior is no payload, and its prefab's come back
        codec.differs = [](std::span<const uint8_t> base, std::span<const uint8_t> mine, const ostd::map<natural_t, natural_t>* ids) -> ostd::vector<uint8_t> {
          const script_payload was = decode_script_payload(base);
          const script_payload is = decode_script_payload(mine);
          script_payload differing = { .behaviors = is.behaviors, .disabled = is.disabled, .fields = {} };
          for (const auto& [name, stream] : is.fields) {
            const auto had = std::ranges::find_if(was.fields, [&name](const auto& entry) -> bool { return entry.first == name; });
            ostd::vector<behavior_fields::field> mine_fields = {};
            ostd::vector<behavior_fields::field> seen_fields = {};
            ostd::vector<behavior_fields::field> base_fields = {};
            /// compared with the objects it names called as base calls them; kept as it calls them
            const ostd::vector<uint8_t> seen = ids != nullptr ? remap_kept(stream, *ids) : ostd::vector<uint8_t>{ stream.begin(), stream.end() };
            if (had == was.fields.end() || !behavior_fields::read(stream, mine_fields) || !behavior_fields::read(seen, seen_fields) || !behavior_fields::read(had->second, base_fields) ||
                mine_fields.size() != seen_fields.size()) {
              differing.fields.emplace_back(name, stream);
              continue;
            }
            behavior_fields::writer changed = {};
            for (size_t i = 0; i < mine_fields.size(); ++i) {
              const auto same = std::ranges::find_if(base_fields, [&](const behavior_fields::field& f) -> bool {
                return f.name == seen_fields[i].name && f.kind == seen_fields[i].kind && std::ranges::equal(f.body, seen_fields[i].body);
              });
              if (same == base_fields.end()) {
                changed.add(mine_fields[i].name, mine_fields[i].kind, mine_fields[i].body);
              }
            }
            if (changed.count() > 0) {
              differing.fields.emplace_back(name, changed.take());
            }
          }
          if (differing.fields.empty() && is.behaviors == was.behaviors && is.disabled == was.disabled) {
            return {};
          }
          return encode_script_payload(differing);
        };

        codec.merge = [](std::span<const uint8_t> base, std::span<const uint8_t> partial) -> ostd::vector<uint8_t> {
          const script_payload was = decode_script_payload(base);
          const script_payload given = decode_script_payload(partial);
          script_payload merged = { .behaviors = given.behaviors, .disabled = given.disabled, .fields = {} };
          for (const std::string& name : given.behaviors) {
            const auto had = std::ranges::find_if(was.fields, [&name](const auto& entry) -> bool { return entry.first == name; });
            const auto has = std::ranges::find_if(given.fields, [&name](const auto& entry) -> bool { return entry.first == name; });
            if (had == was.fields.end() && has == given.fields.end()) {
              continue;
            }
            if (had == was.fields.end() || has == given.fields.end()) {
              merged.fields.emplace_back(name, had != was.fields.end() ? had->second : has->second);
              continue;
            }
            ostd::vector<behavior_fields::field> base_fields = {};
            ostd::vector<behavior_fields::field> given_fields = {};
            if (!behavior_fields::read(had->second, base_fields) || !behavior_fields::read(has->second, given_fields)) {
              merged.fields.emplace_back(name, has->second);
              continue;
            }
            behavior_fields::writer whole = {};
            for (const behavior_fields::field& f : base_fields) {
              const auto over = std::ranges::find_if(given_fields, [&f](const behavior_fields::field& g) -> bool { return g.name == f.name; });
              const behavior_fields::field& taken = over != given_fields.end() ? *over : f;
              whole.add(taken.name, taken.kind, taken.body);
            }
            for (const behavior_fields::field& g : given_fields) {
              if (std::ranges::none_of(base_fields, [&g](const behavior_fields::field& f) -> bool { return f.name == g.name; })) {
                whole.add(g.name, g.kind, g.body);
              }
            }
            merged.fields.emplace_back(name, whole.take());
          }
          return encode_script_payload(merged);
        };

        /// a behavior's field is named by the behavior and the field: "Mover.speed". which
        ///  behaviors there are, where a payload differs only in that, is "behaviors"
        codec.name_fields = [](std::span<const uint8_t> payload, ostd::vector<std::string>& out) {
          const script_payload contents = decode_script_payload(payload);
          if (!contents.behaviors.empty() && contents.fields.empty()) {
            out.push_back(std::string{ kBehaviorsFieldName });
          }
          for (const auto& [name, stream] : contents.fields) {
            ostd::vector<behavior_fields::field> fields = {};
            if (!behavior_fields::read(stream, fields)) {
              continue;
            }
            for (const behavior_fields::field& f : fields) {
              out.push_back(std::format("{}.{}", name, f.name));
            }
          }
        };

        codec.only_field = [](std::span<const uint8_t> payload, const std::string_view field) -> ostd::vector<uint8_t> {
          const script_payload contents = decode_script_payload(payload);
          script_payload one = { .behaviors = contents.behaviors, .disabled = contents.disabled, .fields = {} };
          if (field == kBehaviorsFieldName) {
            return encode_script_payload(one);
          }
          /// a behavior's own name may have dots in it: the field is what follows the last
          const size_t dot = field.rfind('.');
          if (dot == std::string_view::npos) {
            return {};
          }
          for (const auto& [name, stream] : contents.fields) {
            ostd::vector<behavior_fields::field> fields = {};
            if (name != field.substr(0, dot) || !behavior_fields::read(stream, fields)) {
              continue;
            }
            const auto found = std::ranges::find(fields, field.substr(dot + 1), &behavior_fields::field::name);
            if (found == fields.end()) {
              continue;
            }
            behavior_fields::writer alone = {};
            alone.add(found->name, found->kind, found->body);
            one.fields.emplace_back(name, alone.take());
            return encode_script_payload(one);
          }
          return {};
        };

        codec.remap_objects = [](std::span<const uint8_t> payload, const ostd::map<natural_t, natural_t>& ids, bool keep_others) -> ostd::vector<uint8_t> {
          script_payload contents = decode_script_payload(payload);
          if (contents.fields.empty()) {
            return ostd::vector<uint8_t>{ payload.begin(), payload.end() };
          }
          for (auto& [name, stream] : contents.fields) {
            stream = keep_others ? remap_kept(stream, ids) : behavior_fields::remap_objects(stream, ids);
          }
          return encode_script_payload(contents);
        };

        codec.collect_asset_refs = [](std::span<const uint8_t> payload, ostd::vector<component_asset_ref>& out) {
          const script_payload contents = decode_script_payload(payload);
          ostd::vector<std::string> paths = {};
          for (const auto& [name, stream] : contents.fields) {
            behavior_fields::collect_assets(stream, paths);
          }
          /// a script's field does not say what kind of asset it holds: its extension does
          for (std::string& path : paths) {
            out.push_back({ .path = std::move(path), .type = asset::EMPTY });
          }
        };

        codec.rewrite_asset_refs = [](std::span<const uint8_t> payload, const asset_path_rewrite_fn& rewrite) -> ostd::vector<uint8_t> {
          script_payload contents = decode_script_payload(payload);
          if (contents.fields.empty()) {
            return ostd::vector<uint8_t>{ payload.begin(), payload.end() };
          }
          for (auto& [name, stream] : contents.fields) {
            stream = behavior_fields::rewrite_assets(stream, rewrite);
          }
          return encode_script_payload(contents);
        };

        return codec;
      }

      /// authored camera tables usually give only position/direction; the view matrix reads the basis,
      ///  so canonicalize it (look()'s degenerate-up fallback) after the generic field apply
      component_codec make_camera_codec() {
        component_codec codec = make_generic_codec<camera_component>("camera", "Camera", /*implicit=*/false);
        auto generic_apply = codec.apply;
        codec.apply = [generic_apply](scene& s, scene_object* object, std::span<const uint8_t> payload, const codec_services& services) {
          generic_apply(s, object, payload, services);
          camera_component* component = s.get_component<camera_component>(object);
          OTHER_ASSERT(component != nullptr, "camera apply left the object without a camera component");
          component->camera.look(component->camera.position, component->camera.position + component->camera.direction);
        };
        return codec;
      }

      ostd::vector<component_codec> build_builtin_codecs() {
        ostd::vector<component_codec> codecs = {};
        codecs.push_back(make_generic_codec<transform>("transform", "Transform", /*implicit=*/true));
        codecs.push_back(make_script_codec());
        codecs.push_back(make_generic_codec<render_component>("render", "Graphics Object", /*implicit=*/false));
        codecs.push_back(make_generic_codec<physics_component>("physics", "Physics Object", /*implicit=*/false));
        codecs.push_back(make_generic_codec<physics_joint_component>("physics-joint", "Physics Joint", /*implicit=*/false));
        codecs.push_back(make_generic_codec<character_controller_component>("character-controller", "Character Controller", /*implicit=*/false));
        codecs.push_back(make_camera_codec());
        codecs.push_back(make_generic_codec<grid_component>("grid", "Grid", /*implicit=*/false));
        codecs.push_back(make_generic_codec<point_light_component>("point-light", "Point Light", /*implicit=*/false));
        codecs.push_back(make_generic_codec<direction_light_component>("direction-light", "Directional Light", /*implicit=*/false));
        codecs.push_back(make_generic_codec<spot_light_component>("spot-light", "Spot Light", /*implicit=*/false));
        codecs.push_back(make_generic_codec<sky_component>("sky", "Sky", /*implicit=*/false));
        codecs.push_back(make_generic_codec<reflection_probe_component>("reflection-probe", "Reflection Probe", /*implicit=*/false));
        codecs.push_back(make_generic_codec<probe_grid_component>("probe-grid", "Probe Grid", /*implicit=*/false));
        codecs.push_back(make_generic_codec<post_effects_component>("post-effects", "Post Effects", /*implicit=*/false));
        codecs.push_back(make_generic_codec<post_volume_component>("post-volume", "Post Volume", /*implicit=*/false));
        codecs.push_back(make_generic_codec<fog_component>("fog", "Fog", /*implicit=*/false));
        codecs.push_back(make_generic_codec<animation_component>("animation", "Animation", /*implicit=*/false));
        codecs.push_back(make_generic_codec<audio_source_component>("audio-source", "Audio Source", /*implicit=*/false));
        codecs.push_back(make_generic_codec<audio_listener_component>("audio-listener", "Audio Listener", /*implicit=*/false));
        codecs.push_back(make_generic_codec<network_component>("network", "Network", /*implicit=*/false));
        codecs.push_back(make_generic_codec<network_settings_component>("network-settings", "Network Settings", /*implicit=*/false));
        codecs.push_back(make_generic_codec<ui_canvas_component>("ui-canvas", "UI Canvas", /*implicit=*/false));
        codecs.push_back(make_generic_codec<ui_rect_component>("ui-rect", "UI Rectangle", /*implicit=*/false));
        codecs.push_back(make_generic_codec<ui_image_component>("ui-image", "UI Image", /*implicit=*/false));
        codecs.push_back(make_generic_codec<ui_text_component>("ui-text", "UI Text", /*implicit=*/false));
        codecs.push_back(make_generic_codec<ui_button_component>("ui-button", "UI Button", /*implicit=*/false));

        for (size_t i = 0; i < codecs.size(); ++i) {
          for (size_t j = i + 1; j < codecs.size(); ++j) {
            OTHER_ASSERT(codecs[i].key_hash != codecs[j].key_hash, "component codec key collision: '{}' vs '{}'", codecs[i].key, codecs[j].key);
          }
        }
        return codecs;
      }

    }  // namespace

    const ostd::vector<component_codec>& component_codecs() {
      /// leaked on purpose: a static's destructor runs after arena shutdown (UAF)
      static const auto* codecs = new ostd::vector<component_codec>(build_builtin_codecs());
      return *codecs;
    }

    bool scene_names_asset(const scene& s, const natural_t asset_id) {
      PROFILE_SECTION("scene_names_asset");
      if (asset_id == 0) {
        return false;
      }
      for (const natural_t id : s.get_all_object_ids()) {
        const scene_object* object = s.find_object(id);
        if (object == nullptr) {
          continue;
        }
        for (const component_codec& codec : component_codecs()) {
          if (codec.names_asset != nullptr && codec.names_asset(s, object, asset_id)) {
            return true;
          }
        }
      }
      return false;
    }

    const component_codec* find_component_codec(natural_t key_hash) {
      for (const component_codec& codec : component_codecs()) {
        if (codec.key_hash == key_hash) {
          return &codec;
        }
      }
      return nullptr;
    }

    const component_codec* find_component_codec(std::string_view key) {
      for (const component_codec& codec : component_codecs()) {
        if (codec.key == key) {
          return &codec;
        }
      }
      return nullptr;
    }

    ostd::vector<uint8_t> payload_differs(const component_codec& codec, std::span<const uint8_t> base, std::span<const uint8_t> mine, const ostd::map<natural_t, natural_t>* ids) {
      if (codec.differs != nullptr) {
        return codec.differs(base, mine, ids);
      }
      return std::ranges::equal(base, mine) ? ostd::vector<uint8_t>{} : ostd::vector<uint8_t>{ mine.begin(), mine.end() };
    }

    ostd::vector<uint8_t> payload_merge(const component_codec& codec, std::span<const uint8_t> base, std::span<const uint8_t> partial) {
      if (codec.merge != nullptr) {
        return codec.merge(base, partial);
      }
      return ostd::vector<uint8_t>{ partial.begin(), partial.end() };
    }

    ostd::vector<uint8_t> payload_only(std::span<const uint8_t> stream, std::span<const natural_t> path) {
      ostd::map<natural_t, detail::payload_field> fields = {};
      if (path.empty() || !detail::index_payload(stream, fields)) {
        return {};
      }
      const auto found = fields.find(path.front());
      if (found == fields.end()) {
        return {};
      }
      ostd::vector<uint8_t> out = {};
      if (path.size() == 1) {
        detail::write_field(found->first, found->second.tag, found->second.body, out);
        return out;
      }
      const ostd::vector<uint8_t> inside = payload_only(found->second.body, path.subspan(1));
      if (!inside.empty()) {
        detail::write_field(found->first, found->second.tag, inside, out);
      }
      return out;
    }

    codec_services& default_codec_services() {
      static codec_services services = {};
      return services;
    }

  }  // namespace serialization
}  // namespace other
