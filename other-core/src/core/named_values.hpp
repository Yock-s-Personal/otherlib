/**
 * \file core/named_values.hpp
 *
 * a short list of values, each with a name: what an event carries when it has more than
 * one thing to say. a script reads it by the names ('hit.point'), so who sends and who
 * takes agree on names and on nothing else
 **/
#ifndef OTHER_CORE_CORE_NAMED_VALUES_HPP
#define OTHER_CORE_CORE_NAMED_VALUES_HPP

#include <span>
#include <string>
#include <string_view>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "core/defines.hpp"
#include "data-structures/std_container.hpp"

namespace other {

  /// one of them. its kind is one of OEBOOL, INT64, DOUBLE, STRING, VEC2, VEC3, VEC4,
  ///  QUATERNION, ENTITY and ASSET
  struct named_value {
    std::string name;
    value_type kind = value_type::EMPTY_TYPE;
    /// OEBOOL as 0 or 1, INT64, ENTITY and ASSET as the id
    int64_t integer = 0;
    double decimal = 0.0;
    /// a vector's and a quaternion's numbers as x y z w
    float parts[4] = {};
    std::string text;
  };

  class named_values {
   public:
    named_values& boolean(const std::string_view name, const bool value) {
      return put({ .name = std::string{ name }, .kind = value_type::OEBOOL, .integer = value ? 1 : 0 });
    }
    named_values& integer(const std::string_view name, const int64_t value) {
      return put({ .name = std::string{ name }, .kind = value_type::INT64, .integer = value });
    }
    named_values& decimal(const std::string_view name, const double value) {
      return put({ .name = std::string{ name }, .kind = value_type::DOUBLE, .decimal = value });
    }
    named_values& text(const std::string_view name, const std::string_view value) {
      return put({ .name = std::string{ name }, .kind = value_type::STRING, .text = std::string{ value } });
    }
    named_values& vec2(const std::string_view name, const glm::vec2& value) {
      return put({ .name = std::string{ name }, .kind = value_type::VEC2, .parts = { value.x, value.y } });
    }
    named_values& vec3(const std::string_view name, const glm::vec3& value) {
      return put({ .name = std::string{ name }, .kind = value_type::VEC3, .parts = { value.x, value.y, value.z } });
    }
    named_values& vec4(const std::string_view name, const glm::vec4& value) {
      return put({ .name = std::string{ name }, .kind = value_type::VEC4, .parts = { value.x, value.y, value.z, value.w } });
    }
    named_values& quat(const std::string_view name, const glm::quat& value) {
      return put({ .name = std::string{ name }, .kind = value_type::QUATERNION, .parts = { value.x, value.y, value.z, value.w } });
    }
    named_values& object(const std::string_view name, const natural_t id) {
      return put({ .name = std::string{ name }, .kind = value_type::ENTITY, .integer = static_cast<int64_t>(id) });
    }
    named_values& asset(const std::string_view name, const natural_t id) {
      return put({ .name = std::string{ name }, .kind = value_type::ASSET, .integer = static_cast<int64_t>(id) });
    }

    /// a name given twice has what it was given last
    named_values& put(named_value value) {
      for (named_value& had : values) {
        if (had.name == value.name) {
          had = std::move(value);
          return *this;
        }
      }
      values.push_back(std::move(value));
      return *this;
    }

    /// null for a name it has not
    const named_value* find(const std::string_view name) const {
      for (const named_value& had : values) {
        if (had.name == name) {
          return &had;
        }
      }
      return nullptr;
    }

    std::span<const named_value> all() const { return values; }
    size_t count() const { return values.size(); }

   private:
    ostd::vector<named_value> values;
  };

}  // namespace other

#endif  // OTHER_CORE_CORE_NAMED_VALUES_HPP
