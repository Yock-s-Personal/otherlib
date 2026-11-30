/**
 * \file services/scene_graph_edits.cpp
 **/
#include "services/scene_graph_edits.hpp"

#include <algorithm>
#include <filesystem>
#include <format>

namespace other {
  namespace {

    scene_graph_edit refused(std::string why) {
      return { .graph = std::nullopt, .refusal = std::move(why) };
    }

    scene_graph_edit made(scene_graph_description graph) {
      return { .graph = std::move(graph), .refusal = "" };
    }

    ostd::vector<scene_transition>::iterator edge_of(scene_graph_description& graph, const std::string_view from, const std::string_view to) {
      return std::ranges::find_if(graph.transitions, [&](const scene_transition& edge) -> bool { return edge.from == from && edge.to == to; });
    }

    /// the list a place names in a description that may be changed, or why there is none
    ostd::vector<transition_function>* list_of(scene_graph_description& graph, const function_list_place& place, std::string& why_not) {
      if (place.leads_to.empty()) {
        const auto row = std::ranges::find(graph.scenes, place.scene, &project_scene_row::name);
        if (row == graph.scenes.end()) {
          why_not = std::format("The project has no scene '{}'.", place.scene);
          return nullptr;
        }
        return place.on_enter ? &row->on_enter : &row->on_exit;
      }

      const auto edge = edge_of(graph, place.scene, place.leads_to);
      if (edge == graph.transitions.end()) {
        why_not = std::format("There is no way from '{}' to '{}'.", place.scene, place.leads_to);
        return nullptr;
      }
      return place.on_enter ? &edge->on_enter : &edge->on_exit;
    }

    /// why a scene cannot be called that. none when it can
    opt<std::string> name_problem(const std::string_view name) {
      if (name.empty()) {
        return "A scene has to have a name.";
      }
      if (name.front() == ' ' || name.back() == ' ') {
        return "A scene's name does not begin or end with a space.";
      }
      if (std::ranges::any_of(name, [](const char c) -> bool { return static_cast<unsigned char>(c) < 0x20; })) {
        return "A scene's name is one line of text.";
      }
      return std::nullopt;
    }

    /// a file's name without its folders and its ending, which is what the engine knows
    ///  a scene by
    std::string stem_of(const std::string_view path) {
      return std::filesystem::path{ path }.filename().stem().generic_string();
    }

    opt<std::string> function_problem(const transition_function& function) {
      if (function.name.empty() || function.name.find_first_not_of(" \t") == std::string::npos) {
        return "A function has to have a name.";
      }
      if (std::ranges::any_of(function.name, [](const char c) -> bool { return static_cast<unsigned char>(c) < 0x20; })) {
        return "A function's name is one line of text.";
      }
      return std::nullopt;
    }

  }  // namespace

  scene_graph_edit add_transition(const scene_graph_description& graph, const std::string_view from, const std::string_view to) {
    if (graph.scene(from) == nullptr || graph.scene(to) == nullptr) {
      return refused(std::format("The project has no scene '{}'.", graph.scene(from) == nullptr ? from : to));
    }
    if (from == to) {
      return refused("A scene does not lead to itself.");
    }
    if (graph.transition(from, to) != nullptr) {
      return refused(std::format("There is a way from '{}' to '{}' already.", from, to));
    }

    scene_graph_description after = graph;
    after.transitions.push_back({ .from = std::string{ from }, .to = std::string{ to } });
    return made(std::move(after));
  }

  scene_graph_edit remove_transition(const scene_graph_description& graph, const std::string_view from, const std::string_view to) {
    scene_graph_description after = graph;
    const auto edge = edge_of(after, from, to);
    if (edge == after.transitions.end()) {
      return refused(std::format("There is no way from '{}' to '{}'.", from, to));
    }
    after.transitions.erase(edge);
    return made(std::move(after));
  }

  scene_graph_edit set_load_when_asked(const scene_graph_description& graph, const std::string_view from, const std::string_view to, bool when_asked) {
    scene_graph_description after = graph;
    const auto edge = edge_of(after, from, to);
    if (edge == after.transitions.end()) {
      return refused(std::format("There is no way from '{}' to '{}'.", from, to));
    }
    edge->load_when_asked = when_asked;
    return made(std::move(after));
  }

  scene_graph_edit set_starting_scene(const scene_graph_description& graph, const std::string_view name) {
    if (graph.scene(name) == nullptr) {
      return refused(std::format("The project has no scene '{}'.", name));
    }
    scene_graph_description after = graph;
    after.starting_scene = name;
    return made(std::move(after));
  }

  scene_graph_edit rename_scene(const scene_graph_description& graph, const std::string_view name, const std::string_view new_name) {
    if (graph.scene(name) == nullptr) {
      return refused(std::format("The project has no scene '{}'.", name));
    }
    if (const opt<std::string> problem = name_problem(new_name); problem.has_value()) {
      return refused(*problem);
    }
    if (new_name != name && graph.scene(new_name) != nullptr) {
      return refused(std::format("The project has a scene '{}' already.", new_name));
    }

    scene_graph_description after = graph;
    const std::string renamed{ new_name };
    for (project_scene_row& row : after.scenes) {
      if (row.name == name) {
        row.name = renamed;
      }
    }
    for (scene_transition& edge : after.transitions) {
      if (edge.from == name) {
        edge.from = renamed;
      }
      if (edge.to == name) {
        edge.to = renamed;
      }
    }
    if (after.starting_scene == name) {
      after.starting_scene = renamed;
    }
    return made(std::move(after));
  }

