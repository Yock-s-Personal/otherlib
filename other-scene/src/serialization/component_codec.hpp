/**
 * \file serialization/component_codec.hpp
 *
 * per-component-type conversion table (component <-> payload <-> .oscn toml) for all scene persistence;
 * document-level conversions are engine-free; asset_identifier_field members serialize as portable paths
 */
#ifndef OTHER_SCENE_SERIALIZATION_COMPONENT_CODEC_HPP
#define OTHER_SCENE_SERIALIZATION_COMPONENT_CODEC_HPP

#include <functional>

#include <toml++/toml.h>

#include "core/fnv.hpp"
#include "serialization/scene_document.hpp"
#include "serialization/scene_field_codec.hpp"
#include "serialization/toml_writer.hpp"

#include "scene/scene.hpp"

#include "asset/asset.hpp"

namespace other {
  namespace serialization {

    struct scene_document;

    struct codec_services {
      /// runtime asset id -> portable path (virtual path when the asset has one)
      std::function<std::string(natural_t asset_id)> asset_path_of = nullptr;
      /// portable path -> runtime asset id, queueing the load (0 = unresolved)
      std::function<natural_t(const std::string& path, const filepath& document)> resolve_asset = nullptr;
      /// a prefab's document, for the path an object names it by (null where there is
      ///  none): what a scene's instances are made whole from, and saved against
      std::function<const scene_document*(const std::string& path)> prefab_of = nullptr;
    };

    /// a portable asset reference decoded out of a component payload, as stored -
    /// resolution against the working directory / mounts is the caller's concern
    struct component_asset_ref {
      std::string path = "";
      asset::type type = asset::EMPTY;
    };

    /// given an asset path as a document stores it, returns the path to store in its place
    using asset_path_rewrite_fn = std::function<std::string(const std::string& path)>;

    struct component_codec {
      std::string_view key = "";           /// toml table key + binary hash source
      std::string_view display_name = "";  /// matches scene_system's component_registry name
      natural_t key_hash = 0;              /// FNV(key)
      /// implicit components exist on every object (transform, script): apply edits them
      /// in place and capture may return an empty payload to omit the record entirely
      bool implicit = false;

      std::function<bool(scene&, scene_object*)> has = nullptr;
      std::function<ostd::vector<uint8_t>(scene&, scene_object*, const codec_services&)> capture = nullptr;
      std::function<void(scene&, scene_object*, std::span<const uint8_t>, const codec_services&)> apply = nullptr;
      /// called for each object after every object of a document has been made and applied,
      ///  with the map from the document's ids to the objects made: what a payload says about
      ///  another object can only be applied then. null for codecs that hold no such thing
      std::function<void(scene&, scene_object*, std::span<const uint8_t>, const codec_services&, const ostd::map<natural_t, natural_t>&)> finish = nullptr;

      /// document-level, engine-free (cli safe); table_path is the dotted path of the
      /// component's own table (e.g. "objects.components.camera") for nested sub-tables
      std::function<void(std::span<const uint8_t>, toml_writer&, const std::string&)> payload_to_toml = nullptr;
      std::function<ostd::vector<uint8_t>(const toml::table&, ostd::vector<std::string>&)> payload_from_toml = nullptr;

      /// document-level, engine-free: append every non-empty asset path the payload
      /// carries (manifest parsing); null for codecs without asset reference members
      std::function<void(std::span<const uint8_t>, ostd::vector<component_asset_ref>&)> collect_asset_refs = nullptr;
      /// document-level, engine-free: the payload again, with every non-empty asset path it
      /// carries replaced by what rewrite returns for it; null as collect_asset_refs is
      std::function<ostd::vector<uint8_t>(std::span<const uint8_t>, const asset_path_rewrite_fn&)> rewrite_asset_refs = nullptr;
      /// whether the object's component has the asset in one of its asset fields, as the
      ///  scene is now; null as collect_asset_refs is
      std::function<bool(const scene&, const scene_object*, natural_t asset_id)> names_asset = nullptr;

      /// -- for an instance of a prefab, which is saved as what it has that its prefab
      ///  does not. document-level, engine-free. null where a payload is compared and
      ///  taken whole (payload_differs and payload_merge below do that)

