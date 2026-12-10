/**
 * \file tests/renderer/texture_importer_tests.cpp
 *
 * the cpu half of loading a texture: a file decoded to four bytes a pixel, whatever its
 * size, and a picture of floats (.hdr) to four floats a pixel
 **/
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <span>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "memory/arena.hpp"

#include "gpu_resource/texture_exporter.hpp"
#include "gpu_resource/texture_importer.hpp"

#include "other_test.hpp"

namespace other {

  class texture_importer_tests : public other_test {
   protected:
    /// a bitmap of 24 bits a pixel, its rows written bottom first as the format has them:
    ///  blue rises with the row and green with the column
    static filepath write_bitmap(const std::string_view name, int32_t width, int32_t height) {
      const filepath dir = std::filesystem::temp_directory_path() / "other-texture-importer-tests";
      std::filesystem::create_directories(dir);
      const filepath path = dir / name;

      const int32_t row = (width * 3 + 3) & ~3;
      std::vector<uint8_t> bytes(54 + static_cast<size_t>(row) * height, 0);
      const auto put = [&bytes](size_t at, uint32_t value) {
        for (size_t i = 0; i < 4; ++i) {
          bytes[at + i] = static_cast<uint8_t>(value >> (8 * i));
        }
      };
      bytes[0] = 'B';
      bytes[1] = 'M';
      put(2, static_cast<uint32_t>(bytes.size()));
      put(10, 54);
      put(14, 40);
      put(18, static_cast<uint32_t>(width));
      put(22, static_cast<uint32_t>(height));
      bytes[26] = 1;
      bytes[28] = 24;
      put(34, static_cast<uint32_t>(row * height));
      for (int32_t y = 0; y < height; ++y) {
        uint8_t* at = bytes.data() + 54 + static_cast<size_t>(y) * row;
        for (int32_t x = 0; x < width; ++x, at += 3) {
          at[0] = static_cast<uint8_t>(y % 251);
          at[1] = static_cast<uint8_t>(x % 241);
          at[2] = 200;
        }
      }
      std::ofstream file(path, std::ios::binary | std::ios::trunc);
      file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
      return path;
    }

    /// a Radiance picture (.hdr) of one colour, its pixels written flat as the format
    ///  allows of a narrow one: three mantissas and the exponent they share
    static filepath write_radiance(const std::string_view name, int32_t width, int32_t height, const std::array<uint8_t, 4>& pixel) {
      const filepath dir = std::filesystem::temp_directory_path() / "other-texture-importer-tests";
      std::filesystem::create_directories(dir);
      const filepath path = dir / name;

      std::ofstream file(path, std::ios::binary | std::ios::trunc);
      file << "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n"
           << std::format("-Y {} +X {}\n", height, width);
      for (int32_t i = 0; i < width * height; ++i) {
        file.write(reinterpret_cast<const char*>(pixel.data()), static_cast<std::streamsize>(pixel.size()));
      }
      return path;
    }
  };

  TEST_F(texture_importer_tests, a_picture_of_floats_is_decoded_to_four_floats_a_pixel) {
    /// 128, 64 and 32 parts of 256, times two to the third: 4, 2 and 1
    const filepath file = write_radiance("bright.hdr", 4, 2, { 128, 64, 32, 131 });
    const texture_importer::texture_data data = texture_importer::load_texture_data(file);
    ASSERT_TRUE(data.valid());
    EXPECT_EQ(data.width, 4);
    EXPECT_EQ(data.height, 2);
    EXPECT_TRUE(data.pixels.empty());
    ASSERT_EQ(data.floats.size(), 4u * 2u * 4u);
    EXPECT_FLOAT_EQ(data.floats[0], 4.f);
    EXPECT_FLOAT_EQ(data.floats[1], 2.f);
    EXPECT_FLOAT_EQ(data.floats[2], 1.f);
    EXPECT_FLOAT_EQ(data.floats[3], 1.f);
    EXPECT_FLOAT_EQ(data.floats[28], 4.f);
  }

  TEST_F(texture_importer_tests, a_float_brighter_than_a_texture_holds_is_held_to_what_it_does) {
    /// 255 parts of 256 times two to the thirty-second
    const filepath file = write_radiance("sun.hdr", 4, 2, { 255, 255, 255, 160 });
    const texture_importer::texture_data data = texture_importer::load_texture_data(file);
    ASSERT_TRUE(data.valid());
    ASSERT_EQ(data.floats.size(), 4u * 2u * 4u);
    for (size_t i = 0; i < data.floats.size(); i += 4) {
      EXPECT_FLOAT_EQ(data.floats[i], texture_importer::kMostFloatPixel);
      EXPECT_FLOAT_EQ(data.floats[i + 3], 1.f);
    }
  }

