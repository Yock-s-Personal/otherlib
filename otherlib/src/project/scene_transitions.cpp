/**
 * \file project/scene_transitions.cpp
 **/
#include "project/scene_transitions.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <sstream>

#include "core/profiler.hpp"

namespace other {
  namespace {

    constexpr std::array<transition_function::language, 3> kLanguages = {
      transition_function::language::DOTNET,
      transition_function::language::LUA,
      transition_function::language::OCMD,
    };

    /// a list of functions as a row writes it: [ { lua = "fade_out" }, { dotnet = "Game.Levels.Begin" } ]
    ostd::vector<transition_function> read_functions(const toml::node* listed, const std::string_view where, ostd::vector<std::string>& problems) {
      ostd::vector<transition_function> functions;
      if (listed == nullptr) {
        return functions;
      }
      const toml::array* rows = listed->as_array();
      if (rows == nullptr) {
        problems.push_back(std::format("{} is not a list of functions and is not read", where));
        return functions;
      }

      for (const toml::node& row : *rows) {
        const toml::table* written = row.as_table();
        opt<transition_function> read;
        size_t keys = 0;
        if (written != nullptr) {
          for (const transition_function::language language : kLanguages) {
            const opt<std::string> name = (*written)[transition_language_key(language)].value<std::string>();
            if (name.has_value() && !name->empty()) {
              read = transition_function{ .written_in = language, .name = *name };
              ++keys;
            }
          }
        }
        if (written == nullptr || keys != 1 || written->size() != 1) {
          problems.push_back(std::format("a function of {} is left out: each is one name under dotnet, lua or ocmd, as in {{ lua = \"fade_out\" }}", where));
          continue;
        }
        functions.push_back(std::move(*read));
      }
      return functions;
    }

    void add_edge_once(scene_graph_description& graph, const std::string& from, const std::string& to) {
      if (graph.transition(from, to) == nullptr) {
        graph.transitions.push_back({ .from = from, .to = to });
      }
    }

    /// the rows of the older `graph`: a scene with the scenes that lead to it and that it
    ///  leads to. each edge was written twice, once from each end
    void read_older_graph(const toml::node_view<const toml::node> rows, scene_graph_reading& reading) {
      const toml::array* listed = rows.as_array();
      if (listed == nullptr) {
        reading.problems.push_back("'graph' is not a list and is not read");
        return;
      }

      const auto known = [&reading](const std::string& name) -> bool {
        if (reading.graph.scene(name) != nullptr) {
          return true;
        }
        reading.problems.push_back(std::format("'graph' names the scene '{}', which the project does not have: that edge is left out", name));
        return false;
      };
      for (const toml::node& row : *listed) {
        const toml::table* written = row.as_table();
        const opt<std::string> name = written != nullptr ? (*written)["name"].value<std::string>() : std::nullopt;
        if (!name.has_value() || !known(*name)) {
          continue;
        }
        if (const toml::array* outgoing = (*written)["outgoing"].as_array(); outgoing != nullptr) {
          for (const toml::node& to : *outgoing) {
            if (const opt<std::string> to_name = to.value<std::string>(); to_name.has_value() && known(*to_name) && *to_name != *name) {
              add_edge_once(reading.graph, *name, *to_name);
            }
          }
        }
        if (const toml::array* incoming = (*written)["incoming"].as_array(); incoming != nullptr) {
          for (const toml::node& from : *incoming) {
            if (const opt<std::string> from_name = from.value<std::string>(); from_name.has_value() && known(*from_name) && *from_name != *name) {
              add_edge_once(reading.graph, *from_name, *name);
            }
          }
        }
      }
    }

