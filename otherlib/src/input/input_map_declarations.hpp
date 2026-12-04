/**
 * \file input/input_map_declarations.hpp
 * a project's input maps, declared in the command language, made into the engine's own
 **/
#ifndef OTHERLIB_INPUT_INPUT_MAP_DECLARATIONS_HPP
#define OTHERLIB_INPUT_INPUT_MAP_DECLARATIONS_HPP

#include "input/input_action.hpp"

#include "vm/command_files/asset_footprint.hpp"

namespace other {

  /// a map as its file declared it, and what it says of the pads' dead zones
  struct declared_input_map {
    input_map map;
    opt<float> stick_dead_zone;
    opt<float> trigger_dead_zone;
  };

  /// the map a footprint holds: its contexts with their actions bound. empty, with every
  ///  fault in the log beside the file it came from, when the footprint is no map the
  ///  input system can take. the faults are also given to whoever passes a place for them
  opt<declared_input_map> input_map_from_footprint(const footprint_node& footprint, const filepath& source, ostd::vector<std::string>* faults = nullptr);

  /// every input map a file of declarations declares itself, compiled as it is read. a map
  ///  with a fault is left out and said in the log; none at all for a file that cannot be read
  ostd::vector<declared_input_map> read_input_map_declarations(const filepath& path, ostd::vector<std::string>* faults = nullptr);

  /// every .oass file under a folder that declares an input map, in the order of their
  ///  names. told by the file's own words, without compiling it, so a project with many
  ///  declarations is looked through quickly
  ostd::vector<filepath> find_input_map_files(const filepath& folder);

}  // namespace other

#endif  // OTHERLIB_INPUT_INPUT_MAP_DECLARATIONS_HPP
