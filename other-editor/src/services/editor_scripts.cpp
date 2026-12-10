/**
 * \file services/editor_scripts.cpp
 **/
#include "services/editor_scripts.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>

#include "core/job_system.hpp"
#include "core/logger.hpp"
#include "core/profiler.hpp"

#include "script/scripting_environment.hpp"

#include "tools/project_tool.hpp"

namespace other {

  namespace {

    /// how often the folder is looked at for a file that is new, gone or written
    constexpr double kLookEverySeconds = 1.0;

    std::string lowered(const std::string_view text) {
      std::string out{ text };
      std::ranges::transform(out, out.begin(), [](const unsigned char c) -> char { return static_cast<char>(std::tolower(c)); });
      return out;
    }

    std::string read_text(const filepath& file) {
      std::ifstream in(file, std::ios::binary);
      if (!in.is_open()) {
        return {};
      }
      return std::string{ std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
    }

    /// what a path is written as in a C# project: '&' and the like cannot be in one as they are
    std::string xml_text(const filepath& path) {
      std::string out;
      for (const char c : path.string()) {
        switch (c) {
          case '&': out += "&amp;"; break;
          case '<': out += "&lt;"; break;
          case '>': out += "&gt;"; break;
          case '"': out += "&quot;"; break;
          default: out.push_back(c); break;
        }
      }
      return out;
    }

    ostd::vector<std::string> lines_of(const std::string_view text) {
      ostd::vector<std::string> lines;
      size_t at = 0;
      while (at < text.size()) {
        size_t end = text.find('\n', at);
        if (end == std::string_view::npos) {
          end = text.size();
        }
        std::string_view line = text.substr(at, end - at);
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) {
          line.remove_suffix(1);
        }
        if (!line.empty()) {
          lines.emplace_back(line);
        }
        at = end + 1;
      }
      return lines;
    }

    scripting_environment* scripting() {
      return subsystem<scripting_environment>::inert ? nullptr : subsystem<scripting_environment>::get();
    }

  }  // namespace

  ostd::vector<filepath> editor_scripts::sources_in(const filepath& project_folder) {
    PROFILE_SECTION("editor_scripts::sources_in");
    ostd::vector<filepath> sources;
    if (project_folder.empty()) {
      return sources;
    }
    std::error_code ec;
    const filepath folder = project_folder / kFolder;
    if (!std::filesystem::is_directory(folder, ec)) {
      return sources;
    }
    for (std::filesystem::recursive_directory_iterator entry(folder, ec), end; !ec && entry != end; entry.increment(ec)) {
      std::error_code is_ec;
      if (entry->is_regular_file(is_ec) && lowered(entry->path().extension().string()) == ".cs") {
        sources.push_back(entry->path());
      }
    }
    std::ranges::sort(sources);
    return sources;
  }

  std::string editor_scripts::stamp_of(std::span<const filepath> sources, const filepath& game_assembly) {
    std::string stamp;
    const auto add = [&stamp](const filepath& file) {
      std::error_code size_ec;
      std::error_code time_ec;
      const uintmax_t size = std::filesystem::file_size(file, size_ec);
      const auto written = std::filesystem::last_write_time(file, time_ec);
      stamp += std::format("{}|{}|{}\n", file.generic_string(), size_ec ? 0 : size, time_ec ? 0 : written.time_since_epoch().count());
    };
    for (const filepath& source : sources) {
      add(source);
    }
    if (!game_assembly.empty()) {
      add(game_assembly);
    }
    return stamp;
  }

  std::string editor_scripts::assembly_name(const filepath& game_project) {
    return std::format("{}.Editor", game_project.empty() ? std::string{ "Project" } : game_project.stem().string());
  }

  filepath editor_scripts::project_file(const filepath& project_folder, const std::string_view assembly_name) {
    return project_folder / "obj" / kFolder / std::format("{}.csproj", assembly_name);
  }

  filepath editor_scripts::built_assembly(const filepath& project_folder, const std::string_view assembly_name, const std::string_view configuration) {
    return project_folder / "obj" / kFolder / "bin" / configuration / std::format("{}.dll", assembly_name);
  }

