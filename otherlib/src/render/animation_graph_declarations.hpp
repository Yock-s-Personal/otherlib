/**
 * \file render/animation_graph_declarations.hpp
 * an animation graph declared in the command language, made into what the engine holds
 **/
#ifndef OTHERLIB_RENDER_ANIMATION_GRAPH_DECLARATIONS_HPP
#define OTHERLIB_RENDER_ANIMATION_GRAPH_DECLARATIONS_HPP

#include "model/animation_graph.hpp"

#include "vm/command_files/asset_footprint.hpp"

namespace other {

  /// the graph a footprint holds, linked. a clip in a file of its own keeps its path as
  ///  written. with anything wrong with it there is no graph, and the error says all of
  ///  it, a line each. source names the file in what is said about it
  animation_graph_parse_result animation_graph_from_footprint(const footprint_node& footprint, const filepath& source);

  /// the graph a file of declarations declares, compiled as it is read; the file's own
  ///  first graph is the one
  animation_graph_parse_result read_animation_graph_declarations(const filepath& path);

  /// why a state, a parameter or the graph cannot be called that in a file: a name is one
  ///  word of the command language. none when it can
  opt<std::string> animation_graph_name_problem(std::string_view name);

  /// the graph as a file of declarations: what read_animation_graph_declarations reads
  ///  back as the same graph
  std::string animation_graph_declaration_text(const animation_graph& graph);
  /// writes it. empty when it was written, and otherwise why it was not: a name that is
  ///  no word is refused before anything is written
  std::string write_animation_graph_file(const filepath& path, const animation_graph& graph);

}  // namespace other

#endif  // OTHERLIB_RENDER_ANIMATION_GRAPH_DECLARATIONS_HPP
