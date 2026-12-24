/**
 * \file project/project_compiler.cpp
 **/
#include "project/project_compiler.hpp"

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <sstream>

#include <nlohmann/json.hpp>
#include <toml++/toml.hpp>

#include "core/logger.hpp"
#include "core/profiler.hpp"
#include "file/filesystem.hpp"
#include "file/glob.hpp"
#include "file/path_helpers.hpp"
#include "input/input_map_declarations.hpp"
#include "serialization/prefab_library.hpp"
#include "serialization/prefab_link.hpp"
#include "serialization/scene_serializer.hpp"

#include "model/model_importer.hpp"

#include "project/pipeline_collector.hpp"
#include "project/project.hpp"
#include "project/script_assembly.hpp"
#include "vm/command_files/ocmd_toolchain.hpp"
#include "vm/diagnostics/diagnostic_engine.hpp"
#include "vm/project_program.hpp"

#include "asset/asset_resolver.hpp"
#include "text/font_source.hpp"

namespace other {
  namespace {

    constexpr std::string_view kStagingFolder = ".staging";
    constexpr std::string_view kBootProgram = "boot.obin";
    constexpr std::string_view kNoticeRule = "================================================================================";
    /// what a project folder holds that a package must not: build output, logs, source control
    /// .other is the editor's own working data for the project: where each graph's nodes
    ///  are drawn, and the fonts kept from being made again
    /// where a project's packages go when they are made inside it: no part of the project
    constexpr std::string_view kProjectPackagesFolder = "packages";
    /// 'editor' is the project's editor code and whatever that code keeps beside it: a game has none of it
    constexpr std::array<std::string_view, 7> kSkippedProjectFolders = { "bin", "obj", "logs", ".git", ".other", "editor", kProjectPackagesFolder };
    constexpr std::array<std::string_view, 22> kReservedFileNames = {
      "CON",
      "PRN",
      "AUX",
      "NUL",
      "COM1",
      "COM2",
      "COM3",
      "COM4",
      "COM5",
      "COM6",
      "COM7",
      "COM8",
      "COM9",
      "LPT1",
      "LPT2",
      "LPT3",
      "LPT4",
      "LPT5",
      "LPT6",
      "LPT7",
      "LPT8",
      "LPT9",
    };

    opt<std::string> read_text(const filepath& path) {
      std::ifstream file(path, std::ios::binary);
      if (!file.is_open()) {
        return std::nullopt;
      }
      std::ostringstream text;
      text << file.rdbuf();
      return text.str();
    }

    bool write_text(const filepath& path, const std::string_view text) {
      std::error_code ec;
      std::filesystem::create_directories(path.parent_path(), ec);
      std::ofstream file(path, std::ios::binary | std::ios::trunc);
      if (!file.is_open()) {
        return false;
      }
      file.write(text.data(), static_cast<std::streamsize>(text.size()));
      return file.good();
    }

    /// the path from root to file, when file is inside root
    opt<filepath> inside(const filepath& root, const filepath& file) {
      std::error_code ec;
      const filepath relative = std::filesystem::relative(file, root, ec);
      if (ec || relative.empty() || relative.is_absolute() || *relative.begin() == ".." || relative == ".") {
        return std::nullopt;
      }
      return relative;
    }

    std::string toml_string(const std::string_view value) {
      std::string out = "\"";
      for (const char c : value) {
        if (c == '\\' || c == '"') {
          out += '\\';
        }
        out += c;
      }
      out += '"';
      return out;
    }

    std::string_view trimmed(std::string_view line) {
      const auto is_blank = [](const char c) -> bool {
        return c == ' ' || c == '\t' || c == '\r' || c == '\n';
      };
      while (!line.empty() && is_blank(line.front())) {
        line.remove_prefix(1);
      }
      while (!line.empty() && is_blank(line.back())) {
        line.remove_suffix(1);
      }
      return line;
    }

    /// each line with its own ending kept, so putting them back together changes nothing
    ostd::vector<std::string> split_lines(std::string_view text) {
      ostd::vector<std::string> lines;
      while (!text.empty()) {
        const size_t end = text.find('\n');
        const size_t count = end == std::string_view::npos ? text.size() : end + 1;
        lines.emplace_back(text.substr(0, count));
        text.remove_prefix(count);
      }
      return lines;
    }

    std::string joined(std::span<const std::string> lines) {
      std::string text;
      for (const std::string& line : lines) {
        text += line;
      }
      return text;
    }

    bool is_table_header(const std::string_view line, const std::string_view table) {
      const std::string_view text = trimmed(line);
      const std::string header = std::format("[{}]", table);
      if (!text.starts_with(header)) {
        return false;
      }
      /// only a comment may follow on the line
      const std::string_view rest = trimmed(text.substr(header.size()));
      return rest.empty() || rest.starts_with('#');
    }

    bool is_key_line(const std::string_view line, const std::string_view key) {
      std::string_view text = trimmed(line);
      if (!text.starts_with(key)) {
        return false;
      }
      text = trimmed(text.substr(key.size()));
      return text.starts_with('=');
    }

    struct table_position {
      /// lines.size() when the table is not in the text
      size_t header = 0;
      /// the key's line inside the table, when it has one
      opt<size_t> key;
    };

    table_position find_in_table(std::span<const std::string> lines, const std::string_view table, const std::string_view key) {
      table_position position = { .header = lines.size() };
      for (size_t i = 0; i < lines.size(); ++i) {
        if (is_table_header(lines[i], table)) {
          position.header = i;
          break;
        }
      }
      /// the table runs to the next header of any kind
      for (size_t i = position.header + 1; i < lines.size() && !trimmed(lines[i]).starts_with('['); ++i) {
        if (is_key_line(lines[i], key)) {
          position.key = i;
          break;
        }
      }
      return position;
    }

    std::string_view line_ending_of(const std::string_view text) {
      return text.contains("\r\n") ? "\r\n" : "\n";
    }

    /// the last line of the value that begins on a key's line: a list may run over several
    size_t value_end(std::span<const std::string> lines, const size_t key_line) {
      int32_t depth = 0;
      for (size_t i = key_line; i < lines.size(); ++i) {
        const std::string_view line = lines[i];
        char quote = '\0';
        for (size_t at = i == key_line ? line.find('=') + 1 : 0; at < line.size(); ++at) {
          const char c = line[at];
          if (quote != '\0') {
            if (c == '\\' && quote == '"') {
              ++at;
            } else if (c == quote) {
              quote = '\0';
            }
            continue;
          }
          if (c == '#') {
            break;
          }
          if (c == '"' || c == '\'') {
            quote = c;
          }
          if (c == '[') {
            ++depth;
          } else if (c == ']') {
            --depth;
          }
        }
        if (depth <= 0) {
          return i;
        }
      }
      /// a list that never ends is not this function's to mend: the key's own line
      return key_line;
    }

    /// what a compile needs of the process for its own run, put back when it ends.
    ///  the mounts: the engine's, and the project's under its folder's name, as a project load
    ///  makes it. one that is already there (a compile run from inside the editor) is left alone.
    ///  the working directory: a project's paths are found from the folder that holds the
    ///  project's folder, which is where the packaged game runs.
    ///  a tool has no mount for the working directory. an editor saved the project's files
    ///  from the project's own folder, so that is what 'cwd://' in them is read as here
    class scoped_project_environment {
     public:
      scoped_project_environment(const filepath& engine_root, const std::string& project_name, const filepath& project_folder) {
        /// left alone when it is already there, which it is in the editor: the working directory
        ///  belongs to the whole process, and a compile may be on a worker thread
        std::error_code ec;
        const filepath current = std::filesystem::current_path(ec);
        if (!ec && !std::filesystem::equivalent(current, project_folder.parent_path(), ec)) {
          previous_directory = current;
          std::filesystem::current_path(project_folder.parent_path(), ec);
        }
        add(file_system::kEngineMount, engine_root, mount_scope::ENGINE);
        add(project_name, project_folder, mount_scope::PROJECT);
        add(file_system::kCwd, project_folder, mount_scope::ENGINE);
      }
      ~scoped_project_environment() {
        auto* fs = subsystem<file_system>::get();
        for (const std::string& name : added) {
          fs->unmount(name);
        }
        if (!previous_directory.empty()) {
          std::error_code ec;
          std::filesystem::current_path(previous_directory, ec);
        }
      }

      scoped_project_environment(const scoped_project_environment&) = delete;
      scoped_project_environment& operator=(const scoped_project_environment&) = delete;

     private:
      ostd::vector<std::string> added;
      /// empty when the working directory was not changed
      filepath previous_directory;

      void add(const std::string_view name, const filepath& folder, const mount_scope scope) {
        auto* fs = subsystem<file_system>::get();
        OTHER_ASSERT(fs != nullptr, "file_system subsystem is not available for a project compile");
        if (fs->get_mount(name) == nullptr && fs->mount_directory(name, folder, scope) != nullptr) {
          added.emplace_back(name);
        }
      }
    };

    /// the kinds of file a scene reaches through its objects: models, textures, materials,
    ///  audio, animation clips and other scenes. only these can be told to be unused. anything
    ///  else a project holds may be read by a script, so it is always copied
    bool is_scene_content(const filepath& file) {
      switch (asset::get_type_from_extension(file.extension().string())) {
        case asset::TEXTURE:
        case asset::MODEL_SOURCE:
        case asset::ANIMATION:
        case asset::AUDIO:
        case asset::MATERIAL:
        case asset::FONT:
        case asset::SCENE: return true;
        default: return false;
      }
    }

    /// a font as its maker left it, which a package carries baked instead
    bool is_font_file(const filepath& file) {
      const std::string extension = file.extension().string();
      return asset::get_type_from_extension(extension) == asset::FONT && extension != kBakedFontExtension;
    }

    /// one spelling for a path inside the project, to look a file up by
    std::string file_key(const filepath& relative) {
      std::string key = relative.generic_string();
#if OTHER_ENVIRONMENT_WINDOWS
      std::ranges::transform(key, key.begin(), [](const char c) -> char { return detail::fold_case(c); });
#endif
      return key;
    }

