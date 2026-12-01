/**
 * \file services/thumbnail_cache.cpp
 **/
#include "services/thumbnail_cache.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <limits>

#include <stb/stb_image.h>

#include "core/profiler.hpp"

namespace other {
  namespace {

    /// an image larger than this on a side is not read for a picture
    constexpr int32_t kLargestSide = 16384;
  }  // namespace

  thumbnail_cache::thumbnail_cache() {
    cache.most_kept = kKept;
    cache.finishes_a_frame = kUploadsAFrame;
    cache.forgotten_after = kForgottenAfter;
    cache.make = [this](const filepath& file) -> pixels {
      return decode != nullptr ? shrink(decode(file), kSide) : pixels{};
    };
    cache.finish = [this](pixels& made) -> finished_picture {
      finished_picture uploaded;
      if (made.valid() && upload != nullptr) {
        uploaded.texture = upload(made, uploaded.handle);
        uploaded.width = made.width;
        uploaded.height = made.height;
      }
      return uploaded;
    };
    cache.release = [this](uint64_t handle) {
      if (release != nullptr) {
        release(handle);
      }
    };
  }

  thumbnail_cache::~thumbnail_cache() {
    clear();
  }

  thumbnail_cache::pixels thumbnail_cache::decode_file(const filepath& file) {
    /// read through the path itself: the image reader opens a file by a narrow name only
    std::ifstream in{ file, std::ios::binary };
    if (!in.is_open()) {
      return {};
    }
    const ostd::vector<uint8_t> bytes{ std::istreambuf_iterator<char>{ in }, std::istreambuf_iterator<char>{} };
    if (bytes.empty() || bytes.size() > static_cast<size_t>(std::numeric_limits<int32_t>::max())) {
      return {};
    }

    int32_t width = 0;
    int32_t height = 0;
    int32_t channels = 0;
    const int32_t length = static_cast<int32_t>(bytes.size());
    if (stbi_info_from_memory(bytes.data(), length, &width, &height, &channels) == 0 || width <= 0 || height <= 0 || width > kLargestSide || height > kLargestSide) {
      return {};
    }
    stbi_uc* read = stbi_load_from_memory(bytes.data(), length, &width, &height, &channels, STBI_rgb_alpha);
    if (read == nullptr) {
      return {};
    }

    pixels made = { .width = width, .height = height };
    made.rgba.assign(read, read + static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
    stbi_image_free(read);
    return made;
  }

  thumbnail_cache::pixels thumbnail_cache::shrink(const pixels& from, int32_t side) {
    if (!from.valid() || side <= 0) {
      return {};
    }
    const int32_t longer = std::max(from.width, from.height);
    if (longer <= side) {
      return from;
    }

    pixels made;
    made.width = std::max(1, static_cast<int32_t>(static_cast<int64_t>(from.width) * side / longer));
    made.height = std::max(1, static_cast<int32_t>(static_cast<int64_t>(from.height) * side / longer));
    made.rgba.resize(static_cast<size_t>(made.width) * static_cast<size_t>(made.height) * 4);

    /// each pixel is the mean of the block of the image it stands for
    for (int32_t y = 0; y < made.height; ++y) {
      const int32_t top = static_cast<int32_t>(static_cast<int64_t>(y) * from.height / made.height);
      const int32_t bottom = std::max(top + 1, static_cast<int32_t>(static_cast<int64_t>(y + 1) * from.height / made.height));
      for (int32_t x = 0; x < made.width; ++x) {
        const int32_t left = static_cast<int32_t>(static_cast<int64_t>(x) * from.width / made.width);
        const int32_t right = std::max(left + 1, static_cast<int32_t>(static_cast<int64_t>(x + 1) * from.width / made.width));

        uint32_t sum[4] = { 0, 0, 0, 0 };
        for (int32_t row = top; row < bottom; ++row) {
          const uint8_t* at = from.rgba.data() + (static_cast<size_t>(row) * from.width + left) * 4;
          for (int32_t column = left; column < right; ++column, at += 4) {
            sum[0] += at[0];
            sum[1] += at[1];
            sum[2] += at[2];
            sum[3] += at[3];
          }
        }

        const uint32_t count = static_cast<uint32_t>(bottom - top) * static_cast<uint32_t>(right - left);
        uint8_t* out = made.rgba.data() + (static_cast<size_t>(y) * made.width + x) * 4;
        out[0] = static_cast<uint8_t>(sum[0] / count);
        out[1] = static_cast<uint8_t>(sum[1] / count);
        out[2] = static_cast<uint8_t>(sum[2] / count);
        out[3] = static_cast<uint8_t>(sum[3] / count);
      }
    }
    return made;
  }

}  // namespace other
