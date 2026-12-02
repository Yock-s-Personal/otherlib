/**
 * \file text/font_maker.hpp
 **/
#ifndef OTHER_RENDERER_TEXT_FONT_MAKER_HPP
#define OTHER_RENDERER_TEXT_FONT_MAKER_HPP

#include "text/font.hpp"

namespace other {

  /// a font file's bytes to its texture and its table. for any thread but one a frame
  ///  waits on: two hundred characters are a quarter of a second of one core in Release
  ///  and several times that in Debug, spread over `threads` threads of its own (0 for
  ///  half of what the machine has, eight at most). nothing valid for bytes that are no
  ///  font, or a font with none of the characters asked for
  font_data make_font(std::span<const uint8_t> bytes, const font_settings& settings, uint32_t threads = 0);

}  // namespace other

#endif  // OTHER_RENDERER_TEXT_FONT_MAKER_HPP