    /// glob_set asserts on a pattern it cannot read, and these are written by hand
    opt<std::string> invalid_pattern_reason(const std::string_view pattern) {
      if (pattern.empty()) {
        return "it is empty";
      }
      if (pattern.contains('\\')) {
        return "folders are separated by '/'";
      }
      if (pattern.front() == '/') {
        return "it is a path from the project's folder, with no '/' at its start";
      }
      /// the one '/' that names a folder was taken off by whoever asks
      if (pattern.back() == '/') {
        return "it has an empty folder name";
      }
      if (pattern.find_first_of("{}[]") != std::string_view::npos) {
        return "braces and brackets are not supported";
      }
      for (std::string_view rest = pattern; !rest.empty();) {
        const size_t slash = rest.find('/');
        const std::string_view segment = rest.substr(0, slash);
        if (segment.empty()) {
          return "it has an empty folder name";
        }
        if (segment.contains("**") && segment != "**") {
          return "'**' has to be a whole folder name";
        }
        rest = slash == std::string_view::npos ? std::string_view{} : rest.substr(slash + 1);
      }
      return std::nullopt;
    }

    /// a pattern that names a folder by a '/' at its end, without that '/'
    std::string_view without_folder_slash(const std::string_view pattern) {
      return pattern.size() > 1 && pattern.back() == '/' ? pattern.substr(0, pattern.size() - 1) : pattern;
    }

    struct scene_entry {
      std::string name;
      /// the path as the project file has it, which is what is replaced in the packaged file
      std::string written;
      filepath file;
      std::string source_key;
      /// where the binary copy goes, from the project's folder
      filepath packaged;
      serialization::scene_document document;
    };

    /// a scene's path as the project file writes it, pointed at the binary copy
    std::string packaged_scene_path(const std::string_view written) {
      return std::format("{}{}", written.substr(0, written.rfind('.')), serialization::kSceneBinaryExtension);
    }

    /// a game's name when nobody chose one: the project's own key, then the name in its
    ///  metadata, then its folder
    std::string default_public_name(const toml::table& table, const std::string_view project_name) {
      std::string name{ project_name };
      if (const toml::array* metadata = table.at_path("project.metadata").as_array(); metadata != nullptr) {
        for (const toml::node& entry : *metadata) {
          const toml::table* row = entry.as_table();
          if (row != nullptr && row->at_path("key").value_or(std::string{}) == "name") {
            name = row->at_path("value").value_or(name);
          }
        }
      }
      return table.at_path("project.public-name").value_or(name);
    }

    /// a word whatever its case, as a person types "Debug" and a project file has "debug"
    bool same_word(const std::string_view a, const std::string_view b) {
      return std::ranges::equal(a, b, [](const char x, const char y) -> bool { return detail::fold_case(x) == detail::fold_case(y); });
    }

    /// whether the scripts' configuration, as a caller or a project file says it, is the
    ///  debug one; empty when it is neither of the two
    opt<bool> debug_scripts_named(const std::string_view word) {
      if (same_word(word, "debug")) {
        return true;
      }
      return same_word(word, "release") ? opt<bool>{ false } : std::nullopt;
    }

    /// what a kind adds to its package folder's name; a release package has the name alone
    std::string package_folder_suffix(const package_config config) {
      return config == package_config::RELEASE ? std::string{} : std::format("-{}", package_kind_name(config));
    }

    struct plugin_entry {
      std::string name;
      /// the path as the project file has it, which is what is replaced in the packaged file
      std::string written;
      /// the library to ship: the one built in the package's configuration
      filepath file;
    };

    /// one compile, from the settings to the swapped-in package. each stage returns false
    ///  once it has put its reason in the report
    struct compile_run {
      const command_bus& bus;
      const compile_settings& settings;
      compile_report report = {};
      /// for a preview: every check and every count as a compile makes them, and nothing is
      ///  copied, chosen or said in the log
      bool listing_only = false;

      engine_sources engine = {};
      filepath project_file;
      filepath project_folder;
      std::string project_name;
      /// the folder that holds the project's folder. a project's own paths are written from
      ///  here, and a package has the same shape, so they still hold inside it
      filepath base;
      std::string project_text;
      toml::table table;
      /// the two debug kinds: symbols, the louder log and the console
      bool debug = false;
      /// what the project's C# is built as, which is its own choice and not the kind's
      bool debug_scripts = false;

      std::string public_name;
      filepath output;
      filepath final_folder;
      filepath staging;
      filepath staged_project;

      ostd::vector<scene_entry> scenes;
      std::string starting_scene;
      /// the project's VM sources, as paths from its folder; they are built in and not copied
      ostd::vector<std::string> vm_sources;
      /// as the packaged project file names it; empty when the project has no scripts
      std::string packaged_assembly;
      ostd::vector<plugin_entry> plugins;
      ostd::vector<std::string> config_pipelines;
      std::string main_pipeline;
      /// the project's input maps, as the packaged project file names them
      ostd::vector<std::string> input_maps;
      /// engine files the package needs, absolute
      ostd::vector<filepath> engine_files;
      /// the project's files that something in the package uses, as file keys
      ostd::vector<std::string> used;
      /// [package] keep: what ships although nothing a compile can see uses it
      glob_set kept;
      /// [package] exclude: what never ships
      glob_set excluded;
      /// the fonts the scenes draw their texts in, absolute. each goes as its baked copy
      ostd::vector<filepath> fonts;
      /// those of them that are the project's own, as file keys: their files stay behind
      ostd::vector<std::string> font_keys;

      bool fail(std::string reason) {
        CORE_LOG_ERROR("[COMPILE] : {}", reason);
        report.errors.push_back(std::move(reason));
        return false;
      }

      void warn(std::string reason) {
        if (!listing_only) {
          CORE_LOG_WARN("[COMPILE] : {}", reason);
        }
        report.warnings.push_back(std::move(reason));
      }

      /// true once whoever watches has asked for the compile to stop. said once
      bool cancelled() {
        if (settings.progress == nullptr || !settings.progress->cancel_requested.load()) {
          return false;
        }
        if (!report.cancelled) {
          report.cancelled = true;
          CORE_LOG_INFO("[COMPILE] : cancelled while {}", compile_stage_label(settings.progress->stage.load()));
        }
        return true;
      }

      /// the start of a stage: says where the compile is, and is false when it was cancelled
      bool enter(const compile_stage stage) {
        if (settings.progress != nullptr) {
          settings.progress->stage = stage;
        }
        return !cancelled();
      }

      bool copy(const filepath& from, const filepath& to) {
        if (listing_only) {
          return true;
        }
        if (cancelled()) {
          return false;
        }
        std::error_code ec;
        std::filesystem::create_directories(to.parent_path(), ec);
        std::filesystem::copy_file(from, to, std::filesystem::copy_options::overwrite_existing, ec);
        return ec ? fail(std::format("could not copy '{}' to '{}': {}", from.string(), to.string(), ec.message())) : true;
      }

      /// a path written in the project file: through its mount when it names one, and
      ///  otherwise where the project finds it. a file that is nowhere is said from the
      ///  folder beside the project; empty when a mount path leads nowhere
      filepath project_path(const std::string_view written) const {
        const std::string text = perform_tag_replacement(written);
        if (text.contains(file_system::kPathSeparator)) {
          return resolve_asset_path(text, project_file).resolved;
        }
        const filepath as_written{ text };
        if (const opt<filepath> found = project::find_named_file(project_folder, as_written); found.has_value()) {
          return *found;
        }
        return as_written.is_absolute() ? as_written : (base / as_written).lexically_normal();
      }

      /// how a file is named in the package's runtime config; empty when it is in neither
      ///  the project nor the engine's resources and so is not in the package
      std::string packaged_entry(const filepath& file) const {
        if (const opt<filepath> in_project = inside(project_folder, file); in_project.has_value()) {
          return std::format("{}/{}", project_name, in_project->generic_string());
        }
        if (const opt<filepath> in_engine = inside(engine.root / "resources", file); in_engine.has_value()) {
          return std::format("engine://resources/{}", in_engine->generic_string());
        }
        return {};
      }

      /// a file something in the package needs: the project's is marked as used, the engine's
      ///  is copied from the engine, and one that is in neither cannot come along
      void need(const filepath& file, const std::string_view needed_by) {
        if (const opt<filepath> in_project = inside(project_folder, file); in_project.has_value()) {
          used.push_back(file_key(*in_project));
        } else if (inside(engine.root / "resources", file).has_value()) {
          engine_files.push_back(file);
        } else {
          warn(std::format("{} uses '{}', which is in neither the project nor the engine's resources; it is not in the package", needed_by, file.string()));
        }
      }

      /// the project's or the engine's file that an id written through the working directory
      ///  ('cwd://...') leads to. an editor works from the project's own folder, and used to
      ///  from the folder that holds it, which in a source tree is the engine's root as well.
      ///  no mount is asked: this process is not where that editor was
      opt<filepath> through_working_directory(const std::string_view id) const {
        const std::string prefix = std::format("{}{}", file_system::kCwd, file_system::kPathSeparator);
        if (!id.starts_with(prefix)) {
          return std::nullopt;
        }
        const filepath written{ std::string{ id.substr(prefix.size()) } };
        std::error_code ec;
        for (const filepath& root : { project_folder, base, engine.root }) {
          const filepath file = (root / written).lexically_normal();
          if (std::filesystem::is_regular_file(file, ec) && (inside(project_folder, file).has_value() || inside(engine.root, file).has_value())) {
            return file;
          }
        }
        return std::nullopt;
      }

      /// an asset id as a package has to have it. an id through the working directory holds
      ///  only where its editor was started: a package has the project's files under the
      ///  project's folder and the engine's under engine/. such an id is given the mount of
      ///  the file it leads to. user is who names it, for the warning: "scene 'Main'"
      std::string packaged_asset_id(const std::string& id, const std::string_view user) {
        if (!id.starts_with(std::format("{}{}", file_system::kCwd, file_system::kPathSeparator))) {
          return id;
        }
        if (const opt<filepath> file = through_working_directory(id); file.has_value()) {
          if (const opt<filepath> in_project = inside(project_folder, *file); in_project.has_value()) {
            return std::format("{}{}{}", project_name, file_system::kPathSeparator, in_project->generic_string());
          }
          return std::format("{}{}{}", file_system::kEngineMount, file_system::kPathSeparator, inside(engine.root, *file)->generic_string());
        }
        warn(std::format("{} names '{}' through the working directory, which leads to no file of the project or the engine; the packaged game will not find it", user, id));
        return id;
      }

