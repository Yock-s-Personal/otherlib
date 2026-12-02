/**
 * \file text/font_source.hpp
 * a font from its file: read where it was baked already, made where it was not
 **/
#ifndef OTHER_RENDERER_TEXT_FONT_SOURCE_HPP
#define OTHER_RENDERER_TEXT_FONT_SOURCE_HPP

#include "text/font.hpp"

namespace other {

  struct loaded_font {
    enum class source : uint8_t {
      /// nothing came of it: `problem` says why
      NONE,
      /// a baked font's own file, or one beside the font's file
      BAKED,
      /// one kept from an earlier run
      KEPT,
      /// made now from the font's file
      MADE,
    };

    font_data data = {};
    source from = source::NONE;
    std::string problem = {};
    ostd::vector<std::string> warnings = {};
  };

  /// where a font's file has its baked font beside it: its whole name and the baked ending
  filepath baked_font_beside(const filepath& font_file);
  /// the file a font is kept in, in a folder for kept fonts: its name and a number for
  ///  where it is, so that two fonts of one name in two folders are two files
  filepath kept_font_file(const filepath& kept_folder, const filepath& font_file);

  /// a font from a baked file, or from a font file: its baked font beside it if that is
  ///  of the same bytes and settings, then one kept in `kept_folder` likewise, and made
  ///  only when neither is. one that is made is kept there. an empty folder keeps none.
  ///  any thread: see make_font for what making costs
  loaded_font load_font_file(const filepath& file, const filepath& kept_folder);

}  // namespace other

#endif  // OTHER_RENDERER_TEXT_FONT_SOURCE_HPP
