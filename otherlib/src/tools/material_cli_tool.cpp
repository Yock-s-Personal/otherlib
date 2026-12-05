/**
 * \file tools/material_cli_tool.cpp
 */
#include "tools/material_cli_tool.hpp"

#include "core/profiler.hpp"
#include "file/path_helpers.hpp"

#include "gpu_resource/material.hpp"
#include "renderer/material_layout.hpp"

#include "render/pipeline_declarations.hpp"
#include "tools/scene_cli_tool.hpp"

namespace other {
  namespace cli {
    namespace {

      constexpr std::string_view kUsage =
        "usage: oecli material <command> <input> [options]\n"
        "\n"
        "commands:\n"
        "  info <input.oass>                        read a material and print its params/textures\n"
        "  check <input.oass> -p <pipeline.oass>    dry-run the material against a pipeline's material layout\n"
        "\n"
        "options:\n"
        "  -p, --pipeline <path>   render pipeline whose material layout to pack against";

      struct parsed_arguments {
        std::string command = "";
        filepath input = "";
        opt<filepath> pipeline = std::nullopt;
        opt<std::string> error = std::nullopt;
      };

      /// same loop as the scene tool's, with -p/--pipeline in place of -o/--out
      parsed_arguments parse_arguments(std::span<const std::string> args) {
        parsed_arguments parsed = {};
        if (args.empty()) {
          parsed.error = "missing command";
          return parsed;
        }
        parsed.command = args[0];

        for (size_t i = 1; i < args.size(); ++i) {
          const std::string& arg = args[i];
          if (arg == "-p" || arg == "--pipeline") {
            if (i + 1 >= args.size()) {
              parsed.error = std::format("'{}' expects a path argument", arg);
              return parsed;
            }
            parsed.pipeline = filepath(args[++i]);
          } else if (!arg.empty() && arg.front() == '-') {
            parsed.error = std::format("unknown option '{}'", arg);
            return parsed;
          } else if (parsed.input.empty()) {
            parsed.input = filepath(arg);
          } else {
            parsed.error = std::format("unexpected argument '{}'", arg);
            return parsed;
          }
        }

        if (parsed.input.empty()) {
          parsed.error = "missing input file";
        }
        return parsed;
      }

      std::string_view kind_name(material_value::kind kind) {
        switch (kind) {
          case material_value::kind::F32: return "float";
          case material_value::kind::VEC2: return "vec2";
          case material_value::kind::VEC3: return "vec3";
          case material_value::kind::VEC4: return "vec4";
          case material_value::kind::I32: return "int";
          case material_value::kind::B32: return "bool";
          default: return "?";
        }
      }

      std::string format_value(const material_value& v) {
        switch (v.value_kind) {
          case material_value::kind::F32: return std::format("{}", v.data.x);
          case material_value::kind::VEC2: return std::format("[{}, {}]", v.data.x, v.data.y);
          case material_value::kind::VEC3: return std::format("[{}, {}, {}]", v.data.x, v.data.y, v.data.z);
          case material_value::kind::VEC4: return std::format("[{}, {}, {}, {}]", v.data.x, v.data.y, v.data.z, v.data.w);
          case material_value::kind::I32:
          case material_value::kind::B32: {
            int32_t i = 0;  /// ints/bools are bit-cast into data.x (material.hpp)
            std::memcpy(&i, &v.data.x, sizeof(i));
            return v.value_kind == material_value::kind::I32 ? std::format("{}", i) : (i != 0 ? "true" : "false");
          }
          default: return "?";
        }
      }

      ostd::vector<std::pair<std::string, material_value>> sorted_params(const material& mat) {
        ostd::vector<std::pair<std::string, material_value>> out;
        for (const auto& [hash, value] : mat.params) {
          const auto name_it = mat.param_names.find(hash);
          out.emplace_back(name_it != mat.param_names.end() ? name_it->second : std::format("{:#018x}", hash), value);
        }
        std::ranges::sort(out, {}, &std::pair<std::string, material_value>::first);
        return out;
      }

