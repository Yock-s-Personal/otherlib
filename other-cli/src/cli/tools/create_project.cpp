/**
 * \file cli/tools/create_project.cpp
 **/
#include "cli/tools/create_project.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <utility>
#include <vector>

#include "core/profiler.hpp"

namespace other {
  namespace cli {
    namespace {

      constexpr std::string_view kCreateUsage =
        R"(usage: create <name> [options...]

  Creates a new project directory <name> containing the project file, a project
  runtime script, a starter scene, and (when an environment is found) a C# script
  project referencing the environment's assemblies.

  <name> must start with a letter and may contain letters, digits, '-' and '_'.

  options:
    -d, --dir <path>        parent directory for the project (default: working directory)
    -a, --author <name>     author written into the project metadata (default: N/A)
        --description <d>   description written into the project metadata (default: N/A)
        --env-root <path>   explicit Other Environment root to wire the C# project against)";

      constexpr std::string_view kProjectFileTemplate =
        R"__([project]
metadata = [
  { key = "name", value = "${project-name}" },
  { key = "description", value = "${project-description}" },
  { key = "author", value = "${project-author}" },
  { key = "version", value = "0.0.0" }
]

[filesystem]
working-directory = "${project-name}"

[scripting]
lua-files = [ "${project-name}/${project-name}.lua" ]
${cs-project-line}
[scene-graph]
starting-scene = "main"
scenes = [
  { name = "main", path = "${project-name}/assets/scenes/main.oscn" }
]
graph = [
  { name = "main", incoming = [], outgoing = [] }
]
)__";

      /// a project's paths are written from the folder that holds its folder: the environment
      ///  finds them from there or from the project's own folder
      constexpr std::string_view kCsProjectLine = "cs_project = \"${project-name}/${csproj-name}.csproj\"\n";

      constexpr std::string_view kProjectRcTemplate =
        R"__(--- ${project-name} runtime configuration; runs when the environment loads the project
print("[${project-name}] project loaded")
)__";

      constexpr std::string_view kStarterSceneTemplate =
        R"__(## default scene for ${project-name}
[scene]
name = "${project-name}"

[[objects]]
id = 1
name = "Camera"
tags = [ "main-camera" ]
[objects.components.transform]
local_position = [ 0.0, 1.0, 4.5 ]
local_scale = [ 1.0, 1.0, 1.0 ]
local_rotation_quat = [ 0.0, 0.0, 0.0, 0.0 ]
[objects.components.transform.local_basis]
i = [ 0.0, 0.0, 1.0 ]
j = [ 0.0, 1.0, 0.0 ]
k = [ -1.0, 0.0, 0.0 ]
[objects.components.camera]
[objects.components.camera.camera]
position = [ 0.0, 1.0, 4.5 ]
euler_angles = [ 0.0, 0.0, 0.0 ]
world_up = [ 0.0, 1.0, 0.0 ]
defocus_angle = 0.0
focus_dist = 10.0
image_width = 2.0
aspect_ratio = 0.85179853
samples_per_pixel = 100
max_bounce_depth = 50
fov = 90.0
sensitivity = 10.0
constrain_pitch = true
[objects.components.camera.camera.basis]
i = [ -1.0, 0.0, 0.0 ]
j = [ 0.0, 1.0, 0.0 ]
k = [ 0.0, 0.0, -1.0 ]

## the scene's sun and sky, as the environment has them when a scene says nothing: here to
## be selected and changed. where the Sun object is does not matter, only its light's direction
[[objects]]
id = 2
name = "Sun"
tags = [ "sun" ]
[objects.components.transform]
local_position = [ 0.0, 6.0, 0.0 ]
local_scale = [ 1.0, 1.0, 1.0 ]
local_rotation_quat = [ 0.0, 0.0, 0.0, 0.0 ]
[objects.components.transform.local_basis]
i = [ 0.0, 0.0, 1.0 ]
j = [ 0.0, 1.0, 0.0 ]
k = [ -1.0, 0.0, 0.0 ]
[objects.components.direction-light]
[objects.components.direction-light.light]
direction = [ 0.36, 0.82, 0.45 ]
color = [ 1.0, 0.95, 0.86, 1.0 ]
intensity = 1.6
[objects.components.sky]
zenith_color = [ 0.2, 0.38, 0.72 ]
horizon_color = [ 0.72, 0.8, 0.88 ]
ground_color = [ 0.3, 0.28, 0.26 ]
sun_size = 1.1459156
)__";

      constexpr std::string_view kCsprojTemplate =
        R"__(<Project Sdk="Microsoft.NET.Sdk">
  <PropertyGroup>
    <OutputType>Library</OutputType>
    <TargetFramework>net9.0</TargetFramework>
    <RootNamespace></RootNamespace>
    <AppendTargetFrameworkToOutputPath>false</AppendTargetFrameworkToOutputPath>
  </PropertyGroup>
  <ItemGroup>
    <!-- the C# files under 'editor' are the project's editor scripts: the editor builds them
         into an assembly of their own, and a game has none of them -->
    <Compile Remove="editor/**" />
  </ItemGroup>
  <ItemGroup Condition="'$(Configuration)' == 'Debug'">
    <Reference Include="OtherCs">
      <HintPath>${othercs-debug}</HintPath>
    </Reference>
  </ItemGroup>
  <ItemGroup Condition="'$(Configuration)' == 'Release'">
    <Reference Include="OtherCs">
      <HintPath>${othercs-release}</HintPath>
    </Reference>
  </ItemGroup>
