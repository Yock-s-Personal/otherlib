/**
 * \file project/scene_transitions.hpp
 * a project's scenes and the ways between them, as its file writes them: the edges a
 * change of scene may follow, and the functions that run on the way out and on the way in
 **/
#ifndef OTHERLIB_PROJECT_SCENE_TRANSITIONS_HPP
#define OTHERLIB_PROJECT_SCENE_TRANSITIONS_HPP

#include <span>
#include <string>
#include <string_view>

#include <toml++/toml.hpp>

#include "core/defines.hpp"
#include "data-structures/std_container.hpp"

namespace other {

  /// a function a change of scene runs, by its name in the language it is written in
  struct transition_function {
    enum class language : uint8_t {
      /// a static method of the project's assembly: "Game.Levels.Begin"
      DOTNET,
      /// a function of the project's Lua files
      LUA,
      /// a function of the project's command-language sources
      OCMD,
    };

    language written_in = language::LUA;
    std::string name;

    bool operator==(const transition_function&) const = default;
  };

  /// the key a function of that language is written under: "dotnet", "lua", "ocmd"
  std::string_view transition_language_key(transition_function::language written_in);

  struct scene_transition {
    /// the scenes it leaves and leads to, by the names the project gives them
    std::string from;
    std::string to;
    ostd::vector<transition_function> on_exit;
    ostd::vector<transition_function> on_enter;
    /// the scene it leads to is loaded when it is asked for: by a change of scene, or
    ///  ahead of one. false is `load = "with-scene"`: loaded with the scene it leaves
    bool load_when_asked = true;

    bool operator==(const scene_transition&) const = default;
  };

  /// one scene of the project, with the functions that run whatever edge is taken
  struct project_scene_row {
    std::string name;
    std::string path;
    ostd::vector<transition_function> on_exit;
    ostd::vector<transition_function> on_enter;

    bool operator==(const project_scene_row&) const = default;
  };

  struct scene_graph_description {
    std::string starting_scene;
    ostd::vector<project_scene_row> scenes;
    ostd::vector<scene_transition> transitions;

    const project_scene_row* scene(const std::string_view name) const;
    const scene_transition* transition(const std::string_view from, const std::string_view to) const;
    /// the scenes an edge leads to from that one, in the order the edges are written
    ostd::vector<std::string> leads_to(const std::string_view from) const;

    bool operator==(const scene_graph_description&) const = default;
  };

  struct scene_graph_reading {
    scene_graph_description graph;
    /// what is wrong in the file, each with what was done about it: a row that is wrong is
    ///  left out and the rest is read
    ostd::vector<std::string> problems;
    /// what is not wrong and worth saying
    ostd::vector<std::string> notes;
  };

  /// [scene-graph] of a project file: its scenes, its transitions, and where it starts.
  ///  where there is no `transitions`, the rows of the older `graph` are read as edges
  ///  with no functions
  scene_graph_reading read_scene_graph(const toml::table& project_file);

  enum class scene_change_answer : uint8_t {
    ACCEPTED,
    /// no project is open, or no scene is the active one to leave
    NOTHING_TO_LEAVE,
    NO_SUCH_SCENE,
    /// it is the scene that is active
    ALREADY_THERE,
    /// no edge leads there from the active scene
    NO_EDGE,
    /// a change that was asked for has not happened yet
    ANOTHER_WAITING,
  };

  /// why a change was refused, as the end of a sentence: "there is no way from ..."
  std::string scene_change_refusal(scene_change_answer answer, const std::string_view from, const std::string_view to);

  /// a change of scene worked out and not yet carried out: whether it may happen, and what
  ///  runs on the way out and on the way in, each in the order it runs
  struct scene_change_plan {
    scene_change_answer answer = scene_change_answer::NOTHING_TO_LEAVE;
    std::string from;
    std::string to;
    /// the functions of the scene left, then the exit functions of the edge
    ostd::vector<transition_function> on_exit;
    /// the enter functions of the edge, then the functions of the scene entered
    ostd::vector<transition_function> on_enter;
    /// how many of on_exit are the scene's own, and how many of on_enter the edge's: where
    ///  what a script handles of the same moment runs
    size_t scene_exits = 0;
    size_t edge_enters = 0;
  };

  scene_change_plan plan_scene_change(const scene_graph_description& graph, const std::string_view from, const std::string_view to);

  /// where a scene of a project is, between its file and the game
  enum class scene_load_state : uint8_t {
    NOT_LOADED,
    LOADING,
    LOADED,
    UNLOADING,
    /// its file is missing or could not be read. its edges refuse
    FAILED,
    /// the project has no scene of that name
    UNKNOWN,
  };

  /// "not-loaded", "loading", "loaded", "unloading", "failed", "unknown"
  std::string_view scene_load_state_name(scene_load_state state);

  /// the scenes that are to be loaded while one is active, in the order the project lists
  ///  them: the scene itself, each scene an edge leads to from it unless that edge loads
  ///  only when asked, and each scene of asked that an edge of either kind leads to from it.
  ///  none when the graph has no such scene
  ostd::vector<std::string> scenes_wanted(const scene_graph_description& graph, const std::string_view active, std::span<const std::string> asked = {});

  /// the [scene-graph] table as a project file writes it
  std::string scene_graph_text(const scene_graph_description& graph, const std::string_view line_end = "\n");

  /// a project file's text with its [scene-graph] table written again from a description.
  ///  every line outside that table is as it was, comments too; comments inside it are
  ///  not kept, except those between its last value and the next table. none when the text
  ///  is not a project file that can be read, or the result would not be one
  opt<std::string> write_scene_graph(const std::string_view project_file_text, const scene_graph_description& graph);

}  // namespace other

#endif  // OTHERLIB_PROJECT_SCENE_TRANSITIONS_HPP
