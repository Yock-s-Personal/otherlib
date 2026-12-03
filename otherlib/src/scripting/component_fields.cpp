/**
 * \file scripting/component_fields.cpp
 **/
#include "scripting/component_fields.hpp"

#include <algorithm>
#include <charconv>
#include <cstring>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "core/profiler.hpp"

namespace other {
  namespace component_fields {

    namespace {

      using kind = behavior_field_kind;

      template <typename T>
        requires std::is_trivially_copyable_v<T>
      void put(ostd::vector<uint8_t>& out, const T& value) {
        const auto* bytes = reinterpret_cast<const uint8_t*>(&value);
        out.insert(out.end(), bytes, bytes + sizeof(T));
      }

      void put_text(ostd::vector<uint8_t>& out, const std::string_view text) {
        out.insert(out.end(), text.begin(), text.end());
      }

      template <typename T>
        requires std::is_trivially_copyable_v<T>
      bool take(std::span<const uint8_t> body, T& out) {
        if (body.size() != sizeof(T)) {
          return false;
        }
        std::memcpy(&out, body.data(), sizeof(T));
        return true;
      }

      std::string_view text_of(std::span<const uint8_t> body) {
        return std::string_view{ reinterpret_cast<const char*>(body.data()), body.size() };
      }

      bool is_signed_type(value_type type) {
        return type == value_type::INT8 || type == value_type::INT16 || type == value_type::INT32 || type == value_type::INT64;
      }

      /// a whole number of any width the field has, as 64 bits, with its sign kept
      int64_t read_whole(const field_binding_descriptor& field, const void* at) {
        if (is_signed_type(field.type)) {
          switch (field.size) {
            case 1: return *static_cast<const int8_t*>(at);
            case 2: return *static_cast<const int16_t*>(at);
            case 4: return *static_cast<const int32_t*>(at);
            default: return *static_cast<const int64_t*>(at);
          }
        }
        switch (field.size) {
          case 1: return *static_cast<const uint8_t*>(at);
          case 2: return *static_cast<const uint16_t*>(at);
          case 4: return *static_cast<const uint32_t*>(at);
          default: return static_cast<int64_t>(*static_cast<const uint64_t*>(at));
        }
      }

      /// the low bytes of a number into a field of the width it has
      void store_whole(const field_binding_descriptor& field, void* at, int64_t value) {
        std::memcpy(at, &value, std::min<size_t>(field.size, sizeof(value)));
      }

      template <typename T>
      T held_to_range(const field_binding_descriptor& field, T value) {
        if (!field.has_range) {
          return value;
        }
        return static_cast<T>(std::clamp(static_cast<double>(value), field.range_min, field.range_max));
      }

      /// the names of an enum's value: the one it is, or for one whose members combine
      ///  every member that is in it, with ", " between
      std::string enum_text(const field_binding_descriptor& field, int64_t value) {
        const enum_description& of = *field.enumeration;
        if (!of.flags) {
          const enum_value_description* named = of.find(value);
          return named != nullptr ? named->name : std::to_string(value);
        }
        std::string text;
        for (const enum_value_description& member : of.values) {
          if (member.listed && member.value != 0 && (value & member.value) == member.value) {
            text += text.empty() ? "" : ", ";
            text += member.name;
          }
        }
        return text;
      }

      /// a member by its name, or the number a value with no name was written as
      bool member_value(const enum_description& of, const std::string_view text, int64_t& out) {
        if (const enum_value_description* named = of.find(text); named != nullptr) {
          out = named->value;
          return true;
        }
        const auto [end, problem] = std::from_chars(text.data(), text.data() + text.size(), out);
        return problem == std::errc{} && end == text.data() + text.size();
      }

      bool enum_value(const field_binding_descriptor& field, const std::string_view text, int64_t& out) {
        const enum_description& of = *field.enumeration;
        if (!of.flags) {
          return member_value(of, text, out);
        }
        out = 0;
        std::string_view rest = text;
        while (!rest.empty()) {
          const size_t end = rest.find(',');
          std::string_view name = rest.substr(0, end);
          while (!name.empty() && name.front() == ' ') {
            name.remove_prefix(1);
          }
          while (!name.empty() && name.back() == ' ') {
            name.remove_suffix(1);
          }
          if (!name.empty()) {
            int64_t bits = 0;
            if (!member_value(of, name, bits)) {
              return false;
            }
            out |= bits;
          }
          rest = end == std::string_view::npos ? std::string_view{} : rest.substr(end + 1);
        }
        return true;
      }

      void write_body(const field_binding_descriptor& field, const void* at, const asset_paths& assets, ostd::vector<uint8_t>& out);

