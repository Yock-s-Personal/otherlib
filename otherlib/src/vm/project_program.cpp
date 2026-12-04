/**
 * \file vm/project_program.cpp
 **/
#include "vm/project_program.hpp"

#include <algorithm>
#include <fstream>
#include <sstream>

#include <toml++/toml.hpp>

#include "core/logger.hpp"
#include "core/profiler.hpp"
#include "file/path_helpers.hpp"

#include "project/scene_transitions.hpp"
#include "vm/command_files/ocmd_toolchain.hpp"
#include "vm/command_language/command_lowering.hpp"
#include "vm/device_utils.hpp"
#include "vm/diagnostics/diagnostic_engine.hpp"
#include "vm/opcode.hpp"

namespace other {
  namespace {

    constexpr std::string_view kBootUnitName = "__boot.oasm";
    constexpr std::string_view kSourcesFolder = "assets/vm";
    constexpr std::string_view kBootFileKey = "vm.boot-file";
    constexpr std::string_view kMainFileKey = "vm.main-file";

    opt<std::string> read_text(const filepath& path) {
      std::ifstream file(path, std::ios::binary);
      if (!file.is_open()) {
        return std::nullopt;
      }
      std::ostringstream text;
      text << file.rdbuf();
      return text.str();
    }

    bool is_vm_source(const filepath& path) {
      return path.extension() == ".ocmd" || path.extension() == ".oasm";
    }

    filepath canonical_path(const filepath& path) {
      std::error_code ec;
      const filepath canonical = std::filesystem::weakly_canonical(path, ec);
      return ec ? path : canonical;
    }

    /// the path from the project's folder; a file outside it goes by its file name alone
    std::string source_name(const filepath& path, const filepath& project_folder) {
      std::error_code ec;
      const filepath relative = std::filesystem::relative(path, project_folder, ec);
      const bool inside = !ec && !relative.empty() && *relative.begin() != "..";
      return inside ? relative.generic_string() : path.filename().generic_string();
    }

    bool is_reserved(const std::string_view name) {
      return name.starts_with(kGeneratedNamePrefix);
    }

    bool is_stop(const instruction& instr) {
      return instr.opcode == opcode_stop_device();
    }

    /// the scenes and edges of a project file. empty, with nothing in it, when it cannot be read
    scene_graph_description scene_graph_of(const filepath& project_file) {
      const opt<std::string> text = read_text(project_file);
      if (!text.has_value()) {
        return {};
      }
      try {
        return read_scene_graph(toml::parse(*text)).graph;
      } catch (const std::exception&) {
        return {};
      }
    }

  }  // namespace

  opt<project_vm_settings> read_project_vm_settings(const filepath& project_file) {
    PROFILE_SECTION("read_project_vm_settings");
    const opt<std::string> text = read_text(project_file);
    if (!text.has_value()) {
      CORE_LOG_ERROR("[VM] : project file '{}' does not exist or cannot be read", project_file.string());
      return std::nullopt;
    }

    toml::table table;
    try {
      table = toml::parse(*text);
    } catch (const std::exception& e) {
      CORE_LOG_ERROR("[VM] : '{}' is not a project file: {}", project_file.string(), e.what());
      return std::nullopt;
    }

    const filepath folder = project_file.parent_path();
    project_vm_settings settings = { .project_file = project_file, .sources_folder = folder / kSourcesFolder };
    if (const opt<std::string> boot_file = table.at_path(kBootFileKey).value<std::string>(); boot_file.has_value() && !boot_file->empty()) {
      /// left under the project's folder when it is not found, so the error says where it was looked for
      const asset_path found = resolve_asset_path(*boot_file, project_file);
      settings.boot_file = found.found() ? found.resolved : folder / *boot_file;
    }
    if (const opt<std::string> main_file = table.at_path(kMainFileKey).value<std::string>(); main_file.has_value() && !main_file->empty()) {
      const asset_path found = find_asset_path(*main_file, project_file);
      settings.main_file = found.found() ? found.resolved : folder / *main_file;
    }
    return settings;
  }