  TEST_F(texture_importer_tests, a_small_picture_is_decoded_to_four_bytes_a_pixel) {
    const filepath file = write_bitmap("small.bmp", 8, 4);
    const texture_importer::texture_data data = texture_importer::load_texture_data(file);
    ASSERT_TRUE(data.valid());
    EXPECT_EQ(data.width, 8);
    EXPECT_EQ(data.height, 4);
    EXPECT_EQ(data.source_channels, 3);
    ASSERT_EQ(data.pixels.size(), 8u * 4u * 4u);
    EXPECT_EQ(data.pixels[0], 200);
    EXPECT_EQ(data.pixels[3], 255);
  }

  TEST_F(texture_importer_tests, pixels_made_into_a_png_are_read_from_it_as_they_were) {
    /// 5 by 3: red rises with the column, green with the row, and each pixel less solid than the last
    std::vector<uint8_t> pixels(5u * 3u * 4u);
    for (size_t at = 0; at < 15; ++at) {
      pixels[at * 4] = static_cast<uint8_t>((at % 5) * 50);
      pixels[at * 4 + 1] = static_cast<uint8_t>((at / 5) * 100);
      pixels[at * 4 + 2] = 7;
      pixels[at * 4 + 3] = static_cast<uint8_t>(255 - at * 10);
    }
    const filepath dir = std::filesystem::temp_directory_path() / "other-texture-importer-tests";
    std::filesystem::create_directories(dir);
    const auto written_and_read = [&dir](const std::string_view name, const ostd::vector<uint8_t>& png) -> texture_importer::texture_data {
      const filepath file = dir / name;
      std::ofstream out{ file, std::ios::binary | std::ios::trunc };
      out.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
      out.close();
      return texture_importer::load_texture_data(file);
    };

    const ostd::vector<uint8_t> whole = texture_exporter::png_of(pixels, { 5, 3 });
    ASSERT_GT(whole.size(), 8u);
    EXPECT_EQ(whole[1], 'P');
    const texture_importer::texture_data back = written_and_read("made.png", whole);
    ASSERT_TRUE(back.valid());
    EXPECT_EQ(back.width, 5);
    EXPECT_EQ(back.height, 3);
    ASSERT_EQ(back.pixels.size(), pixels.size());
    EXPECT_TRUE(std::equal(pixels.begin(), pixels.end(), back.pixels.begin()));

    /// solid: the colours as they were, and every pixel wholly solid
    const texture_importer::texture_data solid = written_and_read("made-solid.png", texture_exporter::png_of(pixels, { 5, 3 }, true));
    ASSERT_TRUE(solid.valid());
    ASSERT_EQ(solid.pixels.size(), pixels.size());
    for (size_t at = 0; at < 15; ++at) {
      EXPECT_EQ(solid.pixels[at * 4], pixels[at * 4]) << at;
      EXPECT_EQ(solid.pixels[at * 4 + 1], pixels[at * 4 + 1]) << at;
      EXPECT_EQ(solid.pixels[at * 4 + 3], 255) << at;
    }

    /// pixels that are not the size's make no file
    EXPECT_TRUE(texture_exporter::png_of(pixels, { 5, 4 }).empty());
    EXPECT_TRUE(texture_exporter::png_of(pixels, { 0, 3 }).empty());
  }

  TEST_F(texture_importer_tests, a_file_that_is_no_picture_is_no_texture) {
    EXPECT_FALSE(texture_importer::load_texture_data(std::filesystem::temp_directory_path() / "other-texture-importer-tests" / "not-there.png").valid());
  }

  /// regression: 2048 x 2048 at four bytes a pixel is 16 bytes more than the arena's largest
  ///  block could hold, and loading one ended the process
  TEST_F(texture_importer_tests, a_picture_of_2048_by_2048_is_decoded_whole) {
    constexpr int32_t kSide = 2048;
    const filepath file = write_bitmap("two-thousand.bmp", kSide, kSide);
    const texture_importer::texture_data data = texture_importer::load_texture_data(file);
    ASSERT_TRUE(data.valid());
    EXPECT_EQ(data.width, kSide);
    EXPECT_EQ(data.height, kSide);
    ASSERT_EQ(data.pixels.size(), size_t{ kSide } * kSide * 4);
    EXPECT_GT(data.pixels.size(), arena::kLargestBlockRequest);

    /// the last pixel of the last row decoded, which is the file's first row
    const size_t last = data.pixels.size() - 4;
    EXPECT_EQ(data.pixels[last + 0], 200);
    EXPECT_EQ(data.pixels[last + 1], (kSide - 1) % 241);
    EXPECT_EQ(data.pixels[last + 2], 0);
    EXPECT_EQ(data.pixels[last + 3], 255);

    std::error_code ec;
    std::filesystem::remove(file, ec);
  }

