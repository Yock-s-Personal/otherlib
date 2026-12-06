/**
 * \file gpu_resource/texture_importer.cpp
 **/
#include "gpu_resource/texture_importer.hpp"

#include <filesystem>

#include "core/logger.hpp"

#include "gpu_resource/texture.hpp"
#include "renderer/renderer_backend.hpp"

#define STB_IMAGE_IMPLEMENTATION
#include <stb/stb_image.h>

namespace other {
  namespace texture_importer {
    namespace {

      /// with no mipmaps made, a filter that reads them has nothing under the first level
      texture::filter min_filter_of(const texture_settings& settings) {
        if (settings.mipmaps) {
          return settings.min_filter;
        }

        switch (settings.min_filter) {
          case texture::filter::NEAREST:
          case texture::filter::NEAREST_MIPMAP_NEAREST:
          case texture::filter::NEAREST_MIPMAP_LINEAR: return texture::filter::NEAREST;
          default: return texture::filter::LINEAR;
        }
      }

    }  // namespace

    texture_data load_texture_data(const filepath& file_path) {
      PROFILE_SECTION("texture_importer::load_texture_data");

      texture_data data;
      if (!std::filesystem::exists(file_path)) {
        CORE_LOG_ERROR("Texture file does not exist: {}", file_path.string());
        return data;
      }

      int32_t width = 0;
      int32_t height = 0;
      int32_t channels = 0;
      /// force rgba so the upload format is uniform regardless of source encoding
      stbi_uc* pixels = stbi_load(file_path.string().c_str(), &width, &height, &channels, STBI_rgb_alpha);
      if (pixels == nullptr) {
        CORE_LOG_ERROR("Failed to decode texture '{}': {}", file_path.string(), stbi_failure_reason());
        return data;
      }

      data.width = width;
      data.height = height;
      data.source_channels = channels;
      data.pixels.assign(pixels, pixels + static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
      stbi_image_free(pixels);
      return data;
    }

    resource_handle upload_texture_data(const std::string& name, const texture_data& data, const texture_settings& settings) {
      OTHER_ASSERT(data.valid(), "upload_texture_data called with invalid texture data for '{}'", name);
      return upload_texture_data(name, glm::ivec2{ data.width, data.height }, data.pixels, settings);
    }

    resource_handle upload_texture_data(const std::string& name, const glm::ivec2& size, const std::span<const uint8_t> pixels, const texture_settings& settings) {
      PROFILE_SECTION("texture_importer::upload_texture_data");
      OTHER_ASSERT(size.x > 0 && size.y > 0 && !pixels.empty(), "upload_texture_data called with invalid texture data for '{}'", name);

      auto* renderer = subsystem<renderer_backend>::get();
      OTHER_ASSERT(renderer != nullptr, "Renderer backend subsystem is not available in upload_texture_data");

      resource_handle handle = renderer->api()->create_resource(name, resource_type::TEXTURE);
      if (handle.id == 0) {
        CORE_LOG_ERROR("Failed to create texture resource with name: {}", name);
        return { 0, resource_type::EMPTY };
      }

      texture& text = *renderer->api()->get_resource_as<texture>(handle);
      text.set_type(texture::tex_type::TEXTURE_2D)
        .set_format(texture::format::RGBA8)
        .set_size(static_cast<uint32_t>(size.x), static_cast<uint32_t>(size.y))
        /// generate_mips has the upload build the full chain, whatever the level count is
        .set_generate_mips(settings.mipmaps)
        .set_filter(min_filter_of(settings), settings.mag_filter)
        .set_wrap_mode(settings.wrap_s, settings.wrap_t)
        .set_data(const_cast<uint8_t*>(pixels.data()), pixels.size());
      text.finalize_texture();

      /// the pixel buffer belongs to the caller; never leave a dangling pointer behind
      text.data = nullptr;
      text.data_size = 0;

      return handle;
    }

    bool renew_texture_data(natural_t texture_hash, const std::string& name, const glm::ivec2& size, const std::span<const uint8_t> pixels, const texture_settings& settings) {
      PROFILE_SECTION("texture_importer::renew_texture_data");
      auto* renderer = subsystem<renderer_backend>::get();
      OTHER_ASSERT(renderer != nullptr, "Renderer backend subsystem is not available in renew_texture_data");

      const resource_handle held = renderer->get_texture(texture_hash);
      texture* text = held.id != 0 ? renderer->api()->get_resource_as<texture>(held) : nullptr;
      if (text == nullptr) {
        CORE_LOG_ERROR("Texture '{}' is not held by the renderer: its pixels are not changed.", name);
        return false;
      }

      /// its storage was made once, for one size and one count of mipmap levels
      if (text->get_size() != size || text->generated_mips() != settings.mipmaps) {
        const resource_handle made = upload_texture_data(name, size, pixels, settings);
        if (made.id == 0) {
          return false;
        }
        renderer->replace_texture(texture_hash, made);
        return true;
      }

      if (const texture::filter min_filter = min_filter_of(settings); text->get_min_filter() != min_filter || text->get_mag_filter() != settings.mag_filter) {
        text->set_filter(min_filter, settings.mag_filter);
      }
      if (text->get_wrap_s() != settings.wrap_s || text->get_wrap_t() != settings.wrap_t) {
        text->set_wrap_mode(settings.wrap_s, settings.wrap_t);
      }
      return text->update({ 0, 0, size.x, size.y }, pixels.data(), pixels.size());
    }

  }  // namespace texture_importer
}  // namespace other