  ostd::vector<project_vm_source> collect_project_vm_sources(const project_vm_settings& settings) {
    PROFILE_SECTION("collect_project_vm_sources");
    const filepath project_folder = canonical_path(settings.project_file.parent_path());

    ostd::vector<project_vm_source> sources;
    const auto add = [&sources, &project_folder](const filepath& path) {
      const filepath canonical = canonical_path(path);
      if (std::ranges::find(sources, canonical, &project_vm_source::path) == sources.end()) {
        sources.push_back({ .path = canonical, .name = source_name(canonical, project_folder) });
      }
    };

    /// in a packaged project the key names the linked .obin, which is not a source
    if (settings.boot_file.has_value() && is_vm_source(*settings.boot_file)) {
      add(*settings.boot_file);
    }
    /// a main file may be kept anywhere; a file that is not there is the build's to say
    if (settings.main_file.has_value() && is_vm_source(*settings.main_file) && std::filesystem::exists(*settings.main_file)) {
      add(*settings.main_file);
    }

    std::error_code ec;
    for (std::filesystem::recursive_directory_iterator entry(settings.sources_folder, ec), end; !ec && entry != end; entry.increment(ec)) {
      if (entry->is_regular_file(ec) && is_vm_source(entry->path())) {
        add(entry->path());
      }
    }

    /// name order, so the same project gives the same program however the folder is listed
    std::ranges::sort(sources, {}, &project_vm_source::name);
    return sources;
  }

  /// every hook there is today is called from the generated entry. a new row in the hook table needs
  ///  its caller written before this number goes up, or its handlers are linked and never run
  static_assert(static_cast<size_t>(hook_id::NUM_HOOKS) == 2, "decide what calls the new hook");

  std::string generate_boot_unit(const std::string_view project_load_path, std::span<const project_hook_handler> hooks) {
    const std::string path{ project_load_path };
    const std::string refused = std::format("the project did not start loading: {}", path);

    std::string text = "; generated: the entry of a project's boot program\n/entry: __boot_main\n\n";
    text += "#__boot_project {\n";
    text += std::format("{}\n", command_lowering::text_field("path", path));
    text += std::format("  .path_length : = {}\n", uint64_t{ path.size() } << detail::kTextLengthShift);
    text += std::format("{}\n", command_lowering::text_field("refused", refused));
    text += std::format("  .refused_length : = {}\n", uint64_t{ refused.size() } << detail::kTextLengthShift);
    text += "}\n\n";

    const auto call_handlers = [&text, hooks](const hook_id hook) {
      for (const project_hook_handler& handler : hooks) {
        if (handler.hook == hook) {
          text += std::format("  call {}    ; {}\n", handler.block, handler.unit);
        }
      }
    };

    text += "$__boot_main:\n";
    call_handlers(hook_id::PRE_LOAD);
    /// a text is one value: its length, kept shifted in a field, above its address.
    ///  project.load leaves rflag set when nothing started loading
    text += "  set r0, __boot_project.path\n";
    text += "  set re, [__boot_project.path_length]\n";
    text += "  or r0, re, r0\n";
    text += "  syscall project.load\n";
    text += "  jne __boot_refused\n";
    /// the load runs over many frames, and only a post_load handler has to see it finish. the
    ///  answer cannot change within a frame, so the wait asks once and gives the rest away
    if (std::ranges::any_of(hooks, [](const project_hook_handler& handler) -> bool { return handler.hook == hook_id::POST_LOAD; })) {
      text += "@__boot_wait:\n";
      text += "  syscall core.yield\n";
      text += "  syscall project.loaded\n";
      text += "  mov rf, rflag\n";
      text += "  je __boot_wait\n";
      call_handlers(hook_id::POST_LOAD);
    }
    text += "  stopdev\n";
    /// level 4 is an error. the device then stops with the project still empty, which is what
    ///  a driver takes as a failed boot
    text += "@__boot_refused:\n";
    text += "  set r0, __boot_project.refused\n";
    text += "  set re, [__boot_project.refused_length]\n";
    text += "  or r0, re, r0\n";
    text += "  set r1, 4\n";
    text += "  syscall core.log\n";
    text += "  stopdev\n";
    text += "end\n";
    return text;
  }