      void write_list(const field_binding_descriptor& field, const void* at, const asset_paths& assets, ostd::vector<uint8_t>& out) {
        const field_binding_descriptor& one = field.element.front();
        const kind one_kind = kind_of(one);
        const size_t count = one_kind != kind::NONE && field.list_size_fn != nullptr && field.list_at_fn != nullptr ? field.list_size_fn(at) : 0;
        put<uint32_t>(out, static_cast<uint32_t>(count));
        /// reaching one of a list does not change the list
        void* list = const_cast<void*>(at);
        ostd::vector<uint8_t> body;
        for (size_t i = 0; i < count; ++i) {
          body.clear();
          write_body(one, field.list_at_fn(list, i), assets, body);
          put<uint8_t>(out, static_cast<uint8_t>(one_kind));
          put<uint32_t>(out, static_cast<uint32_t>(body.size()));
          out.insert(out.end(), body.begin(), body.end());
        }
      }

      void write_body(const field_binding_descriptor& field, const void* at, const asset_paths& assets, ostd::vector<uint8_t>& out) {
        switch (kind_of(field)) {
          case kind::BOOL: put<uint8_t>(out, *static_cast<const bool*>(at) ? 1 : 0); break;
          case kind::INT32: put<int32_t>(out, static_cast<int32_t>(read_whole(field, at))); break;
          case kind::UINT32: put<uint32_t>(out, static_cast<uint32_t>(read_whole(field, at))); break;
          case kind::INT64: put<int64_t>(out, read_whole(field, at)); break;
          case kind::UINT64: put<uint64_t>(out, static_cast<uint64_t>(read_whole(field, at))); break;
          case kind::FLOAT: put<float>(out, *static_cast<const float*>(at)); break;
          case kind::DOUBLE: put<double>(out, *static_cast<const double*>(at)); break;
          case kind::TEXT: put_text(out, *static_cast<const std::string*>(at)); break;
          case kind::ENUM: put_text(out, enum_text(field, read_whole(field, at))); break;
          case kind::ASSET: {
            const natural_t id = *static_cast<const natural_t*>(at);
            put_text(out, id != 0 && assets.path_of ? assets.path_of(id) : std::string{});
          } break;

          case kind::VEC2: put<glm::vec2>(out, *static_cast<const glm::vec2*>(at)); break;
          case kind::VEC3: put<glm::vec3>(out, *static_cast<const glm::vec3*>(at)); break;
          case kind::VEC4: put<glm::vec4>(out, *static_cast<const glm::vec4*>(at)); break;
          case kind::QUAT: {
            const glm::quat& turn = *static_cast<const glm::quat*>(at);
            put<float>(out, turn.x);
            put<float>(out, turn.y);
            put<float>(out, turn.z);
            put<float>(out, turn.w);
          } break;

          case kind::STRUCT: {
            const ostd::vector<uint8_t> inside = capture(field.fields, at, assets);
            out.insert(out.end(), inside.begin(), inside.end());
          } break;

          case kind::OBJECT: put<natural_t>(out, *static_cast<const natural_t*>(at)); break;
          case kind::LIST: write_list(field, at, assets, out); break;
          default: break;
        }
      }

      bool read_value(const field_binding_descriptor& field, void* at, std::span<const uint8_t> body, const asset_paths& assets);

      bool read_list(const field_binding_descriptor& field, void* at, std::span<const uint8_t> body, const asset_paths& assets) {
        const field_binding_descriptor& one = field.element.front();
        const kind one_kind = kind_of(one);
        if (one_kind == kind::NONE || field.list_size_fn == nullptr || field.list_at_fn == nullptr || field.list_insert_fn == nullptr || field.list_erase_fn == nullptr) {
          return false;
        }

        /// every one of the list is read before the list is touched: a stream cut short,
        ///  or one of another kind in it, changes nothing
        ostd::vector<behavior_fields::field> read;
        if (!behavior_fields::read_list(body, read) || std::ranges::any_of(read, [one_kind](const behavior_fields::field& held) -> bool { return held.kind != one_kind; })) {
          return false;
        }

        /// the list is made the length the stream's is at its end, and each is then given
        ///  what the stream has for it. what a struct of the list has that a stream cannot
        ///  hold stays at its place in the list
        while (field.list_size_fn(at) > read.size()) {
          field.list_erase_fn(at, field.list_size_fn(at) - 1);
        }
        while (field.list_size_fn(at) < read.size()) {
          if (field.list_insert_fn(at, field.list_size_fn(at)) == nullptr) {
            return false;
          }
        }
        for (size_t i = 0; i < read.size(); ++i) {
          read_value(one, field.list_at_fn(at, i), read[i].body, assets);
        }
        return true;
      }