      /// a prefab is laid down by a script from its own file, so its ids are repaired as a
      ///  scene's are. one with nothing to repair is copied as it is
      bool copy_prefab(const filepath& from, const filepath& to, const std::string_view name) {
        if (!read_text(from).value_or(std::string{}).contains(std::format("{}{}", file_system::kCwd, file_system::kPathSeparator))) {
          return copy(from, to);
        }
        serialization::scene_parse_result parsed = serialization::load_scene_document(from);
        if (!parsed.success()) {
          return copy(from, to);
        }
        const std::string user = std::format("prefab '{}'", name);
        const size_t repaired = serialization::rewrite_scene_asset_refs(*parsed.document, [&](const std::string& id) -> std::string {
          return packaged_asset_id(id, user);
        });
        if (repaired == 0 || listing_only) {
          return copy(from, to);
        }
        if (cancelled()) {
          return false;
        }
        std::error_code ec;
        std::filesystem::create_directories(to.parent_path(), ec);
        if (!serialization::save_scene_document(*parsed.document, to)) {
          return fail(std::format("could not write prefab '{}' as '{}'", name, to.string()));
        }
        CORE_LOG_INFO("[COMPILE] : prefab '{}': {} asset id(s) written through the working directory now name the project's mount or the engine's", name, repaired);
        return true;
      }

      bool read_project();
      bool read_package_rules();
      bool check_names_and_output();
      bool check_scenes();
      bool check_scripts();
      bool check_plugins();
      bool build_vm();
      bool build_scripts();
      bool collect_rendering();
      void collect_scene_assets();
      void collect_model_files(const filepath& model);
      void collect_input_maps();
      bool copy_runtime();
      bool copy_engine();
      bool copy_project();
      bool bake_fonts();
      bool write_scenes();
      bool copy_plugins();
      bool write_project_file();
      bool write_runtime_config();
      bool write_notices();
      bool swap_in();
    };

    bool compile_run::read_project() {
      const opt<filepath> found = project::find_project_file(settings.project_file);
      if (!found.has_value()) {
        return fail(std::format("'{}' is not a project file, nor a folder holding a .toml or .oproj file of its own name", settings.project_file.string()));
      }
      std::error_code ec;
      project_file = std::filesystem::absolute(*found, ec);
      project_folder = project_file.parent_path();
      project_name = project_folder.filename().string();
      base = project_folder.parent_path();
      debug = is_debug_package(settings.config);

      const opt<std::string> text = read_text(project_file);
      if (!text.has_value()) {
        return fail(std::format("project file '{}' cannot be read", project_file.string()));
      }
      project_text = *text;
      try {
        table = toml::parse(project_text);
      } catch (const std::exception& e) {
        return fail(std::format("'{}' is not a project file: {}", project_file.string(), e.what()));
      }

      if (settings.engine.has_value()) {
        engine = *settings.engine;
      } else if (const opt<engine_sources> located = locate_engine_sources(settings.config, report.errors); located.has_value()) {
        engine = *located;
      } else {
        return false;
      }
      /// a listing needs the engine's root and none of the things a package is made from
      if (listing_only) {
        return true;
      }
      if (!std::filesystem::is_regular_file(engine.runtime_executable, ec)) {
        return fail(std::format("the runtime to package, '{}', does not exist; a {} package is made from the engine's {} build, which has to be built first",
                                engine.runtime_executable.string(), package_kind_name(settings.config), package_build_name(settings.config)));
      }

      if (debug) {
        warn(std::format("a {} package needs the debug C runtime, so it starts only on a machine that has Visual Studio; ship the Release package", package_build_name(settings.config)));
      }
      return true;
    }

    bool compile_run::read_package_rules() {
      const auto read = [this](const std::string_view key, glob_set& into) -> bool {
        const toml::node_view listed = table.at_path(std::format("package.{}", key));
        if (!listed) {
          return true;
        }
        const toml::array* patterns = listed.as_array();
        if (patterns == nullptr) {
          return fail(std::format("[package] {} is a list of patterns, such as [ \"assets/audio/**\" ]", key));
        }
        for (const toml::node& entry : *patterns) {
          const opt<std::string> pattern = entry.value<std::string>();
          if (!pattern.has_value()) {
            return fail(std::format("[package] {} holds something that is not a pattern in quotes", key));
          }
          const std::string_view written = without_folder_slash(*pattern);
          if (const opt<std::string> reason = invalid_pattern_reason(written); reason.has_value()) {
            return fail(std::format("[package] {} has the pattern '{}', which cannot be used: {}", key, *pattern, *reason));
          }
          /// a folder is everything under it: one written with '/' at its end, or the plain
          ///  name of a folder the project has. a file of that name is the file
          std::error_code ec;
          const bool is_folder = written.size() != pattern->size() || (written.find_first_of("*?") == std::string_view::npos && std::filesystem::is_directory(project_folder / written, ec));
          into.include(is_folder ? std::format("{}/**", written) : std::string{ written });
        }
        return true;
      };
      if (const toml::node_view console = table.at_path("package.console"); console && !console.is_boolean()) {
        return fail("[package] console is true or false: whether the packaged game has the engine's console");
      }

      /// the caller's, then the project's, then as the package's kind has it
      opt<std::string> scripts = settings.scripts_configuration;
      if (const toml::node_view written = table.at_path("package.scripts"); !scripts.has_value() && written) {
        scripts = written.value<std::string>();
        if (!scripts.has_value()) {
          return fail("[package] scripts is \"debug\" or \"release\": what the project's C# is built as");
        }
      }
      debug_scripts = debug;
      if (scripts.has_value()) {
        const opt<bool> named = debug_scripts_named(*scripts);
        if (!named.has_value()) {
          return fail(std::format("the scripts are built as Debug or Release, not '{}'", *scripts));
        }
        debug_scripts = *named;
      }
      report.scripts_configuration = debug_scripts ? "Debug" : "Release";
      return read("keep", kept) && read("exclude", excluded);
    }

    bool compile_run::check_names_and_output() {
      /// the caller's, or the one the project gives by itself
      public_name = settings.public_name.value_or(default_public_name(table, project_name));
      if (const opt<std::string> reason = invalid_public_name_reason(public_name); reason.has_value()) {
        return fail(std::format("the public name '{}' cannot be used: {}", public_name, *reason));
      }

      std::error_code ec;
      output = std::filesystem::absolute(settings.output_directory, ec).lexically_normal();
      /// inside the project only its own folder of packages will do: that one is left out of
      ///  every package, and of what is found by looking through the project
      const opt<filepath> within = inside(project_folder, output);
      if (output == project_folder || (within.has_value() && within->generic_string() != kProjectPackagesFolder)) {
        return fail(std::format("the output folder '{}' is inside the project, which would put the package in its own copy; choose the project's own '{}' folder or one outside it",
                                output.string(), kProjectPackagesFolder));
      }

      /// each kind has its own folder, so a package of one never lands on another's
      const std::string package_name = std::format("{}{}", public_name, package_folder_suffix(settings.config));
      final_folder = output / package_name;
      staging = output / kStagingFolder / package_name;
      staged_project = staging / project_name;
      if (std::filesystem::exists(final_folder, ec) && !std::filesystem::exists(final_folder / kPackageMarker, ec)) {
        return fail(std::format("'{}' exists and was not made by a compile, so it will not be replaced; remove it or choose another output folder", final_folder.string()));
      }
      return true;
    }

    bool compile_run::check_scenes() {
      std::string names;
      if (const toml::array* listed = table.at_path("scene-graph.scenes").as_array(); listed != nullptr) {
        for (const toml::node& entry : *listed) {
          const toml::table* row = entry.as_table();
          if (row == nullptr) {
            continue;
          }
          const std::string name = row->at_path("name").value_or(std::string{});
          const std::string written = row->at_path("path").value_or(std::string{});
          const filepath file = project_path(written);
          std::error_code ec;
          if (file.empty() || !std::filesystem::is_regular_file(file, ec)) {
            return fail(std::format("scene '{}' is listed as '{}', which does not exist", name, written));
          }
          const opt<filepath> relative = inside(project_folder, file);
          if (!relative.has_value()) {
            return fail(std::format("scene '{}' is at '{}', outside the project's folder, so it cannot be packaged with it", name, file.string()));
          }
          /// read now, so a scene that cannot be read stops the compile before anything is
          ///  written; the same document is what the package gets, in binary
          serialization::scene_parse_result parsed = serialization::load_scene_document(file);
          if (!parsed.success()) {
            return fail(std::format("scene '{}' ('{}') cannot be read: {}", name, written, parsed.error));
          }
          /// an instance of a prefab is laid down here: the package's scene is plain
          ///  objects, and the game knows nothing of the link
          if (serialization::has_linked_instances(*parsed.document)) {
            ostd::vector<std::string> unread = {};
            *parsed.document = serialization::expand_instances(
              *parsed.document,
              [this, &file](const std::string& path) -> const serialization::scene_document* {
                if (const opt<filepath> through = through_working_directory(path); through.has_value()) {
                  return serialization::prefabs().get(*through);
                }
                const asset_path prefab = find_asset_path(path, file);
                return prefab.found() ? serialization::prefabs().get(prefab.resolved) : nullptr;
              },
              &unread);
            for (const std::string& problem : unread) {
              warn(std::format("scene '{}': {}", name, problem));
            }
          }
          serialization::strip_prefab_links(*parsed.document);
          const std::string user = std::format("scene '{}'", name);
          const size_t repaired = serialization::rewrite_scene_asset_refs(*parsed.document, [&](const std::string& id) -> std::string {
            return packaged_asset_id(id, user);
          });
          if (repaired > 0) {
            CORE_LOG_INFO("[COMPILE] : scene '{}': {} asset id(s) written through the working directory now name the project's mount or the engine's", name, repaired);
          }
          filepath packaged = *relative;
          packaged.replace_extension(serialization::kSceneBinaryExtension);
          const std::string source_key = file_key(*relative);
          for (const scene_entry& other : scenes) {
            if (other.packaged == packaged && other.source_key != source_key) {
              return fail(std::format("scenes '{}' and '{}' would both be packaged as '{}'; one of their files has to be renamed", other.name, name, packaged.generic_string()));
            }
          }
          scenes.push_back({
            .name = name,
            .written = written,
            .file = file,
            .source_key = source_key,
            .packaged = std::move(packaged),
            .document = std::move(*parsed.document),
          });
          names += std::format("{}{}", names.empty() ? "" : ", ", name);
        }
      }
      if (scenes.empty()) {
        return fail("the project has no scenes, so there is nothing for a package to start in");
      }
      if (listing_only) {
        return true;
      }

      starting_scene = table.at_path("scene-graph.starting-scene").value_or(std::string{});
      starting_scene = settings.starting_scene.value_or(starting_scene);
      if (starting_scene.empty()) {
        return fail(std::format("the project has no starting scene; choose one of: {}", names));
      }
      if (std::ranges::find(scenes, starting_scene, &scene_entry::name) == scenes.end()) {
        return fail(std::format("the starting scene '{}' is not one of the project's scenes: {}", starting_scene, names));
      }
      return true;
    }

