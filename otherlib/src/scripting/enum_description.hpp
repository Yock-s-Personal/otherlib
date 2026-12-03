/**
 * \file scripting/enum_description.hpp
 * an enum as whoever shows one or writes one needs it: each value's name as the code has
 * it, a name to show, its number, and whether a list offers it
 **/
#ifndef OTHERLIB_SCRIPTING_ENUM_DESCRIPTION_HPP
#define OTHERLIB_SCRIPTING_ENUM_DESCRIPTION_HPP

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>

#include <magic_enum/magic_enum.hpp>

#include "core/defines.hpp"
#include "data-structures/std_container.hpp"

namespace other {

  struct enum_value_description {
    /// as the code has it: "GRID_PLANE_XZ"
    std::string name;
    /// as a list shows it: "XZ"
    std::string display_name;
    int64_t value = 0;
    /// false for a value that is a count and no choice: a list does not offer it
    bool listed = true;
  };

  struct enum_description {
    std::string name;
    /// its values are bits that combine, and a field of it holds any number of them
    bool flags = false;
    ostd::vector<enum_value_description> values;

    const enum_value_description* find(int64_t value) const;
    const enum_value_description* find(const std::string_view code_name) const;
  };

  /// said for an enum whose values' names in the code do not make the names to show: one
  ///  name for each value, in the order the enum has them
  ///    template <> struct enum_display_names<audio_bus> { constexpr static std::string_view kNames[] = { "Master", "Music", "SFX", "UI", "" }; };
  template <typename E>
  struct enum_display_names {};

  /// said true for an enum whose values combine
  template <typename E>
  struct enum_is_flags : std::false_type {};

  namespace detail {

    /// a name to show from the code's: what every value begins with is taken off, and
    ///  each word has its first letter large and the rest small. two letters that stand
    ///  for something stay as they are, and two that are a word do not: "GRID_PLANE_XZ"
    ///  among its kind is "XZ", "GAME_UI" is "Game UI", "IN_WORLD" is "In World"
    std::string shown_enum_name(const std::string_view code_name, size_t shared_prefix);
    /// how much every name begins with alike, up to and with an underscore. 0 for one
    ///  name alone
    size_t shared_enum_prefix(std::span<const std::string_view> names);
    /// whether a value is a count of the others and no choice of its own
    bool is_enum_count(const std::string_view code_name);

    void fill_enum_description(enum_description& made, const std::string_view type_name, std::span<const std::string_view> names, std::span<const int64_t> values,
                               std::span<const std::string_view> given, bool flags);

  }  // namespace detail

  /// the one description of an enum, made the first time it is asked for
  template <typename E>
    requires std::is_enum_v<E>
  const enum_description& describe_enum() {
    static const enum_description described = []() -> enum_description {
      enum_description made;
      const auto& names = magic_enum::enum_names<E>();
      const auto& values = magic_enum::enum_values<E>();
      ostd::vector<int64_t> numbers;
      numbers.reserve(values.size());
      for (const E value : values) {
        numbers.push_back(static_cast<int64_t>(static_cast<std::underlying_type_t<E>>(value)));
      }
      std::span<const std::string_view> given = {};
      if constexpr (requires { enum_display_names<E>::kNames; }) {
        given = enum_display_names<E>::kNames;
      }
      detail::fill_enum_description(made, magic_enum::enum_type_name<E>(), names, numbers, given, enum_is_flags<E>::value);
      return made;
    }();
    return described;
  }

}  // namespace other

#endif  // OTHERLIB_SCRIPTING_ENUM_DESCRIPTION_HPP