      bool read_value(const field_binding_descriptor& field, void* at, std::span<const uint8_t> body, const asset_paths& assets) {
        switch (kind_of(field)) {
          case kind::BOOL: {
            uint8_t on = 0;
            if (!take(body, on)) {
              return false;
            }
            *static_cast<bool*>(at) = on != 0;
            return true;
          }

          case kind::INT32: {
            int32_t value = 0;
            if (!take(body, value)) {
              return false;
            }
            store_whole(field, at, held_to_range(field, value));
            return true;
          }

          case kind::UINT32: {
            uint32_t value = 0;
            if (!take(body, value)) {
              return false;
            }
            store_whole(field, at, static_cast<int64_t>(held_to_range(field, value)));
            return true;
          }

          case kind::INT64: {
            int64_t value = 0;
            if (!take(body, value)) {
              return false;
            }
            store_whole(field, at, held_to_range(field, value));
            return true;
          }

          case kind::UINT64: {
            uint64_t value = 0;
            if (!take(body, value)) {
              return false;
            }
            store_whole(field, at, static_cast<int64_t>(held_to_range(field, value)));
            return true;
          }

          case kind::FLOAT: {
            float value = 0.f;
            if (!take(body, value)) {
              return false;
            }
            *static_cast<float*>(at) = held_to_range(field, value);
            return true;
          }

          case kind::DOUBLE: {
            double value = 0.0;
            if (!take(body, value)) {
              return false;
            }
            *static_cast<double*>(at) = held_to_range(field, value);
            return true;
          }

          case kind::TEXT: *static_cast<std::string*>(at) = std::string{ text_of(body) }; return true;

          case kind::ENUM: {
            int64_t value = 0;
            if (!enum_value(field, text_of(body), value)) {
              return false;
            }
            store_whole(field, at, value);
            return true;
          }

          case kind::ASSET: {
            if (!assets.id_of) {
              return false;
            }
            *static_cast<natural_t*>(at) = body.empty() ? 0 : assets.id_of(std::string{ text_of(body) });
            return true;
          }

          case kind::VEC2:
          case kind::VEC3:
          case kind::VEC4: {
            if (body.size() != field.size) {
              return false;
            }
            auto* into = static_cast<float*>(at);
            for (size_t i = 0; i < field.size / sizeof(float); ++i) {
              float part = 0.f;
              std::memcpy(&part, body.data() + i * sizeof(float), sizeof(float));
              into[i] = held_to_range(field, part);
            }
            return true;
          }

          case kind::QUAT: {
            float parts[4] = { 0.f, 0.f, 0.f, 1.f };
            if (body.size() != sizeof(parts)) {
              return false;
            }
            std::memcpy(parts, body.data(), sizeof(parts));
            *static_cast<glm::quat*>(at) = glm::quat{ parts[3], parts[0], parts[1], parts[2] };
            return true;
          }

          case kind::STRUCT: return apply(field.fields, at, body, assets);

          case kind::OBJECT: {
            natural_t id = 0;
            if (!take(body, id)) {
              return false;
            }
            *static_cast<natural_t*>(at) = id;
            return true;
          }

          case kind::LIST: return read_list(field, at, body, assets);
          default: return false;
        }
      }

      ostd::vector<uint8_t> describe_fields(const ostd::vector<field_binding_descriptor>& fields, bool read_only);

      /// a description of one field, as a struct of what is said of it. read_only is said
      ///  of it by what it is inside
      ostd::vector<uint8_t> describe_one(const field_binding_descriptor& field, kind as, bool read_only) {
        behavior_fields::writer about;
        about.add_value("kind", kind::UINT32, static_cast<uint32_t>(as));
        about.add_text("label", kind::TEXT, field.label);
        if (!field.tooltip.empty()) {
          about.add_text("tooltip", kind::TEXT, field.tooltip);
        }
        if (field.read_only || read_only) {
          about.add_value("read-only", kind::BOOL, uint8_t{ 1 });
        }
        if (field.is_color) {
          about.add_value("color", kind::BOOL, uint8_t{ 1 });
        }
        if (field.has_range) {
          about.add_value("min", kind::FLOAT, static_cast<float>(field.range_min));
          about.add_value("max", kind::FLOAT, static_cast<float>(field.range_max));
        }
        if (field.names_object) {
          about.add_value("names-object", kind::BOOL, uint8_t{ 1 });
        }
        if (as == kind::ASSET) {
          about.add_value("asset-kind", kind::UINT32, static_cast<uint32_t>(field.asset_kind));
        }
        if (as == kind::ENUM) {
          /// only what a list offers: a count of the values is no choice
          std::string members;
          std::string shown;
          for (const enum_value_description& member : field.enumeration->values) {
            /// of an enum whose members combine, one that is no bit at all is no tick
            if (!member.listed || (field.enumeration->flags && member.value == 0)) {
              continue;
            }
            members += members.empty() ? "" : "\n";
            members += member.name;
            shown += shown.empty() ? "" : "\n";
            shown += member.display_name;
          }
          about.add_text("members", kind::TEXT, members);
          about.add_text("shown", kind::TEXT, shown);
          if (field.enumeration->flags) {
            about.add_value("flags", kind::BOOL, uint8_t{ 1 });
          }
        }
        if (as == kind::STRUCT) {
          const ostd::vector<uint8_t> inside = describe_fields(field.fields, field.read_only || read_only);
          about.add("fields", kind::STRUCT, inside);
        }
        if (as == kind::LIST) {
          const field_binding_descriptor& one = field.element.front();
          behavior_fields::writer of_one;
          const ostd::vector<uint8_t> said = describe_one(one, kind_of(one), field.read_only || read_only);
          of_one.add("one", kind::STRUCT, said);
          const ostd::vector<uint8_t> inside = of_one.take();
          about.add("element", kind::STRUCT, inside);
        }
        return about.take();
      }

