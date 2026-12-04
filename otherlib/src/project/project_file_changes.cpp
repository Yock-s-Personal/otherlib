/**
 * \file project/project_file_changes.cpp
 **/
#include "project/project_file_changes.hpp"

#include <format>
#include <sstream>

#include <toml++/toml.hpp>

#include "core/profiler.hpp"

namespace other {
  namespace {

    /// a part of a project file as text, so two versions of it can be compared whatever
    ///  kind of value it is. empty when the file does not have the part
    std::string part_of(const toml::table& table, const std::string_view path) {
      const toml::node_view part = table.at_path(path);
      if (!part) {
        return {};
      }
      std::ostringstream text;
      text << toml::json_formatter{ *part.node() };
      return text.str();
    }

    /// the scenes a project has, by what a loaded project read of each: its name and its
    ///  file. the functions written on a scene are taken as the file has them
    std::string scenes_read_at_load(const toml::table& table) {
      std::string scenes;
      if (const toml::array* rows = table.at_path("scene-graph.scenes").as_array(); rows != nullptr) {
        for (const toml::node& row : *rows) {
          const toml::table* written = row.as_table();
          if (written == nullptr) {
            scenes += "?\n";
            continue;
          }
          scenes += std::format("{}|{}\n", (*written)["name"].value_or(std::string{ "?" }), (*written)["path"].value_or(std::string{ "?" }));
        }
      }
      return scenes;
    }

    /// the scripting table without the Lua files it names: an open project takes a change
    ///  of those as it is
    std::string scripting_read_at_load(const toml::table& table) {
      const toml::table* scripting = table.at_path("scripting").as_table();
      if (scripting == nullptr) {
        return part_of(table, "scripting");
      }

      toml::table rest = *scripting;
      rest.erase("lua-files");
      rest.erase("lua-behaviors");
      rest.erase("projectrc-path");
      std::ostringstream text;
      text << toml::json_formatter{ rest };
      return rest.empty() ? std::string{} : text.str();
    }

  }  // namespace

  ostd::vector<project_scene_name> scene_names_of(const toml::table& project_file) {
    ostd::vector<project_scene_name> names;
    const toml::array* rows = project_file.at_path("scene-graph.scenes").as_array();
    if (rows == nullptr) {
      return names;
    }
    for (const toml::node& row : *rows) {
      const toml::table* written = row.as_table();
      const opt<std::string> name = written != nullptr ? (*written)["name"].value<std::string>() : std::nullopt;
      const opt<std::string> path = written != nullptr ? (*written)["path"].value<std::string>() : std::nullopt;
      if (name.has_value() && path.has_value()) {
        names.push_back({ .name = *name, .path = *path });
      }
    }
    return names;
  }

  opt<scene_list_change> scene_list_changes(std::span<const project_scene_name> before, std::span<const project_scene_name> now) {
    for (size_t i = 0; i < now.size(); ++i) {
      if (now[i].name.empty()) {
        return std::nullopt;
      }
      for (size_t j = 0; j < i; ++j) {
        if (now[j].name == now[i].name) {
          return std::nullopt;
        }
      }
    }

    scene_list_change change;
    /// each row of before is the row of one scene of now at most: two rows may name one file
    ostd::vector<bool> kept(before.size(), false);
    for (const project_scene_name& row : now) {
      size_t was = before.size();
      /// the row of that file and that name first, so that two rows of one file that
      ///  are as they were are not read as having taken each other's names
      for (size_t i = 0; i < before.size() && was == before.size(); ++i) {
        if (!kept[i] && before[i].path == row.path && before[i].name == row.name) {
          was = i;
        }
      }
      for (size_t i = 0; i < before.size() && was == before.size(); ++i) {
        if (!kept[i] && before[i].path == row.path) {
          was = i;
        }
      }

      if (was == before.size()) {
        change.added.push_back(row);
        continue;
      }
      kept[was] = true;
      if (before[was].name != row.name) {
        change.renamed.emplace_back(before[was].name, row.name);
      }
    }
    for (size_t i = 0; i < before.size(); ++i) {
      if (!kept[i]) {
        change.removed.push_back(before[i]);
      }
    }
    return change;
  }

  project_file_changes compare_project_files(const std::string_view loaded, const std::string_view on_disk) {
    PROFILE_SECTION("compare_project_files");
    project_file_changes changes;
    toml::table before;
    toml::table after;
    try {
      after = toml::parse(on_disk);
    } catch (const std::exception& e) {
      changes.error = std::format("the project file on disk cannot be read: {}", e.what());
      return changes;
    }
    try {
      before = toml::parse(loaded);
    } catch (const std::exception&) {
      /// what was loaded did parse once; treated as empty, so everything in the new file differs
    }

    changes.metadata_changed = part_of(before, "project.metadata") != part_of(after, "project.metadata");
    if (const std::string now = after.at_path("scene-graph.starting-scene").value_or(std::string{}); now != before.at_path("scene-graph.starting-scene").value_or(std::string{})) {
      changes.starting_scene = now;
    }

    constexpr std::pair<std::string_view, std::string_view> kReadAtLoad[] = {
      { "scene-graph.scenes", "the scene list" },
      { "scripting", "the scripting table" },
      { "project.plugins", "the plugins" },
      { "filesystem", "the filesystem table" },
    };
    for (const auto& [path, words] : kReadAtLoad) {
      /// the ways between the scenes, the older `graph` among them, are not here: an open
      ///  project takes a change of those as it is
      bool differs = part_of(before, path) != part_of(after, path);
      if (path == "scripting") {
        differs = scripting_read_at_load(before) != scripting_read_at_load(after);
      } else if (path == "scene-graph.scenes") {
        differs = scenes_read_at_load(before) != scenes_read_at_load(after);
      }
      if (differs) {
        changes.needs_reopen.emplace_back(words);
      }
    }
    return changes;
  }

}  // namespace other