      /// what of a payload is not as a base payload has it, as a payload of those fields
      ///  alone; empty when nothing is. a struct inside is gone into, so one number changed
      ///  in it is that number and not the struct. ids, where given, says for an object
      ///  mine names the object base would name for the same thing: for the comparing
      ///  alone, what comes back names what mine names
      std::function<ostd::vector<uint8_t>(std::span<const uint8_t> base, std::span<const uint8_t> mine, const ostd::map<natural_t, natural_t>* ids)> differs = nullptr;
      /// a base payload with the fields a partial one has in the place of its own
      std::function<ostd::vector<uint8_t>(std::span<const uint8_t> base, std::span<const uint8_t> partial)> merge = nullptr;
      /// the payload with every object it names passed through ids. one ids does not have
      ///  is left as it is (keep_others) or made none. null for a codec that names no object
      std::function<ostd::vector<uint8_t>(std::span<const uint8_t>, const ostd::map<natural_t, natural_t>& ids, bool keep_others)> remap_objects = nullptr;
      /// the fields a payload has, by name: a field of a struct inside as "settings.mass".
      ///  what differs gives is named with it, for whoever shows which fields differ
      std::function<void(std::span<const uint8_t>, ostd::vector<std::string>& out)> name_fields = nullptr;
      /// of a payload, the one field a name of that kind leads to, as a payload of it
      ///  alone. empty when the payload has no such field
      std::function<ostd::vector<uint8_t>(std::span<const uint8_t>, const std::string_view field)> only_field = nullptr;
    };

    /// what of mine is not as base has it (component_codec::differs), for any codec: one
    ///  that does not say how is compared whole, and differs as the whole of mine
    ostd::vector<uint8_t> payload_differs(const component_codec& codec, std::span<const uint8_t> base, std::span<const uint8_t> mine, const ostd::map<natural_t, natural_t>* ids = nullptr);
    /// base with what partial has (component_codec::merge), for any codec: one that does
    ///  not say how is the whole of partial
    ostd::vector<uint8_t> payload_merge(const component_codec& codec, std::span<const uint8_t> base, std::span<const uint8_t> partial);
    /// of a field stream, the one field a path of field ids leads to and what is around it:
    ///  the stream a codec's differs would give had that field alone differed. empty when
    ///  the path leads nowhere
    ostd::vector<uint8_t> payload_only(std::span<const uint8_t> stream, std::span<const natural_t> path);

    /// registration order = document emission order; self-populates with the builtin
    /// component codecs on first use, so no engine boot is required
    /// whether a script component's payload names a behaviour, written exactly so
    bool script_payload_names_behavior(std::span<const uint8_t> payload, std::string_view name);
    /// the payload with that behaviour written another way, its switch and its fields
    ///  with it. the payload as it is when it does not name it
    ostd::vector<uint8_t> rename_script_behavior(std::span<const uint8_t> payload, std::string_view from, std::string_view to);

    const ostd::vector<component_codec>& component_codecs();
    /// whether a component of any object of the scene has the asset in an asset field
    bool scene_names_asset(const scene& s, natural_t asset_id);
    const component_codec* find_component_codec(natural_t key_hash);
    const component_codec* find_component_codec(std::string_view key);

    /// process-wide services for live-scene capture/apply, wired by the asset_system at boot;
    /// tests/cli leave them null (asset refs then serialize as empty paths / resolve to 0)
    codec_services& default_codec_services();

    /// generic codec machinery (used by component_codec.cpp and tests)
    namespace detail {

      template <typename member_descriptor_t>
      consteval bool is_asset_reference_member() {
        return refl::descriptor::has_attribute<attr::asset_identifier_field>(member_descriptor_t{});
      }

      /// -- an enum in text ------------------------------------------------
      ///  written as the name the code has for the value, so that a file says what it
      ///  means and still means it when a value is put in before it. read as the name or
      ///  as the number, which is what every file written before this has. a value with
      ///  no name is written as its number

      template <typename W, typename E>
        requires std::is_enum_v<E>
      void emit_toml_enum(W& w, std::string_view key, E value) {
        if (const std::string_view name = magic_enum::enum_name(value); !name.empty()) {
          w.key(key, name);
        } else {
          w.key(key, static_cast<std::underlying_type_t<E>>(value));
        }
      }

      template <typename E>
        requires std::is_enum_v<E>
      bool read_toml_enum(const toml::node& node, E& out) {
        if (const auto name = node.value<std::string>(); name.has_value()) {
          const auto named = magic_enum::enum_cast<E>(*name);
          if (!named.has_value()) {
            return false;
          }
          out = *named;
          return true;
        }
        const auto number = node.value<int64_t>();
        if (!number.has_value()) {
          return false;
        }
        out = static_cast<E>(*number);
        return true;
      }

      /// a member that is a number said to be one of an enum's values (attr::enum_of)
      template <typename MemberDescriptor>
      consteval bool is_enum_number_member() {
        return refl::descriptor::has_attribute<attr::enum_of>(MemberDescriptor{});
      }

      template <typename MemberDescriptor>
      using enum_of_member_t = typename std::remove_cvref_t<decltype(refl::descriptor::get_attribute<attr::enum_of>(MemberDescriptor{}))>::enum_type;

      /// -- toml emission per member value ---------------------------------