    void read_transitions(const toml::node_view<const toml::node> rows, scene_graph_reading& reading) {
      const toml::array* listed = rows.as_array();
      if (listed == nullptr) {
        reading.problems.push_back("'transitions' is not a list: the project has no way from one scene to another");
        return;
      }

      for (const toml::node& row : *listed) {
        const toml::table* written = row.as_table();
        const opt<std::string> from = written != nullptr ? (*written)["from"].value<std::string>() : std::nullopt;
        const opt<std::string> to = written != nullptr ? (*written)["to"].value<std::string>() : std::nullopt;
        if (!from.has_value() || !to.has_value()) {
          reading.problems.push_back("a transition is left out: each names the scene it is 'from' and the scene it leads 'to'");
          continue;
        }

        const std::string edge = std::format("the transition from '{}' to '{}'", *from, *to);
        if (reading.graph.scene(*from) == nullptr || reading.graph.scene(*to) == nullptr) {
          const std::string& missing = reading.graph.scene(*from) == nullptr ? *from : *to;
          reading.problems.push_back(std::format("{} is left out: the project has no scene '{}'", edge, missing));
          continue;
        }
        if (*from == *to) {
          reading.problems.push_back(std::format("{} is left out: a scene does not lead to itself", edge));
          continue;
        }
        if (reading.graph.transition(*from, *to) != nullptr) {
          reading.problems.push_back(std::format("{} is written twice: the second is left out", edge));
          continue;
        }

        scene_transition transition = { .from = *from, .to = *to };
        transition.on_exit = read_functions(written->get("on-exit"), std::format("'on-exit' of {}", edge), reading.problems);
        transition.on_enter = read_functions(written->get("on-enter"), std::format("'on-enter' of {}", edge), reading.problems);
        if (const toml::node* load = written->get("load"); load != nullptr) {
          const std::string when = load->value_or(std::string{});
          if (when == "with-scene") {
            transition.load_when_asked = false;
          } else if (when != "when-asked") {
            reading.problems.push_back(std::format("'load' of {} is neither \"with-scene\" nor \"when-asked\": it is read as \"when-asked\"", edge));
          }
        }
        reading.graph.transitions.push_back(std::move(transition));
      }
    }

    std::string toml_text(const std::string_view text) {
      std::string out = "\"";
      for (const char c : text) {
        switch (c) {
          case '\\': out += "\\\\"; break;
          case '"': out += "\\\""; break;
          case '\n': out += "\\n"; break;
          case '\r': out += "\\r"; break;
          case '\t': out += "\\t"; break;
          default:
            if (static_cast<unsigned char>(c) < 0x20) {
              out += std::format("\\u{:04X}", static_cast<unsigned char>(c));
            } else {
              out += c;
            }
            break;
        }
      }
      out += "\"";
      return out;
    }

    /// ", on-exit = [ { lua = "a" }, { dotnet = "b" } ]", or nothing for no functions
    std::string functions_text(const std::string_view key, const ostd::vector<transition_function>& functions) {
      if (functions.empty()) {
        return {};
      }
      std::string text = std::format(", {} = [ ", key);
      for (size_t i = 0; i < functions.size(); ++i) {
        text += std::format("{}{{ {} = {} }}", i == 0 ? "" : ", ", transition_language_key(functions[i].written_in), toml_text(functions[i].name));
      }
      text += " ]";
      return text;
    }

    std::string json_of(const toml::node& node) {
      std::ostringstream text;
      text << toml::json_formatter{ node };
      return text.str();
    }

    /// where the [scene-graph] table is in a project file's text: from the start of its
    ///  header line to the start of the next table's, less the blank lines and comments
    ///  that stand before that table. both npos when the file has no such table
    struct table_extent {
      size_t begin = std::string_view::npos;
      size_t end = std::string_view::npos;
    };