  scene_graph_edit add_scene(const scene_graph_description& graph, const std::string_view name, const std::string_view path) {
    if (const opt<std::string> problem = name_problem(name); problem.has_value()) {
      return refused(*problem);
    }
    if (graph.scene(name) != nullptr) {
      return refused(std::format("The project has a scene '{}' already.", name));
    }
    if (path.empty() || stem_of(path).empty()) {
      return refused("A scene has to have a file.");
    }
    const std::string written = std::filesystem::path{ path }.generic_string();
    for (const project_scene_row& row : graph.scenes) {
      if (std::filesystem::path{ row.path }.generic_string() == written) {
        return refused(std::format("That file is the scene '{}' already.", row.name));
      }
      if (stem_of(row.path) == stem_of(path)) {
        return refused(std::format("The scene '{}' has a file of that name, '{}': two scenes whose files are named alike are one scene to the engine.", row.name, stem_of(path)));
      }
    }

    scene_graph_description after = graph;
    after.scenes.push_back({ .name = std::string{ name }, .path = written });
    return made(std::move(after));
  }

  scene_graph_edit remove_scene(const scene_graph_description& graph, const std::string_view name) {
    if (graph.scene(name) == nullptr) {
      return refused(std::format("The project has no scene '{}'.", name));
    }
    if (graph.starting_scene == name) {
      return refused(std::format("'{}' is the starting scene. Make another the starting scene first.", name));
    }

    scene_graph_description after = graph;
    std::erase_if(after.scenes, [&name](const project_scene_row& row) -> bool { return row.name == name; });
    std::erase_if(after.transitions, [&name](const scene_transition& edge) -> bool { return edge.from == name || edge.to == name; });
    return made(std::move(after));
  }

  scene_graph_edit add_function(const scene_graph_description& graph, const function_list_place& place, const transition_function& function, size_t at) {
    if (const opt<std::string> problem = function_problem(function); problem.has_value()) {
      return refused(*problem);
    }
    scene_graph_description after = graph;
    std::string why_not;
    ostd::vector<transition_function>* list = list_of(after, place, why_not);
    if (list == nullptr) {
      return refused(std::move(why_not));
    }
    list->insert(list->begin() + static_cast<ptrdiff_t>(std::min(at, list->size())), function);
    return made(std::move(after));
  }

  scene_graph_edit remove_function(const scene_graph_description& graph, const function_list_place& place, size_t index) {
    scene_graph_description after = graph;
    std::string why_not;
    ostd::vector<transition_function>* list = list_of(after, place, why_not);
    if (list == nullptr) {
      return refused(std::move(why_not));
    }
    if (index >= list->size()) {
      return refused("That list has no such function.");
    }
    list->erase(list->begin() + static_cast<ptrdiff_t>(index));
    return made(std::move(after));
  }

  scene_graph_edit move_function(const scene_graph_description& graph, const function_list_place& place, size_t index, size_t to) {
    scene_graph_description after = graph;
    std::string why_not;
    ostd::vector<transition_function>* list = list_of(after, place, why_not);
    if (list == nullptr) {
      return refused(std::move(why_not));
    }
    if (index >= list->size() || to >= list->size()) {
      return refused("That list has no such place.");
    }
    transition_function moved = std::move((*list)[index]);
    list->erase(list->begin() + static_cast<ptrdiff_t>(index));
    list->insert(list->begin() + static_cast<ptrdiff_t>(to), std::move(moved));
    return made(std::move(after));
  }

  scene_graph_edit set_function(const scene_graph_description& graph, const function_list_place& place, size_t index, const transition_function& function) {
    if (const opt<std::string> problem = function_problem(function); problem.has_value()) {
      return refused(*problem);
    }
    scene_graph_description after = graph;
    std::string why_not;
    ostd::vector<transition_function>* list = list_of(after, place, why_not);
    if (list == nullptr) {
      return refused(std::move(why_not));
    }
    if (index >= list->size()) {
      return refused("That list has no such function.");
    }
    (*list)[index] = function;
    return made(std::move(after));
  }

  const ostd::vector<transition_function>* function_list(const scene_graph_description& graph, const function_list_place& place) {
    if (place.leads_to.empty()) {
      const project_scene_row* row = graph.scene(place.scene);
      if (row == nullptr) {
        return nullptr;
      }
      return place.on_enter ? &row->on_enter : &row->on_exit;
    }
    const scene_transition* edge = graph.transition(place.scene, place.leads_to);
    if (edge == nullptr) {
      return nullptr;
    }
    return place.on_enter ? &edge->on_enter : &edge->on_exit;
  }

}  // namespace other
