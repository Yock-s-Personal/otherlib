/**
 * \file font-libraries/check.cpp
 * a font's bytes to a four-channel atlas and its table, by the calls the engine makes.
 * it is linked so that a function missing from a bare library is an error where the
 * library is built, and it prints sums that two builds of the libraries can be held to
 **/
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include <msdfgen/msdfgen.h>

#include <msdf-atlas-gen/BitmapAtlasStorage.h>
#include <msdf-atlas-gen/Charset.h>
#include <msdf-atlas-gen/FontGeometry.h>
#include <msdf-atlas-gen/GlyphGeometry.h>
#include <msdf-atlas-gen/ImmediateAtlasGenerator.h>
#include <msdf-atlas-gen/TightAtlasPacker.h>
#include <msdf-atlas-gen/glyph-generators.h>
#include <msdfgen/ext/import-font.h>

/// font_check <font file> [weight]
int main(int argc, char** argv) {
  if (argc < 2) {
    std::printf("font_check <font file> [weight]\n");
    return 1;
  }
  std::FILE* file = std::fopen(argv[1], "rb");
  if (file == nullptr) {
    std::printf("%s cannot be opened\n", argv[1]);
    return 1;
  }
  std::fseek(file, 0, SEEK_END);
  std::vector<unsigned char> bytes(static_cast<size_t>(std::ftell(file)));
  std::fseek(file, 0, SEEK_SET);
  const size_t read = std::fread(bytes.data(), 1, bytes.size(), file);
  std::fclose(file);

  const auto began = std::chrono::steady_clock::now();
  msdfgen::FreetypeHandle* freetype = msdfgen::initializeFreetype();
  msdfgen::FontHandle* font = msdfgen::loadFontData(freetype, bytes.data(), static_cast<int>(read));
  if (font == nullptr) {
    std::printf("%s is not a font\n", argv[1]);
    return 1;
  }
  if (argc > 2) {
    const bool set = msdfgen::setFontVariationAxis(freetype, font, msdfgen::FontVariationAxis::Tag("wght"), std::atof(argv[2]));
    std::printf("weight %s %s; ", argv[2], set ? "set" : "not set");
  }

  msdf_atlas::Charset characters;
  for (msdf_atlas::unicode_t c = 0x20; c <= 0x7E; ++c) {
    characters.add(c);
  }
  for (msdf_atlas::unicode_t c = 0xA0; c <= 0xFF; ++c) {
    characters.add(c);
  }
  std::vector<msdf_atlas::GlyphGeometry> glyphs;
  msdf_atlas::FontGeometry geometry(&glyphs);
  geometry.loadCharset(font, 1.0, characters);
  for (msdf_atlas::GlyphGeometry& glyph : glyphs) {
    glyph.edgeColoring(&msdfgen::edgeColoringInkTrap, 3.0, 0);
  }

  msdf_atlas::TightAtlasPacker packer;
  packer.setDimensionsConstraint(msdf_atlas::DimensionsConstraint::MULTIPLE_OF_FOUR_SQUARE);
  packer.setScale(48.0);
  packer.setPixelRange(4.0);
  packer.setMiterLimit(1.0);
  packer.pack(glyphs.data(), static_cast<int>(glyphs.size()));
  int width = 0;
  int height = 0;
  packer.getDimensions(width, height);

  msdf_atlas::ImmediateAtlasGenerator<float, 4, msdf_atlas::mtsdfGenerator, msdf_atlas::BitmapAtlasStorage<msdf_atlas::byte, 4>> generator(width, height);
  generator.setAttributes(msdf_atlas::GeneratorAttributes{});
  generator.setThreadCount(8);
  generator.generate(glyphs.data(), static_cast<int>(glyphs.size()));
  const msdfgen::BitmapConstRef<msdf_atlas::byte, 4> atlas = generator.atlasStorage();
  const double took = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();

  uint64_t pixels = 1469598103934665603ull;
  for (int i = 0; i < atlas.width * atlas.height * 4; ++i) {
    pixels = (pixels ^ atlas.pixels[i]) * 1099511628211ull;
  }
  double table = 0.0;
  for (const msdf_atlas::GlyphGeometry& glyph : glyphs) {
    double left = 0.0;
    double bottom = 0.0;
    double right = 0.0;
    double top = 0.0;
    glyph.getQuadAtlasBounds(left, bottom, right, top);
    table += left + bottom * 3.0 + right * 5.0 + top * 7.0 + glyph.getAdvance() * 11.0;
  }
  double pair = 0.0;
  geometry.getAdvance(pair, 'A', 'V');
  std::printf("%d glyphs, atlas %d x %d, pixels %016llx, table %.6f, A then V %.6f, %d pairs, line height %.6f, %.1f ms\n", static_cast<int>(glyphs.size()),
              atlas.width, atlas.height, static_cast<unsigned long long>(pixels), table, pair, static_cast<int>(geometry.getKerning().size()),
              geometry.getMetrics().lineHeight, took);

  msdfgen::destroyFont(font);
  msdfgen::deinitializeFreetype(freetype);
  return 0;
}
