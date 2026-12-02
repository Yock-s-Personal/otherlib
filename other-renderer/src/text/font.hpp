/**
 * \file text/font.hpp
 * what a font is to the engine: one texture of its glyphs as distance fields, and a table
 * of where each glyph is and how it is spaced. nothing here names the libraries that make
 * one, which only text/font_maker.cpp includes
 **/
#ifndef OTHER_RENDERER_TEXT_FONT_HPP
#define OTHER_RENDERER_TEXT_FONT_HPP

#include <array>
#include <span>
#include <string>

#include <glm/glm.hpp>

#include "core/defines.hpp"
#include "data-structures/std_container.hpp"

#include "gpu_resource/renderer_resource.hpp"

namespace other {

  /// the version of a baked font's file. a file of another version is not read: the
  ///  font is made again from its source, and a package without the source has no font
  constexpr inline uint32_t kBakedFontFormatVersion = 1;
  constexpr inline std::string_view kBakedFontExtension = ".ofont";
  /// a font's settings are beside it under its whole name and this
  constexpr inline std::string_view kFontSettingsSuffix = ".odecl.toml";
  /// what a text that names no font is drawn in, where no config says otherwise
  constexpr inline std::string_view kEngineGameFont = "engine://resources/fonts/BlexMonoNerdFont-Regular.ttf";

  /// characters a font is made with, both ends among them
  struct character_range {
    uint32_t first = 0;
    uint32_t last = 0;

    constexpr auto operator<=>(const character_range&) const = default;
  };

  /// one thing a variable font has to choose, by its four-letter tag: "wght" 700
  struct font_axis {
    std::array<char, 4> tag = {};
    float value = 0.f;

    constexpr auto operator<=>(const font_axis&) const = default;
  };

  struct font_settings {
    /// how many pixels of the texture an em is. larger keeps finer detail and costs
    ///  texture; the size text is drawn at has nothing to do with it
    uint32_t glyph_size = 48;
    /// Basic Latin and Latin-1 where none are given
    ostd::vector<character_range> ranges = {};
    ostd::vector<font_axis> axes = {};

    bool operator==(const font_settings&) const = default;
  };

  struct font_glyph {
    uint32_t character = 0;
    /// how far the pen moves after it, in ems
    float advance = 0.f;
    /// its quad from the pen on the baseline, in ems: left, bottom, right, top. a glyph
    ///  with nothing to draw, a space, has none
    glm::vec4 plane{ 0.f };
    /// the same quad in the texture, 0 to 1 with the texture's first row at 0: left,
    ///  top, right, bottom
    glm::vec4 uv{ 0.f };
  };

  /// what is added to the first one's advance when the second follows it, in ems
  struct font_pair {
    uint32_t first = 0;
    uint32_t second = 0;
    float advance = 0.f;
  };

  struct font_table {
    uint32_t glyph_size = 0;
    /// over how many pixels of the texture a field runs from outside a glyph to inside
    float distance_range = 0.f;
    /// from one baseline to the next, and how far a line reaches above and below its
    ///  baseline, in ems. the descender is below, and negative
    float line_height = 0.f;
    float ascender = 0.f;
    float descender = 0.f;
    /// by character, and by first then second
    ostd::vector<font_glyph> glyphs = {};
    ostd::vector<font_pair> pairs = {};

    const font_glyph* find(uint32_t character) const;
    float pair_spacing(uint32_t first, uint32_t second) const;
  };

  /// a font as it is made and as a baked file holds it: nothing of the GPU yet
  struct font_data {
    font_table table = {};
    uint32_t width = 0;
    uint32_t height = 0;
    /// four channels a pixel, the first row the top: three of a distance field with
    ///  corners kept and the plain distance in the fourth
    ostd::vector<uint8_t> pixels = {};
    /// what it was made from: font_stamp of the font's bytes and its settings
    uint64_t stamp = 0;

    bool valid() const { return width > 0 && height > 0 && pixels.size() == size_t{ width } * height * 4 && !table.glyphs.empty(); }
  };

  /// a font the renderer holds: its table and its texture
  struct font {
    font_table table = {};
    resource_handle texture = {};
  };

  /// one number for a font's bytes, its settings and the version of what is made of them.
  ///  a baked font with another stamp is of another font, or other settings, and is stale
  uint64_t font_stamp(std::span<const uint8_t> bytes, const font_settings& settings);

  /// the characters a font with these settings is made with
  std::span<const character_range> font_ranges(const font_settings& settings);

  /// the settings beside a font file, or the defaults where there is no such file. what
  ///  is wrong in the file is said in warnings and left at its default
  font_settings read_font_settings(const filepath& font_file, ostd::vector<std::string>& warnings);

  ostd::vector<uint8_t> read_font_bytes(const filepath& file);

  bool write_baked_font(const font_data& data, const filepath& file);
  /// nothing for a file that is not there, is cut short, or is of another version
  opt<font_data> read_baked_font(const filepath& file);
  /// the stamp alone, without the pixels being read
  opt<uint64_t> read_baked_font_stamp(const filepath& file);

  /// a font's texture handed to the GPU. main thread only
  resource_handle upload_font_texture(const std::string& name, const font_data& data);

}  // namespace other

#endif  // OTHER_RENDERER_TEXT_FONT_HPP
