/**
 * \file services/scene_graph_service.hpp
 * a project's scenes and the ways between them as a thing the editor changes: read from
 * the project file, written back to it with each change, and each change one step of an
 * undo that is this graph's own. where the nodes are drawn is kept beside it, in the
 * editor's folder for the project
 **/
#ifndef OTHER_EDITOR_SERVICES_SCENE_GRAPH_SERVICE_HPP
#define OTHER_EDITOR_SERVICES_SCENE_GRAPH_SERVICE_HPP

#include <functional>
#include <span>
#include <string>
#include <string_view>

#include "core/defines.hpp"

#include "project/scene_transitions.hpp"

#include "services/edit_stack.hpp"
#include "services/graph_layout.hpp"
#include "services/scene_graph_edits.hpp"

namespace other {

  class scene_graph_service {
   public:
    /// a moment of a change of scene that the project's command-language sources handle
    ///  themselves: `on exit "Menu"`, `on enter "Level" from "Menu"`
    struct script_handler {
      bool on_enter = false;
      std::string scene = "";
      /// the scene at the other end, for a handler of one edge. empty for every edge
      std::string other = "";
    };

    /// where a scene of the open project is
    struct scene_standing {
      bool active = false;
      scene_load_state loaded = scene_load_state::UNKNOWN;
    };

    /// what only a driver can say or do, set by the one that is the editor. unset, as in
    ///  a test, each is nothing: no project follows the file, and the lists are empty
    std::function<void()> file_was_written = nullptr;
    std::function<void(transition_function::language, ostd::vector<std::string>&)> list_functions = nullptr;
    std::function<bool(const transition_function&)> has_function = nullptr;
    std::function<void(ostd::vector<script_handler>&)> list_handlers = nullptr;
    std::function<scene_standing(const std::string_view)> standing_of = nullptr;

    /// the project file whose graph this is, none for no project, and a number that
    ///  differs when the file may have changed. the file is read when either is not what
    ///  it was. another file is another graph: the undo steps of the last one go
    void follow(const opt<filepath>& file, uint64_t stamp);
    /// reads the project file as it is now
    void read_again();

    bool has_project() const { return project_file.has_value(); }
    /// as it is, or as the changes of a step that is open have left it so far
    const scene_graph_description& graph() const { return stepping ? step_document.graph : current.graph; }
    /// what the file says wrong about its scenes and transitions, as it was last read
    std::span<const std::string> problems() const { return read_problems; }
    /// goes up whenever the graph or where its nodes are is not what it was
    uint64_t revision() const { return changes; }

    /// makes a change that an edit worked out: writes the project file, and is one step
    ///  that can be undone. empty when it was made, or changed nothing; otherwise why not
    std::string apply(const std::string_view step, const scene_graph_edit& edited);
    /// a rename takes the node's place with it
    std::string rename_scene(const std::string_view name, const std::string_view new_name);

    /// several changes as one step: what is applied between the two is written once,
    ///  when the step ends, and is undone together. empty when it was written, or nothing
    ///  changed; otherwise why not, and then none of it was made
    void begin_step(const std::string_view step);
    std::string end_step();

    /// a scene of a file that is there, under a name. the file is written into the project
    ///  file as its others are: from the folder the editor works in. with no file given,
    ///  the file is the one in the project's assets/scenes that is named for the scene:
    ///  added when it is there, and written new, as add_new_scene writes it, when it is not
    std::string add_scene(const std::string_view name, const filepath& file);
    /// a scene that is new: a file with a camera in it, written under the project's
    ///  assets/scenes and named for the scene. a file that is there already is not
    ///  written over
    std::string add_new_scene(const std::string_view name);
    /// out of the project, with its ways. its file stays. the scene in the editor is not
    ///  taken out: another is opened first
    std::string remove_scene(const std::string_view name);
    /// the file a new scene of that name would be written to
    filepath new_scene_file(const std::string_view name) const;

    const graph_layout& layout() const { return stepping ? step_document.layout : current.layout; }
    filepath layout_file() const;
    /// the places of nodes are said between these two. recorded, they are written to the
    ///  layout's file and are one step that can be undone: a person moved something.
    ///  otherwise they are only kept: the canvas laid the graph out by itself
    void begin_places();
    void place(const std::string_view name, const glm::vec2& position);
    void end_places(const std::string_view step, bool recorded);

    /// what the lists above were last asked to fill, kept here for whoever reads them one
    ///  at a time
    ostd::vector<std::string> listed_functions = {};
    ostd::vector<script_handler> listed_handlers = {};

    bool can_undo() const { return history.can_undo(); }
    bool can_redo() const { return history.can_redo(); }
    std::string_view undo_name() const { return history.undo_name(); }
    void undo();
    void redo();

   private:
    struct document {
      scene_graph_description graph;
      graph_layout layout;
    };

    /// writes what differs between the two: the project file, the layout's file. empty
    ///  when both are as wanted, otherwise why not
    std::string put(const document& from, const document& to);
    std::string commit(const std::string_view step, document after);
    void become(const document& from, const document& to);

    opt<filepath> project_file = std::nullopt;
    uint64_t followed_stamp = 0;
    document current;
    ostd::vector<std::string> read_problems;
    uint64_t changes = 0;

    bool placing = false;
    graph_layout pending_layout;

    bool stepping = false;
    std::string step_name;
    document step_document;

    edit_stack history;
  };

}  // namespace other

#endif  // OTHER_EDITOR_SERVICES_SCENE_GRAPH_SERVICE_HPP
