/**
 * \file project/behavior_names.cpp
 **/
#include "project/behavior_names.hpp"

#include <algorithm>
#include <filesystem>
#include <format>

#include "core/logger.hpp"
#include "core/profiler.hpp"
#include "serialization/prefab_link.hpp"
#include "serialization/scene_serializer.hpp"

#include "script/scripting_environment.hpp"

#include "project/project.hpp"

namespace other {
  namespace behavior_names {

    namespace {

      struct named_file {
        filepath path;
        std::string shown;
        /// the scene is loaded: what it holds now is what is changed
        bool loaded = false;
      };

      /// the project's scenes, and the prefabs under the folder its file is in
      ostd::vector<named_file> files_of(const project& of, const filepath& project_file) {
        ostd::vector<named_file> files;
        for (const project::scene& listed : of.get_scenes()) {
          files.push_back({ .path = listed.path, .shown = listed.path.generic_string(), .loaded = listed.scene_loaded });
        }

        const filepath folder = project_file.parent_path();
        const size_t first = files.size();
        std::error_code ec;
        for (std::filesystem::recursive_directory_iterator entry(folder, ec), end; !ec && entry != end; entry.increment(ec)) {
          /// a package made inside the project holds copies of its prefabs
          if (entry.depth() == 0 && entry->is_directory(ec) && entry->path().filename() == "packages") {
            entry.disable_recursion_pending();
            continue;
          }
          if (entry->is_regular_file(ec) && entry->path().extension() == serialization::kPrefabTomlExtension) {
            files.push_back({ .path = entry->path(), .shown = entry->path().generic_string() });
          }
        }
        std::ranges::sort(files.begin() + first, files.end(), {}, &named_file::shown);
        return files;
      }

    }  // namespace

    ostd::vector<std::string> plain_uses(const project& of, const filepath& project_file, const std::string_view name) {
      PROFILE_SECTION("behavior_names::plain_uses");
      ostd::vector<std::string> uses;
      for (const named_file& file : files_of(of, project_file)) {
        const serialization::scene_parse_result parsed = serialization::load_scene_document(file.path);
        if (parsed.success() && serialization::count_behavior_uses(*parsed.document, name) > 0) {
          uses.push_back(file.shown);
        }
      }
      return uses;
    }

    size_t write_language(const project& of, const filepath& project_file, const std::string_view name, behavior_language language) {
      PROFILE_SECTION("behavior_names::write_language");
      const std::string written = std::format("{}{}", language == behavior_language::LUA ? kLuaBehaviorPrefix : kDotnetBehaviorPrefix, name);
      size_t changed = 0;
      for (const named_file& file : files_of(of, project_file)) {
        if (file.loaded) {
          continue;
        }
        serialization::scene_parse_result parsed = serialization::load_scene_document(file.path);
        if (!parsed.success() || serialization::rename_behavior(*parsed.document, name, written) == 0) {
          continue;
        }
        if (!serialization::save_scene_document(*parsed.document, file.path)) {
          CORE_LOG_ERROR("[PROJECT] '{}' could not be written with '{}' in place of '{}'.", file.shown, written, name);
          continue;
        }
        CORE_LOG_INFO("[PROJECT] '{}' now names the behavior '{}' as '{}'.", file.shown, name, written);
        ++changed;
      }

      if (!subsystem<scripting_environment>::inert && subsystem<scripting_environment>::get() != nullptr) {
        changed += subsystem<scripting_environment>::get()->rename_behaviors(name, written);
      }
      return changed;
    }

  }  // namespace behavior_names
}  // namespace other
