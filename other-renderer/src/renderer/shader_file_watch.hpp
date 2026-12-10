/**
 * \file renderer/shader_file_watch.hpp
 * the files shaders were made of, looked at by their time of writing
 **/
#ifndef OTHER_RENDERER_RENDERER_SHADER_FILE_WATCH_HPP
#define OTHER_RENDERER_RENDERER_SHADER_FILE_WATCH_HPP

#include <filesystem>
#include <span>
#include <string>

#include "core/defines.hpp"
#include "data-structures/std_container.hpp"

namespace other {

  /// a shader's file is not an asset, and the engine's are in no watched folder: each is
  ///  asked its time of writing instead, a few dozen files at the assets' interval
  class shader_file_watch {
   public:
    /// the files of @p watched written since they were last looked at whose time has
    ///  then stayed the same from one look to the next: a file half written is not read.
    ///  a file first seen is not one, and one that is not there is left as it was
    ostd::vector<filepath> changed(const std::span<const filepath> watched);

   private:
    struct seen_file {
      std::filesystem::file_time_type written;
      /// the time it was last told of
      std::filesystem::file_time_type told;
    };
    /// by the file's path as text
    ostd::map<std::string, seen_file> files;
  };

}  // namespace other

#endif  // OTHER_RENDERER_RENDERER_SHADER_FILE_WATCH_HPP
