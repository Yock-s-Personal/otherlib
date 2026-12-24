/**
 * \file project/project_compiler.hpp
 * turns a project into a folder a player can run: the runtime under the game's name, the
 * project's boot program, its script assembly, the pipelines it draws with, and only the
 * parts of the engine those need
 **/
#ifndef OTHERLIB_PROJECT_PROJECT_COMPILER_HPP
#define OTHERLIB_PROJECT_PROJECT_COMPILER_HPP

#include <atomic>
#include <span>
#include <string>
#include <string_view>

#include "core/defines.hpp"
#include "data-structures/std_container.hpp"

#include "vm/project_program.hpp"

namespace other {

  class command_bus;

  /// the kind of a package, which is the build of the engine it is made from. the editor
  ///  passes one as a number, so the order is kept
  enum class package_config : uint8_t {
    RELEASE,
    DEBUG,
    PROFILE,
    DEBUG_PROFILE,
    NUM_CONFIGS,
  };

  /// the kind as a package says it of itself: "release", "debug", "profile", "debug-profile"
  constexpr std::string_view package_kind_name(const package_config config) {
    switch (config) {
      case package_config::RELEASE: return "release";
      case package_config::DEBUG: return "debug";
      case package_config::PROFILE: return "profile";
      case package_config::DEBUG_PROFILE: return "debug-profile";
      default: return "release";
    }
  }

  /// the engine build a kind is made from, as CMake names it: Release, Debug, Profile, ProfileD
  constexpr std::string_view package_build_name(const package_config config) {
    switch (config) {
      case package_config::RELEASE: return "Release";
      case package_config::DEBUG: return "Debug";
      case package_config::PROFILE: return "Profile";
      case package_config::DEBUG_PROFILE: return "ProfileD";
      default: return "Release";
    }
  }

  /// the kind a build name is, whatever its case; empty when it names none of the four
  opt<package_config> package_config_of_build(std::string_view build);

  /// the two kinds that keep symbols, the louder log and the console
  constexpr bool is_debug_package(const package_config config) {
    return config == package_config::DEBUG || config == package_config::DEBUG_PROFILE;
  }

  /// the two kinds whose runtime has Tracy in it
  constexpr bool is_profile_package(const package_config config) {
    return config == package_config::PROFILE || config == package_config::DEBUG_PROFILE;
  }

  /// where the pieces of the engine that go into a package are taken from
  struct engine_sources {
    /// other_runtime.exe; the DLLs beside it go with it
    filepath runtime_executable;
    /// the folder holding OtherCs.dll and OtherCsBindings.dll
    filepath assemblies;
    /// OtherCsBindings.runtimeconfig.json
    filepath dotnet_runtime_config;
    /// the folder of the engine's .lua files
    filepath lua;
    /// the engine root: resources/ is under it, and engine://x is root/x
    filepath root;
  };

  /// what a compile is doing, in the order it does it
  enum class compile_stage : uint32_t {
    CHECKS,
    VM,
    SCRIPTS,
    PIPELINES,
    SCENE_ASSETS,
    RUNTIME,
    ENGINE,
    PROJECT,
    SCENES,
    PLUGINS,
    FINISH,
    NUM_STAGES,
  };

  /// a few words for a person: "building the scripts"
  std::string_view compile_stage_label(compile_stage stage);

  /// shared by a compile and whoever watches it from another thread
  struct compile_progress {
    std::atomic<compile_stage> stage = compile_stage::CHECKS;
    /// set by the watcher. the compile stops at the next file or stage, ends a script build
    ///  that is running, removes what it had made and reports that it was cancelled
    std::atomic<bool> cancel_requested = false;
  };

  struct compile_settings {
    filepath project_file;
    /// the package folder is made inside this one
    filepath output_directory;
    /// each overrides the project's own value when set, and is not written back to it
    opt<std::string> public_name;
    opt<std::string> starting_scene;
    opt<std::string> main_pipeline;
    package_config config = package_config::RELEASE;
    /// "Debug" or "Release" for the project's C#. empty means [package] scripts in the project
    ///  file, and without that Debug for the two debug kinds and Release for the others
    opt<std::string> scripts_configuration;
    /// empty means the engine this code is running from, as locate_engine_sources finds it
    opt<engine_sources> engine;
    /// null when nobody watches. it has to outlive the compile
    compile_progress* progress = nullptr;
  };

  struct compile_report {
    bool success = false;
    /// the finished package; set only on success
    filepath package_root;
    ostd::vector<std::string> errors;
    ostd::vector<std::string> warnings;
    /// files of the project that are not in the package because nothing a compile can see
    ///  uses them, as paths from the project's folder. [package] keep in the project file
    ///  names the ones the game loads by path
    ostd::vector<std::string> left_out;
    uint64_t left_out_bytes = 0;
    /// stopped through compile_progress::cancel_requested; nothing was packaged
    bool cancelled = false;
    /// what the project's C# is built as, "Debug" or "Release"; empty until the checks reach it
    std::string scripts_configuration;
  };