  std::string editor_scripts::project_text(const std::string_view assembly_name, const editor_scripts_engine& engine, const filepath& game_assembly) {
    const auto reference = [](const filepath& to) -> std::string {
      return std::format("    <Reference Include=\"{}\"><HintPath>{}</HintPath><Private>false</Private></Reference>\n", to.stem().string(), xml_text(to));
    };

    std::string text =
      "<Project Sdk=\"Microsoft.NET.Sdk\">\n"
      "  <!-- written by the editor each time it builds this project's editor scripts, which are\n"
      "       the C# files under the project's 'editor' folder: a change made here is lost -->\n"
      "  <PropertyGroup>\n"
      "    <OutputType>Library</OutputType>\n"
      "    <TargetFramework>net9.0</TargetFramework>\n";
    text += std::format("    <AssemblyName>{}</AssemblyName>\n", assembly_name);
    text +=
      "    <RootNamespace></RootNamespace>\n"
      "    <AppendTargetFrameworkToOutputPath>false</AppendTargetFrameworkToOutputPath>\n"
      "    <EnableDefaultCompileItems>false</EnableDefaultCompileItems>\n"
      "  </PropertyGroup>\n"
      "  <ItemGroup>\n";
    /// this file is two folders under the project's root
    text += std::format("    <Compile Include=\"../../{}/**/*.cs\" />\n", kFolder);
    text +=
      "  </ItemGroup>\n"
      "  <ItemGroup>\n";
    text += reference(engine.other_cs);
    text += reference(engine.bindings);
    text += reference(engine.editor_api);
    if (!game_assembly.empty()) {
      text += reference(game_assembly);
    }
    text +=
      "  </ItemGroup>\n"
      "</Project>\n";
    return text;
  }

  bool editor_scripts::leaves_the_folder_out(const std::string_view game_project_text) {
    std::string text = lowered(game_project_text);
    std::ranges::replace(text, '\\', '/');
    /// a project that lists what it compiles has the folder only if it says so
    if (text.find("<enabledefaultcompileitems>false</enabledefaultcompileitems>") != std::string::npos) {
      return true;
    }

    const std::string wanted = std::format("{}/**", kFolder);
    constexpr std::string_view kRemove = "remove=\"";
    for (size_t at = text.find(kRemove); at != std::string::npos; at = text.find(kRemove, at + 1)) {
      const size_t from = at + kRemove.size();
      const size_t to = text.find('"', from);
      if (to == std::string::npos) {
        break;
      }
      /// one Remove takes several, with ';' between them
      std::string_view removed{ text.data() + from, to - from };
      while (!removed.empty()) {
        const size_t cut = removed.find(';');
        std::string_view one = removed.substr(0, cut);
        while (!one.empty() && one.front() == ' ') {
          one.remove_prefix(1);
        }
        if (one.starts_with("./")) {
          one.remove_prefix(2);
        }
        if (one.starts_with(wanted)) {
          return true;
        }
        removed = cut == std::string_view::npos ? std::string_view{} : removed.substr(cut + 1);
      }
    }
    return false;
  }

  void editor_scripts::tick(job_system& jobs, const editor_scripts_project& open, double seconds) {
    if (scripting() == nullptr) {
      return;
    }
    follow(open);

    if (build != nullptr) {
      if (!build->done()) {
        return;
      }
      finish_build();
      return;
    }
    if (followed.folder.empty()) {
      return;
    }

    /// they are written against the project's own assembly, and cannot outlive the one they
    ///  were built against: while it is away they are too
    if (!followed.game_project.empty() && followed.game_assembly.empty()) {
      if (now != status::WAITING) {
        unload();
        built_stamp.clear();
        said.clear();
        now = status::WAITING;
      }
      return;
    }

    since_look += seconds;
    if (!look_now && since_look < kLookEverySeconds) {
      return;
    }
    since_look = 0.0;
    look_now = false;
    look(jobs);
  }

  void editor_scripts::close() {
    unload();
    followed = {};
    built_stamp.clear();
    said.clear();
    now = status::NONE;
  }

  void editor_scripts::follow(const editor_scripts_project& asked) {
    /// the C# project that is written names these from its own folder
    const auto whole = [this](const filepath& path) -> filepath {
      return path.empty() || path.is_absolute() ? path : (built_against.working_folder / path).lexically_normal();
    };
    const editor_scripts_project open = { .folder = whole(asked.folder), .game_project = whole(asked.game_project), .game_assembly = whole(asked.game_assembly) };
    if (open.folder != followed.folder) {
      unload();
      built_stamp.clear();
      said.clear();
      now = status::NONE;
      look_now = true;
    } else if (open.game_assembly != followed.game_assembly) {
      look_now = true;
    }
    followed = open;
  }

