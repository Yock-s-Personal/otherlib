/**
 * \file ui/node_layout.cpp
 **/
#include "ui/node_layout.hpp"

#include <algorithm>

#include "core/profiler.hpp"

namespace other {
  namespace {

    constexpr size_t kNone = static_cast<size_t>(-1);
    constexpr uint32_t kOrderingPasses = 4;

    /// the graph by the nodes' places in the list they were given in, with the edges that
    ///  decide the order: not those that run back, not a node to itself, none twice
    struct ordered_graph {
      ostd::vector<ostd::vector<size_t>> leads_to;
      ostd::vector<ostd::vector<size_t>> led_to_by;
      /// touched by any edge at all, one that runs back included
      ostd::vector<bool> joined;
    };

    ordered_graph graph_of(std::span<const arranged_node> nodes, std::span<const arranged_edge> edges) {
      const auto index_of = [nodes](natural_t id) -> size_t {
        const auto found = std::ranges::find(nodes, id, &arranged_node::id);
        return found != nodes.end() ? static_cast<size_t>(found - nodes.begin()) : kNone;
      };

      ordered_graph graph;
      graph.leads_to.resize(nodes.size());
      graph.led_to_by.resize(nodes.size());
      graph.joined.assign(nodes.size(), false);
      for (const arranged_edge& edge : edges) {
        const size_t from = index_of(edge.from);
        const size_t to = index_of(edge.to);
        if (from == kNone || to == kNone || from == to) {
          continue;
        }
        graph.joined[from] = true;
        graph.joined[to] = true;
        if (!edge.feedback && !std::ranges::contains(graph.leads_to[from], to)) {
          graph.leads_to[from].push_back(to);
        }
      }

      /// what is left may still hold a ring. walked depth first in the order given, an edge
      ///  to a node the walk is still inside is the one that closes it, and is taken out
      enum class mark : uint8_t {
        UNSEEN,
        INSIDE,
        DONE,
      };
      ostd::vector<mark> marks(nodes.size(), mark::UNSEEN);
      const auto walk = [&](this const auto& self, size_t at) -> void {
        marks[at] = mark::INSIDE;
        std::erase_if(graph.leads_to[at], [&](size_t next) -> bool { return marks[next] == mark::INSIDE; });
        /// by index: the list is not changed while a node further on is walked
        for (size_t i = 0; i < graph.leads_to[at].size(); ++i) {
          const size_t next = graph.leads_to[at][i];
          if (marks[next] == mark::UNSEEN) {
            self(next);
          }
        }
        marks[at] = mark::DONE;
      };
      for (size_t i = 0; i < nodes.size(); ++i) {
        if (marks[i] == mark::UNSEEN) {
          walk(i);
        }
      }

      for (size_t from = 0; from < nodes.size(); ++from) {
        for (const size_t to : graph.leads_to[from]) {
          graph.led_to_by[to].push_back(from);
        }
      }
      return graph;
    }

    /// a node is one column after the last of the nodes that lead to it
    ostd::vector<uint32_t> columns_of(const ordered_graph& graph) {
      const size_t count = graph.leads_to.size();
      ostd::vector<uint32_t> column(count, 0);
      ostd::vector<size_t> waiting(count, 0);
      ostd::vector<size_t> ready;
      for (size_t i = 0; i < count; ++i) {
        waiting[i] = graph.led_to_by[i].size();
        if (waiting[i] == 0) {
          ready.push_back(i);
        }
      }
      for (size_t at = 0; at < ready.size(); ++at) {
        const size_t node = ready[at];
        for (const size_t next : graph.leads_to[node]) {
          column[next] = std::max(column[next], column[node] + 1);
          if (--waiting[next] == 0) {
            ready.push_back(next);
          }
        }
      }
      return column;
    }

  }  // namespace

  ostd::vector<uint32_t> arrange_columns(std::span<const arranged_node> nodes, std::span<const arranged_edge> edges) {
    return columns_of(graph_of(nodes, edges));
  }