      template <typename T>
      void emit_toml_value(toml_writer& w, std::string_view key, const T& value) {
        using no_cvref_t = std::remove_cvref_t<T>;
        if constexpr (std::is_same_v<no_cvref_t, bool>) {
          w.key(key, value);
        } else if constexpr (std::is_enum_v<no_cvref_t>) {
          emit_toml_enum(w, key, value);
        } else if constexpr (std::is_arithmetic_v<no_cvref_t>) {
          w.key(key, value);
        } else if constexpr (is_stringlike_type<no_cvref_t>) {
          w.key(key, std::string_view{ value });
        } else if constexpr (std::is_same_v<no_cvref_t, glm::quat>) {
          const std::array<float, 4> wxyz = { value.w, value.x, value.y, value.z };
          w.key_array(key, wxyz);
        } else if constexpr (field_codec::scene_glm_value<no_cvref_t>) {
          constexpr size_t component_count = sizeof(no_cvref_t) / sizeof(float);
          w.key_array(key, std::span<const float>(glm::value_ptr(value), component_count));
        } else if constexpr (field_codec::scene_container_value<no_cvref_t>) {
          using element_t = typename no_cvref_t::value_type;
          if constexpr (field_codec::scene_reflected_value<element_t>) {
            w.key_inline_table_array(key, std::ranges::size(value), [&](toml_writer::inline_table& element, size_t index) {
              refl::util::for_each(refl::reflect<element_t>().members, [&](auto member) {
                using member_descriptor_t = std::decay_t<decltype(member)>;
                if constexpr (other::detail::should_serialize_member<member_descriptor_t>()) {
                  using member_t = std::remove_cvref_t<decltype(member(std::declval<const element_t&>()))>;
                  static_assert(std::is_arithmetic_v<member_t> || std::is_enum_v<member_t> || is_stringlike_type<member_t> || field_codec::scene_container_value<member_t>,
                                "inline table elements support scalar / string / scalar-array members only");
                  const auto& element_value = value[index];
                  if constexpr (field_codec::scene_container_value<member_t>) {
                    element.key_array(std::string{ member.name }, member(element_value));
                  } else if constexpr (std::is_enum_v<member_t>) {
                    emit_toml_enum(element, std::string{ member.name }, member(element_value));
                  } else {
                    element.key(std::string{ member.name }, member(element_value));
                  }
                }
              });
            });
          } else {
            w.key_array(key, value);
          }
        } else {
          static_assert(field_codec::scene_reflected_value<no_cvref_t>, "unsupported toml member type");
          /// handled by the caller's nested-table pass
        }
      }

      template <typename T>
      constexpr bool is_nested_table_member =
        field_codec::scene_reflected_value<std::remove_cvref_t<T>> &&
        !field_codec::scene_glm_value<std::remove_cvref_t<T>> &&
        !std::is_arithmetic_v<std::remove_cvref_t<T>> &&
        !is_stringlike_type<std::remove_cvref_t<T>> &&
        !field_codec::scene_container_value<std::remove_cvref_t<T>>;

      /// emits all serializable members of @p value into the writer's current table: scalars first
      /// (toml forbids keys after a sub-table opens), then nested members as sub-tables; asset refs are skipped (emitted separately as paths)
      template <typename T>
      void emit_toml_members(toml_writer& w, const std::string& table_path, const T& value) {
        refl::util::for_each(refl::reflect<T>().members, [&](auto member) {
          using member_descriptor_t = std::decay_t<decltype(member)>;
          if constexpr (other::detail::should_serialize_member<member_descriptor_t>() && !is_asset_reference_member<member_descriptor_t>()) {
            using member_t = std::remove_cvref_t<decltype(member(value))>;
            if constexpr (is_enum_number_member<member_descriptor_t>()) {
              emit_toml_enum(w, std::string{ member.name }, static_cast<enum_of_member_t<member_descriptor_t>>(member(value)));
            } else if constexpr (!is_nested_table_member<member_t>) {
              emit_toml_value(w, std::string{ member.name }, member(value));
            }
          }
        });
        refl::util::for_each(refl::reflect<T>().members, [&](auto member) {
          using member_descriptor_t = std::decay_t<decltype(member)>;
          if constexpr (other::detail::should_serialize_member<member_descriptor_t>() && !is_asset_reference_member<member_descriptor_t>()) {
            using member_t = std::remove_cvref_t<decltype(member(value))>;
            if constexpr (is_nested_table_member<member_t>) {
              const std::string nested_path = table_path + "." + std::string{ member.name };
              w.table(nested_path);
              emit_toml_members(w, nested_path, member(value));
            }
          }
        });
      }

      /// -- toml reading per member value -----------------------------------

      template <typename T>
      bool read_toml_value(const toml::node& node, T& out, ostd::vector<std::string>& warnings);

      /// a member's value from its node, by what the member is said to be as well as by
      ///  its type
      template <typename MemberDescriptor, typename T>
      bool read_toml_member_value(const toml::node& node, T& out, ostd::vector<std::string>& warnings) {
        if constexpr (is_enum_number_member<MemberDescriptor>()) {
          enum_of_member_t<MemberDescriptor> named = {};
          if (!read_toml_enum(node, named)) {
            return false;
          }
          out = static_cast<std::remove_cvref_t<T>>(named);
          return true;
        } else {
          return read_toml_value(node, out, warnings);
        }
      }

