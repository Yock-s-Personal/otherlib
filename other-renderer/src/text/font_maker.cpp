/**
 * \file text/font_maker.cpp
 * the one file that includes FreeType's and msdf-atlas-gen's code
 **/
#include "text/font_maker.hpp"

#include <algorithm>
#include <cstring>
#include <thread>
#include <vector>

#include <msdfgen/msdfgen.h>

#include "core/logger.hpp"
#include "core/profiler.hpp"

#include <msdf-atlas-gen/BitmapAtlasStorage.h>
#include <msdf-atlas-gen/Charset.h>
#include <msdf-atlas-gen/FontGeometry.h>
#include <msdf-atlas-gen/GlyphGeometry.h>
#include <msdf-atlas-gen/ImmediateAtlasGenerator.h>
#include <msdf-atlas-gen/TightAtlasPacker.h>
#include <msdf-atlas-gen/glyph-generators.h>
#include <msdfgen/ext/import-font.h>

namespace other {

  namespace {

    /// over how many pixels of the texture a field runs from outside a glyph to inside
    constexpr double kDistanceRange = 4.0;
    /// a corner sharper than this, in radians, is kept as a corner
    constexpr double kCornerAngle = 3.0;
    constexpr double kMiterLimit = 1.0;
    constexpr uint32_t kMostThreads = 8;

    /// the libraries' handles, let go however the making ends
    struct opened_font {
      msdfgen::FreetypeHandle* library = nullptr;
      msdfgen::FontHandle* font = nullptr;

      opened_font() = default;
      opened_font(const opened_font&) = delete;
      opened_font& operator=(const opened_font&) = delete;
      ~opened_font() {
        if (font != nullptr) {
          msdfgen::destroyFont(font);
        }
        if (library != nullptr) {
          msdfgen::deinitializeFreetype(library);
        }
      }
    };

  }  // namespace

