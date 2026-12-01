/**
 * \file tests/renderer/texture_importer_tests.cpp
 *
 * the cpu half of loading a texture: a file decoded to four bytes a pixel, whatever its size
 **/
#include <filesystem>
#include <fstream>
#include <vector>

#include <gtest/gtest.h>

#include "memory/arena.hpp"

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
  };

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

}  // namespace other