  /// a number of bytes as a person reads it: "182 bytes", "41.2 KB", "3.4 MB"
  std::string readable_size(uint64_t bytes);

  /// marks a folder as one compile made, so compile will replace it and nothing else. its
  ///  second line says the package's kind
  constexpr inline std::string_view kPackageMarker = ".other-package";

  /// written at a package's root: every library the package carries, with its licence
  constexpr inline std::string_view kNoticesFile = "third-party-notices.txt";
  /// the list the notices are written from, with each licence's text beside it
  constexpr inline std::string_view kNoticesList = "resources/notices/third-party.toml";

  /// a source tree has the runtime under build/, an installed SDK under bin/<kind>. empty,
  ///  with the reason in errors, when the runtime of that kind has not been built
  opt<engine_sources> locate_engine_sources(package_config config, ostd::vector<std::string>& errors);

  /// why name cannot be a game's public name; empty when it can. the name becomes the
  ///  package folder, the executable and the log file, so it has to be a file name
  opt<std::string> invalid_public_name_reason(std::string_view name);

  /// text with key = "value" in [table]: the line is replaced when it is there, added under
  ///  the table's header when it is not, and the table is added at the end when that is
  ///  missing. every other line, comments included, is left as it was
  std::string set_toml_string(std::string_view text, std::string_view table, std::string_view key, std::string_view value);
  /// as set_toml_string, with the value an array of strings on one line. a value that was
  ///  written over several lines is replaced whole
  std::string set_toml_string_array(std::string_view text, std::string_view table, std::string_view key, std::span<const std::string> values);
  /// text without key's line in [table]; unchanged when there is none
  std::string remove_toml_key(std::string_view text, std::string_view table, std::string_view key);

  /// what a compile of a project would use, for showing before one is run
  struct compile_preview {
    /// the name a package gets when the caller gives none
    std::string public_name;
    ostd::vector<std::string> scenes;
    /// empty when the project names none, or names one it does not have
    std::string starting_scene;
    /// in load order
    ostd::vector<std::string> pipelines;
    /// empty when the project has several and does not say which
    std::string main_pipeline;
    /// [package] scripts as the project file has it, "debug" or "release"; empty when it
    ///  does not say, and the scripts are built as the package's kind has them
    std::string scripts_configuration;
    /// the VM sources that are linked, as paths from the project's folder
    ostd::vector<std::string> vm_sources;
    ostd::vector<project_hook_handler> hooks;
    /// what stops a compile whatever is chosen: a project file that cannot be read, VM sources
    ///  that do not build, a pipeline that cannot be collected, a scene that cannot be read
    ostd::vector<std::string> problems;
    /// what a compile would leave out, as compile_report has it afterwards. empty while
    ///  there are problems
    ostd::vector<std::string> left_out;
    uint64_t left_out_bytes = 0;
    /// [package] keep as the project file writes it
    ostd::vector<std::string> keep;
  };

  /// reads the project, builds its boot program in memory and works out what a compile would
  ///  leave out, which means reading every scene and every model a scene uses. nothing is
  ///  written anywhere
  compile_preview preview_project_compile(const command_bus& bus, const filepath& project_file);

  /// the things a compile can be told that a project file can also hold. an empty one is
  ///  left as the file has it
  struct compile_choices {
    std::string public_name;
    std::string starting_scene;
    std::string main_pipeline;
    /// "debug" or "release", or kScriptsAsThePackage, which takes the key out of the file
    std::string scripts_configuration;
  };

  /// the scripts built as the package's kind has them, which is what a file that does not say gets
  constexpr inline std::string_view kScriptsAsThePackage = "package";

  /// writes into the project file each choice that differs from what the file gives, as a
  ///  text edit that keeps everything else. the file is not touched when nothing differs.
  ///  returns why it could not, or nothing when it is done
  opt<std::string> save_compile_choices(const filepath& project_file, const compile_choices& choices);

  /// writes [package] keep in the project file as those patterns, in place of what it has:
  ///  one on the key's line, several one a line, and none takes the key out. a text edit
  ///  that keeps everything else. returns why it could not, or nothing when it is done
  opt<std::string> save_package_keep(const filepath& project_file, std::span<const std::string> patterns);

  /// builds the package in a staging folder and swaps it in when every stage has passed, so
  ///  a failed compile never replaces a good package. commands resolve against the devices
  ///  on bus, as in build_project_program
  compile_report compile_project(const command_bus& bus, const compile_settings& settings);

}  // namespace other

#endif  // OTHERLIB_PROJECT_PROJECT_COMPILER_HPP