      template <typename T>
      bool read_toml_members(const toml::table& table, T& out, ostd::vector<std::string>& warnings) {
        refl::util::for_each(refl::reflect<T>().members, [&](auto member) {
          using member_descriptor_t = std::decay_t<decltype(member)>;
          if constexpr (other::detail::should_serialize_member<member_descriptor_t>()) {
            const std::string key{ member.name };
            const toml::node* node = table.get(key);
            if (node == nullptr) {
              return;  /// missing member keeps its default
            }
            if (!read_toml_member_value<member_descriptor_t>(*node, member(out), warnings)) {
              warnings.push_back(std::format("toml key '{}' of '{}' has an unexpected type and was ignored", key, get_type_name_safe<T>()));
            }
          }
        });
        return true;
      }

      template <typename T>
      bool read_toml_value(const toml::node& node, T& out, ostd::vector<std::string>& warnings) {
        using no_cvref_t = std::remove_cvref_t<T>;
        if constexpr (std::is_same_v<no_cvref_t, bool>) {
          const auto v = node.value<bool>();
          if (!v.has_value()) {
            return false;
          }
          out = *v;
          return true;
        } else if constexpr (std::is_enum_v<no_cvref_t>) {
          return read_toml_enum(node, out);
        } else if constexpr (std::is_integral_v<no_cvref_t>) {
          const auto v = node.value<int64_t>();
          if (!v.has_value()) {
            return false;
          }
          out = static_cast<no_cvref_t>(*v);
          return true;
        } else if constexpr (std::is_floating_point_v<no_cvref_t>) {
          /// accept integers where floats are expected ("scale = 1")
          if (const auto f = node.value<double>(); f.has_value()) {
            out = static_cast<no_cvref_t>(*f);
            return true;
          }
          return false;
        } else if constexpr (is_stringlike_type<no_cvref_t>) {
          const auto v = node.value<std::string>();
          if (!v.has_value()) {
            return false;
          }
          out = *v;
          return true;
        } else if constexpr (std::is_same_v<no_cvref_t, glm::quat>) {
          const toml::array* arr = node.as_array();
          if (arr == nullptr || arr->size() != 4) {
            return false;
          }
          std::array<float, 4> wxyz = {};
          for (size_t i = 0; i < 4; ++i) {
            const auto v = arr->get(i)->value<double>();
            if (!v.has_value()) {
              return false;
            }
            wxyz[i] = static_cast<float>(*v);
          }
          out = glm::quat(wxyz[0], wxyz[1], wxyz[2], wxyz[3]);
          return true;
        } else if constexpr (field_codec::scene_glm_value<no_cvref_t>) {
          constexpr size_t component_count = sizeof(no_cvref_t) / sizeof(float);
          const toml::array* arr = node.as_array();
          if (arr == nullptr || arr->size() != component_count) {
            return false;
          }
          float* components = glm::value_ptr(out);
          for (size_t i = 0; i < component_count; ++i) {
            const auto v = arr->get(i)->value<double>();
            if (!v.has_value()) {
              return false;
            }
            components[i] = static_cast<float>(*v);
          }
          return true;
        } else if constexpr (field_codec::scene_container_value<no_cvref_t>) {
          using element_t = typename no_cvref_t::value_type;
          const toml::array* arr = node.as_array();
          if (arr == nullptr) {
            return false;
          }
          out.clear();
          bool all_elements_ok = true;
          arr->for_each([&](auto&& element_node) {
            element_t element{};
            if constexpr (field_codec::scene_reflected_value<element_t>) {
              const toml::table* element_table = element_node.as_table();
              if (element_table == nullptr || !read_toml_members(*element_table, element, warnings)) {
                all_elements_ok = false;
                return;
              }
            } else {
              if (!read_toml_value(element_node, element, warnings)) {
                all_elements_ok = false;
                return;
              }
            }
            out.push_back(std::move(element));
          });
          return all_elements_ok;
        } else {
          static_assert(field_codec::scene_reflected_value<no_cvref_t>, "unsupported toml member type");
          const toml::table* sub_table = node.as_table();
          if (sub_table == nullptr) {
            return false;
          }
          return read_toml_members(*sub_table, out, warnings);
        }
      }

      /// -- payload <-> member map -------------------------------------------

      struct payload_field {
        uint8_t tag = 0;
        std::span<const uint8_t> body = {};
      };

      /// index a payload's fields by id; false = truncated payload
      inline bool index_payload(std::span<const uint8_t> payload, ostd::map<natural_t, payload_field>& out) {
        size_t offset = 0;
        while (offset < payload.size()) {
          natural_t field_id = 0;
          uint8_t tag = 0;
          std::span<const uint8_t> body = {};
          if (!field_codec::read_raw(payload, offset, field_id) || !field_codec::read_frame(payload, offset, tag, body)) {
            return false;
          }
          out[field_id] = payload_field{ .tag = tag, .body = body };
        }
        return true;
      }

