/**
 * \file render/animation_graph_declarations.cpp
 **/
#include "render/animation_graph_declarations.hpp"

#include <fstream>

#include "core/logger.hpp"
#include "core/profiler.hpp"

#include "gpu_resource/material.hpp"

#include "render/pipeline_declarations.hpp"
#include "vm/command_language/command_lexer.hpp"
#include "vm/diagnostics/diagnostic_engine.hpp"

namespace other {
  namespace {

    constexpr std::string_view kGraphKind = "animation-graph";

    /// the words of the two enums of the engine's kinds, in the order the engine has them
    constexpr std::string_view kParameterKinds[] = { "number", "whole", "flag", "trigger" };
    constexpr std::string_view kComparisons[] = { "greater", "less", "equal", "not-equal", "triggered" };
    static_assert(std::size(kParameterKinds) == graph_parameter::TRIGGER + 1 && std::size(kComparisons) == graph_condition::TRIGGERED + 1);

    float number_of(const footprint_node& node, const std::string_view field, const float unsaid) {
      const footprint_field* found = node.field(asset_hash(field));
      if (found == nullptr) {
        return unsaid;
      }
      if (found->value.kind == ASSET_VALUE_DECIMAL) {
        return static_cast<float>(found->value.decimal);
      }
      return found->value.kind == ASSET_VALUE_INTEGER ? static_cast<float>(found->value.integer) : unsaid;
    }

    /// a text, a word or the name of what a field points at: empty when the node has none
    std::string text_of(const footprint_node& node, const std::string_view field) {
      const footprint_field* found = node.field(asset_hash(field));
      const bool is_text = found != nullptr && (found->value.kind == ASSET_VALUE_TEXT || found->value.kind == ASSET_VALUE_WORD);
      return is_text ? found->value.text : std::string{};
    }

    /// where a word is in one of the lists above, or nothing
    opt<uint8_t> place_of(const std::span<const std::string_view> words, const std::string_view word) {
      const auto found = std::ranges::find(words, word);
      return found != words.end() ? opt<uint8_t>{ static_cast<uint8_t>(found - words.begin()) } : std::nullopt;
    }

    graph_clip clip_of(const footprint_node& node) {
      return { .name = text_of(node, "clip"), .path = text_of(node, "file") };
    }

    std::string in_quotes(const std::string_view text) {
      std::string out = "\"";
      for (const char c : text) {
        switch (c) {
          case '\\': out += "\\\\"; break;
          case '"': out += "\\\""; break;
          case '\n': out += "\\n"; break;
          case '\t': out += "\\t"; break;
          default: out += c; break;
        }
      }
      return out + '"';
    }

    /// with a point always, as a material's values are written
    std::string number_text(const float value) {
      return material_value_text(material_value::from(value));
    }

    /// 'clip = "name"' or 'file = "path"', and nothing for a clip that names neither
    std::string clip_text(const graph_clip& clip) {
      return !clip.path.empty() ? std::format("file = {}", in_quotes(clip.path)) : !clip.name.empty() ? std::format("clip = {}", in_quotes(clip.name)) :
                                                                                                        std::string{};
    }

  }  // namespace