    bool compile_run::check_scripts() {
      std::error_code ec;
      if (const opt<std::string> csproj = table.at_path("scripting.cs_project").value<std::string>(); csproj.has_value()) {
        if (const filepath file = project_path(*csproj); file.empty() || !std::filesystem::is_regular_file(file, ec)) {
          return fail(std::format("the project's C# project, '{}', does not exist", *csproj));
        }
      } else if (const opt<std::string> assembly = table.at_path("scripting.assembly").value<std::string>(); assembly.has_value()) {
        if (const filepath file = project_path(*assembly); file.empty() || !std::filesystem::is_regular_file(file, ec)) {
          return fail(std::format("the project's script assembly, '{}', does not exist", *assembly));
        }
      }
      return true;
    }

    bool compile_run::check_plugins() {
      const toml::array* listed = table.at_path("project.plugins").as_array();
      if (listed == nullptr) {
        return true;
      }
      const std::string_view built = package_build_name(settings.config);
      for (const toml::node& entry : *listed) {
        const toml::table* row = entry.as_table();
        /// an editor's plugin is not the game's: it is not looked for and not copied. its row
        ///  stays in the packaged file as it is, and a game does not load such a row
        if (row != nullptr && row->at_path("editor-only").value_or(false)) {
          continue;
        }
        const opt<std::string> name = row == nullptr ? std::nullopt : row->at_path("name").value<std::string>();
        const opt<std::string> written = row == nullptr ? std::nullopt : row->at_path("path").value<std::string>();
        if (!name.has_value() || !written.has_value()) {
          return fail("a plugin in the project file has no name or no path; each needs both to be packaged");
        }

        /// ${build-config} stands for the configuration of whichever program reads the path. the
        ///  one that matters here is the packaged runtime's, which a plugin has to match, and
        ///  not this tool's
        std::string for_package = *written;
        constexpr std::string_view kBuildConfigTag = "${build-config}";
        for (size_t at = for_package.find(kBuildConfigTag); at != std::string::npos; at = for_package.find(kBuildConfigTag, at + built.size())) {
          for_package.replace(at, kBuildConfigTag.size(), built);
        }

        const filepath file = project_path(for_package);
        std::error_code ec;
        if (file.empty() || !std::filesystem::is_regular_file(file, ec)) {
          return fail(std::format("plugin '{}' is listed as '{}', and there is no {} build of it at '{}'; build the plugin in that configuration first", *name, *written, built,
                                  for_package));
        }
        if (file.extension() != ".dll") {
          return fail(std::format("plugin '{}' is '{}', which is not a .dll", *name, file.string()));
        }
        /// they share one folder in the package
        if (std::ranges::any_of(plugins, [&file](const plugin_entry& other) -> bool { return other.file.filename() == file.filename(); })) {
          return fail(std::format("two plugins are both named '{}'; a package keeps its plugins in one folder, so each needs its own file name", file.filename().string()));
        }
        plugins.push_back({ .name = *name, .written = *written, .file = file });
      }
      return true;
    }

    bool compile_run::build_vm() {
      PROFILE_SECTION("compile_project--vm");
      diagnostic_engine diagnostics;
      /// the packaged config starts the game in the package's folder, so this is where the
      ///  boot program finds the project file
      const std::string load_path = std::format("{}/{}", project_name, project_file.filename().string());
      project_program_result program = build_project_program(bus, project_file, &diagnostics, { .project_load_path = load_path });
      for (const std::string& warning : program.warnings) {
        warn(warning);
      }
      if (!program.success) {
        return fail("the project's VM sources did not build; the errors are in the log");
      }
      vm_sources = std::move(program.sources);
      if (!ocmd_toolchain{}.write_obin(staged_project / kBootProgram, program.bytes)) {
        return fail(std::format("could not write '{}'", (staged_project / kBootProgram).string()));
      }
      return true;
    }

    bool compile_run::build_scripts() {
      PROFILE_SECTION("compile_project--scripts");
      const filepath destination = staged_project / "bin";
      if (const opt<std::string> csproj = table.at_path("scripting.cs_project").value<std::string>(); csproj.has_value()) {
        const script_assembly_result built = build_script_assembly({
          .csproj = project_path(*csproj),
          .configuration = debug_scripts ? "Debug" : "Release",
          .destination = destination,
          .copy_symbols = debug_scripts,
          .should_stop = [this]() -> bool { return cancelled(); },
        });
        if (cancelled()) {
          return false;
        }
        if (!built.success) {
          report.errors.append_range(built.errors);
          return fail("the project's C# project did not build");
        }
        packaged_assembly = std::format("{}/bin/{}", project_name, built.assembly.filename().string());
      } else if (const opt<std::string> assembly = table.at_path("scripting.assembly").value<std::string>(); assembly.has_value()) {
        /// already built by someone else: it ships as it is
        const filepath file = project_path(*assembly);
        if (!copy(file, destination / file.filename())) {
          return false;
        }
        packaged_assembly = std::format("{}/bin/{}", project_name, file.filename().string());
      }
      return true;
    }

    bool compile_run::collect_rendering() {
      PROFILE_SECTION("compile_project--pipelines");
      const opt<project_rendering_settings> rendering = read_project_rendering_settings(project_file);
      if (!rendering.has_value()) {
        return fail("the project's [rendering] table could not be read");
      }
      const size_t errors_before = report.errors.size();
      const ostd::vector<filepath> files = project_pipeline_files(*rendering, report.errors);
      if (report.errors.size() != errors_before) {
        return false;
      }
      pipeline_collection collection = collect_pipelines(files);
      if (!collection.success) {
        report.errors.append_range(collection.errors);
        return false;
      }

      std::string names;
      for (const collected_pipeline& pipeline : collection.pipelines) {
        names += std::format("{}{}", names.empty() ? "" : ", ", pipeline.name);
      }
      /// the caller's choice, then the project's, then the only one there is
      main_pipeline = settings.main_pipeline.value_or(rendering->main_pipeline.value_or(collection.pipelines.size() == 1 ? collection.pipelines.front().name : std::string{}));
      /// which pipeline reaches the window is the caller's to choose, and a listing has no
      ///  caller's choice yet: the files are the same whichever it is
      if (!listing_only && main_pipeline.empty()) {
        return fail(std::format("the project draws with several pipelines and does not say which one reaches the window; choose one of: {}", names));
      }
      if (!listing_only && std::ranges::find(collection.pipelines, main_pipeline, &collected_pipeline::name) == collection.pipelines.end()) {
        return fail(std::format("the main pipeline '{}' is not one of the project's pipelines: {}", main_pipeline, names));
      }

      /// already in load order
      for (const collected_pipeline& pipeline : collection.pipelines) {
        ostd::vector<filepath> needed = pipeline.files;
        needed.push_back(pipeline.source);
        for (const filepath& file : needed) {
          const std::string entry = packaged_entry(file);
          if (entry.empty()) {
            return fail(std::format("pipeline '{}' needs '{}', which is in neither the project nor the engine's resources, so it cannot be packaged", pipeline.name, file.string()));
          }
          need(file, std::format("pipeline '{}'", pipeline.name));
        }
        config_pipelines.push_back(packaged_entry(pipeline.source));
      }
      return true;
    }

