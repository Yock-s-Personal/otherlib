/**
 * \file text/font.cpp
 **/
#include "text/font.hpp"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>

#include <toml++/toml.hpp>

#include <xxHash/xxh3.h>

#include "core/logger.hpp"
#include "core/profiler.hpp"

#include "gpu_resource/texture.hpp"
#include "renderer/renderer_backend.hpp"

namespace other {

  namespace {

    constexpr std::array<character_range, 2> kDefaultRanges = { character_range{ 0x20, 0x7E }, character_range{ 0xA0, 0xFF } };
    constexpr uint32_t kSmallestGlyphSize = 8;
    constexpr uint32_t kLargestGlyphSize = 256;
    /// the last character there is
    constexpr uint32_t kLastCharacter = 0x10FFFF;

    /// raised when the same font and settings would be made into something else: another
    ///  way of making the fields, another layout of the texture
    constexpr uint32_t kFontMakerVersion = 1;

    constexpr std::array<char, 4> kBakedFontMagic = { 'O', 'F', 'N', 'T' };

    /// the head of a baked font's file. the glyphs, the pairs and the pixels follow it
    struct baked_font_header {
      std::array<char, 4> magic = kBakedFontMagic;
      uint32_t version = kBakedFontFormatVersion;
      uint64_t stamp = 0;
      uint32_t width = 0;
      uint32_t height = 0;
      uint32_t glyph_size = 0;
      float distance_range = 0.f;
      float line_height = 0.f;
      float ascender = 0.f;
      float descender = 0.f;
      uint32_t glyph_count = 0;
      uint32_t pair_count = 0;
      uint32_t unused = 0;
    };
    static_assert(sizeof(baked_font_header) == 56, "a baked font's head is written as it lies in memory.");
    static_assert(sizeof(font_glyph) == 40 && sizeof(font_pair) == 12, "a baked font's tables are written as they lie in memory.");

    /// a texture this large on a side is no font's: a file that claims one is not read
    constexpr uint32_t kLargestAtlasSide = 16384;

    opt<baked_font_header> read_header(std::ifstream& in) {
      baked_font_header header;
      in.read(reinterpret_cast<char*>(&header), sizeof(header));
      if (!in || header.magic != kBakedFontMagic || header.version != kBakedFontFormatVersion) {
        return std::nullopt;
      }
      if (header.width == 0 || header.height == 0 || header.width > kLargestAtlasSide || header.height > kLargestAtlasSide || header.glyph_count == 0) {
        return std::nullopt;
      }
      return header;
    }

  }  // namespace

  const font_glyph* font_table::find(uint32_t character) const {
    const auto itr = std::ranges::lower_bound(glyphs, character, {}, &font_glyph::character);
    return itr != glyphs.end() && itr->character == character ? &*itr : nullptr;
  }

  float font_table::pair_spacing(uint32_t first, uint32_t second) const {
    if (pairs.empty()) {
      return 0.f;
    }
    const uint64_t wanted = (uint64_t{ first } << 32) | second;
    const auto itr = std::ranges::lower_bound(pairs, wanted, {}, [](const font_pair& pair) -> uint64_t { return (uint64_t{ pair.first } << 32) | pair.second; });
    return itr != pairs.end() && itr->first == first && itr->second == second ? itr->advance : 0.f;
  }

  std::span<const character_range> font_ranges(const font_settings& settings) {
    if (settings.ranges.empty()) {
      return kDefaultRanges;
    }
    return settings.ranges;
  }

  uint64_t font_stamp(std::span<const uint8_t> bytes, const font_settings& settings) {
    PROFILE_SECTION("font_stamp");
    XXH3_state_t state;
    XXH3_64bits_reset(&state);
    XXH3_64bits_update(&state, bytes.data(), bytes.size());
    const std::array<uint32_t, 3> versions = { kFontMakerVersion, kBakedFontFormatVersion, settings.glyph_size };
    XXH3_64bits_update(&state, versions.data(), sizeof(versions));
    for (const character_range& range : font_ranges(settings)) {
      XXH3_64bits_update(&state, &range, sizeof(range));
    }
    for (const font_axis& axis : settings.axes) {
      XXH3_64bits_update(&state, axis.tag.data(), axis.tag.size());
      XXH3_64bits_update(&state, &axis.value, sizeof(axis.value));
    }
    return XXH3_64bits_digest(&state);
  }

