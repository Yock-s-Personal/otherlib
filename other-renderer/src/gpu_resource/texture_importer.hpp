/**
 * \file gpu_resource/texture_importer.hpp
 *
 * load_texture_data = pure cpu decode (any thread); upload_texture_data = gpu upload (main thread only)
 **/
#ifndef OTHER_RENDERER_GPU_RESOURCE_TEXTURE_IMPORTER_HPP
#define OTHER_RENDERER_GPU_RESOURCE_TEXTURE_IMPORTER_HPP

#include <span>
#include <string>
#include <string_view>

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
      /// a picture with more light in it than a byte holds (.hdr): four floats a pixel, row
      ///  by row, and no bytes. its texture is one of half floats
      ostd::vector<float> floats = {};

      bool valid() const { return width > 0 && height > 0 && (!pixels.empty() || !floats.empty()); }
    };

    /// how a texture is sampled. a file's texture gets these as they stand, but for what
    ///  the settings beside it say
    struct texture_settings {
      texture::filter min_filter = texture::filter::LINEAR_MIPMAP_LINEAR;
      texture::filter mag_filter = texture::filter::LINEAR;
      texture::wrap wrap_s = texture::wrap::REPEAT;
      texture::wrap wrap_t = texture::wrap::REPEAT;
      bool mipmaps = true;
      /// a colour or plain numbers, where the slot it is bound at is not to say
      texture::content content = texture::content::BY_SLOT;
      float anisotropy = 1.f;
    };

    /// a texture's settings are beside its image under the image's whole name and this
    constexpr inline std::string_view kTextureSettingsSuffix = ".odecl.toml";
    constexpr inline float kMostAnisotropy = 16.f;
    /// the most a float of a picture is kept as: a half float holds little more, and the
    ///  sun of an .hdr is often brighter
    constexpr inline float kMostFloatPixel = 65000.f;

    texture_data load_texture_data(const filepath& file_path);
    /// an image file's bytes, wherever they are: a model's file carries its own. what is
    ///  named in the error when they are no image
    texture_data decode_texture_data(const std::span<const uint8_t> bytes, const std::string_view what);
    /// the settings beside an image, or the defaults where there is no such file. what
    ///  could not be taken is told in warnings and left as it was
    texture_settings read_texture_settings(const filepath& image_file, ostd::vector<std::string>& warnings);
    resource_handle upload_texture_data(const std::string& name, const texture_data& data, const texture_settings& settings = {});
    /// pixels are rgba8, row by row
    resource_handle upload_texture_data(const std::string& name, const glm::ivec2& size, const std::span<const uint8_t> pixels, const texture_settings& settings = {});
    /// new pixels for the texture the renderer holds under a hash: written where they are when
    ///  its storage fits them, else another texture takes its place. it is never without one
    bool renew_texture_data(natural_t texture_hash, const std::string& name, const glm::ivec2& size, const std::span<const uint8_t> pixels, const texture_settings& settings);
    /// the same for a decoded image, whichever its pixels are. one of floats is always
    ///  another texture in the old one's place
    bool renew_texture_data(natural_t texture_hash, const std::string& name, const texture_data& data, const texture_settings& settings);

  }  // namespace texture_importer
}  // namespace other

#endif  // OTHER_RENDERER_GPU_RESOURCE_TEXTURE_IMPORTER_HPP