  animation_graph_parse_result animation_graph_from_footprint(const footprint_node& footprint, const filepath& source) {
    PROFILE_SECTION("animation_graph_from_footprint");
    animation_graph_parse_result result;
    if (footprint.kind != asset_hash(kGraphKind)) {
      result.error = std::format("the asset '{}' of '{}' is not an animation graph", footprint.name, source.string());
      return result;
    }

    ostd::vector<std::string> wrong;
    animation_graph made;
    made.name = footprint.name.empty() ? source.stem().string() : footprint.name;
    made.entry = text_of(footprint, "entry");

    const uint64_t parameter_kind = asset_hash("parameter");
    const uint64_t state_kind = asset_hash("state");
    const uint64_t transition_kind = asset_hash("transition");
    const uint64_t blend_kind = asset_hash("blend-clip");
    const uint64_t condition_kind = asset_hash("condition");
    for (const footprint_node& part : footprint.parts) {
      if (part.kind == parameter_kind) {
        const std::string word = text_of(part, "type");
        const opt<uint8_t> kind = place_of(kParameterKinds, word);
        if (!kind.has_value()) {
          wrong.push_back(std::format("the parameter '{}' is a '{}', which is no kind of parameter", part.name, word));
          continue;
        }
        made.parameters.push_back({ .name = part.name, .kind = static_cast<graph_parameter::value_kind>(*kind), .starts_at = number_of(part, "starts", 0.f) });
      } else if (part.kind == state_kind) {
        graph_state state = { .name = part.name, .speed = number_of(part, "speed", 1.f), .clip = clip_of(part), .blend_by = text_of(part, "blend-by") };
        if (const footprint_field* looping = part.field(asset_hash("looping")); looping != nullptr && looping->value.kind == ASSET_VALUE_BOOL) {
          state.looping = looping->value.integer != 0;
        }
        for (const footprint_node& blended : part.parts) {
          if (blended.kind == blend_kind) {
            state.blend.push_back({ .clip = clip_of(blended), .at = number_of(blended, "at", 0.f) });
          }
        }
        if (!state.blend_by.empty() && !(state.clip.name.empty() && state.clip.path.empty())) {
          result.warnings.push_back(std::format("animation graph '{}': the state '{}' blends, so the clip it also names is not played", source.string(), state.name));
        }
        if (state.blend_by.empty() && !state.blend.empty()) {
          result.warnings.push_back(std::format("animation graph '{}': the state '{}' has clips to blend and no 'blend-by'; they are not played", source.string(), state.name));
        }
        made.states.push_back(std::move(state));
      } else if (part.kind == transition_kind) {
        graph_transition transition = { .from = text_of(part, "from"), .to = text_of(part, "to"), .exit_time = number_of(part, "exit-time", 0.f), .length = number_of(part, "length", 0.f) };
        for (const footprint_node& asked : part.parts) {
          if (asked.kind != condition_kind) {
            continue;
          }
          const std::string word = text_of(asked, "is");
          const opt<uint8_t> how = place_of(kComparisons, word);
          if (!how.has_value()) {
            wrong.push_back(std::format("a condition on '{}' is '{}', which is no way to hold a parameter against a value", text_of(asked, "parameter"), word));
            continue;
          }
          transition.conditions.push_back({ .parameter = text_of(asked, "parameter"), .how = static_cast<graph_condition::compare>(*how), .value = number_of(asked, "value", 0.f) });
        }
        made.transitions.push_back(std::move(transition));
      }
    }

    wrong.append_range(made.link());
    if (!wrong.empty()) {
      result.error = std::format("the animation graph '{}' of '{}' is not used. {} wrong with it:", made.name, source.string(), wrong.size());
      for (const std::string& line : wrong) {
        result.error += std::format("\n  {}", line);
      }
      return result;
    }
    result.graph = std::move(made);
    return result;
  }

  animation_graph_parse_result read_animation_graph_declarations(const filepath& path) {
    PROFILE_SECTION("read_animation_graph_declarations");
    const opt<ostd::vector<asset_node>> assets = read_declared_assets(path);
    if (!assets.has_value()) {
      return { .error = std::format("failed to read animation graph '{}' as a file of declarations; the errors are in the log", path.string()) };
    }
    const auto declared = std::ranges::find(*assets, std::string{ kGraphKind }, &asset_node::kind);
    if (declared == assets->end()) {
      return { .error = std::format("'{}' declares no animation graph", path.string()) };
    }

    /// through the bytes a linked program carries, as a pipeline and a material are read
    if (const opt<std::string> refusal = asset_footprint_refusal(*declared); refusal.has_value()) {
      return { .error = std::format("animation graph '{}': {}", path.string(), *refusal) };
    }
    const ostd::vector<uint8_t> bytes = asset_footprint(*declared);
    const opt<footprint_node> footprint = read_asset_footprint(bytes);
    OTHER_ASSERT(footprint.has_value(), "A footprint that was just written could not be read: {}", path.string());
    animation_graph_parse_result result = animation_graph_from_footprint(*footprint, path);
    if (result.success()) {
      CORE_LOG_INFO("[RENDERING] : animation graph '{}' read from its declaration in '{}': {} states, {} transitions, a footprint of {} bytes, hash {:016x}", result.graph->name,
                    path.string(), result.graph->states.size(), result.graph->transitions.size(), bytes.size(), asset_hash(std::span<const uint8_t>{ bytes }));
    }
    return result;
  }