  font_settings read_font_settings(const filepath& font_file, ostd::vector<std::string>& warnings) {
    PROFILE_SECTION("read_font_settings");
    font_settings settings;

    filepath settings_file = font_file;
    settings_file += kFontSettingsSuffix;
    std::error_code ec;
    if (!std::filesystem::is_regular_file(settings_file, ec)) {
      return settings;
    }

    toml::table root;
    try {
      root = toml::parse_file(settings_file.string());
    } catch (const toml::parse_error& e) {
      warnings.push_back(std::format("malformed settings '{}' ({}); the font is made with the defaults", settings_file.string(), std::string{ e.description() }));
      return settings;
    } catch (const std::exception& e) {
      warnings.push_back(std::format("malformed settings '{}' ({}); the font is made with the defaults", settings_file.string(), e.what()));
      return settings;
    }

    const toml::table* table = root["font"].as_table();
    if (table == nullptr) {
      warnings.push_back(std::format("settings '{}' have no [font] table; the font is made with the defaults", settings_file.string()));
      return settings;
    }

    const int64_t size = (*table)["size"].value_or(int64_t{ settings.glyph_size });
    if (size < kSmallestGlyphSize || size > kLargestGlyphSize) {
      warnings.push_back(std::format("font size {} is outside {} to {}; {} is used", size, kSmallestGlyphSize, kLargestGlyphSize, settings.glyph_size));
    } else {
      settings.glyph_size = static_cast<uint32_t>(size);
    }

    if (const toml::array* ranges = (*table)["ranges"].as_array(); ranges != nullptr) {
      for (const toml::node& entry : *ranges) {
        const toml::array* pair = entry.as_array();
        const opt<int64_t> first = pair != nullptr && pair->size() == 2 ? (*pair)[0].value<int64_t>() : std::nullopt;
        const opt<int64_t> last = pair != nullptr && pair->size() == 2 ? (*pair)[1].value<int64_t>() : std::nullopt;
        if (!first.has_value() || !last.has_value() || *first < 0 || *last < *first || *last > kLastCharacter) {
          warnings.push_back(std::format("settings '{}': a range is two numbers, the first not above the second; one is left out", settings_file.string()));
          continue;
        }
        settings.ranges.push_back({ .first = static_cast<uint32_t>(*first), .last = static_cast<uint32_t>(*last) });
      }
    }

    if (const toml::table* axes = (*table)["axes"].as_table(); axes != nullptr) {
      for (const auto& [tag, value] : *axes) {
        const opt<double> number = value.value<double>();
        if (tag.str().size() != 4 || !number.has_value()) {
          warnings.push_back(std::format("settings '{}': an axis is a tag of four letters and a number; '{}' is left out", settings_file.string(), tag.str()));
          continue;
        }
        font_axis axis{ .value = static_cast<float>(*number) };
        std::memcpy(axis.tag.data(), tag.str().data(), axis.tag.size());
        settings.axes.push_back(axis);
      }
    }
    return settings;
  }

  ostd::vector<uint8_t> read_font_bytes(const filepath& file) {
    PROFILE_SECTION("read_font_bytes");
    ostd::vector<uint8_t> bytes;
    std::ifstream in(file, std::ios::binary | std::ios::ate);
    if (!in) {
      return bytes;
    }
    const std::streamsize size = in.tellg();
    if (size <= 0) {
      return bytes;
    }
    bytes.resize(static_cast<size_t>(size));
    in.seekg(0);
    in.read(reinterpret_cast<char*>(bytes.data()), size);
    if (!in) {
      bytes.clear();
    }
    return bytes;
  }

  bool write_baked_font(const font_data& data, const filepath& file) {
    PROFILE_SECTION("write_baked_font");
    if (!data.valid()) {
      return false;
    }

    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    /// written under another name and then given its own, so that a reader never finds
    ///  half a font
    filepath partial = file;
    partial += ".part";
    {
      std::ofstream out(partial, std::ios::binary | std::ios::trunc);
      if (!out) {
        return false;
      }
      const baked_font_header header{
        .stamp = data.stamp,
        .width = data.width,
        .height = data.height,
        .glyph_size = data.table.glyph_size,
        .distance_range = data.table.distance_range,
        .line_height = data.table.line_height,
        .ascender = data.table.ascender,
        .descender = data.table.descender,
        .glyph_count = static_cast<uint32_t>(data.table.glyphs.size()),
        .pair_count = static_cast<uint32_t>(data.table.pairs.size()),
      };
      out.write(reinterpret_cast<const char*>(&header), sizeof(header));
      out.write(reinterpret_cast<const char*>(data.table.glyphs.data()), static_cast<std::streamsize>(data.table.glyphs.size() * sizeof(font_glyph)));
      out.write(reinterpret_cast<const char*>(data.table.pairs.data()), static_cast<std::streamsize>(data.table.pairs.size() * sizeof(font_pair)));
      out.write(reinterpret_cast<const char*>(data.pixels.data()), static_cast<std::streamsize>(data.pixels.size()));
      if (!out) {
        return false;
      }
    }
    std::filesystem::rename(partial, file, ec);
    if (ec) {
      std::filesystem::remove(partial, ec);
      return false;
    }
    return true;
  }

