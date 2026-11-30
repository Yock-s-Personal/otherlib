/**
 * \file project/project_file_changes.hpp
 * what changed in a project file on disk, measured against the text a project was loaded
 * from: what an open project can take as it is, and what it cannot take without being
 * opened again
 **/
#ifndef OTHERLIB_PROJECT_PROJECT_FILE_CHANGES_HPP
#define OTHERLIB_PROJECT_PROJECT_FILE_CHANGES_HPP

#include <span>
#include <string>
#include <string_view>
#include <utility>

#include <toml++/toml.hpp>

#include "core/defines.hpp"
#include "data-structures/std_container.hpp"

namespace other {

  /// a scene as a project file's list of scenes writes it: what the project calls it, and
  ///  its file
  struct project_scene_name {
    std::string name;
    std::string path;

    bool operator==(const project_scene_name&) const = default;
  };

  /// the rows of [scene-graph] scenes that have a name and a file, in the file's order
  ostd::vector<project_scene_name> scene_names_of(const toml::table& project_file);

  /// how one list of scenes became another. a scene is the scene it was while it names
  ///  the file it named, whatever it is called and wherever in the list it is
  struct scene_list_change {
    /// what each scene that is called something else was called, and is called now
    ostd::vector<std::pair<std::string, std::string>> renamed;
    /// as the list has them now
    ostd::vector<project_scene_name> added;
    /// as the list had them before
    ostd::vector<project_scene_name> removed;

    bool any() const { return !renamed.empty() || !added.empty() || !removed.empty(); }
  };

  /// none when the list as it is now cannot be a project's: a scene with no name, or two
  ///  of one name, which would be one scene to everything that asks by name
  opt<scene_list_change> scene_list_changes(std::span<const project_scene_name> before, std::span<const project_scene_name> now);

  struct project_file_changes {
    /// why the text on disk cannot be used; nothing else is set when this is
    opt<std::string> error;
    /// the metadata rows differ; an open project re-reads them
    bool metadata_changed = false;
    /// the starting scene the file names now, when it is not the one it named before
    opt<std::string> starting_scene;
    /// the parts that differ and that a loaded project only reads when it is opened, in words
    ///  for a person: "the scene list", "the plugins"
    ostd::vector<std::string> needs_reopen;

    bool any() const { return error.has_value() || metadata_changed || starting_scene.has_value() || !needs_reopen.empty(); }
  };

  /// loaded is the text the project was opened from. a part of the file that only a compile
  ///  reads ([vm], [rendering], [package], the public name) is not reported: a compile reads
  ///  the file each time
  project_file_changes compare_project_files(std::string_view loaded, std::string_view on_disk);

}  // namespace other

#endif  // OTHERLIB_PROJECT_PROJECT_FILE_CHANGES_HPP
