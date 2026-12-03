/**
 * \file scripting/enum_description.cpp
 **/
#include "scripting/enum_description.hpp"

#include <algorithm>
#include <cctype>

namespace other {

  const enum_value_description* enum_description::find(int64_t value) const {
    const auto found = std::ranges::find(values, value, &enum_value_description::value);
    return found != values.end() ? &*found : nullptr;
  }

  const enum_value_description* enum_description::find(const std::string_view code_name) const {
    const auto found = std::ranges::find(values, code_name, &enum_value_description::name);
    return found != values.end() ? &*found : nullptr;
  }

  namespace detail {

    bool is_enum_count(const std::string_view code_name) {
      return code_name.starts_with("NUM_");
    }

    /// a word of two letters that is a word, and not letters that stand for something:
    ///  "IN" is "In" where "UI" and "XZ" stay as they are
    bool is_small_word(const std::string_view word) {
      constexpr std::string_view kSmallWords[] = { "IN", "ON", "OF", "TO", "AT", "BY", "NO", "UP", "OR", "AS", "IS", "IT", "AN", "IF", "DO", "GO", "A" };
      return std::ranges::find(kSmallWords, word) != std::ranges::end(kSmallWords);
    }

    size_t shared_enum_prefix(std::span<const std::string_view> names) {
      /// a count is named for its enum and not as the values are, and is left out
      ostd::vector<std::string_view> choices;
      for (const std::string_view name : names) {
        if (!is_enum_count(name)) {
          choices.push_back(name);
        }
      }
      if (choices.size() < 2) {
        return 0;
      }

      size_t alike = choices.front().size();
      for (const std::string_view name : choices) {
        size_t same = 0;
        while (same < alike && same < name.size() && name[same] == choices.front()[same]) {
          ++same;
        }
        alike = same;
      }
      /// only whole words are taken off: "XZ" and "XY" keep their X
      const size_t last_break = choices.front().substr(0, alike).rfind('_');
      return last_break == std::string_view::npos ? 0 : last_break + 1;
    }

    std::string shown_enum_name(const std::string_view code_name, size_t shared_prefix) {
      const std::string_view rest = shared_prefix < code_name.size() ? code_name.substr(shared_prefix) : code_name;
      std::string shown;
      size_t at = 0;
      while (at < rest.size()) {
        const size_t end = std::min(rest.find('_', at), rest.size());
        const std::string_view word = rest.substr(at, end - at);
        if (!word.empty()) {
          if (!shown.empty()) {
            shown += ' ';
          }
          if (word.size() <= 2 && !is_small_word(word)) {
            shown += word;
          } else {
            shown += static_cast<char>(std::toupper(static_cast<unsigned char>(word.front())));
            for (const char letter : word.substr(1)) {
              shown += static_cast<char>(std::tolower(static_cast<unsigned char>(letter)));
            }
          }
        }
        at = end + 1;
      }
      return shown.empty() ? std::string{ code_name } : shown;
    }

    void fill_enum_description(enum_description& made, const std::string_view type_name, std::span<const std::string_view> names, std::span<const int64_t> values,
                               std::span<const std::string_view> given, bool flags) {
      made.name = std::string{ type_name };
      made.flags = flags;
      const size_t shared = shared_enum_prefix(names);
      made.values.reserve(names.size());
      for (size_t i = 0; i < names.size() && i < values.size(); ++i) {
        const bool said = i < given.size() && !given[i].empty();
        made.values.push_back({
          .name = std::string{ names[i] },
          .display_name = said ? std::string{ given[i] } : shown_enum_name(names[i], shared),
          .value = values[i],
          .listed = !is_enum_count(names[i]),
        });
      }
    }

  }  // namespace detail

}  // namespace other