      inline void write_field(natural_t field_id, uint8_t tag, std::span<const uint8_t> body, ostd::vector<uint8_t>& out) {
        field_codec::write_raw<natural_t>(field_id, out);
        field_codec::write_raw<uint8_t>(tag, out);
        field_codec::write_raw<uint32_t>(static_cast<uint32_t>(body.size()), out);
        out.insert(out.end(), body.begin(), body.end());
      }

      template <typename T, typename Member>
      using member_value_t = std::remove_cvref_t<decltype(std::declval<Member>()(std::declval<const T&>()))>;

      /// the fields of mine that are not as base has them, appended to out. a member that
      ///  is a struct is gone into where both have it. false for a stream cut short
      template <typename T>
      bool diff_members(std::span<const uint8_t> base, std::span<const uint8_t> mine, ostd::vector<uint8_t>& out) {
        ostd::map<natural_t, payload_field> was = {};
        ostd::map<natural_t, payload_field> is = {};
        if (!index_payload(base, was) || !index_payload(mine, is)) {
          return false;
        }
        refl::util::for_each(refl::reflect<T>().members, [&](auto member) {
          using member_descriptor_t = std::decay_t<decltype(member)>;
          if constexpr (other::detail::should_serialize_member<member_descriptor_t>()) {
            const natural_t id = FNV(std::string{ member.name });
            const auto has = is.find(id);
            if (has == is.end()) {
              return;
            }
            const auto had = was.find(id);
            if (had != was.end() && had->second.tag == has->second.tag && std::ranges::equal(had->second.body, has->second.body)) {
              return;
            }
            using member_t = member_value_t<T, member_descriptor_t>;
            if constexpr (is_nested_table_member<member_t> && !is_asset_reference_member<member_descriptor_t>()) {
              if (had != was.end()) {
                ostd::vector<uint8_t> inside = {};
                if (diff_members<member_t>(had->second.body, has->second.body, inside) && !inside.empty()) {
                  write_field(id, has->second.tag, inside, out);
                }
                return;
              }
            }
            write_field(id, has->second.tag, has->second.body, out);
          }
        });
        return true;
      }

      /// base's fields with partial's in the place of its own, appended to out: a member
      ///  that is a struct is merged field by field. what base has that T does not know
      ///  is kept. false for a stream cut short
      template <typename T>
      bool merge_members(std::span<const uint8_t> base, std::span<const uint8_t> partial, ostd::vector<uint8_t>& out) {
        ostd::map<natural_t, payload_field> was = {};
        ostd::map<natural_t, payload_field> given = {};
        if (!index_payload(base, was) || !index_payload(partial, given)) {
          return false;
        }
        refl::util::for_each(refl::reflect<T>().members, [&](auto member) {
          using member_descriptor_t = std::decay_t<decltype(member)>;
          if constexpr (other::detail::should_serialize_member<member_descriptor_t>()) {
            const natural_t id = FNV(std::string{ member.name });
            const auto had = was.find(id);
            const auto has = given.find(id);
            if (has == given.end()) {
              if (had != was.end()) {
                write_field(id, had->second.tag, had->second.body, out);
              }
              was.erase(id);
              return;
            }
            using member_t = member_value_t<T, member_descriptor_t>;
            if constexpr (is_nested_table_member<member_t> && !is_asset_reference_member<member_descriptor_t>()) {
              if (had != was.end()) {
                ostd::vector<uint8_t> inside = {};
                if (merge_members<member_t>(had->second.body, has->second.body, inside)) {
                  write_field(id, has->second.tag, inside, out);
                  was.erase(id);
                  return;
                }
              }
            }
            write_field(id, has->second.tag, has->second.body, out);
            was.erase(id);
          }
        });
        for (const auto& [id, field] : was) {
          write_field(id, field.tag, field.body, out);
        }
        return true;
      }

      /// the names of the members a stream has, a member of a struct inside with the
      ///  struct's name and a dot before it
      template <typename T>
      void name_members(std::span<const uint8_t> stream, const std::string& inside, ostd::vector<std::string>& out) {
        ostd::map<natural_t, payload_field> fields = {};
        if (!index_payload(stream, fields)) {
          return;
        }
        refl::util::for_each(refl::reflect<T>().members, [&](auto member) {
          using member_descriptor_t = std::decay_t<decltype(member)>;
          if constexpr (other::detail::should_serialize_member<member_descriptor_t>()) {
            const auto field = fields.find(FNV(std::string{ member.name }));
            if (field == fields.end()) {
              return;
            }
            using member_t = member_value_t<T, member_descriptor_t>;
            if constexpr (is_nested_table_member<member_t> && !is_asset_reference_member<member_descriptor_t>()) {
              name_members<member_t>(field->second.body, inside + std::string{ member.name } + ".", out);
            } else {
              out.push_back(inside + std::string{ member.name });
            }
          }
        });
      }

