/**
 * \file gpu_resource/shader_source.hpp
 * a shader's text made of its file and the files that one includes, and what a driver
 * says of that text said by file and line
 **/
#ifndef OTHER_RENDERER_GPU_RESOURCE_SHADER_SOURCE_HPP
#define OTHER_RENDERER_GPU_RESOURCE_SHADER_SOURCE_HPP

#include <functional>
#include <string>
#include <string_view>

#include "core/defines.hpp"
#include "data-structures/std_container.hpp"

namespace other {

  /// files are data: what is wrong with one is an error with a message, never an assert
  struct shader_text {
    std::string text;
    std::string error;

    bool success() const { return error.empty(); }
  };

  /// @p file's text after @p head, with each `#include "path"` line's file in the line's
  ///  place, to any depth; a path is from the folder of @p file, wherever the line is.
  ///  a `#line n k` says whose lines follow: k is the file's place in @p files, which is
  ///  one list for all the stages of a shader and is added to
  shader_text expand_shader_file(const filepath& file, const std::string_view head, ostd::vector<filepath>& files);

  /// a driver's log with the `3(41)` or `3:41` a line begins with said as file(41).
  ///  @p file_of gives the file a number is; a number it has none for is left as it is
  std::string name_shader_log(const std::string_view log, const std::function<opt<std::string>(uint32_t)>& file_of);

  /// a file as an error names it: from the working folder where it is under it
  std::string shown_shader_file(const filepath& file);

}  // namespace other

#endif  // OTHER_RENDERER_GPU_RESOURCE_SHADER_SOURCE_HPP