  void editor_scripts::look(job_system& jobs) {
    PROFILE_SECTION("editor_scripts::look");
    const ostd::vector<filepath> sources = sources_in(followed.folder);
    if (sources.empty()) {
      if (now != status::NONE) {
        CORE_LOG_INFO("[EDITOR] The project has no editor scripts left: what was built from them is let go.");
        unload();
        said.clear();
        now = status::NONE;
      }
      built_stamp.clear();
      return;
    }

    std::string stamp = stamp_of(sources, followed.game_assembly);
    if (stamp == built_stamp) {
      return;
    }
    built_stamp = std::move(stamp);
    /// the old ones go before the new are built: they may be of a game assembly that is gone
    unload();

    if (!followed.game_project.empty() && !leaves_the_folder_out(read_text(followed.game_project))) {
      fail({ std::format("'{}' compiles every C# file under its folder, the editor scripts too. Add <Compile Remove=\"{}/**\" /> to an ItemGroup of it.",
                         followed.game_project.string(), kFolder) });
      return;
    }

    const std::string name = assembly_name(followed.game_project);
    const filepath project = project_file(followed.folder, name);
    const std::string text = project_text(name, built_against, followed.game_assembly);
    if (read_text(project) != text) {
      std::error_code ec;
      std::filesystem::create_directories(project.parent_path(), ec);
      std::ofstream out(project, std::ios::binary | std::ios::trunc);
      if (!out.is_open()) {
        fail({ std::format("'{}' could not be written, so the editor scripts were not built.", project.string()) });
        return;
      }
      out << text;
    }

    CORE_LOG_INFO("[EDITOR] Building the project's {} editor script(s) into '{}'.", sources.size(), name);
    said.clear();
    now = status::BUILDING;
    building_for = followed.folder;
    building_project = project;
    building_assembly = built_assembly(followed.folder, name, built_against.configuration);
    /// a build that fails leaves the last one's assembly where it was: it must not be taken for this one's
    std::error_code ec;
    std::filesystem::remove(building_assembly, ec);
    build = jobs.submit(
      {
        .name = std::format("Build editor scripts '{}'", project.string()),
        .priority = job::priority::LOW,
        .thread_affinity = job::affinity::BLOCKING_THREAD,
      },
      /// a process started off the main thread, and no managed code. what it made is read
      ///  from the disk when it is done: nothing here is shared with it
      [project]() { project_tool::build_project(project); });
    if (build == nullptr) {
      fail({ "The build of the editor scripts could not be started." });
    }
  }

  void editor_scripts::finish_build() {
    PROFILE_SECTION("editor_scripts::finish_build");
    build = nullptr;
    /// another project was opened while it ran, or this one closed
    if (building_for != followed.folder) {
      look_now = true;
      return;
    }

    ostd::vector<std::string> errors = lines_of(project_tool::read_build_log(building_project));
    std::error_code ec;
    if (errors.empty() && !std::filesystem::is_regular_file(building_assembly, ec)) {
      errors.push_back(std::format("The build wrote no '{}'.", building_assembly.string()));
    }
    if (!errors.empty()) {
      fail(std::move(errors));
      return;
    }
    /// the game's assembly went away while this was built against it: built again when it is back
    if (!followed.game_project.empty() && followed.game_assembly.empty()) {
      built_stamp.clear();
      now = status::WAITING;
      return;
    }

    scripting_environment* env = scripting();
    loaded = env != nullptr ? env->load_dotnet_module(building_assembly.string()) : nullptr;
    if (loaded == nullptr) {
      fail({ std::format("'{}' was built and could not be loaded.", building_assembly.string()) });
      return;
    }
    /// the editor's code, as its own windows are: not a type a scene's object is given
    loaded->driver_module = true;
    now = status::LOADED;
    CORE_LOG_INFO("[EDITOR] The project's editor scripts are loaded from '{}'.", building_assembly.string());
    /// a file written while it was built is seen at once
    look_now = true;
  }

  void editor_scripts::unload() {
    if (loaded == nullptr) {
      return;
    }
    if (scripting_environment* env = scripting(); env != nullptr) {
      env->unload_dotnet_module(loaded);
    }
    loaded = nullptr;
  }

  void editor_scripts::fail(ostd::vector<std::string> why) {
    said = std::move(why);
    now = status::FAILED;
    CORE_LOG_ERROR("[EDITOR] The project's editor scripts were not built, and none are loaded:");
    for (const std::string& line : said) {
      CORE_LOG_ERROR("[EDITOR]   {}", line);
    }
  }

}  // namespace other