  opt<std::string> animation_graph_name_problem(const std::string_view name) {
    /// as the language reads it: one name, which a word the language keeps is not
    diagnostic_engine unheard;
    command_lexer lexer{ name };
    const ostd::vector<command_token> tokens = lexer.tokenize(&unheard);
    const bool is_word = !lexer.failed() && tokens.size() == 2 && tokens.front().type == CMD_TOKEN_NAME && tokens.front().text == name;
    if (is_word) {
      return std::nullopt;
    }
    return std::format("'{}' cannot be a name: a name is one word of letters, digits, '_' and '-' that begins with a letter, and is not a word of the command language.", name);
  }

  std::string animation_graph_declaration_text(const animation_graph& graph) {
    std::string text = std::format("animation-graph {} {{\n", graph.name);
    if (!graph.entry.empty()) {
      text += std::format("  entry = {}\n", graph.entry);
    }

    if (!graph.parameters.empty()) {
      text += "\n";
    }
    for (const graph_parameter& parameter : graph.parameters) {
      text += std::format("  parameter {} {} {}\n", parameter.name, kParameterKinds[parameter.kind], number_text(parameter.starts_at));
    }

    for (const graph_state& state : graph.states) {
      text += std::format("\n  state {} {{\n", state.name);
      if (state.blend_by.empty()) {
        if (const std::string clip = clip_text(state.clip); !clip.empty()) {
          text += std::format("    {}\n", clip);
        }
      }
      if (state.speed != 1.f) {
        text += std::format("    speed = {}\n", number_text(state.speed));
      }
      if (!state.looping) {
        text += "    looping = false\n";
      }
      if (!state.blend_by.empty()) {
        text += std::format("    blend-by = {}\n", state.blend_by);
        for (const graph_blend_clip& blended : state.blend) {
          const std::string clip = clip_text(blended.clip);
          text += std::format("    blend-clip {{ at = {}{}{} }}\n", number_text(blended.at), clip.empty() ? "" : "  ", clip);
        }
      }
      text += "  }\n";
    }

    for (const graph_transition& transition : graph.transitions) {
      text += "\n  transition {\n";
      if (!transition.from.empty()) {
        text += std::format("    from = {}\n", transition.from);
      }
      text += std::format("    to = {}\n", transition.to);
      if (transition.exit_time != 0.f) {
        text += std::format("    exit-time = {}\n", number_text(transition.exit_time));
      }
      if (transition.length != 0.f) {
        text += std::format("    length = {}\n", number_text(transition.length));
      }
      for (const graph_condition& condition : transition.conditions) {
        if (condition.how == graph_condition::TRIGGERED) {
          text += std::format("    condition {{ parameter = {}  is = triggered }}\n", condition.parameter);
        } else {
          text += std::format("    condition {{ parameter = {}  is = {}  value = {} }}\n", condition.parameter, kComparisons[condition.how], number_text(condition.value));
        }
      }
      text += "  }\n";
    }
    return text + "}\n";
  }

  std::string write_animation_graph_file(const filepath& path, const animation_graph& graph) {
    if (const opt<std::string> why = animation_graph_name_problem(graph.name); why.has_value()) {
      return *why;
    }
    for (const graph_parameter& parameter : graph.parameters) {
      if (const opt<std::string> why = animation_graph_name_problem(parameter.name); why.has_value()) {
        return *why;
      }
    }
    for (const graph_state& state : graph.states) {
      if (const opt<std::string> why = animation_graph_name_problem(state.name); why.has_value()) {
        return *why;
      }
    }

    const std::string text = animation_graph_declaration_text(graph);
    std::ofstream file{ path, std::ios::binary | std::ios::trunc };
    if (!file.is_open()) {
      return std::format("'{}' could not be opened to be written.", path.generic_string());
    }
    file << text;
    file.close();
    return file.fail() ? std::format("'{}' could not be written.", path.generic_string()) : std::string{};
  }

}  // namespace other