  font_data make_font(std::span<const uint8_t> bytes, const font_settings& settings, uint32_t threads) {
    PROFILE_SECTION("make_font");
    font_data made;
    if (bytes.empty()) {
      return made;
    }

    opened_font opened;
    opened.library = msdfgen::initializeFreetype();
    if (opened.library == nullptr) {
      CORE_LOG_ERROR("FreeType could not be started; no font is made");
      return made;
    }
    opened.font = msdfgen::loadFontData(opened.library, bytes.data(), static_cast<int>(bytes.size()));
    if (opened.font == nullptr) {
      return made;
    }

    for (const font_axis& axis : settings.axes) {
      const char tag[5] = { axis.tag[0], axis.tag[1], axis.tag[2], axis.tag[3], '\0' };
      if (!msdfgen::setFontVariationAxis(opened.library, opened.font, msdfgen::FontVariationAxis::Tag(tag), axis.value)) {
        CORE_LOG_WARN("the font has no '{}' to set; {} is not used", tag, axis.value);
      }
    }

    msdf_atlas::Charset characters;
    for (const character_range& range : font_ranges(settings)) {
      for (uint32_t character = range.first; character <= range.last; ++character) {
        characters.add(character);
      }
    }

    /// msdf-atlas-gen takes and fills these itself, and they are gone when this returns
    std::vector<msdf_atlas::GlyphGeometry> glyphs;
    msdf_atlas::FontGeometry geometry(&glyphs);
    /// a scale of 1 leaves every measure in ems
    if (geometry.loadCharset(opened.font, 1.0, characters) <= 0 || glyphs.empty()) {
      return made;
    }
    for (msdf_atlas::GlyphGeometry& glyph : glyphs) {
      glyph.edgeColoring(&msdfgen::edgeColoringInkTrap, kCornerAngle, 0);
    }

    msdf_atlas::TightAtlasPacker packer;
    packer.setDimensionsConstraint(msdf_atlas::DimensionsConstraint::MULTIPLE_OF_FOUR_SQUARE);
    packer.setScale(static_cast<double>(settings.glyph_size));
    packer.setPixelRange(kDistanceRange);
    packer.setMiterLimit(kMiterLimit);
    if (packer.pack(glyphs.data(), static_cast<int>(glyphs.size())) != 0) {
      CORE_LOG_ERROR("{} glyph(s) at {} px do not fit a texture; no font is made", glyphs.size(), settings.glyph_size);
      return made;
    }
    int width = 0;
    int height = 0;
    packer.getDimensions(width, height);
    if (width <= 0 || height <= 0) {
      return made;
    }

    if (threads == 0) {
      threads = std::clamp(std::thread::hardware_concurrency() / 2, 1u, kMostThreads);
    }
    msdf_atlas::ImmediateAtlasGenerator<float, 4, msdf_atlas::mtsdfGenerator, msdf_atlas::BitmapAtlasStorage<msdf_atlas::byte, 4>> generator(width, height);
    msdf_atlas::GeneratorAttributes attributes;
    /// outlines that cross themselves, which a variable font's often do, are read by
    ///  which side is inside and not by which way each one winds
    attributes.config.overlapSupport = true;
    attributes.scanlinePass = true;
    generator.setAttributes(attributes);
    generator.setThreadCount(static_cast<int>(threads));
    generator.generate(glyphs.data(), static_cast<int>(glyphs.size()));
    const msdfgen::BitmapConstRef<msdf_atlas::byte, 4> atlas = generator.atlasStorage();

    /// the atlas has its first row at the bottom, a texture of the engine's at the top
    made.width = static_cast<uint32_t>(atlas.width);
    made.height = static_cast<uint32_t>(atlas.height);
    made.pixels.resize(size_t{ made.width } * made.height * 4);
    const size_t row_bytes = size_t{ made.width } * 4;
    for (uint32_t row = 0; row < made.height; ++row) {
      std::memcpy(made.pixels.data() + row * row_bytes, atlas.pixels + (made.height - 1 - row) * row_bytes, row_bytes);
    }

    const msdfgen::FontMetrics& metrics = geometry.getMetrics();
    made.table.glyph_size = settings.glyph_size;
    made.table.distance_range = static_cast<float>(kDistanceRange);
    made.table.line_height = static_cast<float>(metrics.lineHeight);
    made.table.ascender = static_cast<float>(metrics.ascenderY);
    made.table.descender = static_cast<float>(metrics.descenderY);

    const double across = static_cast<double>(made.width);
    const double down = static_cast<double>(made.height);
    made.table.glyphs.reserve(glyphs.size());
    for (const msdf_atlas::GlyphGeometry& glyph : glyphs) {
      font_glyph entry{ .character = glyph.getCodepoint(), .advance = static_cast<float>(glyph.getAdvance()) };
      if (!glyph.isWhitespace()) {
        double left = 0.0;
        double bottom = 0.0;
        double right = 0.0;
        double top = 0.0;
        glyph.getQuadPlaneBounds(left, bottom, right, top);
        entry.plane = glm::vec4(glm::dvec4(left, bottom, right, top));
        glyph.getQuadAtlasBounds(left, bottom, right, top);
        entry.uv = glm::vec4(glm::dvec4(left / across, (down - top) / down, right / across, (down - bottom) / down));
      }
      made.table.glyphs.push_back(entry);
    }
    std::ranges::sort(made.table.glyphs, {}, &font_glyph::character);

    /// the spacing of pairs is kept by the glyphs' own numbers. a table of the engine's
    ///  is by character
    const auto character_of = [&glyphs](int index) -> uint32_t {
      const auto itr = std::ranges::find(glyphs, index, &msdf_atlas::GlyphGeometry::getIndex);
      return itr != glyphs.end() ? itr->getCodepoint() : 0u;
    };
    made.table.pairs.reserve(geometry.getKerning().size());
    for (const auto& [pair, advance] : geometry.getKerning()) {
      const uint32_t first = character_of(pair.first);
      const uint32_t second = character_of(pair.second);
      if (first != 0 && second != 0) {
        made.table.pairs.push_back({ .first = first, .second = second, .advance = static_cast<float>(advance) });
      }
    }
    std::ranges::sort(made.table.pairs, [](const font_pair& a, const font_pair& b) -> bool { return a.first != b.first ? a.first < b.first : a.second < b.second; });

    made.stamp = font_stamp(bytes, settings);
    return made;
  }

}  // namespace other