      /// the members a stream has, into the writer's current table: as emit_toml_members,
      ///  but a member the stream says nothing of is not written. so what a payload does
      ///  not hold stays unsaid, which is what an instance of a prefab is saved as. value
      ///  is the stream read onto a T as it is made
      template <typename T>
      void emit_present_members(toml_writer& w, const std::string& table_path, const T& value, std::span<const uint8_t> stream) {
        ostd::map<natural_t, payload_field> fields = {};
        if (!index_payload(stream, fields)) {
          return;
        }
        refl::util::for_each(refl::reflect<T>().members, [&](auto member) {
          using member_descriptor_t = std::decay_t<decltype(member)>;
          if constexpr (other::detail::should_serialize_member<member_descriptor_t>() && !is_asset_reference_member<member_descriptor_t>()) {
            using member_t = std::remove_cvref_t<decltype(member(value))>;
            if (!fields.contains(FNV(std::string{ member.name }))) {
              return;
            }
            if constexpr (is_enum_number_member<member_descriptor_t>()) {
              emit_toml_enum(w, std::string{ member.name }, static_cast<enum_of_member_t<member_descriptor_t>>(member(value)));
            } else if constexpr (!is_nested_table_member<member_t>) {
              emit_toml_value(w, std::string{ member.name }, member(value));
            }
          }
        });
        refl::util::for_each(refl::reflect<T>().members, [&](auto member) {
          using member_descriptor_t = std::decay_t<decltype(member)>;
          if constexpr (other::detail::should_serialize_member<member_descriptor_t>() && !is_asset_reference_member<member_descriptor_t>()) {
            using member_t = std::remove_cvref_t<decltype(member(value))>;
            if constexpr (is_nested_table_member<member_t>) {
              const auto field = fields.find(FNV(std::string{ member.name }));
              if (field == fields.end()) {
                return;
              }
              const std::string nested_path = table_path + "." + std::string{ member.name };
              w.table(nested_path);
              emit_present_members(w, nested_path, member(value), field->second.body);
            }
          }
        });
      }

      /// a table's keys as a field stream of the members it names, and of no other: a
      ///  member the table says nothing of is not in the stream, so that what reads the
      ///  stream leaves it as it is. a struct inside is read the same way
      template <typename T>
      void members_from_toml(const toml::table& table, ostd::vector<std::string>& warnings, ostd::vector<uint8_t>& out) {
        refl::util::for_each(refl::reflect<T>().members, [&](auto member) {
          using member_descriptor_t = std::decay_t<decltype(member)>;
          if constexpr (other::detail::should_serialize_member<member_descriptor_t>()) {
            const std::string key{ member.name };
            const toml::node* node = table.get(key);
            if (node == nullptr) {
              return;
            }
            using member_t = member_value_t<T, member_descriptor_t>;
            if constexpr (is_asset_reference_member<member_descriptor_t>()) {
              field_codec::write_raw<natural_t>(FNV(key), out);
              field_codec::encode_value(node->value<std::string>().value_or(std::string{}), out);
            } else if constexpr (is_nested_table_member<member_t>) {
              const toml::table* inside_table = node->as_table();
              if (inside_table == nullptr) {
                warnings.push_back(std::format("toml key '{}' of '{}' has an unexpected type and was ignored", key, get_type_name_safe<T>()));
                return;
              }
              ostd::vector<uint8_t> inside = {};
              members_from_toml<member_t>(*inside_table, warnings, inside);
              write_field(FNV(key), static_cast<uint8_t>(field_codec::tag_of<member_t>()), inside, out);
            } else {
              member_t member_value{};
              if (!read_toml_member_value<member_descriptor_t>(*node, member_value, warnings)) {
                warnings.push_back(std::format("toml key '{}' of '{}' has an unexpected type and was ignored", key, get_type_name_safe<T>()));
                return;
              }
              field_codec::write_raw<natural_t>(FNV(key), out);
              field_codec::encode_value(member_value, out);
            }
          }
        });
      }

    }  // namespace detail

