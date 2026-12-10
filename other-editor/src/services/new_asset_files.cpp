/**
 * \file services/new_asset_files.cpp
 **/
#include "services/new_asset_files.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>

#include "core/profiler.hpp"
#include "file/path_helpers.hpp"

#include "project/pipeline_collector.hpp"
#include "render/animation_graph_declarations.hpp"

#include "cli/tools/create_project.hpp"

namespace other {

  namespace {

    constexpr std::string_view kPipelineKind = "pipeline";

    std::string read_text(const filepath& file) {
      std::ifstream in(file, std::ios::binary);
      if (!in.is_open()) {
        return {};
      }
      return std::string{ std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
    }

    bool write_text(const filepath& path, const std::string_view text) {
      std::ofstream file(path, std::ios::binary | std::ios::trunc);
      if (!file.is_open()) {
        return false;
      }
      file.write(text.data(), static_cast<std::streamsize>(text.size()));
      return file.good();
    }

    std::string cs_behavior_text(const std::string_view class_name) {
      return std::format("using Other;\n\npublic class {} : SceneBehavior\n{{\n  protected override void OnStart()\n  {{\n  }}\n\n  protected override void OnUpdate()\n  {{\n  }}\n}}\n", class_name);
    }

    std::string lua_behavior_text(const std::string_view class_name) {
      return std::format("local {0} = Other.Behavior()\n\nfunction {0}:OnStart()\nend\n\nfunction {0}:OnUpdate(delta)\nend\n\nreturn {0}\n", class_name);
    }

    std::string input_map_text(const std::string_view name) {
      return std::format(
        "# what a player does, by name, and what does it. a script asks for an action by its name\n"
        "input-map {} {{\n"
        "  context play {{\n"
        "    active = true\n"
        "    action jump {{ key = SPACE }}\n"
        "  }}\n"
        "}}\n",
        name);
    }

    /// the engine's pipeline under another name: the first line that begins with the kind
    ///  is the one that names it, what is inside it being written further in
    opt<std::string> renamed_pipeline_text(const std::string_view original, const std::string_view name) {
      size_t line_start = 0;
      while (line_start < original.size()) {
        const size_t line_end = std::min(original.find('\n', line_start), original.size());
        const std::string_view line = original.substr(line_start, line_end - line_start);
        if (line.starts_with(kPipelineKind) && line.size() > kPipelineKind.size() && line[kPipelineKind.size()] == ' ') {
          const size_t name_start = line_start + kPipelineKind.size() + 1;
          const size_t name_end = original.find_first_of(" \t{\r\n", name_start);
          if (name_end == std::string_view::npos || name_end == name_start) {
            return std::nullopt;
          }
          return std::format("{}{}{}", original.substr(0, name_start), name, original.substr(name_end));
        }
        line_start = line_end + 1;
      }
      return std::nullopt;
    }

    new_asset_text behavior_text(const std::string_view name, std::string (*written_for)(std::string_view)) {
      const std::string class_name = class_name_of(name);
      if (class_name.empty()) {
        return { .refusal = std::format("A behavior's class is named for its file, and '{}' has no letter to begin one with.", name) };
      }
      return { .text = written_for(class_name) };
    }

    /// a map and a pipeline are named in the file by one word of the command language,
    ///  which is the rule an animation graph's name is held to. text is none when the
    ///  engine's own file, which a new one is a copy of, was not read
    new_asset_text declaration_text(const std::string_view name, opt<std::string> text) {
      if (opt<std::string> why = animation_graph_name_problem(name); why.has_value()) {
        return { .refusal = std::move(*why) };
      }
      if (!text.has_value()) {
        return { .refusal = "The engine's own pipeline, which a new one is a copy of, could not be read." };
      }
      return { .text = std::move(*text) };
    }

  }  // namespace

  std::string class_name_of(const std::string_view name) {
    std::string out;
    bool begins_word = true;
    for (const char c : name) {
      const unsigned char u = static_cast<unsigned char>(c);
      if (u >= 0x80 || std::isalnum(u) == 0) {
        begins_word = true;
        continue;
      }
      /// a class does not begin with a digit: one before any letter is left out
      if (out.empty() && std::isdigit(u) != 0) {
        continue;
      }
      out += begins_word ? static_cast<char>(std::toupper(u)) : c;
      begins_word = false;
    }
    return out;
  }

