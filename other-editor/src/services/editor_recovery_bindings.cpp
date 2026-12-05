/**
 * \file services/editor_recovery_bindings.cpp
 * the editor's bindings about what could not be loaded and is tried again: the scenes a
 * project dropped, and the assets whose last load failed
 **/
#include <algorithm>
#include <string>
#include <string_view>

#include "core/logger.hpp"
#include "core/profiler.hpp"
#include "data-structures/std_container.hpp"

#include "driver/driver.hpp"
#include "driver/systems/asset_system.hpp"
#include "driver/systems/project_system.hpp"
#include "project/project.hpp"
#include "scripting/main_thread_only.hpp"

#include "asset/asset.hpp"
#include "asset/asset_handler.hpp"
#include "services/editor_bindings.hpp"
#include "services/editor_services.hpp"

namespace other {
  namespace bindings {
    namespace {

      enum class recovery_list : int32_t {
        LOAD_ERRORS = 0,
        DROPPED_SCENES,
        FAILED_ASSETS,
      };

      enum class recovery_field : int32_t {
        NAME = 0,
        PATH,
        DETAIL,
      };

      struct recovery_row {
        /// an error's subject, a scene's name, the words for an asset's kind
        std::string name;
        std::string path;
        /// an error's message, why an asset's load failed
        std::string detail;
        int32_t kind = 0;

        bool operator==(const recovery_row&) const = default;
      };

      struct recovery_lists {
        ostd::vector<recovery_row> errors;
        ostd::vector<recovery_row> scenes;
        ostd::vector<recovery_row> assets;

        bool operator==(const recovery_lists&) const = default;
      };

      struct recovery_copy {
        recovery_lists lists;
        /// goes up when what was read is not what was read before
        uint64_t stamp = 1;
      };

      /// built on first use: the arena is not there when statics are
      recovery_copy& held() {
        static recovery_copy copy;
        return copy;
      }

      std::string_view text_or_empty(const char* text) {
        return text != nullptr ? std::string_view{ text } : std::string_view{};
      }

      driver_kernel* kernel_of_editor() {
        editor_services* editor = get_editor_services();
        return editor != nullptr && editor->driver_ptr != nullptr ? &editor->driver_ptr->get_kernel() : nullptr;
      }

      /// a scene is tried again by its project, and the C# project by a rebuild
      bool loaded_again_by_file(asset::type kind) {
        return kind != asset::type::SCENE && kind != asset::type::SCRIPT_PROJECT;
      }

      const ostd::vector<recovery_row>* list_of(int32_t list) {
        switch (static_cast<recovery_list>(list)) {
          case recovery_list::LOAD_ERRORS: return &held().lists.errors;
          case recovery_list::DROPPED_SCENES: return &held().lists.scenes;
          case recovery_list::FAILED_ASSETS: return &held().lists.assets;
          default: return nullptr;
        }
      }

    }  // namespace

    uint64_t native_editor_recovery_read() {
      PROFILE_SECTION("bindings::native_editor_recovery_read");
      recovery_lists now;
      driver_kernel* kernel = kernel_of_editor();
      if (kernel != nullptr && kernel->has_core_system<project_system>()) {
        if (project_system& projects = kernel->get_core_system<project_system>(); projects.has_project()) {
          const project& open = projects.get_project();
          for (const load_error& said : open.get_load_errors()) {
            now.errors.push_back({ .name = said.subject, .detail = said.message, .kind = static_cast<int32_t>(said.kind) });
          }
          for (const dropped_scene& dropped : open.get_dropped_scenes()) {
            now.scenes.push_back({ .name = dropped.name, .path = dropped.path.generic_string() });
          }
        }
      }
      if (kernel != nullptr && kernel->has_core_system<asset_system>()) {
        for (const asset_handler::failed_load& failed : kernel->get_core_system<asset_system>().get_asset_manager()->get_failed_loads()) {
          if (loaded_again_by_file(failed.kind)) {
            now.assets.push_back({ .name = std::string{ asset::kind_with_article(failed.kind) }, .path = failed.path.string(), .detail = failed.reason, .kind = static_cast<int32_t>(failed.kind) });
          }
        }
      }

      recovery_copy& copy = held();
      if (now != copy.lists) {
        copy.lists = std::move(now);
        ++copy.stamp;
      }
      return copy.stamp;
    }

    int32_t native_editor_recovery_count(int32_t list) {
      const ostd::vector<recovery_row>* rows = list_of(list);
      return rows != nullptr ? static_cast<int32_t>(rows->size()) : 0;
    }

    const char* native_editor_recovery_text(int32_t list, int32_t index, int32_t field) {
      const ostd::vector<recovery_row>* rows = list_of(list);
      if (rows == nullptr || index < 0 || static_cast<size_t>(index) >= rows->size()) {
        return returned_string({});
      }
      const recovery_row& row = (*rows)[index];
      switch (static_cast<recovery_field>(field)) {
        case recovery_field::NAME: return returned_string(row.name);
        case recovery_field::PATH: return returned_string(row.path);
        case recovery_field::DETAIL: return returned_string(row.detail);
        default: return returned_string({});
      }
    }

    int32_t native_editor_recovery_kind(int32_t list, int32_t index) {
      const ostd::vector<recovery_row>* rows = list_of(list);
      if (rows == nullptr || index < 0 || static_cast<size_t>(index) >= rows->size()) {
        return -1;
      }
      return (*rows)[index].kind;
    }

    const char* native_editor_recovery_retry_scene(const char* name) {
      PROFILE_SECTION("bindings::native_editor_recovery_retry_scene");
      driver_kernel* kernel = kernel_of_editor();
      if (kernel == nullptr || !kernel->has_core_system<project_system>()) {
        return returned_string("There is no project to try a scene of again.");
      }
      return returned_string(kernel->get_core_system<project_system>().retry_scene(text_or_empty(name)));
    }

    nbool32 native_editor_recovery_load_again(const char* path) {
      PROFILE_SECTION("bindings::native_editor_recovery_load_again");
      driver_kernel* kernel = kernel_of_editor();
      const std::string_view file = text_or_empty(path);
      if (kernel == nullptr || file.empty() || !kernel->has_core_system<asset_system>()) {
        return 0;
      }
      const bool begun = kernel->get_core_system<asset_system>().load_again(filepath{ file });
      if (begun) {
        CORE_LOG_INFO("[EDITOR] Loading '{}' again.", file);
      } else {
        CORE_LOG_WARN("[EDITOR] There is nothing of '{}' to load again.", file);
      }
      return begun ? 1 : 0;
    }

  }  // namespace bindings
}  // namespace other