    void compile_run::collect_scene_assets() {
      PROFILE_SECTION("compile_project--scene-assets");
      /// everything the scenes reach: the engine's files (a stock model, say) have to come
      ///  along, and the project's are the ones a package keeps. the scenes are asked as the
      ///  package will have them, so an id that was repaired leads where the game will look
      const std::string through_working_directory = std::format("{}{}", file_system::kCwd, file_system::kPathSeparator);
      ostd::vector<filepath> roots;
      std::error_code ec;
      const serialization::component_codec* text_codec = serialization::find_component_codec("ui-text");
      for (const scene_entry& scene : scenes) {
        const std::string user = std::format("scene '{}'", scene.name);
        if (const filepath script = scene.document.script.empty() ? filepath{} : resolve_relative(scene.file, scene.document.script); std::filesystem::is_regular_file(script, ec)) {
          need(script, user);
        }
        /// a text that names no font is in the engine's own, which is then baked too. a
        ///  game whose scenes have no such text and whose scripts make one has it made
        ///  when it is first drawn, from the font's file, which every package carries
        for (const serialization::object_record& object : scene.document.objects) {
          for (const serialization::component_record& component : object.components) {
            if (text_codec == nullptr || component.key_hash != text_codec->key_hash || text_codec->collect_asset_refs == nullptr) {
              continue;
            }
            ostd::vector<serialization::component_asset_ref> named;
            text_codec->collect_asset_refs(component.payload, named);
            if (named.empty()) {
              fonts.push_back((engine.root / kEngineGameFont.substr(kEngineGameFont.find("://") + 3)).lexically_normal());
            }
          }
        }
        for (const serialization::component_asset_ref& ref : serialization::collect_scene_asset_refs(scene.document)) {
          /// one that could not be repaired has been warned about already
          if (ref.path.starts_with(through_working_directory)) {
            continue;
          }
          const asset_path resolved = resolve_asset_path(ref.path, scene.file);
          if (!resolved.found()) {
            warn(std::format("{} names '{}', which cannot be found; it is not in the package", user, ref.path));
            continue;
          }
          /// the dependency graph only takes a file that is under a mount
          const filepath file = resolved.resolved.lexically_normal();
          /// a font is not one of the files a package keeps: bake_fonts writes what it has
          if (is_font_file(file)) {
            fonts.push_back(file);
            continue;
          }
          if (inside(project_folder, file).has_value() || inside(engine.root, file).has_value()) {
            roots.push_back(file);
          } else {
            need(file, user);
          }
        }
      }
      /// a prefab is kept whole in the package, since a script may lay any of them down:
      ///  what each reaches has to come along with it
      for (std::filesystem::recursive_directory_iterator at(project_folder, std::filesystem::directory_options::skip_permission_denied, ec), end; !ec && at != end; at.increment(ec)) {
        const std::string folder = at->path().filename().string();
        if (at->is_directory(ec) && (folder.starts_with(".") || folder == "bin" || folder == "obj" || (at.depth() == 0 && folder == kProjectPackagesFolder))) {
          at.disable_recursion_pending();
          continue;
        }
        const bool is_prefab = at->is_regular_file(ec) && asset::get_type_from_extension(at->path().extension().string()) == asset::PREFAB;
        if (is_prefab && !excluded.matches(inside(project_folder, at->path())->generic_string())) {
          roots.push_back(at->path().lexically_normal());
        }
      }
      std::ranges::sort(roots);
      const auto repeated = std::ranges::unique(roots);
      roots.erase(repeated.begin(), repeated.end());

      std::ranges::sort(fonts);
      const auto repeated_fonts = std::ranges::unique(fonts);
      fonts.erase(repeated_fonts.begin(), repeated_fonts.end());
      for (const filepath& font : fonts) {
        if (const opt<filepath> in_project = inside(project_folder, font); in_project.has_value()) {
          font_keys.push_back(file_key(*in_project));
        } else if (!inside(engine.root / "resources", font).has_value()) {
          warn(std::format("a scene's text is in the font '{}', which is in neither the project nor the engine's resources; it is not in the package", font.string()));
        }
      }
      std::ranges::sort(font_keys);

      asset_resolver resolver;
      const dependency_snapshot snapshot = resolver.resolve(roots);
      for (const dependency_snapshot::node& node : snapshot.nodes) {
        const filepath file = absolute_of(node.virtual_path).lexically_normal();
        if (!std::filesystem::is_regular_file(file, ec)) {
          continue;
        }
        need(file, "a scene");
        if (node.type == asset::MODEL_SOURCE) {
          collect_model_files(file);
        }
      }
    }

    void compile_run::collect_model_files(const filepath& model) {
      PROFILE_SECTION("compile_project--model-files");
      /// the dependency graph has a model's textures only for some formats. the importer the
      ///  game loads the model with names them for every format, so it is asked
      const std::string user = std::format("model '{}'", model.filename().string());
      const model_import_result imported = import(model, { .detail_levels = false });
      if (!imported.data.has_value()) {
        warn(std::format("model '{}' could not be read, so the textures it names are not known: {}", model.string(), imported.error));
        return;
      }
      std::error_code ec;
      for (const imported_material& material : imported.data->materials) {
        for (const std::string* authored : { &material.base_color_texture, &material.normal_texture, &material.metallic_roughness_texture, &material.emissive_texture, &material.occlusion_texture }) {
          /// one that is not there is the model's own trouble: it draws with a fallback
          if (authored->empty() || authored->starts_with("embedded:")) {
            continue;
          }
          if (const filepath texture = resolve_relative(model, *authored); std::filesystem::is_regular_file(texture, ec)) {
            need(texture, user);
          }
        }
      }

      /// a .gltf keeps its geometry in files beside it
      if (model.extension() != ".gltf") {
        return;
      }
      const nlohmann::json document = nlohmann::json::parse(read_text(model).value_or(std::string{}), nullptr, false);
      if (!document.is_object() || !document.contains("buffers") || !document["buffers"].is_array()) {
        return;
      }
      for (const nlohmann::json& buffer : document["buffers"]) {
        if (!buffer.is_object() || !buffer.contains("uri") || !buffer["uri"].is_string()) {
          continue;
        }
        const std::string uri = buffer["uri"].get<std::string>();
        if (uri.empty() || uri.starts_with("data:")) {
          continue;
        }
        if (const filepath data = resolve_relative(model, uri); std::filesystem::is_regular_file(data, ec)) {
          need(data, user);
        }
      }
    }

    void compile_run::collect_input_maps() {
      for (const filepath& file : find_input_map_files(project_folder)) {
        const opt<filepath> relative = inside(project_folder, file);
        if (!relative.has_value()) {
          continue;
        }
        /// what copy_project never copies is not named: the folders it skips, and what the
        ///  project keeps out of its packages
        const std::string name = relative->generic_string();
        const std::string top = relative->begin()->string();
        if (std::ranges::find(kSkippedProjectFolders, top) != kSkippedProjectFolders.end() || name.starts_with("assets/vm/") || excluded.matches(name)) {
          continue;
        }
        used.push_back(file_key(*relative));
        input_maps.push_back(std::format("{}/{}", project_name, name));
      }
    }

    bool compile_run::copy_runtime() {
      if (!copy(engine.runtime_executable, staging / std::format("{}.exe", public_name))) {
        return false;
      }
      std::error_code ec;
      for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(engine.runtime_executable.parent_path(), ec)) {
        if (entry.is_regular_file(ec) && entry.path().extension() == ".dll" && !copy(entry.path(), staging / entry.path().filename())) {
          return false;
        }
      }
      /// the debugger looks for the symbols under the name the linker gave them
      filepath symbols = engine.runtime_executable;
      symbols.replace_extension(".pdb");
      if (debug && std::filesystem::is_regular_file(symbols, ec)) {
        return copy(symbols, staging / symbols.filename());
      }
      return true;
    }

    bool compile_run::copy_engine() {
      std::error_code ec;
      const filepath resources = engine.root / "resources";
      /// the UI font is opened at start-up whether or not the UI is on
      for (std::filesystem::directory_iterator entry(resources / "fonts", ec), end; !ec && entry != end; entry.increment(ec)) {
        if (entry->is_regular_file(ec)) {
          engine_files.push_back(entry->path());
        }
      }
      if (const filepath layout = resources / "ui" / "default_ui_layout.ini"; std::filesystem::is_regular_file(layout, ec)) {
        engine_files.push_back(layout);
      }
      /// a declaration (.oass) goes as its text and is compiled by the game, which then looks
      ///  for the engine's kinds here: without them a material written as one is not read
      if (const filepath kinds = resources / "ocmd" / "kinds.oass"; std::filesystem::is_regular_file(kinds, ec)) {
        engine_files.push_back(kinds);
      }

      std::ranges::sort(engine_files);
      const auto repeated = std::ranges::unique(engine_files);
      engine_files.erase(repeated.begin(), repeated.end());
      for (const filepath& file : engine_files) {
        const opt<filepath> relative = inside(engine.root, file);
        OTHER_ASSERT(relative.has_value(), "'{}' was collected as an engine file and is not under the engine root", file.string());
        if (!copy(file, staging / "engine" / *relative)) {
          return false;
        }
      }

      for (std::filesystem::recursive_directory_iterator entry(engine.lua, ec), end; !ec && entry != end; entry.increment(ec)) {
        if (entry->is_regular_file(ec) && entry->path().extension() == ".lua" && !copy(entry->path(), staging / "engine" / "lua" / *inside(engine.lua, entry->path()))) {
          return false;
        }
      }

      const filepath assemblies = staging / "engine" / "dotnet-assemblies";
      for (const std::string_view name : { "OtherCs", "OtherCsBindings" }) {
        filepath assembly = engine.assemblies / name;
        assembly += ".dll";
        if (!std::filesystem::is_regular_file(assembly, ec)) {
          return fail(std::format("the engine assembly '{}' does not exist", assembly.string()));
        }
        if (!copy(assembly, assemblies / assembly.filename())) {
          return false;
        }
        filepath symbols = assembly;
        symbols.replace_extension(".pdb");
        if (debug && std::filesystem::is_regular_file(symbols, ec) && !copy(symbols, assemblies / symbols.filename())) {
          return false;
        }
      }
      if (!std::filesystem::is_regular_file(engine.dotnet_runtime_config, ec)) {
        return fail(std::format("the .NET runtime config '{}' does not exist", engine.dotnet_runtime_config.string()));
      }
      return copy(engine.dotnet_runtime_config, assemblies / "OtherCsBindings.runtimeconfig.json");
    }

