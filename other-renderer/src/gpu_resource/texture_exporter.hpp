/**
 * \file gpu_resource/texture_exporter.hpp
 * pixels made into the bytes of an image file
 **/
#ifndef OTHER_RENDERER_GPU_RESOURCE_TEXTURE_EXPORTER_HPP
#define OTHER_RENDERER_GPU_RESOURCE_TEXTURE_EXPORTER_HPP

#include <cstdint>
#include <span>

#include <glm/glm.hpp>

#include "data-structures/std_container.hpp"

namespace other {
  namespace texture_exporter {

    /// a PNG's bytes of pixels that are four bytes each, a row after another from the
    ///  picture's first. `solid` leaves the fourth byte out: every pixel is wholly solid.
    ///  empty where the pixels are not the size's. any thread may make one
    ostd::vector<uint8_t> png_of(std::span<const uint8_t> pixels, const glm::ivec2& size, bool solid = false);

  }  // namespace texture_exporter
}  // namespace other

#endif  // OTHER_RENDERER_GPU_RESOURCE_TEXTURE_EXPORTER_HPP