  ostd::vector<std::pair<natural_t, glm::vec2>> arrange_nodes(std::span<const arranged_node> nodes, std::span<const arranged_edge> edges, const arrange_options& options) {
    PROFILE_SECTION("arrange_nodes");
    ostd::vector<std::pair<natural_t, glm::vec2>> places;
    places.reserve(nodes.size());
    for (const arranged_node& node : nodes) {
      places.emplace_back(node.id, options.origin);
    }
    if (nodes.empty()) {
      return places;
    }

    const ordered_graph graph = graph_of(nodes, edges);
    const ostd::vector<uint32_t> column = columns_of(graph);

    /// the nodes of each column, in the order they were given to begin with. one that no
    ///  edge touches is in no column
    ostd::vector<ostd::vector<size_t>> columns;
    ostd::vector<size_t> alone;
    for (size_t i = 0; i < nodes.size(); ++i) {
      if (!graph.joined[i]) {
        alone.push_back(i);
        continue;
      }
      if (column[i] >= columns.size()) {
        columns.resize(column[i] + 1);
      }
      columns[column[i]].push_back(i);
    }

    /// a node is put where the nodes it is joined to in the column beside it are, on
    ///  average: once from the left by what leads to it, once from the right by what it
    ///  leads to, a few times over
    ostd::vector<float> row(nodes.size(), 0.f);
    const auto number_rows = [&](const ostd::vector<size_t>& members) {
      for (size_t i = 0; i < members.size(); ++i) {
        row[members[i]] = static_cast<float>(i);
      }
    };
    for (const ostd::vector<size_t>& members : columns) {
      number_rows(members);
    }
    const auto order_by = [&](ostd::vector<size_t>& members, const ostd::vector<ostd::vector<size_t>>& joined_to) {
      ostd::vector<float> wanted(nodes.size(), 0.f);
      for (const size_t node : members) {
        float sum = 0.f;
        for (const size_t other : joined_to[node]) {
          sum += row[other];
        }
        /// one with nothing on that side stays where it is
        wanted[node] = joined_to[node].empty() ? row[node] : sum / static_cast<float>(joined_to[node].size());
      }
      std::ranges::stable_sort(members, {}, [&wanted](size_t node) -> float { return wanted[node]; });
      number_rows(members);
    };
    for (uint32_t pass = 0; pass < kOrderingPasses; ++pass) {
      for (size_t i = 1; i < columns.size(); ++i) {
        order_by(columns[i], graph.led_to_by);
      }
      for (size_t i = columns.size(); i-- > 1;) {
        order_by(columns[i - 1], graph.leads_to);
      }
    }

    /// each column as wide as its widest node, and all of them centred on one line
    float tallest = 0.f;
    ostd::vector<float> heights(columns.size(), 0.f);
    for (size_t i = 0; i < columns.size(); ++i) {
      for (const size_t node : columns[i]) {
        heights[i] += nodes[node].size.y;
      }
      heights[i] += options.row_gap * static_cast<float>(columns[i].empty() ? 0 : columns[i].size() - 1);
      tallest = std::max(tallest, heights[i]);
    }

    float x = options.origin.x;
    for (size_t i = 0; i < columns.size(); ++i) {
      float width = 0.f;
      float y = options.origin.y + 0.5f * (tallest - heights[i]);
      for (const size_t node : columns[i]) {
        places[node].second = { x, y };
        y += nodes[node].size.y + options.row_gap;
        width = std::max(width, nodes[node].size.x);
      }
      x += width + options.column_gap;
    }

    /// what no edge touches: a row under the rest, begun again when it is as wide as they are
    const float full_width = std::max(x - options.column_gap - options.origin.x, 600.f);
    float alone_x = options.origin.x;
    float alone_y = options.origin.y + tallest + (columns.empty() ? 0.f : 2.f * options.row_gap);
    float line_height = 0.f;
    for (const size_t node : alone) {
      if (alone_x > options.origin.x && alone_x + nodes[node].size.x > options.origin.x + full_width) {
        alone_x = options.origin.x;
        alone_y += line_height + options.row_gap;
        line_height = 0.f;
      }
      places[node].second = { alone_x, alone_y };
      alone_x += nodes[node].size.x + 0.5f * options.column_gap;
      line_height = std::max(line_height, nodes[node].size.y);
    }
    return places;
  }

}  // namespace other