    bool compile_run::copy_project() {
      std::ranges::sort(used);
      std::error_code ec;
      for (std::filesystem::recursive_directory_iterator entry(project_folder, ec), end; !ec && entry != end; entry.increment(ec)) {
        const filepath relative = *inside(project_folder, entry->path());
        const std::string name = relative.generic_string();
        if (entry->is_directory(ec)) {
          /// build output, logs and source control at the top; VM sources wherever the folder is
          const bool skipped = (relative.has_parent_path() ? false : std::ranges::find(kSkippedProjectFolders, name) != kSkippedProjectFolders.end()) || name == "assets/vm";
          if (skipped) {
            entry.disable_recursion_pending();
          }
          continue;
        }
        const std::string extension = entry->path().extension().string();
        /// sources that were built into the package, and the project file, which is rewritten
        if (extension == ".cs" || extension == ".csproj" || entry->path() == project_file || std::ranges::find(vm_sources, name) != vm_sources.end()) {
          continue;
        }

        const std::string key = file_key(relative);
        const bool is_used = std::ranges::binary_search(used, key);
        const bool is_kept = kept.matches(name);
        /// a listed scene is written in binary by write_scenes. its text comes along only when
        ///  the project asks for it, for a script that loads the scene by that path
        if (std::ranges::find(scenes, key, &scene_entry::source_key) != scenes.end()) {
          if (is_kept && !copy(entry->path(), staged_project / relative)) {
            return false;
          }
          continue;
        }
        /// a font a scene's text is in goes baked, written by bake_fonts, and so do the
        ///  settings it was made with. the font's own file comes along only when the
        ///  project asks for it, for a script that names the font by that path
        const bool is_font_settings = name.ends_with(kFontSettingsSuffix) && std::ranges::binary_search(font_keys, file_key(filepath{ name.substr(0, name.size() - kFontSettingsSuffix.size()) }));
        if (std::ranges::binary_search(font_keys, key) || is_font_settings) {
          if (is_kept && !copy(entry->path(), staged_project / relative)) {
            return false;
          }
          continue;
        }
        if (excluded.matches(name)) {
          if (is_used) {
            warn(std::format("'{}' is left out by [package] exclude, and something in the package uses it", name));
          }
          continue;
        }
        if (is_scene_content(entry->path()) && !is_used && !is_kept) {
          if (!listing_only) {
            CORE_LOG_DEBUG("[COMPILE] : left out '{}', which nothing uses", name);
          }
          report.left_out.push_back(name);
          report.left_out_bytes += entry->file_size(ec);
          continue;
        }
        const bool is_prefab = asset::get_type_from_extension(extension) == asset::PREFAB;
        if (!(is_prefab ? copy_prefab(entry->path(), staged_project / relative, name) : copy(entry->path(), staged_project / relative))) {
          return false;
        }
      }
      if (ec) {
        return fail(std::format("could not read the project folder '{}': {}", project_folder.string(), ec.message()));
      }
      if (!report.left_out.empty() && !listing_only) {
        CORE_LOG_INFO("[COMPILE] : left out {} file(s) that nothing in the project uses, {} bytes in all", report.left_out.size(), report.left_out_bytes);
      }
      return true;
    }

    bool compile_run::bake_fonts() {
      PROFILE_SECTION("compile_project--fonts");
      /// the editor keeps each font it made in the project's own folder, so a font that
      ///  was drawn there once is read here and not made; one made here is kept there too
      const filepath kept_folder = project_folder / ".other" / "fonts";
      size_t made = 0;
      ostd::vector<filepath> baked;
      for (const filepath& font : fonts) {
        const opt<filepath> in_project = inside(project_folder, font);
        const opt<filepath> in_engine = in_project.has_value() ? std::nullopt : inside(engine.root, font);
        if (!in_project.has_value() && !in_engine.has_value()) {
          continue;
        }
        const loaded_font loaded = load_font_file(font, kept_folder);
        for (const std::string& warning : loaded.warnings) {
          warn(std::format("font '{}': {}", font.filename().string(), warning));
        }
        if (loaded.from == loaded_font::source::NONE) {
          warn(std::format("{}; a text in it is not drawn in the packaged game", loaded.problem));
          continue;
        }
        made += loaded.from == loaded_font::source::MADE ? 1 : 0;

        const filepath packaged = baked_font_beside(in_project.has_value() ? staged_project / *in_project : staging / "engine" / *in_engine);
        if (!write_baked_font(loaded.data, packaged)) {
          return fail(std::format("could not write the baked font '{}'", packaged.string()));
        }
        if (in_project.has_value()) {
          baked.push_back(font);
        }
      }
      if (!fonts.empty()) {
        CORE_LOG_INFO("[COMPILE] : {} font(s) baked into the package, {} of them made now and the rest read from the fonts kept for the project", fonts.size(), made);
      }

      /// a scene names the baked copy, which is all the package has of a project's font.
      ///  the engine's font keeps its name: its file is in every package, with its baked
      ///  copy beside it
      for (scene_entry& scene : scenes) {
        serialization::rewrite_scene_asset_refs(scene.document, [&](const std::string& id) -> std::string {
          const asset_path resolved = resolve_asset_path(id, scene.file);
          if (!resolved.found() || std::ranges::find(baked, resolved.resolved.lexically_normal()) == baked.end()) {
            return id;
          }
          return std::format("{}{}", id, kBakedFontExtension);
        });
      }
      return true;
    }

    bool compile_run::write_scenes() {
      PROFILE_SECTION("compile_project--scenes");
      for (const scene_entry& scene : scenes) {
        const filepath packaged = staged_project / scene.packaged;
        std::error_code ec;
        std::filesystem::create_directories(packaged.parent_path(), ec);
        if (!serialization::save_scene_document(scene.document, packaged)) {
          return fail(std::format("could not write scene '{}' as '{}'", scene.name, packaged.string()));
        }
      }
      return true;
    }

    bool compile_run::copy_plugins() {
      /// beside the script assembly: bin/ is the one folder of the project that a compile fills
      ///  and never copies, so nothing of the project's own can be in the way
      const filepath destination = staged_project / "bin";
      for (const plugin_entry& plugin : plugins) {
        std::error_code ec;
        if (std::filesystem::exists(destination / plugin.file.filename(), ec)) {
          return fail(std::format("plugin '{}' has the file name of the project's script assembly, '{}'; one of them has to change", plugin.name, plugin.file.filename().string()));
        }
        if (!copy(plugin.file, destination / plugin.file.filename())) {
          return false;
        }
        filepath symbols = plugin.file;
        symbols.replace_extension(".pdb");
        if (debug && std::filesystem::is_regular_file(symbols, ec) && !copy(symbols, destination / symbols.filename())) {
          return false;
        }
      }
      return true;
    }

    bool compile_run::write_project_file() {
      /// text edits, so the file keeps its comments and its order
      std::string text = project_text;
      /// a plugin's path is rewritten where it stands. the list is usually spread over several
      ///  lines, one table to a line, so the path as it was written is what is looked for
      for (const plugin_entry& plugin : plugins) {
        const std::string packaged = toml_string(std::format("{}/bin/{}", project_name, plugin.file.filename().string()));
        bool replaced = false;
        for (const std::string& literal : { toml_string(plugin.written), std::format("'{}'", plugin.written) }) {
          for (size_t at = text.find(literal); at != std::string::npos; at = text.find(literal, at + packaged.size())) {
            text.replace(at, literal.size(), packaged);
            replaced = true;
          }
        }
        if (!replaced) {
          return fail(std::format("could not find the path of plugin '{}' in the project file's text to point it at the packaged copy", plugin.name));
        }
      }
      /// a scene's path is rewritten the same way, to the binary copy
      for (const scene_entry& scene : scenes) {
        const std::string packaged = packaged_scene_path(scene.written);
        if (packaged == scene.written) {
          continue;
        }
        bool replaced = false;
        for (const auto& [literal, replacement] : { std::pair{ toml_string(scene.written), toml_string(packaged) }, std::pair{ std::format("'{}'", scene.written), std::format("'{}'", packaged) } }) {
          for (size_t at = text.find(literal); at != std::string::npos; at = text.find(literal, at + replacement.size())) {
            text.replace(at, literal.size(), replacement);
            replaced = true;
          }
        }
        if (!replaced) {
          return fail(std::format("could not find the path of scene '{}' in the project file's text to point it at the packaged copy", scene.name));
        }
      }
      text = set_toml_string(text, "vm", "boot-file", kBootProgram);
      /// the main file's statements are in the program; the source it names is not packaged
      text = remove_toml_key(text, "vm", "main-file");
      text = remove_toml_key(text, "scripting", "cs_project");
      if (!packaged_assembly.empty()) {
        text = set_toml_string(text, "scripting", "assembly", packaged_assembly);
      }
      text = set_toml_string(text, "scene-graph", "starting-scene", starting_scene);
      /// a game looks through no folders for its input maps, so the ones found are named here
      if (!input_maps.empty()) {
        text = set_toml_string_array(text, "input", "maps", input_maps);
      }
      const filepath packaged = staged_project / project_file.filename();
      return write_text(packaged, text) ? true : fail(std::format("could not write '{}'", packaged.string()));
    }

    bool compile_run::write_runtime_config() {
      std::string pipelines;
      for (const std::string& entry : config_pipelines) {
        pipelines += std::format("{}{}", pipelines.empty() ? "" : ", ", toml_string(entry));
      }

      std::string text = "[driver]\n";
      text += std::format("boot-file = {}\n", toml_string(std::format("{}/{}", project_name, kBootProgram)));
      text += "plugins = []\n";
      if (debug) {
        text += "vm-debug-mode = false\n";
      }
      text += "\n[application]\n";
      text += std::format("name = {}\n", toml_string(public_name));
      text += std::format("package-kind = {}\n", toml_string(package_kind_name(settings.config)));
      text += std::format("core-log-level = {}\n", toml_string(debug ? "debug" : "info"));
      text += std::format("core-log-file = {}\n", toml_string(std::format("logs/{}.log", public_name)));
      text += "auto-play-loaded-scenes = true\n";
      text += "\n[filesystem]\nwatch-assets = false\n";
      text += "\n[rendering]\n";
      text += std::format("main-pipeline = {}\n", toml_string(main_pipeline));
      text += std::format("pipelines = [ {} ]\n", pipelines);
      /// a Debug package has the engine's console, shut until the key under Esc opens it. a
      ///  Release package draws no UI at all. [package] console says otherwise for either
      const bool console = table.at_path("package.console").value_or(debug);
      text += std::format("\n[ui]\nenable = {}\n", console);
      if (console) {
        text += "console-key = true\n";
      }
      text += "\n[scripting]\n";
      text += "dotnet-runtime-config = \"engine/dotnet-assemblies/OtherCsBindings.runtimeconfig.json\"\n";
      text += "dotnet-bindings = \"engine/dotnet-assemblies/OtherCsBindings.dll\"\n";
      text += "other-csharp = \"engine/dotnet-assemblies/OtherCs.dll\"\n";
      text += "other-lua-directory = \"engine/lua\"\n";

      /// the runtime looks for a config with the executable's name beside it
      const filepath config = staging / std::format("{}.toml", public_name);
      if (!write_text(config, text)) {
        return fail(std::format("could not write '{}'", config.string()));
      }
      const std::string marker = std::format("this folder was made by an Other Environment project compile, which replaces it when it runs again\nkind: {}\n", package_kind_name(settings.config));
      return write_text(staging / kPackageMarker, marker) ? true : fail(std::format("could not write '{}'", (staging / kPackageMarker).string()));
    }