  opt<uint64_t> read_baked_font_stamp(const filepath& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) {
      return std::nullopt;
    }
    const opt<baked_font_header> header = read_header(in);
    return header.has_value() ? opt<uint64_t>{ header->stamp } : std::nullopt;
  }

  opt<font_data> read_baked_font(const filepath& file) {
    PROFILE_SECTION("read_baked_font");
    std::ifstream in(file, std::ios::binary);
    if (!in) {
      return std::nullopt;
    }
    const opt<baked_font_header> header = read_header(in);
    if (!header.has_value()) {
      return std::nullopt;
    }

    /// what the head says is held to the file's size before anything is made room for
    std::error_code ec;
    const uintmax_t file_size = std::filesystem::file_size(file, ec);
    const uintmax_t wanted = sizeof(baked_font_header) + uintmax_t{ header->glyph_count } * sizeof(font_glyph) + uintmax_t{ header->pair_count } * sizeof(font_pair) +
      uintmax_t{ header->width } * header->height * 4;
    if (ec || file_size != wanted) {
      return std::nullopt;
    }

    font_data data;
    data.stamp = header->stamp;
    data.width = header->width;
    data.height = header->height;
    data.table.glyph_size = header->glyph_size;
    data.table.distance_range = header->distance_range;
    data.table.line_height = header->line_height;
    data.table.ascender = header->ascender;
    data.table.descender = header->descender;
    data.table.glyphs.resize(header->glyph_count);
    data.table.pairs.resize(header->pair_count);
    data.pixels.resize(size_t{ header->width } * header->height * 4);
    in.read(reinterpret_cast<char*>(data.table.glyphs.data()), static_cast<std::streamsize>(data.table.glyphs.size() * sizeof(font_glyph)));
    in.read(reinterpret_cast<char*>(data.table.pairs.data()), static_cast<std::streamsize>(data.table.pairs.size() * sizeof(font_pair)));
    in.read(reinterpret_cast<char*>(data.pixels.data()), static_cast<std::streamsize>(data.pixels.size()));
    if (!in || !std::ranges::is_sorted(data.table.glyphs, {}, &font_glyph::character)) {
      return std::nullopt;
    }
    return data;
  }

  resource_handle upload_font_texture(const std::string& name, const font_data& data) {
    PROFILE_SECTION("upload_font_texture");
    OTHER_ASSERT(data.valid(), "upload_font_texture called with a font that was not made: '{}'", name);

    auto* renderer = subsystem<renderer_backend>::get();
    OTHER_ASSERT(renderer != nullptr, "Renderer backend subsystem is not available in upload_font_texture");

    resource_handle handle = renderer->api()->create_resource(name, resource_type::TEXTURE);
    if (handle.id == 0) {
      CORE_LOG_ERROR("Failed to create a font's texture with name: {}", name);
      return { 0, resource_type::EMPTY };
    }

    texture& made = *renderer->api()->get_resource_as<texture>(handle);
    /// a distance field is read between its pixels and never smaller than it was made:
    ///  smaller levels would mix the fields of neighbouring glyphs
    made.set_type(texture::tex_type::TEXTURE_2D)
      .set_format(texture::format::RGBA8)
      .set_size(data.width, data.height)
      .set_generate_mips(false)
      .set_filter(texture::filter::LINEAR, texture::filter::LINEAR)
      .set_wrap_mode(texture::wrap::CLAMP_TO_EDGE, texture::wrap::CLAMP_TO_EDGE)
      .set_data(const_cast<uint8_t*>(data.pixels.data()), data.pixels.size());
    made.finalize_texture();

    /// the pixels belong to the caller
    made.data = nullptr;
    made.data_size = 0;
    return handle;
  }

}  // namespace other