  project_program_result build_project_program(const command_bus& bus, const filepath& project_file, diagnostic_engine* diag, const project_program_options& options) {
    OTHER_ASSERT(diag != nullptr, "Diagnostic engine cannot be null");
    PROFILE_SECTION("build_project_program");
    project_program_result result;

    const opt<project_vm_settings> settings = read_project_vm_settings(project_file);
    if (!settings.has_value()) {
      return result;
    }
    if (settings->boot_file.has_value() && !std::filesystem::exists(*settings->boot_file)) {
      CORE_LOG_ERROR("[VM] : the boot file the project names, '{}', does not exist", settings->boot_file->string());
      return result;
    }

    if (settings->main_file.has_value() && (settings->main_file->extension() != ".ocmd" || !std::filesystem::exists(*settings->main_file))) {
      CORE_LOG_ERROR("[VM] : the main file the project names, '{}', {}", settings->main_file->string(),
                     settings->main_file->extension() != ".ocmd" ? "is not a script: a main file is a .ocmd file" : "does not exist");
      return result;
    }

    /// hand-written assembly goes to the compiler as it is; scripts are lowered to assembly first
    ocmd_toolchain toolchain;
    const ostd::vector<project_vm_source> sources = collect_project_vm_sources(*settings);
    if (settings->main_file.has_value()) {
      const auto main_source = std::ranges::find(sources, canonical_path(*settings->main_file), &project_vm_source::path);
      result.main_source = main_source != sources.end() ? main_source->name : std::string{};
    }
    ostd::vector<oasm_source> assembly;
    ostd::vector<command_unit> scripts;
    for (const project_vm_source& source : sources) {
      const opt<std::string> text = read_text(source.path);
      if (!text.has_value()) {
        CORE_LOG_ERROR("[VM] : '{}' cannot be read", source.name);
        return result;
      }
      result.sources.push_back(source.name);
      if (source.path.extension() == ".oasm") {
        assembly.push_back({ .name = source.name, .text = *text });
        continue;
      }

      opt<command_file> file = toolchain.parse_command_source(source.name, *text, diag);
      if (!file.has_value()) {
        CORE_LOG_ERROR("[VM] : '{}' has errors and was not built", source.name);
        return result;
      }
      /// the folder decides what is in a project's build, so 'use' adds nothing; it is checked,
      ///  so a script cannot quietly depend on a file that will not be there
      for (const command_use& use : file->uses) {
        const filepath used = canonical_path(source.path.parent_path() / use.path);
        if (std::ranges::find(sources, used, &project_vm_source::path) == sources.end()) {
          CORE_LOG_ERROR("[VM] : '{}' uses '{}', which is not one of the project's VM sources", source.name, use.path);
          return result;
        }
      }
      scripts.push_back({ .name = source.name, .file = std::move(*file) });
    }

    ostd::vector<command_hook_record> handlers;
    ostd::vector<command_edge_record> edges;
    const size_t assembly_count = assembly.size();
    if (!scripts.empty()) {
      const command_build_options build_options = { .has_entry_unit = false, .name_by_path = true, .strict = options.link.strict, .main_unit = result.main_source };
      ostd::vector<oasm_source> lowered = toolchain.lower_command_units(bus, scripts, diag, build_options, &handlers, &edges);
      if (lowered.empty()) {
        return result;
      }
      assembly.append_range(std::move(lowered));
    }

    /// a scene or an edge a script names is one the project has, or the script does not build:
    ///  a handler of a change that cannot happen would wait without a word
    if (!handlers.empty() || !edges.empty()) {
      const scene_graph_description graph = scene_graph_of(project_file);
      bool names_hold = true;
      const auto refuse = [&names_hold](const std::string_view unit, const source_location& at, const std::string& message) {
        CORE_LOG_ERROR("[VM] : {} line {}: {}", unit, at.line, message);
        names_hold = false;
      };
      for (const command_hook_record& handler : handlers) {
        if (!handler.main && handler.moment != CMD_SCENE_MOMENT_NONE && graph.scene(handler.scene) == nullptr) {
          refuse(handler.unit, handler.at, std::format("the handler 'on {}' is for the scene '{}', and the project has no scene of that name", handler.name, handler.scene));
        }
      }
      for (const command_edge_record& edge : edges) {
        if (graph.scene(edge.from) == nullptr || graph.scene(edge.to) == nullptr) {
          refuse(edge.unit, edge.at, std::format("the edge '\"{}\" |> \"{}\"' names the scene '{}', and the project has no scene of that name", edge.from, edge.to, graph.scene(edge.from) == nullptr ? edge.from : edge.to));
        } else if (graph.transition(edge.from, edge.to) == nullptr) {
          refuse(edge.unit, edge.at, std::format("the project has no way from '{}' to '{}'; its ways are the transitions of [scene-graph] in the project file", edge.from, edge.to));
        }
      }
      if (!names_hold) {
        return result;
      }
    }

    ostd::vector<ocmd_unit> units;
    if (!assembly.empty()) {
      units = toolchain.compile_units(assembly, diag);
      if (units.empty()) {
        return result;
      }
    }

    bool takes_a_reserved_name = false;
    for (const ocmd_unit& unit : units) {
      for (const compiled_code_block& block : unit.program.compiled_blocks) {
        if (is_reserved(block.name)) {
          CORE_LOG_ERROR("[VM] : block '{}' in '{}' has a name kept for the generated boot unit; names may not start with '{}'", block.name, unit.name, kGeneratedNamePrefix);
          takes_a_reserved_name = true;
        }
      }
      for (const compiled_data_section& section : unit.program.compiled_data_sections) {
        if (is_reserved(section.name)) {
          CORE_LOG_ERROR("[VM] : data block '{}' in '{}' has a name kept for the generated boot unit; names may not start with '{}'", section.name, unit.name, kGeneratedNamePrefix);
          takes_a_reserved_name = true;
        }
      }
    }
    if (takes_a_reserved_name) {
      return result;
    }

    /// in hand-written assembly a hook is a block of the hook's name. the first assembly_count
    ///  units are those files; a script's blocks are never named this way
    for (size_t i = 0; i < assembly_count; ++i) {
      for (const compiled_code_block& block : units[i].program.compiled_blocks) {
        const opt<hook_id> hook = get_hook_id(block.name);
        if (!hook.has_value()) {
          continue;
        }
        result.hooks.push_back({ .hook = *hook, .block = block.name, .unit = units[i].name });
        /// the compiler ends every block with a ret, so a hook always can come back; one that
        ///  stops the device on the way takes with it whatever its caller had left to do
        if (std::ranges::any_of(block.artifact.machine_instructions, is_stop)) {
          result.warnings.push_back(std::format("hook '{}' in '{}' stops the device, so nothing after it runs", block.name, units[i].name));
        }
      }
    }
    for (const std::string& warning : result.warnings) {
      CORE_LOG_WARN("[VM] : {}", warning);
    }
    if (options.link.strict && !result.warnings.empty()) {
      CORE_LOG_ERROR("[VM] : the build is strict, so its warnings stop it");
      return result;
    }
    /// what the engine calls by what it is for: a script's functions by their names and a
    ///  block of hand-written assembly by its own, then the handlers, in the order of their files
    for (const command_unit& script : scripts) {
      for (const command_function& function : script.file.functions) {
        result.callables.push_back({ .kind = callable_kind::FUNCTION, .key = function.name, .block = std::format("f_{}", function.name) });
      }
    }
    for (size_t i = 0; i < assembly_count; ++i) {
      for (const compiled_code_block& block : units[i].program.compiled_blocks) {
        /// a hook is the entry's to call, and a name that starts '__' is the compiler's own
        if (get_hook_id(block.name).has_value() || block.name.starts_with("__")) {
          continue;
        }
        if (std::ranges::contains(result.callables, block.name, &callable_request::key)) {
          CORE_LOG_ERROR("[VM] : block '{}' in '{}' has the name of a function of the project's scripts; one of the two needs another name", block.name, units[i].name);
          return result;
        }
        result.callables.push_back({ .kind = callable_kind::FUNCTION, .key = block.name, .block = block.name });
      }
    }
    /// in a script a hook is an 'on' handler. one for a hook of the load is called by the
    ///  generated entry, and one for an engine event or a change of scene by the engine
    for (const command_hook_record& handler : handlers) {
      if (handler.main) {
        result.callables.push_back({ .kind = callable_kind::MAIN, .block = handler.block });
      } else if (handler.moment != CMD_SCENE_MOMENT_NONE) {
        const callable_kind kind = handler.moment == CMD_SCENE_MOMENT_EXIT ? callable_kind::SCENE_EXIT : callable_kind::SCENE_ENTER;
        result.callables.push_back({ .kind = kind, .key = handler.scene, .other = handler.other, .block = handler.block });
      } else if (handler.engine_event) {
        result.callables.push_back({ .kind = callable_kind::EVENT, .key = handler.name, .block = handler.block, .takes = handler.takes, .names = handler.take_names });
      } else if (const opt<hook_id> hook = get_hook_id(handler.name); hook.has_value()) {
        result.hooks.push_back({ .hook = *hook, .block = handler.block, .unit = handler.unit });
      }
    }
    /// several files may each have a handler for one hook; they run in the order of their names
    std::ranges::stable_sort(result.hooks, {}, &project_hook_handler::unit);

    const std::string load_path = options.project_load_path.empty() ? project_file.generic_string() : options.project_load_path;
    result.boot_unit = generate_boot_unit(load_path, result.hooks);
    const oasm_source boot_source = { .name = std::string{ kBootUnitName }, .text = result.boot_unit };
    ostd::vector<ocmd_unit> boot_unit = toolchain.compile_units(std::span{ &boot_source, 1 }, diag);
    if (boot_unit.empty()) {
      return result;
    }
    units.append_range(std::move(boot_unit));

    /// the table is written even when it is empty: it is how a driver knows the program it
    ///  booted from is a project's own
    ocmd_link_options link = options.link;
    link.callables = result.callables;
    obin_build_result linked = toolchain.link_units(bus, units, diag, link);
    result.bytes = std::move(linked.bytes);
    result.success = linked.success;
    return result;
  }

}  // namespace other