    table_extent scene_graph_extent(const std::string_view text) {
      table_extent extent;
      /// how deep in brackets, and inside which kind of text, as a value may run over lines
      int32_t depth = 0;
      enum class inside : uint8_t { NOTHING,
                                    BASIC,
                                    LITERAL,
                                    BASIC_LINES,
                                    LITERAL_LINES } in = inside::NOTHING;
      /// the end of the last line of the table that holds something: blank lines and
      ///  comments after it belong to what follows
      size_t last_content_end = std::string_view::npos;

      size_t at = 0;
      while (at < text.size()) {
        const size_t line_end = std::min(text.find('\n', at), text.size());
        const std::string_view line = text.substr(at, line_end - at);
        const size_t first = line.find_first_not_of(" \t\r");
        const bool holds_something = first != std::string_view::npos && (line[first] != '#' || in != inside::NOTHING || depth > 0);

        if (depth == 0 && in == inside::NOTHING && first != std::string_view::npos && line[first] == '[') {
          /// a table's header. one of the table's own tables is part of it
          std::string_view header = line.substr(first);
          header = header.substr(0, std::min(header.find('#'), header.size()));
          while (!header.empty() && (header.back() == ' ' || header.back() == '\t' || header.back() == '\r')) {
            header.remove_suffix(1);
          }
          const bool the_table = header == "[scene-graph]";
          const bool one_of_its_own = header.starts_with("[scene-graph.") || header.starts_with("[[scene-graph.");
          if (extent.begin != std::string_view::npos && !one_of_its_own) {
            extent.end = last_content_end;
            return extent;
          }
          if (the_table && extent.begin == std::string_view::npos) {
            extent.begin = at;
          }
          if (extent.begin != std::string_view::npos) {
            last_content_end = std::min(line_end + 1, text.size());
          }
          at = line_end + 1;
          continue;
        }

        for (size_t i = 0; i < line.size(); ++i) {
          const char c = line[i];
          const std::string_view rest = line.substr(i);
          switch (in) {
            case inside::NOTHING:
              if (c == '#') {
                i = line.size();
              } else if (rest.starts_with("\"\"\"")) {
                in = inside::BASIC_LINES;
                i += 2;
              } else if (rest.starts_with("'''")) {
                in = inside::LITERAL_LINES;
                i += 2;
              } else if (c == '"') {
                in = inside::BASIC;
              } else if (c == '\'') {
                in = inside::LITERAL;
              } else if (c == '[' || c == '{') {
                ++depth;
              } else if (c == ']' || c == '}') {
                --depth;
              }
              break;

            case inside::BASIC:
              if (c == '\\') {
                ++i;
              } else if (c == '"') {
                in = inside::NOTHING;
              }
              break;

            case inside::LITERAL:
              if (c == '\'') {
                in = inside::NOTHING;
              }
              break;

            case inside::BASIC_LINES:
              if (c == '\\') {
                ++i;
              } else if (rest.starts_with("\"\"\"")) {
                in = inside::NOTHING;
                i += 2;
              }
              break;

            case inside::LITERAL_LINES:
              if (rest.starts_with("'''")) {
                in = inside::NOTHING;
                i += 2;
              }
              break;

            default: break;
          }
        }
        /// a text of one line ends with its line, whatever it held
        if (in == inside::BASIC || in == inside::LITERAL) {
          in = inside::NOTHING;
        }

        if (extent.begin != std::string_view::npos && holds_something) {
          last_content_end = std::min(line_end + 1, text.size());
        }
        at = line_end + 1;
      }

      if (extent.begin != std::string_view::npos) {
        extent.end = last_content_end;
      }
      return extent;
    }

  }  // namespace

  std::string_view transition_language_key(transition_function::language written_in) {
    switch (written_in) {
      case transition_function::language::DOTNET: return "dotnet";
      case transition_function::language::LUA: return "lua";
      case transition_function::language::OCMD: return "ocmd";
      default: return "lua";
    }
  }

  const project_scene_row* scene_graph_description::scene(const std::string_view name) const {
    const auto found = std::ranges::find(scenes, name, &project_scene_row::name);
    return found != scenes.end() ? &*found : nullptr;
  }

  const scene_transition* scene_graph_description::transition(const std::string_view from, const std::string_view to) const {
    const auto found = std::ranges::find_if(transitions, [from, to](const scene_transition& edge) -> bool {
      return edge.from == from && edge.to == to;
    });
    return found != transitions.end() ? &*found : nullptr;
  }

  ostd::vector<std::string> scene_graph_description::leads_to(const std::string_view from) const {
    ostd::vector<std::string> neighbours;
    for (const scene_transition& edge : transitions) {
      if (edge.from == from) {
        neighbours.push_back(edge.to);
      }
    }
    return neighbours;
  }

