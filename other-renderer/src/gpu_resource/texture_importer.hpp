/**
 * \file gpu_resource/texture_importer.hpp
 *
 * load_texture_data = pure cpu decode (any thread); upload_texture_data = gpu upload (main thread only)
 **/
#ifndef OTHER_RENDERER_GPU_RESOURCE_TEXTURE_IMPORTER_HPP
#define OTHER_RENDERER_GPU_RESOURCE_TEXTURE_IMPORTER_HPP

#include <span>

#include "core/defines.hpp"

#include "gpu_resource/renderer_resource.hpp"
#include "gpu_resource/texture.hpp"

namespace other {
  namespace texture_importer {

    struct texture_data {
      int32_t width = 0;
      int32_t height = 0;
      /// channel count of the source image; pixels are always expanded to rgba8
      int32_t source_channels = 0;
      ostd::vector<uint8_t> pixels = {};

      bool valid() const { return width > 0 && height > 0 && !pixels.empty(); }
    };

    /// how a texture is sampled. a file's texture gets these as they stand
    struct texture_settings {
      texture::filter min_filter = texture::filter::LINEAR_MIPMAP_LINEAR;
      texture::filter mag_filter = texture::filter::LINEAR;
      texture::wrap wrap_s = texture::wrap::REPEAT;
      texture::wrap wrap_t = texture::wrap::REPEAT;
      bool mipmaps = true;
    };

    texture_data load_texture_data(const filepath& file_path);
    resource_handle upload_texture_data(const std::string& name, const texture_data& data, const texture_settings& settings = {});
    /// pixels are rgba8, row by row
    resource_handle upload_texture_data(const std::string& name, const glm::ivec2& size, const std::span<const uint8_t> pixels, const texture_settings& settings = {});
    /// new pixels for the texture the renderer holds under a hash: written where they are when
    ///  its storage fits them, else another texture takes its place. it is never without one
    bool renew_texture_data(natural_t texture_hash, const std::string& name, const glm::ivec2& size, const std::span<const uint8_t> pixels, const texture_settings& settings);

  }  // namespace texture_importer
}  // namespace other

#endif  // OTHER_RENDERER_GPU_RESOURCE_TEXTURE_IMPORTER_HPP