</Project>
)__";

      using template_variables = std::vector<std::pair<std::string_view, std::string>>;

      /// replaces every ${key} occurrence, in variable order, so a variable's value may
      ///  itself contain later variables (kCsProjectLine relies on this)
      std::string apply_template(std::string_view template_text, const template_variables& variables) {
        std::string result{ template_text };
        for (const auto& [key, value] : variables) {
          const std::string tag = std::format("${{{}}}", key);
          size_t pos = 0;
          while ((pos = result.find(tag, pos)) != std::string::npos) {
            result.replace(pos, tag.size(), value);
            pos += value.size();
          }
        }
        return result;
      }

      bool is_valid_project_name(std::string_view name) {
        if (name.empty() || std::isalpha(static_cast<unsigned char>(name[0])) == 0) {
          return false;
        }
        return std::ranges::all_of(name, [](char c) {
          return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '-' || c == '_';
        });
      }

      /// "my-game" -> "MyGame", matching the TestProject/SpaceSim csproj naming
      std::string pascal_case(std::string_view name) {
        std::string result = "";
        bool upper_next = true;
        for (const char c : name) {
          if (c == '-' || c == '_') {
            upper_next = true;
            continue;
          }
          result.push_back(upper_next ? static_cast<char>(std::toupper(static_cast<unsigned char>(c))) : c);
          upper_next = false;
        }
        return result;
      }

      /// the OtherCs reference is written relative to the project directory so a project
      ///  that travels with its environment (a clone of the source tree, a project inside
      ///  an installed sdk) builds on any machine; a different drive has no relative form
      ///  and keeps the absolute path
      std::string othercs_hint_path(const filepath& project_dir, const filepath& assembly) {
        const filepath relative = assembly.lexically_normal().lexically_relative(project_dir);
        return relative.empty() ? assembly.string() : relative.string();
      }

      std::string escape_toml_string(std::string_view text) {
        std::string escaped = "";
        for (const char c : text) {
          if (c == '\\' || c == '"') {
            escaped.push_back('\\');
          }
          escaped.push_back(c);
        }
        return escaped;
      }

      bool write_text_file(const filepath& path, std::string_view contents, std::string& error) {
        /// binary mode keeps the generated files LF-only
        std::ofstream file(path, std::ios::binary);
        if (!file.is_open()) {
          error = std::format("failed to open '{}' for writing", path.string());
          return false;
        }
        file.write(contents.data(), static_cast<std::streamsize>(contents.size()));
        if (!file.good()) {
          error = std::format("failed while writing '{}'", path.string());
          return false;
        }
        return true;
      }

    }  // namespace

    std::string_view create_project_tool::usage() const {
      return kCreateUsage;
    }

    tool_result create_project_tool::execute(tool_context& ctx, std::span<const std::string> args) {
      PROFILE_SECTION("create_project_tool::execute");
      std::string project_name = "";
      opt<filepath> destination = std::nullopt;
      std::string author = "N/A";
      std::string description = "N/A";

      for (size_t i = 0; i < args.size(); ++i) {
        const std::string& arg = args[i];
        auto flag_value = [&args, &i]() -> opt<std::string> {
          if (i + 1 >= args.size()) {
            return std::nullopt;
          }
          return args[++i];
        };

        if (arg == "--dir" || arg == "-d") {
          opt<std::string> value = flag_value();
          if (!value.has_value()) {
            return tool_result::error(std::format("'{}' requires a path value", arg));
          }
          destination = filepath(value.value());
        } else if (arg == "--author" || arg == "-a") {
          opt<std::string> value = flag_value();
          if (!value.has_value()) {
            return tool_result::error(std::format("'{}' requires a value", arg));
          }
          author = value.value();
        } else if (arg == "--description") {
          opt<std::string> value = flag_value();
          if (!value.has_value()) {
            return tool_result::error(std::format("'{}' requires a value", arg));
          }
          description = value.value();
        } else if (arg == "--env-root") {
          opt<std::string> value = flag_value();
          if (!value.has_value()) {
            return tool_result::error(std::format("'{}' requires a path value", arg));
          }
          ctx.env = locate_environment(filepath(value.value()));
          if (!ctx.env.found) {
            return tool_result::error(std::format("'{}' is not an Other Environment root", value.value()));
          }
        } else if (arg.starts_with("-")) {
          return tool_result::error(std::format("unknown option '{}'\n{}", arg, kCreateUsage));
        } else if (project_name.empty()) {
          project_name = arg;
        } else {
          return tool_result::error(std::format("unexpected argument '{}'\n{}", arg, kCreateUsage));
        }
      }

      if (project_name.empty()) {
        return tool_result::error(std::format("no project name given\n{}", kCreateUsage));
      }

      filepath base_dir = destination.value_or(ctx.working_directory);
      if (base_dir.is_relative()) {
        base_dir = ctx.working_directory / base_dir;
      }

      const new_project_result made = create_project({ .name = project_name, .directory = base_dir, .author = author, .description = description }, ctx.env);
      if (made.error.has_value()) {
        return tool_result::error(*made.error);
      }
      for (const filepath& file : made.created) {
        ctx.print("  created {}", file.string());
      }
      if (!made.with_cs_project) {
        ctx.print("  note: no Other Environment found, skipped the C# script project");
        ctx.print("        (set OTHER_ENVIRONMENT_ROOT or pass --env-root, then re-create to wire scripts)");
      }
      return tool_result::ok(std::format("created project '{}'\nopen it with: oecli open \"{}\"", project_name, made.project_file.string()));
    }

    std::string starter_scene_text(const std::string_view scene_name) {
      return apply_template(kStarterSceneTemplate, { { "project-name", std::string{ scene_name } } });
    }

    new_project_result create_project(const new_project& request, const environment_paths& env) {
      PROFILE_SECTION("cli::create_project");
      const std::string& project_name = request.name;
      if (!is_valid_project_name(project_name)) {
        return { .error = std::format("invalid project name '{}' (must start with a letter; letters, digits, '-', '_' only)", project_name) };
      }
      if (request.directory.empty()) {
        return { .error = "no folder was given to make the project in" };
      }

      const filepath base_dir = request.directory.lexically_normal();
      const filepath project_dir = base_dir / project_name;
      if (std::filesystem::exists(project_dir)) {
        return { .error = std::format("'{}' already exists", project_dir.string()) };
      }

      const bool with_cs_project = env.found;
      const std::string csproj_name = pascal_case(project_name);
      const std::string& description = request.description;
      const std::string& author = request.author;

      template_variables variables = {
        { "cs-project-line", with_cs_project ? std::string{ kCsProjectLine } : std::string{} },
        { "project-name", project_name },
        { "project-description", escape_toml_string(description) },
        { "project-author", escape_toml_string(author) },
        { "csproj-name", csproj_name },
        { "othercs-debug", othercs_hint_path(project_dir, env.othercs_assembly("Debug")) },
        { "othercs-release", othercs_hint_path(project_dir, env.othercs_assembly("Release")) },
      };

      struct generated_file {
        filepath path;
        std::string contents;
      };
      std::vector<generated_file> files = {
        { project_dir / std::format("{}.toml", project_name), apply_template(kProjectFileTemplate, variables) },
        { project_dir / std::format("{}.lua", project_name), apply_template(kProjectRcTemplate, variables) },
        { project_dir / "assets" / "scenes" / "main.oscn", apply_template(kStarterSceneTemplate, variables) },
      };
      if (with_cs_project) {
        files.push_back({ project_dir / std::format("{}.csproj", csproj_name), apply_template(kCsprojTemplate, variables) });
      }

      /// the project directory did not exist before this call, so on any failure the
      ///  half-created tree is removed wholesale
      auto fail_and_cleanup = [&project_dir](std::string error) -> new_project_result {
        std::error_code ec;
        std::filesystem::remove_all(project_dir, ec);
        return { .error = std::move(error) };
      };

      std::error_code ec;
      for (const filepath& dir : { project_dir, project_dir / "assets" / "scenes", project_dir / "src" }) {
        std::filesystem::create_directories(dir, ec);
        if (ec) {
          return fail_and_cleanup(std::format("failed to create directory '{}': {}", dir.string(), ec.message()));
        }
      }

      new_project_result made = { .project_file = files[0].path, .with_cs_project = with_cs_project };
      for (const generated_file& file : files) {
        std::string error = "";
        if (!write_text_file(file.path, file.contents, error)) {
          return fail_and_cleanup(std::move(error));
        }
        made.created.push_back(file.path);
      }
      return made;
    }

  }  // namespace cli
}  // namespace other
