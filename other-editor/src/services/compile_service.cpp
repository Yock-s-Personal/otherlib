/**
 * \file services/compile_service.cpp
 **/
#include "services/compile_service.hpp"

#include <algorithm>
#include <filesystem>

#include "core/logger.hpp"
#include "core/profiler.hpp"

#include "driver/driver.hpp"
#include "driver/systems/project_system.hpp"
#include "vm/other_device.hpp"
#include "vm/vm.hpp"

namespace other {
  namespace {

    /// the bus the running VM links against, so a package's boot program is linked against
    ///  the same devices it will find; null before the VM is up
    const command_bus* live_bus() {
      const other_command_device* device = vm::get_initialized_device();
      return device == nullptr ? nullptr : device->bus;
    }

  }  // namespace

  compile_service::state compile_service::poll(driver* drvr) {
    if (drvr == nullptr) {
      return state::NO_PROJECT;
    }
    auto& projects = drvr->get_kernel().get_core_system<project_system>();
    const project& current = projects.get_project();
    const opt<filepath>& project_file = projects.get_project_file();
    if (current.is_empty() || !project_file.has_value()) {
      return state::NO_PROJECT;
    }
    if (!current.is_loaded()) {
      return state::LOADING;
    }

    if (session.poll()) {
      ++stamp;
    }
    if (*project_file != shown_project || projects.project_file_revision() != shown_revision) {
      shown_revision = projects.project_file_revision();
      const bool another_project = *project_file != shown_project;
      shown_project = *project_file;
      if (another_project) {
        /// the project's own folder of packages, the one place inside it a compile writes to
        std::error_code ec;
        default_output = (std::filesystem::absolute(shown_project, ec).parent_path() / "packages").string();
      }
      refresh();
    }
    return state::READY;
  }

  void compile_service::refresh() {
    PROFILE_SECTION("compile_service::refresh");
    ++stamp;
    const command_bus* bus = live_bus();
    if (bus == nullptr || shown_project.empty()) {
      preview = {};
      preview.problems.push_back("the VM is not running, so a boot program cannot be linked");
      return;
    }
    preview = preview_project_compile(*bus, shown_project);
    CORE_LOG_DEBUG("[COMPILE] : '{}' would link {} VM source(s) with {} hook handler(s), draw with {} pipeline(s) and leave out {} file(s)", shown_project.string(),
                   preview.vm_sources.size(), preview.hooks.size(), preview.pipelines.size(), preview.left_out.size());
  }

  std::string compile_service::start(driver* drvr, const std::string_view public_name, const std::string_view output_folder, const std::string_view starting_scene,
                                     const std::string_view main_pipeline, const int32_t kind, const int32_t scripts) {
    PROFILE_SECTION("compile_service::start");
    const command_bus* bus = live_bus();
    if (drvr == nullptr || bus == nullptr || shown_project.empty()) {
      return "The VM is not running, so a boot program cannot be linked.";
    }
    if (kind < 0 || kind >= static_cast<int32_t>(package_config::NUM_CONFIGS)) {
      return "A package is Release, Debug, Profile or ProfileD.";
    }
    if (scripts < 0 || scripts > static_cast<int32_t>(scripts_choice::RELEASE)) {
      return "The scripts are built as the package is, as Debug or as Release.";
    }
    std::string scripts_configuration{ kScriptsAsThePackage };
    switch (static_cast<scripts_choice>(scripts)) {
      case scripts_choice::DEBUG: scripts_configuration = "debug"; break;
      case scripts_choice::RELEASE: scripts_configuration = "release"; break;
      default: break;
    }

    /// what was chosen is the project's choice from now on. a main pipeline is only a choice
    ///  when there are several
    const compile_choices choices = {
      .public_name = std::string{ public_name },
      .starting_scene = std::string{ starting_scene },
      .main_pipeline = preview.pipelines.size() > 1 ? std::string{ main_pipeline } : std::string{},
      .scripts_configuration = std::move(scripts_configuration),
    };
    if (const opt<std::string> error = save_compile_choices(shown_project, choices); error.has_value()) {
      return *error;
    }

    compile_settings settings = {
      .project_file = shown_project,
      .output_directory = filepath{ output_folder },
      .public_name = std::string{ public_name },
      .starting_scene = std::string{ starting_scene },
      .main_pipeline = std::string{ main_pipeline },
      .config = static_cast<package_config>(kind),
    };
    if (!session.start(drvr->get_job_system(), *bus, std::move(settings))) {
      return "A compile is already running.";
    }
    ++stamp;
    return {};
  }

  std::string compile_service::set_keep(const std::span<const std::string> patterns) {
    PROFILE_SECTION("compile_service::set_keep");
    if (shown_project.empty()) {
      return "No project is open.";
    }
    /// a compile reads the file as it goes
    if (session.running()) {
      return "A compile is running: what it keeps is changed when it has ended.";
    }
    if (const opt<std::string> error = save_package_keep(shown_project, patterns); error.has_value()) {
      return *error;
    }
    refresh();
    return {};
  }

  compile_service::result compile_service::last_result() const {
    const opt<compile_report>& report = session.last_report();
    if (!report.has_value()) {
      return result::NONE;
    }
    if (report->success) {
      return result::PACKAGED;
    }
    return report->cancelled ? result::CANCELLED : result::FAILED;
  }

}  // namespace other
