/**
 * \file project/behavior_names.hpp
 * a behaviour's name written without its language, in a project where both languages
 * have one of that name: which of the project's files write it so, and the language
 * written into them
 **/
#ifndef OTHERLIB_PROJECT_BEHAVIOR_NAMES_HPP
#define OTHERLIB_PROJECT_BEHAVIOR_NAMES_HPP

#include <string_view>

#include "core/defines.hpp"
#include "data-structures/std_container.hpp"

#include "script/behavior.hpp"

namespace other {

  class project;

  namespace behavior_names {

    /// the scenes the project lists and the prefabs under its folder that name the
    ///  behaviour plainly, as the project writes their paths
    ostd::vector<std::string> plain_uses(const project& of, const filepath& project_file, const std::string_view name);
    /// the name written with that language wherever it is plain: in those files, but for
    ///  a scene that is loaded, which is changed where it is and written when it is saved.
    ///  how many files and loaded behaviours were changed
    size_t write_language(const project& of, const filepath& project_file, const std::string_view name, behavior_language language);

  }  // namespace behavior_names
}  // namespace other

#endif  // OTHERLIB_PROJECT_BEHAVIOR_NAMES_HPP