    bool compile_run::write_notices() {
      const filepath list = engine.root / kNoticesList;
      const opt<std::string> list_text = read_text(list);
      /// an engine without the list still packages, and says the package lacks its notices
      if (!list_text.has_value()) {
        warn(std::format("the engine has no list of third-party notices at '{}', so the package has no '{}'", list.string(), kNoticesFile));
        return true;
      }
      toml::table listed;
      try {
        listed = toml::parse(*list_text);
      } catch (const std::exception& e) {
        return fail(std::format("the list of third-party notices, '{}', cannot be read: {}", list.string(), e.what()));
      }
      const toml::array* libraries = listed["library"].as_array();
      if (libraries == nullptr) {
        return fail(std::format("the list of third-party notices, '{}', has no [[library]] rows", list.string()));
      }

      std::string text = std::format("Third-party notices\n\n{} is made with Other Environment and carries the work of the libraries below.\nEach is named with its licence, and the licence's text follows it.\n", public_name);
      for (const toml::node& entry : *libraries) {
        const toml::table* row = entry.as_table();
        const opt<std::string> name = row == nullptr ? std::nullopt : row->at_path("name").value<std::string>();
        const opt<std::string> licence = row == nullptr ? std::nullopt : row->at_path("licence").value<std::string>();
        if (!name.has_value() || !licence.has_value()) {
          return fail(std::format("a library in '{}' has no name or no licence", list.string()));
        }
        const std::string when = row->at_path("when").value_or(std::string{ "always" });
        if (when != "always" && when != "profile") {
          return fail(std::format("'{}' in '{}' is carried \"always\" or in a \"profile\" package, not '{}'", *name, list.string(), when));
        }
        /// Tracy is in a game only when its runtime was built with it
        if (when == "profile" && !is_profile_package(settings.config)) {
          continue;
        }

        text += std::format("\n{}\n{}\nlicence: {}\n{}\n\n", kNoticeRule, *name, *licence, kNoticeRule);
        const opt<std::string> file = row->at_path("file").value<std::string>();
        opt<std::string> licence_text = file.has_value() ? read_text(list.parent_path() / *file) : std::nullopt;
        if (!licence_text.has_value()) {
          warn(std::format("the notices name '{}' without its licence's text, which the engine does not have", *name));
          text += "the text of this licence is not with the engine\n";
          continue;
        }
        /// the texts are kept as their libraries wrote them; the one file has one line ending
        std::erase(*licence_text, '\r');
        text += *licence_text;
        if (!text.ends_with('\n')) {
          text += '\n';
        }
      }

      const filepath notices = staging / kNoticesFile;
      return write_text(notices, text) ? true : fail(std::format("could not write '{}'", notices.string()));
    }