      ostd::vector<uint8_t> describe_fields(const ostd::vector<field_binding_descriptor>& fields, bool read_only) {
        behavior_fields::writer described;
        for (const field_binding_descriptor& field : fields) {
          const kind as = kind_of(field);
          if (as == kind::NONE) {
            continue;
          }
          const ostd::vector<uint8_t> about = describe_one(field, as, read_only);
          described.add(field.name, kind::STRUCT, about);
        }
        return described.take();
      }

    }  // namespace

    behavior_field_kind kind_of(const field_binding_descriptor& field) {
      if (field.is_list) {
        return !field.element.empty() && kind_of(field.element.front()) != kind::NONE ? kind::LIST : kind::NONE;
      }
      if (!field.fields.empty()) {
        return kind::STRUCT;
      }
      if (field.enumeration != nullptr) {
        return kind::ENUM;
      }
      if (field.asset_kind != asset::EMPTY) {
        return field.type == value_type::UINT64 ? kind::ASSET : kind::NONE;
      }
      switch (field.type) {
        case value_type::OEBOOL: return kind::BOOL;
        case value_type::INT8:
        case value_type::INT16:
        case value_type::INT32: return kind::INT32;
        case value_type::UINT8:
        case value_type::UINT16:
        case value_type::UINT32: return kind::UINT32;
        case value_type::INT64: return kind::INT64;
        case value_type::UINT64: return kind::UINT64;
        case value_type::FLOAT: return kind::FLOAT;
        case value_type::DOUBLE: return kind::DOUBLE;
        case value_type::STRING: return kind::TEXT;
        case value_type::VEC2: return kind::VEC2;
        case value_type::VEC3: return kind::VEC3;
        case value_type::VEC4: return kind::VEC4;
        case value_type::QUATERNION: return kind::QUAT;
        case value_type::ENTITY: return kind::OBJECT;
        default: return kind::NONE;
      }
    }

    ostd::vector<uint8_t> describe(const ostd::vector<field_binding_descriptor>& fields) {
      PROFILE_SECTION("component_fields::describe");
      return describe_fields(fields, false);
    }

    ostd::vector<uint8_t> capture(const ostd::vector<field_binding_descriptor>& fields, const void* owner, const asset_paths& assets) {
      PROFILE_SECTION_VERBOSE("component_fields::capture");
      behavior_fields::writer captured;
      ostd::vector<uint8_t> body;
      for (const field_binding_descriptor& field : fields) {
        const kind as = kind_of(field);
        if (as == kind::NONE) {
          continue;
        }
        body.clear();
        write_body(field, field.address_in(owner), assets, body);
        captured.add(field.name, as, body);
      }
      return captured.take();
    }

    bool apply(const ostd::vector<field_binding_descriptor>& fields, void* owner, std::span<const uint8_t> stream, const asset_paths& assets) {
      PROFILE_SECTION("component_fields::apply");
      ostd::vector<behavior_fields::field> changes;
      if (!behavior_fields::read(stream, changes)) {
        return false;
      }
      bool changed = false;
      for (const behavior_fields::field& change : changes) {
        const auto field = std::ranges::find_if(fields, [&change](const field_binding_descriptor& has) -> bool { return has.name == change.name; });
        if (field == fields.end() || field->read_only || kind_of(*field) != change.kind) {
          continue;
        }
        changed |= read_value(*field, field->address_in(owner), change.body, assets);
      }
      return changed;
    }

  }  // namespace component_fields
}  // namespace other