  std::string_view scene_load_state_name(scene_load_state state) {
    switch (state) {
      case scene_load_state::NOT_LOADED: return "not-loaded";
      case scene_load_state::LOADING: return "loading";
      case scene_load_state::LOADED: return "loaded";
      case scene_load_state::UNLOADING: return "unloading";
      case scene_load_state::FAILED: return "failed";
      default: return "unknown";
    }
  }

  ostd::vector<std::string> scenes_wanted(const scene_graph_description& graph, const std::string_view active, std::span<const std::string> asked) {
    ostd::vector<std::string> wanted;
    if (graph.scene(active) == nullptr) {
      return wanted;
    }
    for (const project_scene_row& row : graph.scenes) {
      if (row.name == active) {
        wanted.push_back(row.name);
        continue;
      }
      const scene_transition* edge = graph.transition(active, row.name);
      if (edge != nullptr && (!edge->load_when_asked || std::ranges::contains(asked, row.name))) {
        wanted.push_back(row.name);
      }
    }
    return wanted;
  }

  scene_graph_reading read_scene_graph(const toml::table& project_file) {
    PROFILE_SECTION("read_scene_graph");
    scene_graph_reading reading;

    if (const toml::array* rows = project_file.at_path("scene-graph.scenes").as_array(); rows != nullptr) {
      for (const toml::node& row : *rows) {
        const toml::table* written = row.as_table();
        const opt<std::string> name = written != nullptr ? (*written)["name"].value<std::string>() : std::nullopt;
        const opt<std::string> path = written != nullptr ? (*written)["path"].value<std::string>() : std::nullopt;
        if (!name.has_value() || !path.has_value() || name->empty()) {
          reading.problems.push_back("a scene is left out: each has a 'name' and a 'path'");
          continue;
        }
        if (reading.graph.scene(*name) != nullptr) {
          reading.problems.push_back(std::format("the scene '{}' is listed twice: the second is left out", *name));
          continue;
        }

        project_scene_row scene = { .name = *name, .path = *path };
        scene.on_exit = read_functions(written->get("on-exit"), std::format("'on-exit' of the scene '{}'", *name), reading.problems);
        scene.on_enter = read_functions(written->get("on-enter"), std::format("'on-enter' of the scene '{}'", *name), reading.problems);
        reading.graph.scenes.push_back(std::move(scene));
      }
    }

    const toml::node_view<const toml::node> transitions = project_file.at_path("scene-graph.transitions");
    const toml::node_view<const toml::node> older = project_file.at_path("scene-graph.graph");
    if (transitions) {
      read_transitions(transitions, reading);
      if (older) {
        reading.notes.push_back("the project file has both 'transitions' and the older 'graph': 'transitions' is what is read");
      }
    } else if (older) {
      read_older_graph(older, reading);
    }

    reading.graph.starting_scene = project_file.at_path("scene-graph.starting-scene").value_or(std::string{});
    if (!reading.graph.starting_scene.empty() && reading.graph.scene(reading.graph.starting_scene) == nullptr) {
      reading.problems.push_back(std::format("the starting scene '{}' is not one of the project's scenes", reading.graph.starting_scene));
    }
    return reading;
  }

  std::string scene_change_refusal(scene_change_answer answer, const std::string_view from, const std::string_view to) {
    switch (answer) {
      case scene_change_answer::ACCEPTED: return "it was not refused";
      case scene_change_answer::NOTHING_TO_LEAVE: return "no scene of a project is the active one";
      case scene_change_answer::NO_SUCH_SCENE: return std::format("the project has no scene '{}'", to);
      case scene_change_answer::ALREADY_THERE: return std::format("'{}' is the scene that is active", to);
      case scene_change_answer::NO_EDGE: return std::format("there is no way from '{}' to '{}' in the project's scene graph", from, to);
      case scene_change_answer::ANOTHER_WAITING: return "a change that was asked for has not happened yet";
      default: return "it was refused";
    }
  }

