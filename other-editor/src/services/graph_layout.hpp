/**
 * \file services/graph_layout.hpp
 * where the nodes of a graph are drawn, as the editor keeps it for one project: a file a
 * graph in the `.other` folder beside the project file. it is the editor's working data,
 * not the project's: a game never reads it and a package does not carry it
 **/
#ifndef OTHER_EDITOR_SERVICES_GRAPH_LAYOUT_HPP
#define OTHER_EDITOR_SERVICES_GRAPH_LAYOUT_HPP

#include <string>
#include <string_view>

#include <glm/glm.hpp>

#include "core/defines.hpp"
#include "data-structures/std_container.hpp"

namespace other {

  struct graph_layout {
    struct node {
      /// what the graph calls the node: a scene's name in the scene graph
      std::string name = "";
      glm::vec2 position = { 0.f, 0.f };

      bool operator==(const node&) const = default;
    };

    /// in the order they were first placed. a name the graph no longer has stays: a node
    ///  that comes back, as by an undo, is where it was
    ostd::vector<node> nodes = {};

    /// null when the node has no place
    const glm::vec2* place_of(const std::string_view name) const;
    void place(const std::string_view name, const glm::vec2& position);
    /// the place goes with the node to its new name, over whatever that name had
    void rename(const std::string_view name, const std::string_view new_name);

    bool operator==(const graph_layout&) const = default;
  };

  struct graph_layout_reading {
    graph_layout layout;
    /// what is wrong in the file. a row that is wrong is left out and the rest is read
    ostd::vector<std::string> problems;
  };

  graph_layout_reading read_graph_layout(const std::string_view text);
  std::string graph_layout_text(const graph_layout& layout);

  /// the folder the editor keeps its working data for a project in: `.other` beside the
  ///  project file
  filepath editor_data_folder(const filepath& project_file);

}  // namespace other

#endif  // OTHER_EDITOR_SERVICES_GRAPH_LAYOUT_HPP
