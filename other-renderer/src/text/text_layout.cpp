/**
 * \file text/text_layout.cpp
 **/
#include "text/text_layout.hpp"

#include <algorithm>

#include "core/profiler.hpp"

namespace other {

  namespace {

    constexpr uint32_t kUnknownCharacter = 0xFFFD;
    /// a tab is this many spaces wide
    constexpr float kTabSpaces = 4.f;

    /// the next character of a UTF-8 string, and the string moved past it. bytes that
    ///  are no character are one unknown character each
    uint32_t next_character(std::string_view& text) {
      const auto byte = [&text](size_t at) -> uint32_t {
        return static_cast<uint8_t>(text[at]);
      };
      const uint32_t lead = byte(0);
      size_t length = 1;
      uint32_t character = lead;
      if (lead >= 0xF0 && lead < 0xF8) {
        length = 4;
        character = lead & 0x07;
      } else if (lead >= 0xE0) {
        length = 3;
        character = lead & 0x0F;
      } else if (lead >= 0xC0) {
        length = 2;
        character = lead & 0x1F;
      } else if (lead >= 0x80) {
        text.remove_prefix(1);
        return kUnknownCharacter;
      }
      if (lead >= 0xF8 || text.size() < length) {
        text.remove_prefix(1);
        return kUnknownCharacter;
      }
      for (size_t at = 1; at < length; ++at) {
        if ((byte(at) & 0xC0) != 0x80) {
          text.remove_prefix(1);
          return kUnknownCharacter;
        }
        character = (character << 6) | (byte(at) & 0x3F);
      }
      text.remove_prefix(length);
      return character;
    }

    /// a glyph on its line, its pen in ems from the line's start
    struct line_glyph {
      const font_glyph* glyph = nullptr;
      float pen = 0.f;
    };

    struct line {
      size_t first = 0;
      size_t count = 0;
      float width = 0.f;
    };

  }  // namespace

  text_extent lay_out_text(const font_table& table, const std::string_view text, const text_block& block, ostd::vector<placed_glyph>& out) {
    PROFILE_SECTION("lay_out_text");
    text_extent extent;
    if (text.empty() || block.size <= 0.f || table.glyphs.empty()) {
      return extent;
    }

    const font_glyph* unknown = table.find('?');
    const font_glyph* space = table.find(' ');
    const float space_advance = space != nullptr ? space->advance : 0.25f;
    /// in ems, as everything is until the quads are written
    const float widest = block.wrap ? (block.area_max.x - block.area_min.x) / block.size : 0.f;

    ostd::vector<line_glyph> glyphs;
    ostd::vector<line> lines;
    glyphs.reserve(text.size());

    size_t line_first = 0;
    /// where the word being read began, and the pen there; and the pen after the word
    ///  before it, which is the line's width if the line is broken at this word
    size_t word_first = 0;
    float word_pen = 0.f;
    float before_word = 0.f;
    float pen = 0.f;
    uint32_t previous = 0;

    const auto end_line = [&](size_t count, float width) {
      lines.push_back({ .first = line_first, .count = count, .width = width });
      extent.width = std::max(extent.width, width);
    };

    std::string_view rest = text;
    while (!rest.empty()) {
      const uint32_t character = next_character(rest);
      if (character == '\r') {
        continue;
      }
      if (character == '\n') {
        end_line(glyphs.size() - line_first, pen);
        line_first = glyphs.size();
        word_first = line_first;
        word_pen = 0.f;
        before_word = 0.f;
        pen = 0.f;
        previous = 0;
        continue;
      }
      if (character == ' ' || character == '\t') {
        /// the width of the line so far is kept without the spaces that end it
        if (previous != ' ' && previous != '\t') {
          before_word = pen;
        }
        pen += character == ' ' ? space_advance : space_advance * kTabSpaces;
        word_first = glyphs.size();
        word_pen = pen;
        previous = character;
        continue;
      }

      const font_glyph* glyph = table.find(character);
      if (glyph == nullptr) {
        glyph = unknown;
      }
      if (glyph == nullptr) {
        continue;
      }
      pen += previous != 0 ? table.pair_spacing(previous, glyph->character) : 0.f;

      /// past the rectangle's width, and not the line's first word: the word goes to a
      ///  line of its own, with what is already read of it
      if (widest > 0.f && pen + glyph->advance > widest && word_first > line_first) {
        end_line(word_first - line_first, before_word);
        for (size_t at = word_first; at < glyphs.size(); ++at) {
          glyphs[at].pen -= word_pen;
        }
        pen -= word_pen;
        line_first = word_first;
        word_pen = 0.f;
        before_word = 0.f;
      }

      glyphs.push_back({ .glyph = glyph, .pen = pen });
      pen += glyph->advance;
      previous = glyph->character;
    }
    const bool ends_in_space = previous == ' ' || previous == '\t';
    end_line(glyphs.size() - line_first, ends_in_space ? before_word : pen);

    extent.lines = static_cast<uint32_t>(lines.size());
    const float lines_height = (static_cast<float>(lines.size() - 1) * table.line_height + table.ascender - table.descender) * block.size;
    extent.width *= block.size;
    extent.height = lines_height;

    float top = block.area_max.y;
    switch (block.vertical) {
      case text_vertical_align::MIDDLE: top = (block.area_min.y + block.area_max.y) * 0.5f + lines_height * 0.5f; break;
      case text_vertical_align::BOTTOM: top = block.area_min.y + lines_height; break;
      default: break;
    }

    out.reserve(out.size() + glyphs.size());
    float baseline = top - table.ascender * block.size;
    for (const line& placed : lines) {
      const float width = placed.width * block.size;
      float left = block.area_min.x;
      switch (block.align) {
        case text_align::CENTER: left = (block.area_min.x + block.area_max.x) * 0.5f - width * 0.5f; break;
        case text_align::RIGHT: left = block.area_max.x - width; break;
        default: break;
      }

      for (size_t at = placed.first; at < placed.first + placed.count; ++at) {
        const font_glyph& glyph = *glyphs[at].glyph;
        /// nothing to draw for a glyph that only moves the pen
        if (glyph.plane.x == glyph.plane.z || glyph.plane.y == glyph.plane.w) {
          continue;
        }
        const float pen_at = left + glyphs[at].pen * block.size;
        out.push_back({
          .plane = { pen_at + glyph.plane.x * block.size, baseline + glyph.plane.y * block.size, pen_at + glyph.plane.z * block.size, baseline + glyph.plane.w * block.size },
          .uv = glyph.uv,
        });
      }
      baseline -= table.line_height * block.size;
    }
    return extent;
  }

}  // namespace other
