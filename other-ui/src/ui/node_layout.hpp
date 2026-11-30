/**
 * \file ui/node_layout.hpp
 * places for the nodes of a graph that has none: columns from left to right in the order
 * its edges run, each column ordered so that edges cross as little as a few passes can make
 * them. no drawing in it
 **/
#ifndef OTHER_UI_UI_NODE_LAYOUT_HPP
#define OTHER_UI_UI_NODE_LAYOUT_HPP

#include <span>
#include <utility>

#include <glm/glm.hpp>

#include "core/defines.hpp"
#include "data-structures/std_container.hpp"

namespace other {

  struct arranged_node {
    natural_t id = 0;
    glm::vec2 size = { 0.f, 0.f };
  };

  struct arranged_edge {
    natural_t from = 0;
    natural_t to = 0;
    /// it carries what the node it comes from made the frame before: it runs against the
    ///  order of the graph, and takes no part in deciding that order
    bool feedback = false;
  };

  struct arrange_options {
    /// the top left of the whole arrangement
    glm::vec2 origin = { 40.f, 40.f };
    float column_gap = 90.f;
    float row_gap = 32.f;
  };

  /// a place for every node, in the order the nodes were given. a node is one column to the
  ///  right of the last of the nodes that lead to it; a node no edge touches goes in a row
  ///  under the rest. an edge that would close a ring is treated as one that runs back,
  ///  whether or not it says so, so any graph can be arranged
  ostd::vector<std::pair<natural_t, glm::vec2>> arrange_nodes(std::span<const arranged_node> nodes, std::span<const arranged_edge> edges, const arrange_options& options = {});

  /// the column each node is put in, in the order the nodes were given. kept apart for
  ///  whoever wants the order without the places
  ostd::vector<uint32_t> arrange_columns(std::span<const arranged_node> nodes, std::span<const arranged_edge> edges);

}  // namespace other

#endif  // OTHER_UI_UI_NODE_LAYOUT_HPP
