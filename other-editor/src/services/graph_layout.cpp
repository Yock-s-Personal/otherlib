/**
 * \file services/graph_layout.cpp
 **/
#include "services/graph_layout.hpp"

#include <algorithm>
#include <format>

#include <toml++/toml.hpp>

namespace other {
  namespace {

    std::string toml_text(const std::string_view text) {
      std::string out = "\"";
      for (const char c : text) {
        switch (c) {
          case '\\': out += "\\\\"; break;
          case '"': out += "\\\""; break;
          default: out += c; break;
        }
      }
      out += "\"";
      return out;
    }

  }  // namespace

  const glm::vec2* graph_layout::place_of(const std::string_view name) const {
    const auto found = std::ranges::find(nodes, name, &node::name);
    return found != nodes.end() ? &found->position : nullptr;
  }

  void graph_layout::place(const std::string_view name, const glm::vec2& position) {
    const auto found = std::ranges::find(nodes, name, &node::name);
    if (found != nodes.end()) {
      found->position = position;
      return;
    }
    nodes.push_back({ .name = std::string{ name }, .position = position });
  }

  void graph_layout::rename(const std::string_view name, const std::string_view new_name) {
    if (name == new_name) {
      return;
    }
    const auto found = std::ranges::find(nodes, name, &node::name);
    if (found == nodes.end()) {
      return;
    }
    const glm::vec2 position = found->position;
    nodes.erase(found);
    place(new_name, position);
  }

  graph_layout_reading read_graph_layout(const std::string_view text) {
    graph_layout_reading reading;
    toml::table table;
    try {
      table = toml::parse(text);
    } catch (const std::exception& e) {
      reading.problems.push_back(std::format("it cannot be read, so the graph is laid out afresh: {}", e.what()));
      return reading;
    }

    const toml::node_view listed = table["node"];
    if (!listed) {
      return reading;
    }
    const toml::array* rows = listed.as_array();
    if (rows == nullptr) {
      reading.problems.push_back("'node' is not a list of nodes and is not read");
      return reading;
    }

    for (const toml::node& row : *rows) {
      const toml::table* written = row.as_table();
      const opt<std::string> name = written != nullptr ? (*written)["name"].value<std::string>() : std::nullopt;
      const toml::array* position = written != nullptr ? (*written)["position"].as_array() : nullptr;
      const opt<double> x = position != nullptr && position->size() == 2 ? (*position)[0].value<double>() : std::nullopt;
      const opt<double> y = position != nullptr && position->size() == 2 ? (*position)[1].value<double>() : std::nullopt;
      if (!name.has_value() || name->empty() || !x.has_value() || !y.has_value()) {
        reading.problems.push_back("a node is left out: each is a name and a position of two numbers");
        continue;
      }
      if (reading.layout.place_of(*name) != nullptr) {
        reading.problems.push_back(std::format("the node '{}' is written twice: the second is left out", *name));
        continue;
      }
      reading.layout.place(*name, { static_cast<float>(*x), static_cast<float>(*y) });
    }
    return reading;
  }

  std::string graph_layout_text(const graph_layout& layout) {
    std::string text = "# the editor's own: where each node of this graph is drawn. no game reads it\n";
    for (const graph_layout::node& placed : layout.nodes) {
      text += std::format("\n[[node]]\nname = {}\nposition = [ {:.1f}, {:.1f} ]\n", toml_text(placed.name), placed.position.x, placed.position.y);
    }
    return text;
  }

  filepath editor_data_folder(const filepath& project_file) {
    return project_file.parent_path() / ".other";
  }

}  // namespace other