    bool compile_run::swap_in() {
      std::error_code ec;
      std::filesystem::remove_all(final_folder, ec);
      if (ec) {
        return fail(std::format("could not replace '{}': {}. is the game running?", final_folder.string(), ec.message()));
      }
      std::filesystem::rename(staging, final_folder, ec);
      if (ec) {
        return fail(std::format("could not move the finished package to '{}': {}", final_folder.string(), ec.message()));
      }
      /// only when nothing else is staged there
      std::filesystem::remove(output / kStagingFolder, ec);
      report.package_root = final_folder;
      return true;
    }

  }  // namespace

  std::string_view compile_stage_label(const compile_stage stage) {
    switch (stage) {
      case compile_stage::CHECKS: return "checking the project";
      case compile_stage::VM: return "building the boot program";
      case compile_stage::SCRIPTS: return "building the scripts";
      case compile_stage::PIPELINES: return "collecting the pipelines";
      case compile_stage::SCENE_ASSETS: return "finding what the scenes use";
      case compile_stage::RUNTIME: return "copying the runtime";
      case compile_stage::ENGINE: return "copying the engine's files";
      case compile_stage::PROJECT: return "copying the project";
      case compile_stage::SCENES: return "writing the scenes";
      case compile_stage::PLUGINS: return "copying the plugins";
      case compile_stage::FINISH: return "finishing the package";
      default: return "working";
    }
  }

  std::string readable_size(const uint64_t bytes) {
    constexpr uint64_t kKilobyte = 1024;
    constexpr uint64_t kMegabyte = kKilobyte * kKilobyte;
    if (bytes < kKilobyte) {
      return std::format("{} bytes", bytes);
    }
    if (bytes < kMegabyte) {
      return std::format("{:.1f} KB", static_cast<double>(bytes) / static_cast<double>(kKilobyte));
    }
    return std::format("{:.1f} MB", static_cast<double>(bytes) / static_cast<double>(kMegabyte));
  }

  opt<engine_sources> locate_engine_sources(const package_config config, ostd::vector<std::string>& errors) {
    PROFILE_SECTION("locate_engine_sources");
    const std::string_view built = package_build_name(config);
    const filepath root = environment_root();
    engine_sources sources = { .root = root };
    if (is_installed_build()) {
      sources.runtime_executable = root / "bin" / package_kind_name(config) / "other_runtime.exe";
      sources.assemblies = root / "dotnet-assemblies";
      sources.dotnet_runtime_config = sources.assemblies / "OtherCsBindings.runtimeconfig.json";
      sources.lua = root / "lua";
    } else {
      sources.runtime_executable = root / "build" / "other-runtime" / built / "other_runtime.exe";
      sources.assemblies = root / "build" / "other-csharp" / built;
      sources.dotnet_runtime_config = root / "other-csharp-interop" / "resources" / "OtherCsBindings.runtimeconfig.json";
      sources.lua = root / "other-lua-interop";
    }

    std::error_code ec;
    if (!std::filesystem::is_regular_file(sources.runtime_executable, ec)) {
      errors.push_back(std::format("there is no {} runtime at '{}'; the engine has to be built as {} before a {} package can be made from it", built,
                                   sources.runtime_executable.string(), built, package_kind_name(config)));
      return std::nullopt;
    }
    return sources;
  }

  opt<package_config> package_config_of_build(const std::string_view build) {
    for (uint8_t at = 0; at < static_cast<uint8_t>(package_config::NUM_CONFIGS); ++at) {
      if (const package_config config = static_cast<package_config>(at); same_word(build, package_build_name(config))) {
        return config;
      }
    }
    return std::nullopt;
  }

  opt<std::string> invalid_public_name_reason(const std::string_view name) {
    if (name.empty()) {
      return "it is empty";
    }
    for (const char c : name) {
      if (static_cast<unsigned char>(c) < 0x20 || std::string_view{ "<>:\"/\\|?*" }.contains(c)) {
        return std::format("a file name cannot hold '{}'", c);
      }
    }
    if (name.back() == '.' || name.back() == ' ' || name.front() == ' ') {
      return "a file name cannot start with a space or end with a space or a dot";
    }

    /// reserved whatever follows the first dot, and in any case
    std::string stem{ name.substr(0, name.find('.')) };
    std::ranges::transform(stem, stem.begin(), [](const unsigned char c) -> char { return static_cast<char>(std::toupper(c)); });
    if (std::ranges::find(kReservedFileNames, stem) != kReservedFileNames.end()) {
      return std::format("'{}' is a name Windows keeps for a device", stem);
    }
    return std::nullopt;
  }

  namespace {

    /// key = written in [table], where written is the value as TOML spells it
    std::string set_toml_value(const std::string_view text, const std::string_view table, const std::string_view key, const std::string_view written) {
      ostd::vector<std::string> lines = split_lines(text);
      const std::string_view ending = line_ending_of(text);
      const std::string entry = std::format("{} = {}", key, written);
      const table_position position = find_in_table(lines, table, key);

      if (position.key.has_value()) {
        /// the line's own indent stays, and the ending of the last line the old value had
        const size_t last = value_end(lines, *position.key);
        const std::string& end_line = lines[last];
        const size_t body_end = end_line.find_last_not_of("\r\n");
        const std::string line_end = body_end == std::string::npos ? end_line : end_line.substr(body_end + 1);
        std::string& line = lines[*position.key];
        const size_t indent = line.find_first_not_of(" \t");
        line = std::format("{}{}{}", line.substr(0, indent), entry, line_end);
        lines.erase(lines.begin() + static_cast<std::ptrdiff_t>(*position.key) + 1, lines.begin() + static_cast<std::ptrdiff_t>(last) + 1);
      } else if (position.header < lines.size()) {
        if (!lines[position.header].ends_with('\n')) {
          lines[position.header] += ending;
        }
        lines.insert(lines.begin() + static_cast<std::ptrdiff_t>(position.header) + 1, std::format("{}{}", entry, ending));
      } else {
        if (!lines.empty() && !lines.back().ends_with('\n')) {
          lines.back() += ending;
        }
        if (!lines.empty()) {
          lines.emplace_back(ending);
        }
        lines.push_back(std::format("[{}]{}", table, ending));
        lines.push_back(std::format("{}{}", entry, ending));
      }
      return joined(lines);
    }

  }  // namespace

  std::string set_toml_string(const std::string_view text, const std::string_view table, const std::string_view key, const std::string_view value) {
    return set_toml_value(text, table, key, toml_string(value));
  }

  std::string set_toml_string_array(const std::string_view text, const std::string_view table, const std::string_view key, const std::span<const std::string> values) {
    std::string written = "[";
    for (const std::string& value : values) {
      written += std::format("{} {}", written.size() == 1 ? "" : ",", toml_string(value));
    }
    written += values.empty() ? "]" : " ]";
    return set_toml_value(text, table, key, written);
  }

  std::string remove_toml_key(const std::string_view text, const std::string_view table, const std::string_view key) {
    ostd::vector<std::string> lines = split_lines(text);
    const table_position position = find_in_table(lines, table, key);
    if (position.key.has_value()) {
      lines.erase(lines.begin() + static_cast<std::ptrdiff_t>(*position.key), lines.begin() + static_cast<std::ptrdiff_t>(value_end(lines, *position.key)) + 1);
    }
    return joined(lines);
  }

  compile_preview preview_project_compile(const command_bus& bus, const filepath& project_file) {
    PROFILE_SECTION("preview_project_compile");
    compile_preview preview;
    const opt<filepath> found = project::find_project_file(project_file);
    const opt<std::string> text = found.has_value() ? read_text(*found) : std::nullopt;
    if (!text.has_value()) {
      preview.problems.push_back(std::format("project file '{}' cannot be read", project_file.string()));
      return preview;
    }
    toml::table table;
    try {
      table = toml::parse(*text);
    } catch (const std::exception& e) {
      preview.problems.push_back(std::format("'{}' is not a project file: {}", found->string(), e.what()));
      return preview;
    }

    std::error_code ec;
    const filepath file = std::filesystem::absolute(*found, ec);
    preview.public_name = default_public_name(table, file.parent_path().filename().string());
    if (const opt<bool> scripts = debug_scripts_named(table.at_path("package.scripts").value_or(std::string{})); scripts.has_value()) {
      preview.scripts_configuration = *scripts ? "debug" : "release";
    }
    if (const toml::array* kept = table.at_path("package.keep").as_array(); kept != nullptr) {
      for (const toml::node& entry : *kept) {
        if (const opt<std::string> pattern = entry.value<std::string>(); pattern.has_value()) {
          preview.keep.push_back(*pattern);
        }
      }
    }

    if (const toml::array* listed = table.at_path("scene-graph.scenes").as_array(); listed != nullptr) {
      for (const toml::node& entry : *listed) {
        if (const toml::table* row = entry.as_table(); row != nullptr) {
          preview.scenes.push_back(row->at_path("name").value_or(std::string{}));
        }
      }
    }
    if (preview.scenes.empty()) {
      preview.problems.push_back("the project has no scenes, so there is nothing for a package to start in");
    }
    preview.starting_scene = table.at_path("scene-graph.starting-scene").value_or(std::string{});
    if (std::ranges::find(preview.scenes, preview.starting_scene) == preview.scenes.end()) {
      preview.starting_scene.clear();
    }

    if (const opt<project_rendering_settings> rendering = read_project_rendering_settings(file); rendering.has_value()) {
      const ostd::vector<filepath> files = project_pipeline_files(*rendering, preview.problems);
      const pipeline_collection collection = collect_pipelines(files);
      preview.problems.append_range(collection.errors);
      for (const collected_pipeline& pipeline : collection.pipelines) {
        preview.pipelines.push_back(pipeline.name);
      }
      /// the project's own choice when it is one of them, or the only one there is
      const std::string named = rendering->main_pipeline.value_or(preview.pipelines.size() == 1 ? preview.pipelines.front() : std::string{});
      preview.main_pipeline = std::ranges::find(preview.pipelines, named) == preview.pipelines.end() ? std::string{} : named;
    }

    diagnostic_engine diagnostics;
    project_program_result program = build_project_program(bus, file, &diagnostics);
    if (!program.success) {
      preview.problems.push_back("the project's VM sources do not build; the errors are in the log");
    }
    preview.vm_sources = std::move(program.sources);
    preview.hooks = std::move(program.hooks);
    if (!preview.problems.empty()) {
      return preview;
    }

    /// what a compile would leave out: the stages a compile decides that with, run with
    ///  nothing copied. what stops them stops a compile too, so it is a problem here
    const compile_settings listing = { .project_file = file, .engine = engine_sources{ .root = environment_root() } };
    compile_run run = { .bus = bus, .settings = listing };
    run.listing_only = true;
    if (run.read_project()) {
      const scoped_project_environment environment(run.engine.root, run.project_name, run.project_folder);
      if (run.read_package_rules() && run.check_scenes() && run.collect_rendering()) {
        run.collect_scene_assets();
        run.collect_input_maps();
        run.vm_sources = preview.vm_sources;
        run.copy_project();
      }
    }
    preview.problems.append_range(run.report.errors);
    if (preview.problems.empty()) {
      preview.left_out = std::move(run.report.left_out);
      preview.left_out_bytes = run.report.left_out_bytes;
    }
    return preview;
  }

  opt<std::string> save_compile_choices(const filepath& project_file, const compile_choices& choices) {
    PROFILE_SECTION("save_compile_choices");
    const opt<filepath> found = project::find_project_file(project_file);
    const opt<std::string> original = found.has_value() ? read_text(*found) : std::nullopt;
    if (!original.has_value()) {
      return std::format("project file '{}' cannot be read", project_file.string());
    }
    toml::table table;
    try {
      table = toml::parse(*original);
    } catch (const std::exception& e) {
      return std::format("'{}' is not a project file: {}", found->string(), e.what());
    }

    std::error_code ec;
    const std::string project_name = std::filesystem::absolute(*found, ec).parent_path().filename().string();
    std::string text = *original;
    /// a name the project already gives by itself is not written down a second time
    if (!choices.public_name.empty() && choices.public_name != default_public_name(table, project_name)) {
      text = set_toml_string(text, "project", "public-name", choices.public_name);
    }
    if (!choices.starting_scene.empty() && choices.starting_scene != table.at_path("scene-graph.starting-scene").value_or(std::string{})) {
      text = set_toml_string(text, "scene-graph", "starting-scene", choices.starting_scene);
    }
    if (!choices.main_pipeline.empty() && choices.main_pipeline != table.at_path("rendering.main-pipeline").value_or(std::string{})) {
      text = set_toml_string(text, "rendering", "main-pipeline", choices.main_pipeline);
    }
    /// the scripts built as the package's kind has them is the file saying nothing
    if (choices.scripts_configuration == kScriptsAsThePackage) {
      if (table.at_path("package.scripts")) {
        text = remove_toml_key(text, "package", "scripts");
      }
    } else if (!choices.scripts_configuration.empty() && choices.scripts_configuration != table.at_path("package.scripts").value_or(std::string{})) {
      text = set_toml_string(text, "package", "scripts", choices.scripts_configuration);
    }

    if (text != *original && !write_text(*found, text)) {
      return std::format("could not write '{}'", found->string());
    }
    return std::nullopt;
  }

  opt<std::string> save_package_keep(const filepath& project_file, const std::span<const std::string> patterns) {
    PROFILE_SECTION("save_package_keep");
    const opt<filepath> found = project::find_project_file(project_file);
    const opt<std::string> original = found.has_value() ? read_text(*found) : std::nullopt;
    if (!original.has_value()) {
      return std::format("project file '{}' cannot be read", project_file.string());
    }
    toml::table table;
    try {
      table = toml::parse(*original);
    } catch (const std::exception& e) {
      return std::format("'{}' is not a project file: {}", found->string(), e.what());
    }
    /// one the file holds already is not looked at: a list with several that cannot be
    ///  used is mended one at a time
    const toml::array* held = table.at_path("package.keep").as_array();
    for (const std::string& pattern : patterns) {
      const bool is_held = held != nullptr && std::ranges::any_of(*held, [&](const toml::node& entry) -> bool { return entry.value<std::string>() == pattern; });
      if (const opt<std::string> reason = invalid_pattern_reason(without_folder_slash(pattern)); reason.has_value() && !is_held) {
        return std::format("the pattern '{}' cannot be used: {}", pattern, *reason);
      }
    }

    std::string text;
    if (patterns.empty()) {
      text = remove_toml_key(*original, "package", "keep");
    } else if (patterns.size() == 1) {
      text = set_toml_string_array(*original, "package", "keep", patterns);
    } else {
      /// one pattern a line, under the key's own indent
      const ostd::vector<std::string> lines = split_lines(*original);
      const table_position position = find_in_table(lines, "package", "keep");
      const std::string_view key_line = position.key.has_value() ? std::string_view{ lines[*position.key] } : std::string_view{};
      const std::string_view indent = key_line.substr(0, std::min(key_line.find_first_not_of(" \t"), key_line.size()));
      const std::string_view ending = line_ending_of(*original);
      std::string written = "[";
      for (const std::string& pattern : patterns) {
        written += std::format("{}{}  {},", ending, indent, toml_string(pattern));
      }
      written += std::format("{}{}]", ending, indent);
      text = set_toml_value(*original, "package", "keep", written);
    }

    if (text != *original && !write_text(*found, text)) {
      return std::format("could not write '{}'", found->string());
    }
    return std::nullopt;
  }

  compile_report compile_project(const command_bus& bus, const compile_settings& settings) {
    PROFILE_SECTION("compile_project");
    compile_run run = { .bus = bus, .settings = settings };

    /// nothing is written until all of this has passed
    if (!run.enter(compile_stage::CHECKS) || !run.read_project()) {
      return run.report;
    }
    const scoped_project_environment environment(run.engine.root, run.project_name, run.project_folder);
    if (!run.read_package_rules() || !run.check_names_and_output() || !run.check_scenes() || !run.check_scripts() || !run.check_plugins()) {
      return run.report;
    }

    std::error_code ec;
    std::filesystem::remove_all(run.staging, ec);
    std::filesystem::create_directories(run.staged_project, ec);
    if (ec) {
      run.fail(std::format("could not make the staging folder '{}': {}", run.staging.string(), ec.message()));
      return run.report;
    }

    bool built = run.enter(compile_stage::VM) && run.build_vm() && run.enter(compile_stage::SCRIPTS) && run.build_scripts() && run.enter(compile_stage::PIPELINES) &&
      run.collect_rendering() && run.enter(compile_stage::SCENE_ASSETS);
    if (built) {
      run.collect_scene_assets();
      run.collect_input_maps();
      /// past the start of the last stage a compile is not stopped: the package is whole by then
      built = run.enter(compile_stage::RUNTIME) && run.copy_runtime() && run.enter(compile_stage::ENGINE) && run.copy_engine() && run.enter(compile_stage::PROJECT) &&
        run.copy_project() && run.enter(compile_stage::SCENES) && run.bake_fonts() && run.write_scenes() && run.enter(compile_stage::PLUGINS) && run.copy_plugins() &&
        run.enter(compile_stage::FINISH) && run.write_project_file() && run.write_runtime_config() && run.write_notices() && run.swap_in();
    }
    if (!built) {
      /// a failed compile leaves nothing half-made behind, and the package that was there stays
      std::filesystem::remove_all(run.staging, ec);
      std::filesystem::remove(run.output / kStagingFolder, ec);
      return run.report;
    }

    run.report.success = true;
    CORE_LOG_INFO("[COMPILE] : packaged '{}' as '{}'", run.project_name, run.report.package_root.string());
    return run.report;
  }

}  // namespace other
