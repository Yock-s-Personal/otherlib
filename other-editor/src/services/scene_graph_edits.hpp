/**
 * \file services/scene_graph_edits.hpp
 * the changes an editor makes to a project's scenes and the ways between them. each takes
 * a description as the project file reads it and gives the description after the change,
 * or says why the change is not made. none touches a file or a project that is open
 **/
#ifndef OTHER_EDITOR_SERVICES_SCENE_GRAPH_EDITS_HPP
#define OTHER_EDITOR_SERVICES_SCENE_GRAPH_EDITS_HPP

#include <string>
#include <string_view>

#include "core/defines.hpp"

#include "project/scene_transitions.hpp"

namespace other {

  struct scene_graph_edit {
    /// the description after the change. none when it was refused
    opt<scene_graph_description> graph = std::nullopt;
    /// why not, as a sentence. empty when the change was made
    std::string refusal = "";

    explicit operator bool() const { return graph.has_value(); }
  };

  /// one of the lists of functions a description holds: a scene's own, or an edge's, on
  ///  the way out or on the way in
  struct function_list_place {
    /// the scene, or the scene the edge leaves
    std::string scene = "";
    /// the scene the edge leads to. empty for the scene's own list
    std::string leads_to = "";
    bool on_enter = false;
  };

  /// a way from one scene to another, with no functions. refused when either scene is not
  ///  the project's, when the two are one, and when there is such a way already
  scene_graph_edit add_transition(const scene_graph_description& graph, const std::string_view from, const std::string_view to);
  scene_graph_edit remove_transition(const scene_graph_description& graph, const std::string_view from, const std::string_view to);
  /// whether the scene an edge leads to is loaded only when a script asks for it
  scene_graph_edit set_load_when_asked(const scene_graph_description& graph, const std::string_view from, const std::string_view to, bool when_asked);

  scene_graph_edit set_starting_scene(const scene_graph_description& graph, const std::string_view name);
  /// the scene's row, every edge that names it, and the starting scene. its file is not
  ///  touched. refused for a name that is empty, has a character that is not text, begins
  ///  or ends in a space, or is another scene's
  scene_graph_edit rename_scene(const scene_graph_description& graph, const std::string_view name, const std::string_view new_name);

  /// a scene of the project, with no way to or from it and no functions. path is its file
  ///  as the project file writes it. refused for a name a scene cannot have, for a file
  ///  that is a scene's already, and for a file named as another scene's file is: the
  ///  engine knows a scene by its file's name
  scene_graph_edit add_scene(const scene_graph_description& graph, const std::string_view name, const std::string_view path);
  /// the scene's row and every way to and from it. its file is not touched. refused for
  ///  the starting scene: another has to be made that first
  scene_graph_edit remove_scene(const scene_graph_description& graph, const std::string_view name);

  /// puts a function in a list at a place of it, the end when the place is past the end
  scene_graph_edit add_function(const scene_graph_description& graph, const function_list_place& place, const transition_function& function, size_t at = static_cast<size_t>(-1));
  scene_graph_edit remove_function(const scene_graph_description& graph, const function_list_place& place, size_t index);
  /// takes the function at one place of a list and puts it at another, the rest closing up
  scene_graph_edit move_function(const scene_graph_description& graph, const function_list_place& place, size_t index, size_t to);
  /// another function, or another language, in the place of one that is there
  scene_graph_edit set_function(const scene_graph_description& graph, const function_list_place& place, size_t index, const transition_function& function);

  /// the list a place names. null when the description has no such scene or edge
  const ostd::vector<transition_function>* function_list(const scene_graph_description& graph, const function_list_place& place);

}  // namespace other

#endif  // OTHER_EDITOR_SERVICES_SCENE_GRAPH_EDITS_HPP