  namespace {

    /// both functions, each doing nothing, with what each is given said beside it
    constexpr std::string_view kSurfaceShaderText = R"(// {0}: a material's own shader. a material names it in its file: surface = "{0}.surface"
//
// a 'uniform' line is a number or a picture of the shader's own. a material gives a
// number with 'set name value' and a picture with 'map name "file"'; what it leaves
// unsaid is what the line gives it here. OE_time is the seconds that have passed.
uniform float strength = 1.0;

// once a vertex, before the object's pose and its place. v.position and v.normal are in
// the model's own space; v.uv; v.own is four numbers carried to surface as at.own.
// oe_model_matrix() is where the object is
void vertex(inout oe_vertex v) {{
}}

// once a pixel. at is the point: at.position and at.normal in the world, at.uv, at.tint
// (the object's), at.own, at.front, at.tangent, at.eye (the way to the eye) and
// at.depth_behind (how far behind a see-through surface the solid scene is). s is the
// surface as the material makes it without this shader, to change: s.color, s.alpha,
// s.normal (the world's), s.roughness, s.metalness, s.emission, s.occlusion, s.lit
// (false: it takes no light), s.shadowed, and s.mirror (how much it mirrors what is
// round it: a see-through surface's, and one's with a light function). a see-through
// surface may bend what is behind it with s.bend and colour it with s.through
void surface(in oe_point at, inout oe_surface s) {{
  s.color *= strength;
}}

// how one light is sent to the eye, asked once for each lamp and for the sun. without
// it the engine's own answer is used, which is oe_light_default(s, l). l.direction is
// the way to the light and l.eye the way to the eye, l.color the light as it arrives,
// l.reach how much of it the shadows let through (0 to 1), l.sun whether it is the sun
// vec3 light(in oe_point at, in oe_surface s, in oe_light l) {{
//   return oe_light_default(s, l);
// }}
)";

  }  // namespace

  new_asset_text new_asset_file_text(const new_asset_file kind, const std::string_view name, const std::string_view default_pipeline) {
    switch (kind) {
      case new_asset_file::SCENE: return { .text = cli::starter_scene_text(name) };
      case new_asset_file::CS_BEHAVIOR: return behavior_text(name, cs_behavior_text);
      case new_asset_file::LUA_BEHAVIOR: return behavior_text(name, lua_behavior_text);
      case new_asset_file::COMMAND_SCRIPT: return { .text = std::format("# {}: a script of the command language\n", name) };
      case new_asset_file::DECLARATIONS: return { .text = std::format("# {}: declarations of the command language\n", name) };
      case new_asset_file::INPUT_MAP: return declaration_text(name, input_map_text(name));
      case new_asset_file::RENDER_PIPELINE: return declaration_text(name, renamed_pipeline_text(default_pipeline, name));
      case new_asset_file::SURFACE_SHADER: return { .text = std::format(kSurfaceShaderText, name) };
      default: return { .refusal = "That is not a kind of file the editor makes." };
    }
  }

  std::string write_new_asset_file(const new_asset_file kind, const filepath& file) {
    PROFILE_SECTION("write_new_asset_file");
    std::error_code ec;
    if (std::filesystem::exists(file, ec)) {
      return std::format("There is a '{}' there already.", file.filename().string());
    }
    std::string default_pipeline;
    if (kind == new_asset_file::RENDER_PIPELINE) {
      const asset_path engine_pipeline = find_asset_path(kDefaultProjectPipeline);
      default_pipeline = engine_pipeline.found() ? read_text(engine_pipeline.resolved) : std::string{};
    }
    const new_asset_text made = new_asset_file_text(kind, file.stem().string(), default_pipeline);
    if (!made.refusal.empty()) {
      return made.refusal;
    }
    if (!write_text(file, made.text)) {
      return std::format("The file '{}' cannot be written.", file.generic_string());
    }
    return {};
  }

}  // namespace other