      ostd::vector<std::pair<std::string, std::string>> sorted_textures(const material& mat) {
        ostd::vector<std::pair<std::string, std::string>> out;
        for (const auto& [hash, path] : mat.texture_paths) {
          const auto name_it = mat.texture_names.find(hash);
          out.emplace_back(name_it != mat.texture_names.end() ? name_it->second : std::format("{:#018x}", hash), path);
        }
        std::ranges::sort(out, {}, &std::pair<std::string, std::string>::first);
        return out;
      }

      tool_result info(tool_context& ctx, const filepath& input) {
        PROFILE_SECTION("material_tool::info");
        material_parse_result parsed = read_material_file(input);
        for (const std::string& warning : parsed.warnings) {
          ctx.print("warning: {}", warning);
        }
        if (!parsed.success()) {
          return tool_result::error(parsed.error);
        }

        const material& mat = *parsed.mat;
        ctx.print("material '{}'", mat.name);
        ctx.print("  params: {}", mat.params.size());
        for (const auto& [name, value] : sorted_params(mat)) {
          ctx.print("    {}: {} {}", name, kind_name(value.value_kind), format_value(value));
        }
        ctx.print("  textures: {}", mat.texture_paths.size());
        for (const auto& [name, path] : sorted_textures(mat)) {
          ctx.print("    {}: {}", name, path.empty() ? "(none)" : std::format("'{}'", path));
        }
        return tool_result::ok();
      }

      tool_result check(tool_context& ctx, const filepath& input, const filepath& pipeline_path) {
        PROFILE_SECTION("material_tool::check");
        material_parse_result parsed = read_material_file(input);
        for (const std::string& warning : parsed.warnings) {
          ctx.print("warning: {}", warning);
        }
        if (!parsed.success()) {
          return tool_result::error(parsed.error);
        }
        material& mat = *parsed.mat;
        size_t warning_count = parsed.warnings.size();

        if (pipeline_path.extension() == ".toml") {
          return tool_result::error(std::format("'{}' is a pipeline written as TOML, which is no longer read: write it as a file of declarations (.oass)", pipeline_path.string()));
        }
        /// the engine's own reader, so the layout is the one the renderer packs against
        const opt<pipeline_definition> pipeline = read_pipeline_declarations(pipeline_path);
        if (!pipeline.has_value()) {
          return tool_result::error(std::format("'{}' is not a pipeline the renderer can take; why is in the log", pipeline_path.string()));
        }
        if (!pipeline->materials.has_value()) {
          return tool_result::ok(std::format("'{}' declares no material layout - it draws without materials, so '{}' would be ignored",
                                             pipeline_path.filename().string(), mat.name));
        }
        const material_layout& layout = *pipeline->materials;

        ctx.print("material '{}' vs pipeline '{}'", mat.name, pipeline_path.filename().string());
        ctx.print("  layout: {} params, {} texture slots, element size {} bytes, capacity {}",
                  layout.params.size(), layout.texture_slots.size(), layout.element_size, layout.instance_capacity);

        /// the exact pack the renderer runs per draw (render_pipeline::fill_material_slice),
        ///  with the warning callback collecting instead of logging
        ostd::vector<uint8_t> blob;
        blob.resize(layout.element_size);
        ostd::vector<std::pair<std::string, std::string>> pack_warnings;
        layout.pack(&mat, std::span(blob), [&pack_warnings](std::string_view param, std::string_view reason) {
          pack_warnings.emplace_back(std::string{ param }, std::string{ reason });
        });

        ctx.print("  packed values:");
        for (const material_layout::param& p : layout.params) {
          const auto it = mat.params.find(p.name_hash);
          const bool from_material = it != mat.params.end() && it->second.value_kind == p.kind;
          const material_value& effective = from_material ? it->second : p.default_value;
          ctx.print("    +{:<3} {} {} = {}  ({})", p.offset, kind_name(p.kind), p.name, format_value(effective),
                    from_material ? "material" : "layout default");
        }
        for (const auto& [param, reason] : pack_warnings) {
          ctx.print("  warning: param '{}': {}", param, reason);
        }
        warning_count += pack_warnings.size();

        ctx.print("  texture slots:");
        for (const material_layout::texture_slot& slot : layout.texture_slots) {
          const auto it = mat.texture_paths.find(slot.name_hash);
          if (it == mat.texture_paths.end() || it->second.empty()) {
            /// unset slots bind 1x1 stand-ins (render_pipeline.cpp): flat normal for the
            ///  slot literally named "normal", white for everything else
            ctx.print("    {} (unit {}, {}): unset -> {} fallback", slot.name, slot.unit, slot.uniform,
                      slot.name == "normal" ? "flat-normal" : "white");
            continue;
          }
          /// same resolution the asset resolver uses for a material's texture edges
          const filepath abs = resolve_relative(std::filesystem::absolute(input), it->second);
          const bool exists = std::filesystem::exists(abs);
          ctx.print("    {} (unit {}, {}): '{}'{}", slot.name, slot.unit, slot.uniform, it->second, exists ? "" : "  [MISSING]");
          if (!exists) {
            ctx.print("  warning: texture '{}' resolves to '{}' which does not exist", it->second, abs.string());
            ++warning_count;
          }
        }

        for (const auto& [hash, path] : mat.texture_paths) {
          if (path.empty()) {
            continue;
          }
          const bool known = std::ranges::find(layout.texture_slots, hash, &material_layout::texture_slot::name_hash) != layout.texture_slots.end();
          if (!known) {
            const auto name_it = mat.texture_names.find(hash);
            ctx.print("  warning: texture slot '{}' is not declared by the pipeline's layout; ignored",
                      name_it != mat.texture_names.end() ? name_it->second : std::format("{:#018x}", hash));
            ++warning_count;
          }
        }

        if (warning_count == 0) {
          return tool_result::ok(std::format("ok: '{}' packs cleanly against '{}'", mat.name, pipeline_path.filename().string()));
        }
        return tool_result::ok(std::format("{} warning(s) - the material still renders; mismatched params fall back to layout defaults", warning_count));
      }

    }  // namespace

