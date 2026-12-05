/**
 * \file services/editor_type_name_bindings.cpp
 * the editor's bindings about a type name that more than one script assembly has, and
 * the answer the project keeps for it
 **/
#include <algorithm>
#include <format>
#include <fstream>
#include <iterator>
#include <span>
#include <string>
#include <string_view>

#include "core/profiler.hpp"

#include "dotnet/dotnet_assembly.hpp"
#include "dotnet/type_cache.hpp"
#include "script/scripting_environment.hpp"

#include "driver/driver.hpp"
#include "driver/systems/project_system.hpp"
#include "project/project.hpp"
#include "project/script_type_choices.hpp"
#include "scripting/main_thread_only.hpp"

#include "services/editor_bindings.hpp"
#include "services/editor_services.hpp"

namespace other {
  namespace bindings {
    namespace {

      std::string_view text_or_empty(const char* text) {
        return text != nullptr ? std::string_view{ text } : std::string_view{};
      }

      scripting_environment* scripts() {
        return subsystem<scripting_environment>::inert ? nullptr : subsystem<scripting_environment>::get();
      }

      project_system* projects() {
        const editor_services* editor = get_editor_services();
        return editor != nullptr && editor->driver_ptr != nullptr ? &editor->driver_ptr->get_kernel().get_core_system<project_system>() : nullptr;
      }

      /// 0 the project's, 1 the editor's, which it loaded for its own use, 2 the engine's
      int32_t whose(const scripting_environment& env, const assembly& one) {
        if (&one == env.dotnet_binding_assembly.raw_ptr()) {
          return 2;
        }
        return one.driver_module ? 1 : 0;
      }

      opt<std::string> text_of(const filepath& path) {
        std::ifstream file(path, std::ios::binary);
        if (!file.is_open()) {
          return std::nullopt;
        }
        return std::string{ std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };
      }

      bool write_text(const filepath& path, const std::string_view text) {
        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        if (!file.is_open()) {
          return false;
        }
        file.write(text.data(), static_cast<std::streamsize>(text.size()));
        return file.good();
      }

    }  // namespace

    uint64_t native_editor_type_names_stamp() {
      scripting_environment* env = scripts();
      return env != nullptr ? env->get_dotnet_host().get_type_cache()->stamp() : 0;
    }

    const char* native_editor_type_names_shared() {
      PROFILE_SECTION("native_editor_type_names_shared");
      scripting_environment* env = scripts();
      if (env == nullptr) {
        return returned_string("");
      }
      dotnet_host& host = env->get_dotnet_host();
      std::string text;
      for (const shared_type_name& shared : host.get_type_cache()->shared_names(&host)) {
        text += std::format("{}{}\t{}\t{}", text.empty() ? "" : "\n", shared.name, shared.kind, shared.answer);
        for (const assembly* one : shared.assemblies) {
          text += std::format("\t{}\t{}", one->get_name(), whose(*env, *one));
        }
      }
      return returned_string(text);
    }

    const char* native_editor_type_names_kept() {
      PROFILE_SECTION("native_editor_type_names_kept");
      project_system* system = projects();
      if (system == nullptr || !system->has_project()) {
        return returned_string("");
      }
      std::string text;
      for (const script_type_choice& choice : system->get_project().get_script_type_choices()) {
        text += std::format("{}{}\t{}", text.empty() ? "" : "\n", choice.name, choice.assembly);
      }
      return returned_string(text);
    }

    const char* native_editor_type_names_choose(const char* name, const char* assembly) {
      PROFILE_SECTION("native_editor_type_names_choose");
      const std::string_view type_name = text_or_empty(name);
      const std::string_view chosen = text_or_empty(assembly);
      project_system* system = projects();
      if (system == nullptr || !system->has_project() || !system->get_project_file().has_value()) {
        return returned_string("No project is open.");
      }
      if (type_name.empty()) {
        return returned_string("No type was named.");
      }

      const std::span<const script_type_choice> kept = system->get_project().get_script_type_choices();
      ostd::vector<script_type_choice> choices(kept.begin(), kept.end());
      std::erase_if(choices, [&](const script_type_choice& choice) -> bool {
        return choice.name == type_name;
      });
      if (!chosen.empty()) {
        choices.push_back({ .name = std::string{ type_name }, .assembly = std::string{ chosen } });
      }
      std::ranges::sort(choices, {}, &script_type_choice::name);
      if (std::ranges::equal(choices, kept)) {
        return returned_string("");
      }

      /// the file as it is now: what was changed in it by hand is kept
      const filepath file = *system->get_project_file();
      const opt<std::string> text = text_of(file);
      if (!text.has_value()) {
        return returned_string(std::format("The project file '{}' cannot be opened.", file.generic_string()));
      }
      const opt<std::string> written = write_script_type_choices(*text, choices);
      if (!written.has_value()) {
        return returned_string("The project file cannot be written with that answer: it would not read back as what was asked for.");
      }
      if (!write_text(file, *written)) {
        return returned_string(std::format("The project file '{}' cannot be written.", file.generic_string()));
      }
      /// read now and not when the file is next looked at: the answer takes hold at once
      system->project_file_changed();
      return returned_string("");
    }

  }  // namespace bindings
}  // namespace other
