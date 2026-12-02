/**
 * \file text/text_layout.hpp
 * a string into the quads of its glyphs: left to right, in lines, with the font's own
 * spacing. no shaping: letters that join, right-to-left and scripts that need either are
 * not laid out right
 **/
#ifndef OTHER_RENDERER_TEXT_TEXT_LAYOUT_HPP
#define OTHER_RENDERER_TEXT_TEXT_LAYOUT_HPP

#include <string_view>

#include <glm/glm.hpp>

#include "core/defines.hpp"
#include "data-structures/std_container.hpp"

#include "text/font.hpp"

namespace other {

  enum class text_align : uint32_t {
    LEFT = 0,
    CENTER,
    RIGHT,

    NUM_TEXT_ALIGNS,
  };

  enum class text_vertical_align : uint32_t {
    TOP = 0,
    MIDDLE,
    BOTTOM,

    NUM_TEXT_VERTICAL_ALIGNS,
  };

  /// where and how a string is laid out. the rectangle's y grows upward, and its units
  ///  are whatever the caller draws in
  struct text_block {
    glm::vec2 area_min{ 0.f };
    glm::vec2 area_max{ 0.f };
    /// the height of an em in those units
    float size = 32.f;
    text_align align = text_align::LEFT;
    text_vertical_align vertical = text_vertical_align::TOP;
    /// a line too long for the rectangle is broken at its last space. one word too long
    ///  is not broken and runs out of the rectangle, as a line does when this is off
    bool wrap = true;
  };

  /// a glyph where it is drawn: left, bottom, right, top; and its place in the font's
  ///  texture: left, top, right, bottom
  struct placed_glyph {
    glm::vec4 plane{ 0.f };
    glm::vec4 uv{ 0.f };
  };

  struct text_extent {
    uint32_t lines = 0;
    /// of the longest line, and of all the lines, in the rectangle's units
    float width = 0.f;
    float height = 0.f;
  };

  /// UTF-8 in, the quads of what is drawn added to `out`. a character the font does not
  ///  have is drawn as its '?', or not at all where it has none
  text_extent lay_out_text(const font_table& table, const std::string_view text, const text_block& block, ostd::vector<placed_glyph>& out);

}  // namespace other

#endif  // OTHER_RENDERER_TEXT_TEXT_LAYOUT_HPP
