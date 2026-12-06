/**
 * \file project/script_type_choices.cpp
 **/
#include "project/script_type_choices.hpp"

#include <algorithm>
#include <format>
#include <sstream>

#include "core/profiler.hpp"

namespace other {
  namespace {

    constexpr std::string_view kTable = "script-types";
    constexpr std::string_view kHeader = "[script-types]";

    std::string toml_text(const std::string_view text) {
      std::string out = "\"";
      for (const char c : text) {
        switch (c) {
          case '\\': out += "\\\\"; break;
          case '"': out += "\\\""; break;
          case '\n': out += "\\n"; break;
          case '\r': out += "\\r"; break;
          case '\t': out += "\\t"; break;
          default:
            if (static_cast<unsigned char>(c) < 0x20) {
              out += std::format("\\u{:04X}", static_cast<unsigned char>(c));
            } else {
              out += c;
            }
            break;
        }
      }
      out += "\"";
      return out;
    }

    std::string json_of(const toml::node& node) {
      std::ostringstream text;
      text << toml::json_formatter{ node };
      return text.str();
    }

    std::string_view trimmed(std::string_view line) {
      line = line.substr(0, std::min(line.find('#'), line.size()));
      while (!line.empty() && (line.back() == ' ' || line.back() == '\t' || line.back() == '\r')) {
        line.remove_suffix(1);
      }
      const size_t first = line.find_first_not_of(" \t");
      return first == std::string_view::npos ? std::string_view{} : line.substr(first);
    }

    /// where the table is in the text: from the start of its header's line to the end of
    ///  its last row, so that blank lines and comments after it stay with what follows.
    ///  its rows are each one line, so the next line that opens a table ends it. what is
    ///  written is read back before it is used, which is what a wrong extent is caught by
    struct table_extent {
      size_t begin = std::string_view::npos;
      size_t end = std::string_view::npos;
    };

    table_extent extent_of(const std::string_view text) {
      table_extent extent;
      size_t at = 0;
      while (at < text.size()) {
        const size_t line_end = std::min(text.find('\n', at), text.size());
        const size_t next = std::min(line_end + 1, text.size());
        const std::string_view line = trimmed(text.substr(at, line_end - at));
        if (extent.begin == std::string_view::npos) {
          if (line == kHeader) {
            extent.begin = at;
            extent.end = next;
          }
        } else if (line.starts_with('[')) {
          return extent;
        } else if (!line.empty()) {
          extent.end = next;
        }
        at = next;
      }
      return extent;
    }

    void take_rows(const toml::table& rows, const std::string_view prefix, ostd::vector<script_type_choice>& choices, ostd::vector<std::string>* problems) {
      for (const auto& [key, value] : rows) {
        const std::string name = prefix.empty() ? std::string{ key.str() } : std::format("{}.{}", prefix, key.str());
        /// a name written without quotes is read as tables inside each other, a part of it each
        if (const toml::table* inner = value.as_table(); inner != nullptr) {
          take_rows(*inner, name, choices, problems);
          continue;
        }
        const opt<std::string> assembly = value.value<std::string>();
        if (name.empty() || !assembly.has_value() || assembly->empty()) {
          if (problems != nullptr) {
            problems->push_back(std::format("the row '{}' of 'script-types' is left out: each is a type's name with the name of an assembly", name));
          }
          continue;
        }
        choices.push_back({ .name = name, .assembly = *assembly });
      }
    }

  }  // namespace

  ostd::vector<script_type_choice> read_script_type_choices(const toml::table& project_file, ostd::vector<std::string>* problems) {
    ostd::vector<script_type_choice> choices;
    const toml::node* written = project_file.get(kTable);
    if (written == nullptr) {
      return choices;
    }
    const toml::table* rows = written->as_table();
    if (rows == nullptr) {
      if (problems != nullptr) {
        problems->push_back("'script-types' is not a table and is not read");
      }
      return choices;
    }

    take_rows(*rows, "", choices, problems);
    std::ranges::sort(choices, {}, &script_type_choice::name);
    return choices;
  }

  opt<std::string> write_script_type_choices(const std::string_view project_file_text, std::span<const script_type_choice> choices) {
    PROFILE_SECTION("write_script_type_choices");
    toml::table before;
    try {
      before = toml::parse(project_file_text);
    } catch (const std::exception&) {
      return std::nullopt;
    }

    ostd::vector<script_type_choice> asked{ choices.begin(), choices.end() };
    std::ranges::sort(asked, {}, &script_type_choice::name);

    const std::string_view line_end = project_file_text.contains("\r\n") ? "\r\n" : "\n";
    std::string table;
    if (!asked.empty()) {
      table = std::format("{}{}", kHeader, line_end);
      for (const script_type_choice& choice : asked) {
        table += std::format("{} = {}{}", toml_text(choice.name), toml_text(choice.assembly), line_end);
      }
    }

    const table_extent extent = extent_of(project_file_text);
    std::string written;
    if (extent.begin == std::string_view::npos) {
      written = std::string{ project_file_text };
      if (!table.empty()) {
        if (!written.empty() && !written.ends_with('\n')) {
          written += line_end;
        }
        if (!written.empty()) {
          written += line_end;
        }
        written += table;
      }
    } else {
      written = std::string{ project_file_text.substr(0, extent.begin) };
      written += table;
      written += project_file_text.substr(extent.end);
    }

    /// read back before it is given out: the table is what was asked for, and every other
    ///  table what it was
    toml::table after;
    try {
      after = toml::parse(written);
    } catch (const std::exception&) {
      return std::nullopt;
    }
    ostd::vector<std::string> problems;
    if (read_script_type_choices(after, &problems) != asked || !problems.empty()) {
      return std::nullopt;
    }
    for (const auto& [key, value] : before) {
      if (key.str() == kTable) {
        continue;
      }
      const toml::node* kept = after.get(key.str());
      if (kept == nullptr || json_of(*kept) != json_of(value)) {
        return std::nullopt;
      }
    }
    for (const auto& [key, value] : after) {
      if (key.str() != kTable && before.get(key.str()) == nullptr) {
        return std::nullopt;
      }
    }
    return written;
  }

}  // namespace other