    /// generic reflection-driven codec for a component type T
    template <typename T>
    component_codec make_generic_codec(std::string_view key, std::string_view display_name, bool implicit) {
      component_codec codec = {
        .key = key,
        .display_name = display_name,
        .key_hash = FNV(std::string{ key }),
        .implicit = implicit,
      };

      codec.has = [](scene& s, scene_object* object) -> bool {
        return s.has_component<T>(object);
      };

      codec.capture = [](scene& s, scene_object* object, const codec_services& services) -> ostd::vector<uint8_t> {
        const T* component = s.get_component<T>(object);
        OTHER_ASSERT(component != nullptr, "capture called for a component the object does not have");

        ostd::vector<uint8_t> payload = {};
        refl::util::for_each(refl::reflect<T>().members, [&](auto member) {
          using member_descriptor_t = std::decay_t<decltype(member)>;
          if constexpr (other::detail::should_serialize_member<member_descriptor_t>()) {
            using member_t = std::remove_cvref_t<decltype(member(*component))>;
            field_codec::write_raw<natural_t>(FNV(std::string{ member.name }), payload);
            if constexpr (detail::is_asset_reference_member<member_descriptor_t>()) {
              static_assert(std::is_same_v<member_t, natural_t>, "asset reference members must be natural_t ids");
              std::string path = "";
              if (member(*component) != 0 && services.asset_path_of != nullptr) {
                path = services.asset_path_of(member(*component));
              }
              field_codec::encode_value(path, payload);
            } else {
              field_codec::encode_value(member(*component), payload);
            }
          }
        });
        return payload;
      };

      codec.apply = [](scene& s, scene_object* object, std::span<const uint8_t> payload, const codec_services& services) {
        auto decode_into = [&](T& target) {
          ostd::map<natural_t, detail::payload_field> fields = {};
          if (!detail::index_payload(payload, fields)) {
            CORE_LOG_ERROR("truncated payload for component '{}' on object '{}'", get_type_name_safe<T>(), object->name);
            return;
          }
          refl::util::for_each(refl::reflect<T>().members, [&](auto member) {
            using member_descriptor_t = std::decay_t<decltype(member)>;
            if constexpr (other::detail::should_serialize_member<member_descriptor_t>()) {
              const auto it = fields.find(FNV(std::string{ member.name }));
              if (it == fields.end()) {
                return;
              }
              if constexpr (detail::is_asset_reference_member<member_descriptor_t>()) {
                /// a path that is empty is no asset: an instance of a prefab says so to
                ///  have none where its prefab has one
                std::string path = "";
                if (field_codec::decode_body(it->second.tag, it->second.body, path)) {
                  if (path.empty()) {
                    member(target) = 0;
                  } else if (services.resolve_asset != nullptr) {
                    member(target) = services.resolve_asset(path, s.source_path.value_or(filepath{}));
                  }
                }
              } else {
                if (!field_codec::decode_body(it->second.tag, it->second.body, member(target))) {
                  CORE_LOG_WARN("component '{}' member '{}' had an unexpected encoding and was skipped", get_type_name_safe<T>(), std::string{ member.name });
                }
              }
            }
          });
        };

        if (s.has_component<T>(object)) {
          decode_into(*s.get_component<T>(object));
        } else {
          T value{};
          decode_into(value);
          s.add_component<T>(object, std::move(value));
        }
      };

      codec.payload_to_toml = [](std::span<const uint8_t> payload, toml_writer& w, const std::string& table_path) {
        ostd::map<natural_t, detail::payload_field> fields = {};
        if (!detail::index_payload(payload, fields)) {
          return;
        }
        /// materialize a T from the payload for non-asset members so emission reuses
        /// the reflected member walk; asset members carry strings and emit directly
        T value{};
        ostd::vector<std::string> ignored = {};
        ostd::vector<natural_t> member_ids = {};
        refl::util::for_each(refl::reflect<T>().members, [&](auto member) {
          using member_descriptor_t = std::decay_t<decltype(member)>;
          if constexpr (other::detail::should_serialize_member<member_descriptor_t>()) {
            member_ids.push_back(FNV(std::string{ member.name }));
          }
        });
        refl::util::for_each(refl::reflect<T>().members, [&](auto member) {
          using member_descriptor_t = std::decay_t<decltype(member)>;
          if constexpr (other::detail::should_serialize_member<member_descriptor_t>() && !detail::is_asset_reference_member<member_descriptor_t>()) {
            const auto it = fields.find(FNV(std::string{ member.name }));
            if (it != fields.end()) {
              (void)field_codec::decode_body(it->second.tag, it->second.body, member(value));
            }
          }
        });

        /// pass 1a: asset path strings. one that is empty is written only where the
        ///  payload is not the whole component: there it says "none", against a prefab
        const bool whole = std::ranges::all_of(member_ids, [&fields](natural_t id) -> bool { return fields.contains(id); });
        refl::util::for_each(refl::reflect<T>().members, [&](auto member) {
          using member_descriptor_t = std::decay_t<decltype(member)>;
          if constexpr (other::detail::should_serialize_member<member_descriptor_t>() && detail::is_asset_reference_member<member_descriptor_t>()) {
            const auto it = fields.find(FNV(std::string{ member.name }));
            std::string path = "";
            if (it != fields.end()) {
              (void)field_codec::decode_body(it->second.tag, it->second.body, path);
            }
            if (!path.empty() || (it != fields.end() && !whole)) {
              w.key(std::string{ member.name }, path);
            }
          }
        });
        /// pass 1b scalars + pass 2 nested tables (asset members excluded above): the
        ///  members the payload has, which for a whole component is all of them
        detail::emit_present_members<T>(w, table_path, value, payload);
      };

      codec.differs = [](std::span<const uint8_t> base, std::span<const uint8_t> mine, const ostd::map<natural_t, natural_t>*) -> ostd::vector<uint8_t> {
        ostd::vector<uint8_t> out = {};
        if (!detail::diff_members<T>(base, mine, out)) {
          return ostd::vector<uint8_t>{ mine.begin(), mine.end() };
        }
        return out;
      };

      codec.merge = [](std::span<const uint8_t> base, std::span<const uint8_t> partial) -> ostd::vector<uint8_t> {
        ostd::vector<uint8_t> out = {};
        if (!detail::merge_members<T>(base, partial, out)) {
          return ostd::vector<uint8_t>{ partial.begin(), partial.end() };
        }
        return out;
      };

      codec.name_fields = [](std::span<const uint8_t> payload, ostd::vector<std::string>& out) {
        detail::name_members<T>(payload, "", out);
      };

      codec.only_field = [](std::span<const uint8_t> payload, const std::string_view field) -> ostd::vector<uint8_t> {
        ostd::vector<natural_t> path = {};
        std::string_view rest = field;
        while (!rest.empty()) {
          const size_t dot = rest.find('.');
          path.push_back(FNV(std::string{ rest.substr(0, dot) }));
          rest = dot == std::string_view::npos ? std::string_view{} : rest.substr(dot + 1);
        }
        return payload_only(payload, path);
      };

      codec.collect_asset_refs = [](std::span<const uint8_t> payload, ostd::vector<component_asset_ref>& out) {
        ostd::map<natural_t, detail::payload_field> fields = {};
        if (!detail::index_payload(payload, fields)) {
          return;
        }
        refl::util::for_each(refl::reflect<T>().members, [&](auto member) {
          using member_descriptor_t = std::decay_t<decltype(member)>;
          if constexpr (other::detail::should_serialize_member<member_descriptor_t>() && detail::is_asset_reference_member<member_descriptor_t>()) {
            const auto it = fields.find(FNV(std::string{ member.name }));
            if (it == fields.end()) {
              return;
            }
            std::string path = "";
            if (field_codec::decode_body(it->second.tag, it->second.body, path) && !path.empty()) {
              out.push_back({
                .path = std::move(path),
                .type = refl::descriptor::get_attribute<attr::asset_identifier_field>(member_descriptor_t{}).asset_type,
              });
            }
          }
        });
      };

      codec.names_asset = [](const scene& s, const scene_object* object, const natural_t asset_id) -> bool {
        const T* component = s.get_component<T>(object);
        if (component == nullptr) {
          return false;
        }
        bool named = false;
        refl::util::for_each(refl::reflect<T>().members, [&](auto member) {
          using member_descriptor_t = std::decay_t<decltype(member)>;
          if constexpr (detail::is_asset_reference_member<member_descriptor_t>()) {
            named = named || static_cast<natural_t>(member(*component)) == asset_id;
          }
        });
        return named;
      };

      codec.rewrite_asset_refs = [](std::span<const uint8_t> payload, const asset_path_rewrite_fn& rewrite) -> ostd::vector<uint8_t> {
        ostd::vector<natural_t> reference_fields = {};
        refl::util::for_each(refl::reflect<T>().members, [&](auto member) {
          using member_descriptor_t = std::decay_t<decltype(member)>;
          if constexpr (other::detail::should_serialize_member<member_descriptor_t>() && detail::is_asset_reference_member<member_descriptor_t>()) {
            reference_fields.push_back(FNV(std::string{ member.name }));
          }
        });

        /// every other field is copied as its bytes are, so nothing this build does not know
        /// how to read is lost
        ostd::vector<uint8_t> out = {};
        size_t offset = 0;
        while (offset < payload.size()) {
          const size_t field_start = offset;
          natural_t field_id = 0;
          uint8_t tag = 0;
          std::span<const uint8_t> body = {};
          if (!field_codec::read_raw(payload, offset, field_id) || !field_codec::read_frame(payload, offset, tag, body)) {
            /// truncated: left as it is for the reader to report
            return ostd::vector<uint8_t>{ payload.begin(), payload.end() };
          }
          std::string path = "";
          if (std::ranges::contains(reference_fields, field_id) && field_codec::decode_body(tag, body, path) && !path.empty()) {
            field_codec::write_raw<natural_t>(field_id, out);
            field_codec::encode_value(rewrite(path), out);
          } else {
            out.insert(out.end(), payload.begin() + field_start, payload.begin() + offset);
          }
        }
        return out;
      };

      /// what the table names, and no more: a member it says nothing of is left to be what
      ///  the component is made with, or, read over a prefab's, what the prefab has
      codec.payload_from_toml = [](const toml::table& table, ostd::vector<std::string>& warnings) -> ostd::vector<uint8_t> {
        ostd::vector<uint8_t> payload = {};
        detail::members_from_toml<T>(table, warnings, payload);
        return payload;
      };

      return codec;
    }

  }  // namespace serialization
}  // namespace other

#endif  // OTHER_SCENE_SERIALIZATION_COMPONENT_CODEC_HPP
