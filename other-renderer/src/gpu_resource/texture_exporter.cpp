/**
 * \file gpu_resource/texture_exporter.cpp
 **/
#include "gpu_resource/texture_exporter.hpp"

#include "core/profiler.hpp"

/// only the writers that give their bytes to a function: no file is opened here
#define STBI_WRITE_NO_STDIO
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb/stb_image_write.h>

namespace other {
  namespace texture_exporter {
    namespace {

      void add_bytes(void* into, void* bytes, int count) {
        auto* file = static_cast<ostd::vector<uint8_t>*>(into);
        const auto* first = static_cast<const uint8_t*>(bytes);
        file->insert(file->end(), first, first + count);
      }

    }  // namespace

    ostd::vector<uint8_t> png_of(const std::span<const uint8_t> pixels, const glm::ivec2& size, const bool solid) {
      PROFILE_SECTION("texture_exporter::png_of");
      ostd::vector<uint8_t> file;
      if (size.x <= 0 || size.y <= 0 || pixels.size() != static_cast<size_t>(size.x) * static_cast<size_t>(size.y) * 4) {
        return file;
      }
      if (!solid) {
        stbi_write_png_to_func(add_bytes, &file, size.x, size.y, 4, pixels.data(), size.x * 4);
        return file;
      }

      ostd::vector<uint8_t> colors(static_cast<size_t>(size.x) * static_cast<size_t>(size.y) * 3);
      for (size_t at = 0, into = 0; at < pixels.size(); at += 4, into += 3) {
        colors[into] = pixels[at];
        colors[into + 1] = pixels[at + 1];
        colors[into + 2] = pixels[at + 2];
      }
      stbi_write_png_to_func(add_bytes, &file, size.x, size.y, 3, colors.data(), size.x * 3);
      return file;
    }

  }  // namespace texture_exporter
}  // namespace other
