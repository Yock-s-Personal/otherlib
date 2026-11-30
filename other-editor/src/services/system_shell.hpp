/**
 * \file services/system_shell.hpp
 * handing a file to the system the editor runs on: shown in its file explorer, or opened
 * with whatever the system opens that kind of file with
 **/
#ifndef OTHER_EDITOR_SERVICES_SYSTEM_SHELL_HPP
#define OTHER_EDITOR_SERVICES_SYSTEM_SHELL_HPP

#include "core/defines.hpp"

namespace other {

  /// the system's file explorer with that file picked out in its folder; a folder is opened
  ///  itself. false when it is not there, or the system has no such thing the engine knows
  bool show_in_file_explorer(const filepath& path);

  /// false when it is not there, or nothing took it
  bool open_with_system(const filepath& path);

}  // namespace other

#endif  // OTHER_EDITOR_SERVICES_SYSTEM_SHELL_HPP
