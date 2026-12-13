/**
 * \file services/surface_graph.hpp
 * a graph the editor writes a surface shader's text from: nodes joined by links, ending
 * in the two nodes that are the shader's functions. it is the editor's alone: the engine
 * and a game read the `.surface` file written from it and know nothing of graphs
 **/
#ifndef OTHER_EDITOR_SERVICES_SURFACE_GRAPH_HPP
#define OTHER_EDITOR_SERVICES_SURFACE_GRAPH_HPP

#include <string>
#include <string_view>

#include <glm/glm.hpp>

#include "core/defines.hpp"
#include "data-structures/std_container.hpp"

namespace other {

  struct asset_node;

  /// the functions of a surface shader a node may be on the way to
  inline constexpr uint8_t kSurfaceStage = 1;
  inline constexpr uint8_t kVertexStage = 2;

  /// one of the two ends: always there, once
  inline constexpr uint8_t kNodeFixed = 1 << 0;
  /// it may be given a name, and is then a `uniform` line a material gives a value to
  inline constexpr uint8_t kNodeNamed = 1 << 1;
  /// it has a value of its own
  inline constexpr uint8_t kNodeValued = 1 << 2;
  /// how many numbers it is is chosen
  inline constexpr uint8_t kNodeSized = 1 << 3;
  /// its line is an expression its user wrote
  inline constexpr uint8_t kNodeCode = 1 << 4;
  inline constexpr uint8_t kNodePicture = 1 << 5;

  struct surface_graph_pin {
    std::string_view name;
    /// how many numbers: 1 to 4. 0: as many as the widest thing joined to the node
    uint8_t width = 0;
    /// an input: what it is while nothing is joined to it
    glm::vec4 unsaid = { 0.f, 0.f, 0.f, 0.f };
    /// an input that is no value to type while nothing is joined to it: `uv`, `normal`
    std::string_view unsaid_is = "";
    /// an input: what is narrower is filled with 0 up to its width
    bool padded = false;
    /// an output: its GLSL, `{n}` being the node's own line; empty: the node's line. an
    ///  end's input: the line that sets it, `{}` being what is joined
    std::string_view text = "";
  };

  struct surface_node_kind {
    /// what a file calls it
    std::string_view word;
    std::string_view title;
    std::string_view group;
    uint8_t stages = kSurfaceStage | kVertexStage;
    uint8_t flags = 0;
    /// of its line. 0: as many as the widest thing joined to it
    uint8_t width = 0;
    /// the GLSL of its line, an input's name in braces being what is joined to it and
    ///  `{T}` the line's type. empty: it has no line
    std::string_view line = "";
    /// its line where a vertex's is not a surface's
    std::string_view vertex_line = "";
    /// for a kNodeSized one: what it may be, and what it begins as
    uint8_t least_size = 0;
    uint8_t most_size = 0;
    uint8_t first_size = 0;
    ostd::vector<surface_graph_pin> inputs = {};
    ostd::vector<surface_graph_pin> outputs = {};

    bool is(const uint8_t flag) const { return (flags & flag) != 0; }
  };

  /// every kind of node, in the order the window lists them. built on first use
  const ostd::vector<surface_node_kind>& surface_node_kinds();
  opt<size_t> find_surface_node_kind(std::string_view word);

  struct surface_graph_input {
    /// the node joined to it and which of that node's outputs. 0: nothing is
    natural_t from = 0;
    uint8_t output = 0;
    glm::vec4 value = { 0.f, 0.f, 0.f, 0.f };

    bool operator==(const surface_graph_input&) const = default;
  };

  struct surface_graph_node {
    /// its own in the graph, from 1
    natural_t id = 0;
    /// which of surface_node_kinds()
    size_t kind = 0;
    glm::vec2 at = { 0.f, 0.f };
    /// kNodeNamed: the uniform's name, or empty
    std::string name = "";
    /// kNodeCode
    std::string code = "";
    /// kNodeValued
    glm::vec4 value = { 0.f, 0.f, 0.f, 0.f };
    /// kNodeSized
    uint8_t size = 0;
    /// one for each input its kind has
    ostd::vector<surface_graph_input> inputs = {};

    bool operator==(const surface_graph_node&) const = default;
  };

  struct surface_graph {
    std::string name;
    ostd::vector<surface_graph_node> nodes;

    const surface_graph_node* find(natural_t id) const;
    surface_graph_node* find(natural_t id);
    /// one no node has
    natural_t free_id() const;

    bool operator==(const surface_graph&) const = default;
  };

  /// the two ends and nothing joined to them
  surface_graph new_surface_graph(std::string_view name);
  /// a node of a kind as it begins: its inputs with what they are while nothing is joined
  surface_graph_node new_surface_graph_node(size_t kind, natural_t id, const glm::vec2& at);

  struct surface_graph_problem {
    /// the node it is about, or 0
    natural_t node = 0;
    std::string text;
    /// it is of how the nodes are joined, and not of what a node itself is
    bool of_a_link = false;
  };

  /// what is wrong with what the graph would write: a graph with any is not saved. a
  ///  node no end is reached from is not written, and nothing is said of it
  ostd::vector<surface_graph_problem> surface_graph_problems(const surface_graph& graph);
  /// how many numbers an output is, as the graph stands. 0 for one there is not
  uint8_t surface_graph_width(const surface_graph& graph, natural_t node, uint8_t output);
  /// how many numbers an input takes, as the graph stands. 0 for one there is not
  uint8_t surface_graph_input_width(const surface_graph& graph, natural_t node, uint8_t input);
  /// why an output cannot be joined to an input. empty when it can
  std::string surface_graph_link_refusal(const surface_graph& graph, natural_t from, uint8_t output, natural_t to, uint8_t input);
  /// why a uniform cannot be called that. none when it can
  opt<std::string> surface_graph_name_problem(std::string_view name);

  /// the text of the `.surface` file: one line a node, in the order the links say.
  ///  graph_file is the graph's file as the first line names it
  std::string surface_graph_text(const surface_graph& graph, std::string_view graph_file);
  /// whether a `.surface` file's text was written from a graph: one that was not is
  ///  never written over
  bool written_from_a_surface_graph(std::string_view surface_text);

  /// files are data: what is wrong with one is an error with a message, never an assert
  struct surface_graph_parse_result {
    opt<surface_graph> graph;
    std::string error;

    bool success() const { return graph.has_value(); }
  };

  surface_graph_parse_result surface_graph_from_asset(const asset_node& declared, const filepath& source);
  /// the first surface graph a file of declarations declares
  surface_graph_parse_result read_surface_graph_file(const filepath& path);
  /// the graph as a file of declarations: what read_surface_graph_file reads back as it
  std::string surface_graph_declaration_text(const surface_graph& graph);
  /// writes it. empty when it was written, and otherwise why it was not
  std::string write_surface_graph_file(const filepath& path, const surface_graph& graph);

}  // namespace other

#endif  // OTHER_EDITOR_SERVICES_SURFACE_GRAPH_HPP