    std::string_view material_tool::usage() const {
      return kUsage;
    }

    tool_result material_tool::execute(tool_context& ctx, std::span<const std::string> args) {
      PROFILE_SECTION("material_tool::execute");
      ensure_cli_runtime();

      parsed_arguments parsed = parse_arguments(args);
      if (parsed.error.has_value()) {
        return tool_result::error(std::format("{}\n{}", *parsed.error, kUsage));
      }

      if (!parsed.input.is_absolute()) {
        parsed.input = ctx.working_directory / parsed.input;
      }
      if (parsed.pipeline.has_value() && !parsed.pipeline->is_absolute()) {
        parsed.pipeline = ctx.working_directory / *parsed.pipeline;
      }

      if (!std::filesystem::exists(parsed.input)) {
        return tool_result::error(std::format("input file '{}' does not exist", parsed.input.string()));
      }

      if (parsed.command == "info") {
        if (parsed.pipeline.has_value()) {
          return tool_result::error(std::format("'info' takes no --pipeline\n{}", kUsage));
        }
        return info(ctx, parsed.input);
      }
      if (parsed.command == "check") {
        if (!parsed.pipeline.has_value()) {
          return tool_result::error(std::format("'check' needs -p/--pipeline\n{}", kUsage));
        }
        if (!std::filesystem::exists(*parsed.pipeline)) {
          return tool_result::error(std::format("pipeline file '{}' does not exist", parsed.pipeline->string()));
        }
        return check(ctx, parsed.input, *parsed.pipeline);
      }
      return tool_result::error(std::format("unknown command '{}'\n{}", parsed.command, kUsage));
    }

  }  // namespace cli
}  // namespace other