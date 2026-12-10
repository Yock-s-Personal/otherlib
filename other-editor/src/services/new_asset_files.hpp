/**
 * \file services/new_asset_files.hpp
 * what the first file of a kind starts as, for the kinds the Asset Browser makes that
 * have no window of their own to make them: a scene, a behavior, a script, an input map,
 * a pipeline. each is text the engine's own reader of that kind takes
 **/
#ifndef OTHER_EDITOR_SERVICES_NEW_ASSET_FILES_HPP
#define OTHER_EDITOR_SERVICES_NEW_ASSET_FILES_HPP

#include <string>
#include <string_view>

#include "core/defines.hpp"

namespace other {

  /// the numbers are what the editor's C# names them by (AssetTemplate)
  enum class new_asset_file : int32_t {
    SCENE = 0,
    CS_BEHAVIOR,
    LUA_BEHAVIOR,
    COMMAND_SCRIPT,
    DECLARATIONS,
    INPUT_MAP,
    RENDER_PIPELINE,
    SURFACE_SHADER,

    NUM_KINDS,
  };

  struct new_asset_text {
    std::string text;
    /// why a file of that name cannot be one of the kind. empty when it can
    std::string refusal;
  };

  /// a name as a class is named: its words run together, each begun with a capital
  ///  ("player mover", "player_mover" and "PlayerMover" are all PlayerMover). empty when
  ///  it has no letter to begin with
  std::string class_name_of(std::string_view name);

  /// what a file of that kind starts as. name is the file's, without its ending: what the
  ///  kind names by it (a class, a map, a pipeline) is named for it. default_pipeline is
  ///  the text of the engine's own pipeline, which a new one is a copy of; only
  ///  RENDER_PIPELINE reads it
  new_asset_text new_asset_file_text(new_asset_file kind, std::string_view name, std::string_view default_pipeline = {});

  /// written to that file, which is named as it was asked for. why not, when it was not:
  ///  a file that is there is not written over
  std::string write_new_asset_file(new_asset_file kind, const filepath& file);

}  // namespace other

#endif  // OTHER_EDITOR_SERVICES_NEW_ASSET_FILES_HPP