  TEST_F(texture_importer_tests, an_images_bytes_are_decoded_wherever_they_are) {
    const filepath file = write_bitmap("in-memory.bmp", 8, 4);
    std::ifstream in(file, std::ios::binary);
    const std::vector<uint8_t> bytes{ std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
    ASSERT_FALSE(bytes.empty());

    const texture_importer::texture_data data = texture_importer::decode_texture_data(bytes, "in-memory.bmp");
    ASSERT_TRUE(data.valid());
    EXPECT_EQ(data.width, 8);
    EXPECT_EQ(data.height, 4);
    ASSERT_EQ(data.pixels.size(), 8u * 4u * 4u);
    EXPECT_EQ(data.pixels[0], 200);

    /// bytes that are no image, and none at all
    EXPECT_FALSE(texture_importer::decode_texture_data(std::span<const uint8_t>{ bytes }.first(20), "cut short").valid());
    EXPECT_FALSE(texture_importer::decode_texture_data({}, "nothing").valid());
  }

  TEST_F(texture_importer_tests, the_settings_beside_an_image_say_how_it_is_sampled) {
    const filepath file = write_bitmap("with-settings.bmp", 4, 4);
    filepath beside = file;
    beside += texture_importer::kTextureSettingsSuffix;
    const auto write = [&beside](const std::string_view text) {
      std::ofstream out(beside, std::ios::binary | std::ios::trunc);
      out << text;
    };
    std::error_code ec;
    std::filesystem::remove(beside, ec);

    /// no file beside it: the defaults, and nothing to say
    ostd::vector<std::string> warnings;
    const texture_importer::texture_settings plain = texture_importer::read_texture_settings(file, warnings);
    EXPECT_TRUE(warnings.empty());
    EXPECT_EQ(plain.min_filter, texture::filter::LINEAR_MIPMAP_LINEAR);
    EXPECT_EQ(plain.wrap_s, texture::wrap::REPEAT);
    EXPECT_TRUE(plain.mipmaps);
    EXPECT_EQ(plain.content, texture::content::BY_SLOT);
    EXPECT_FLOAT_EQ(plain.anisotropy, 1.f);

    write("[texture]\nfilter = \"nearest\"\nmipmaps = false\nwrap = \"clamp\"\nkind = \"data\"\nanisotropy = 8\n");
    const texture_importer::texture_settings said = texture_importer::read_texture_settings(file, warnings);
    EXPECT_TRUE(warnings.empty()) << (warnings.empty() ? "" : warnings.front());
    EXPECT_EQ(said.min_filter, texture::filter::NEAREST_MIPMAP_NEAREST);
    EXPECT_EQ(said.mag_filter, texture::filter::NEAREST);
    EXPECT_EQ(said.wrap_s, texture::wrap::CLAMP_TO_EDGE);
    EXPECT_EQ(said.wrap_t, texture::wrap::CLAMP_TO_EDGE);
    EXPECT_FALSE(said.mipmaps);
    EXPECT_EQ(said.content, texture::content::DATA);
    EXPECT_FLOAT_EQ(said.anisotropy, 8.f);

    write("[texture]\nwrap = \"mirror\"\nkind = \"color\"\n");
    const texture_importer::texture_settings some = texture_importer::read_texture_settings(file, warnings);
    EXPECT_TRUE(warnings.empty());
    EXPECT_EQ(some.wrap_s, texture::wrap::MIRRORED_REPEAT);
    EXPECT_EQ(some.content, texture::content::COLOR);
    EXPECT_EQ(some.min_filter, texture::filter::LINEAR_MIPMAP_LINEAR);

    /// what it cannot take is told, one line each, and left as it was; the rest is taken
    write("[texture]\nfilter = \"sharp\"\nmipmaps = \"yes\"\nwrap = 3\nkind = \"data\"\nanisotropy = 64\n");
    const texture_importer::texture_settings odd = texture_importer::read_texture_settings(file, warnings);
    EXPECT_EQ(warnings.size(), 4u);
    EXPECT_EQ(odd.min_filter, texture::filter::LINEAR_MIPMAP_LINEAR);
    EXPECT_TRUE(odd.mipmaps);
    EXPECT_EQ(odd.wrap_s, texture::wrap::REPEAT);
    EXPECT_EQ(odd.content, texture::content::DATA);
    EXPECT_FLOAT_EQ(odd.anisotropy, 1.f);

    /// a file of another asset's settings, and one that is no toml
    warnings.clear();
    write("[audio]\nvolume = 1.0\n");
    EXPECT_EQ(texture_importer::read_texture_settings(file, warnings).content, texture::content::BY_SLOT);
    EXPECT_EQ(warnings.size(), 1u);
    write("this is = not [ toml");
    EXPECT_EQ(texture_importer::read_texture_settings(file, warnings).content, texture::content::BY_SLOT);
    EXPECT_EQ(warnings.size(), 2u);

    std::filesystem::remove(beside, ec);
    std::filesystem::remove(file, ec);
  }

}  // namespace other
