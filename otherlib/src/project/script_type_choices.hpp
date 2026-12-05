/**
 * \file project/script_type_choices.hpp
 * the answers a project keeps for the type names more than one script assembly has: which
 * assembly's type each name means. they are in the project file so that a packaged game,
 * which has nobody to ask, means the same types
 **/
#ifndef OTHERLIB_PROJECT_SCRIPT_TYPE_CHOICES_HPP
#define OTHERLIB_PROJECT_SCRIPT_TYPE_CHOICES_HPP

#include <span>
#include <string>
#include <string_view>

#include <toml++/toml.hpp>

#include "core/defines.hpp"
#include "data-structures/std_container.hpp"

namespace other {

  struct script_type_choice {
    /// the type's full name
    std::string name;
    std::string assembly;

    bool operator==(const script_type_choice&) const = default;
  };

  /// the rows of [script-types], each `"Game.Enemy" = "Game"`, by name. a row that is not
  ///  a name with an assembly's name is left out, and said in problems
  ostd::vector<script_type_choice> read_script_type_choices(const toml::table& project_file, ostd::vector<std::string>* problems = nullptr);

  /// the text of a project file with those answers as its [script-types] table, and with
  ///  no such table for none. everything else in the text is kept as it is written. none
  ///  when the text cannot be read, or would not read back as what was asked for
  opt<std::string> write_script_type_choices(const std::string_view project_file_text, std::span<const script_type_choice> choices);

}  // namespace other

#endif  // OTHERLIB_PROJECT_SCRIPT_TYPE_CHOICES_HPP
