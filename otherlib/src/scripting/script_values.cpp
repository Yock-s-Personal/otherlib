/**
 * \file scripting/script_values.cpp
 **/
#include "scripting/script_values.hpp"

#include <algorithm>
#include <string>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "core/profiler.hpp"
#include "data-structures/std_container.hpp"

namespace other {
  namespace script_values {
    namespace {

      /// the value's kind as a script has it. NONE for one a script has no value for
      kind kind_of(const value_type what) {
        switch (what) {
          case value_type::OEBOOL: return kind::BOOL;
          case value_type::INT64: return kind::INT64;
          case value_type::DOUBLE: return kind::DOUBLE;
          case value_type::STRING: return kind::TEXT;
          case value_type::VEC2: return kind::VEC2;
          case value_type::VEC3: return kind::VEC3;
          case value_type::VEC4: return kind::VEC4;
          case value_type::QUATERNION: return kind::QUAT;
          case value_type::ENTITY: return kind::OBJECT;
          case value_type::ASSET: return kind::ASSET;
          default: return kind::NONE;
        }
      }

    }  // namespace

    void give(const value& data, const taker to, void* context) {
      PROFILE_SECTION_VERBOSE("script_values::give");
      if (data.is_empty()) {
        to(context, kind::NONE, nullptr, 0);
        return;
      }

      /// integers narrower than 32 bits are widened; a kind a script has no type for goes
      ///  as NONE, which still reaches what takes no data
      switch (data.type()) {
        case value_type::OEBOOL: {
          const uint32_t v = static_cast<const bool&>(data) ? 1u : 0u;
          to(context, kind::BOOL, &v, 1);
        } break;

        case value_type::INT8: {
          const int32_t v = static_cast<const int8_t&>(data);
          to(context, kind::INT32, &v, 1);
        } break;

        case value_type::INT16: {
          const int32_t v = static_cast<const int16_t&>(data);
          to(context, kind::INT32, &v, 1);
        } break;

        case value_type::INT32: to(context, kind::INT32, &static_cast<const int32_t&>(data), 1); break;
        case value_type::INT64: to(context, kind::INT64, &static_cast<const int64_t&>(data), 1); break;

        case value_type::UINT8: {
          const uint32_t v = static_cast<const uint8_t&>(data);
          to(context, kind::UINT32, &v, 1);
        } break;

        case value_type::UINT16: {
          const uint32_t v = static_cast<const uint16_t&>(data);
          to(context, kind::UINT32, &v, 1);
        } break;

        case value_type::UINT32: to(context, kind::UINT32, &static_cast<const uint32_t&>(data), 1); break;
        case value_type::UINT64: to(context, kind::UINT64, &static_cast<const uint64_t&>(data), 1); break;
        case value_type::FLOAT: to(context, kind::FLOAT, &static_cast<const float&>(data), 1); break;
        case value_type::DOUBLE: to(context, kind::DOUBLE, &static_cast<const double&>(data), 1); break;

        case value_type::STRING: {
          const std::string text = data.as_string();
          to(context, kind::TEXT, text.data(), static_cast<int32_t>(text.size()));
        } break;

        case value_type::VEC2: to(context, kind::VEC2, &static_cast<const glm::vec2&>(data), 2); break;
        case value_type::VEC3: to(context, kind::VEC3, &static_cast<const glm::vec3&>(data), 3); break;
        case value_type::VEC4: to(context, kind::VEC4, &static_cast<const glm::vec4&>(data), 4); break;

        case value_type::QUATERNION: {
          const glm::quat& held = static_cast<const glm::quat&>(data);
          const float parts[4] = { held.x, held.y, held.z, held.w };
          to(context, kind::QUAT, parts, 4);
        } break;

        case value_type::NAMED_VALUES: {
          /// the names and the texts are the list's own, which lasts the call
          const named_values& values = data;
          ostd::vector<named_record> records;
          records.reserve(values.count());
          for (const named_value& one : values.all()) {
            const kind what = kind_of(one.kind);
            if (what == kind::NONE) {
              continue;
            }
            named_record record = {
              .name = one.name.c_str(),
              .text = one.text.data(),
              .integer = one.integer,
              .decimal = one.decimal,
              .parts = { one.parts[0], one.parts[1], one.parts[2], one.parts[3] },
              .what = static_cast<int32_t>(what),
              .text_length = static_cast<int32_t>(one.text.size()),
            };
            records.push_back(record);
          }
          to(context, kind::NAMED, records.data(), static_cast<int32_t>(records.size()));
        } break;

        default: to(context, kind::NONE, nullptr, 0); break;
      }
    }

    named_values take_named(const named_record* records, const int32_t count) {
      named_values values;
      for (int32_t i = 0; records != nullptr && i < count; ++i) {
        const named_record& record = records[i];
        if (record.name == nullptr || record.name[0] == '\0') {
          continue;
        }
        const std::string_view name{ record.name };
        switch (static_cast<kind>(record.what)) {
          case kind::BOOL: values.boolean(name, record.integer != 0); break;
          case kind::INT64: values.integer(name, record.integer); break;
          case kind::DOUBLE: values.decimal(name, record.decimal); break;
          case kind::TEXT: values.text(name, record.text != nullptr ? std::string_view{ record.text, static_cast<size_t>(std::max(record.text_length, 0)) } : std::string_view{}); break;
          case kind::VEC2: values.vec2(name, { record.parts[0], record.parts[1] }); break;
          case kind::VEC3: values.vec3(name, { record.parts[0], record.parts[1], record.parts[2] }); break;
          case kind::VEC4: values.vec4(name, { record.parts[0], record.parts[1], record.parts[2], record.parts[3] }); break;
          case kind::QUAT: values.quat(name, glm::quat{ record.parts[3], record.parts[0], record.parts[1], record.parts[2] }); break;
          case kind::OBJECT: values.object(name, static_cast<natural_t>(record.integer)); break;
          case kind::ASSET: values.asset(name, static_cast<natural_t>(record.integer)); break;
          default: break;
        }
      }
      return values;
    }

    value take(const kind what, const void* data, const int32_t count) {
      if (data == nullptr && what != kind::NAMED) {
        return {};
      }
      switch (what) {
        case kind::BOOL: return value{ *static_cast<const uint32_t*>(data) != 0 };
        case kind::INT32: return value{ *static_cast<const int32_t*>(data) };
        case kind::UINT32: return value{ *static_cast<const uint32_t*>(data) };
        case kind::INT64: return value{ *static_cast<const int64_t*>(data) };
        case kind::UINT64: return value{ *static_cast<const uint64_t*>(data) };
        case kind::FLOAT: return value{ *static_cast<const float*>(data) };
        case kind::DOUBLE: return value{ *static_cast<const double*>(data) };
        case kind::TEXT: return value{ std::string{ static_cast<const char*>(data) } };
        case kind::VEC2: return value{ *static_cast<const glm::vec2*>(data) };
        case kind::VEC3: return value{ *static_cast<const glm::vec3*>(data) };
        case kind::VEC4: return value{ *static_cast<const glm::vec4*>(data) };

        case kind::QUAT: {
          const float* parts = static_cast<const float*>(data);
          return value{ glm::quat{ parts[3], parts[0], parts[1], parts[2] } };
        }

        case kind::NAMED: return value{ take_named(static_cast<const named_record*>(data), count) };
        default: return {};
      }
    }

  }  // namespace script_values
}  // namespace other