  scene_change_plan plan_scene_change(const scene_graph_description& graph, const std::string_view from, const std::string_view to) {
    scene_change_plan plan = { .from = std::string{ from }, .to = std::string{ to } };
    const project_scene_row* left = graph.scene(from);
    const project_scene_row* entered = graph.scene(to);
    if (left == nullptr) {
      plan.answer = scene_change_answer::NOTHING_TO_LEAVE;
      return plan;
    }
    if (entered == nullptr) {
      plan.answer = scene_change_answer::NO_SUCH_SCENE;
      return plan;
    }
    if (from == to) {
      plan.answer = scene_change_answer::ALREADY_THERE;
      return plan;
    }
    const scene_transition* edge = graph.transition(from, to);
    if (edge == nullptr) {
      plan.answer = scene_change_answer::NO_EDGE;
      return plan;
    }

    plan.answer = scene_change_answer::ACCEPTED;
    plan.on_exit = left->on_exit;
    plan.scene_exits = left->on_exit.size();
    plan.edge_enters = edge->on_enter.size();
    plan.on_exit.insert(plan.on_exit.end(), edge->on_exit.begin(), edge->on_exit.end());
    plan.on_enter = edge->on_enter;
    plan.on_enter.insert(plan.on_enter.end(), entered->on_enter.begin(), entered->on_enter.end());
    return plan;
  }

  std::string scene_graph_text(const scene_graph_description& graph, const std::string_view line_end) {
    std::string text = std::format("[scene-graph]{}", line_end);
    if (!graph.starting_scene.empty()) {
      text += std::format("starting-scene = {}{}", toml_text(graph.starting_scene), line_end);
    }

    text += std::format("scenes = [{}", line_end);
    for (const project_scene_row& scene : graph.scenes) {
      text += std::format("  {{ name = {}, path = {}{}{} }},{}", toml_text(scene.name), toml_text(scene.path), functions_text("on-exit", scene.on_exit), functions_text("on-enter", scene.on_enter), line_end);
    }
    text += std::format("]{}", line_end);

    text += std::format("transitions = [{}", line_end);
    for (const scene_transition& edge : graph.transitions) {
      text += std::format("  {{ from = {}, to = {}{}{}{} }},{}", toml_text(edge.from), toml_text(edge.to), functions_text("on-exit", edge.on_exit), functions_text("on-enter", edge.on_enter),
                          edge.load_when_asked ? "" : ", load = \"with-scene\"", line_end);
    }
    text += std::format("]{}", line_end);
    return text;
  }

  opt<std::string> write_scene_graph(const std::string_view project_file_text, const scene_graph_description& graph) {
    PROFILE_SECTION("write_scene_graph");
    toml::table before;
    try {
      before = toml::parse(project_file_text);
    } catch (const std::exception&) {
      return std::nullopt;
    }

    const std::string_view line_end = project_file_text.contains("\r\n") ? "\r\n" : "\n";
    const std::string table = scene_graph_text(graph, line_end);
    const table_extent extent = scene_graph_extent(project_file_text);

    std::string written;
    if (extent.begin == std::string_view::npos) {
      written = std::string{ project_file_text };
      if (!written.empty() && !written.ends_with('\n')) {
        written += line_end;
      }
      if (!written.empty()) {
        written += line_end;
      }
      written += table;
    } else {
      written = std::string{ project_file_text.substr(0, extent.begin) };
      written += table;
      written += project_file_text.substr(extent.end);
    }

    /// what was written is read back before it is given out: the table has to be what was
    ///  asked for, and every other table what it was
    toml::table after;
    try {
      after = toml::parse(written);
    } catch (const std::exception&) {
      return std::nullopt;
    }
    const scene_graph_reading read_back = read_scene_graph(after);
    if (!read_back.problems.empty() || !(read_back.graph == graph)) {
      return std::nullopt;
    }
    for (const auto& [key, value] : before) {
      if (key.str() == "scene-graph") {
        continue;
      }
      const toml::node* kept = after.get(key.str());
      if (kept == nullptr || json_of(*kept) != json_of(value)) {
        return std::nullopt;
      }
    }
    for (const auto& [key, value] : after) {
      if (key.str() != "scene-graph" && before.get(key.str()) == nullptr) {
        return std::nullopt;
      }
    }
    return written;
  }

}  // namespace other
