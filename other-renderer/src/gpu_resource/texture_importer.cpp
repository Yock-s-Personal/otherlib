/**
 * \file gpu_resource/texture_importer.cpp
 **/
#include "gpu_resource/texture_importer.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <format>
#include <initializer_list>

#include <toml++/toml.hpp>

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

      /// bytes are four a pixel for RGBA8 and floats four a pixel for RGBA16F
      resource_handle upload_pixels(const std::string& name, const glm::ivec2& size, const texture::format format, const void* bytes, const size_t byte_count, const texture_settings& settings) {
        auto* renderer = subsystem<renderer_backend>::get();
        OTHER_ASSERT(renderer != nullptr, "Renderer backend subsystem is not available in upload_texture_data");

        resource_handle handle = renderer->api()->create_resource(name, resource_type::TEXTURE);
        if (handle.id == 0) {
          CORE_LOG_ERROR("Failed to create texture resource with name: {}", name);
          return { 0, resource_type::EMPTY };
        }

        texture& text = *renderer->api()->get_resource_as<texture>(handle);
        text.set_type(texture::tex_type::TEXTURE_2D)
          .set_format(format)
          .set_size(static_cast<uint32_t>(size.x), static_cast<uint32_t>(size.y))
          /// generate_mips has the upload build the full chain, whatever the level count is
          .set_generate_mips(settings.mipmaps)
          .set_filter(min_filter_of(settings), settings.mag_filter)
          .set_wrap_mode(settings.wrap_s, settings.wrap_t)
          .set_content(settings.content)
          .set_anisotropy(settings.anisotropy)
          .set_data(const_cast<void*>(bytes), byte_count);
        text.finalize_texture();

        /// the pixel buffer belongs to the caller; never leave a dangling pointer behind
        text.data = nullptr;
        text.data_size = 0;

        return handle;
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
      const std::string file = file_path.string();
      /// a picture of floats is kept as floats: read as bytes it would be squeezed under 1
      if (stbi_is_hdr(file.c_str()) != 0) {
        float* floats = stbi_loadf(file.c_str(), &width, &height, &channels, STBI_rgb_alpha);
        if (floats == nullptr) {
          CORE_LOG_ERROR("Failed to decode texture '{}': {}", file, stbi_failure_reason());
          return data;
        }

        data.width = width;
        data.height = height;
        data.source_channels = channels;
        data.floats.resize(static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
        for (size_t i = 0; i < data.floats.size(); ++i) {
          data.floats[i] = std::isfinite(floats[i]) ? std::clamp(floats[i], 0.f, kMostFloatPixel) : 0.f;
        }
        stbi_image_free(floats);
        return data;
      }

      /// force rgba so the upload format is uniform regardless of source encoding
      stbi_uc* pixels = stbi_load(file.c_str(), &width, &height, &channels, STBI_rgb_alpha);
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

    texture_data decode_texture_data(const std::span<const uint8_t> bytes, const std::string_view what) {
      PROFILE_SECTION("texture_importer::decode_texture_data");

      texture_data data;
      int32_t width = 0;
      int32_t height = 0;
      int32_t channels = 0;
      stbi_uc* pixels = bytes.empty() ? nullptr : stbi_load_from_memory(bytes.data(), static_cast<int32_t>(bytes.size()), &width, &height, &channels, STBI_rgb_alpha);
      if (pixels == nullptr) {
        CORE_LOG_ERROR("Failed to decode texture '{}': {}", what, bytes.empty() ? "it has no bytes" : stbi_failure_reason());
        return data;
      }

      data.width = width;
      data.height = height;
      data.source_channels = channels;
      data.pixels.assign(pixels, pixels + static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
      stbi_image_free(pixels);
      return data;
    }

    texture_settings read_texture_settings(const filepath& image_file, ostd::vector<std::string>& warnings) {
      PROFILE_SECTION("texture_importer::read_texture_settings");
      texture_settings settings;

      filepath settings_file = image_file;
      settings_file += kTextureSettingsSuffix;
      std::error_code ec;
      if (!std::filesystem::is_regular_file(settings_file, ec)) {
        return settings;
      }

      toml::table root;
      try {
        root = toml::parse_file(settings_file.string());
      } catch (const toml::parse_error& e) {
        warnings.push_back(std::format("malformed settings '{}' ({}); the texture is made with the defaults", settings_file.string(), std::string{ e.description() }));
        return settings;
      } catch (const std::exception& e) {
        warnings.push_back(std::format("malformed settings '{}' ({}); the texture is made with the defaults", settings_file.string(), e.what()));
        return settings;
      }

      const toml::table* table = root["texture"].as_table();
      if (table == nullptr) {
        warnings.push_back(std::format("settings '{}' have no [texture] table; the texture is made with the defaults", settings_file.string()));
        return settings;
      }

      /// which of a few words a key says: none where the key is not there, and none with
      ///  a warning that names the words where it says another
      const auto word_of = [&](const std::string_view key, const std::initializer_list<std::string_view> words) -> opt<size_t> {
        const toml::node* node = table->get(key);
        if (node == nullptr) {
          return std::nullopt;
        }
        const opt<std::string> said = node->value<std::string>();
        std::string known;
        size_t at = 0;
        for (const std::string_view one : words) {
          if (said.has_value() && *said == one) {
            return at;
          }
          known += std::format("{}'{}'", known.empty() ? "" : ", ", one);
          ++at;
        }
        warnings.push_back(std::format("settings '{}': {} is one of {}; it is left as it was", settings_file.string(), key, known));
        return std::nullopt;
      };

      if (const opt<size_t> filter = word_of("filter", { "linear", "nearest" }); filter.has_value()) {
        const bool nearest = *filter == 1;
        settings.min_filter = nearest ? texture::filter::NEAREST_MIPMAP_NEAREST : texture::filter::LINEAR_MIPMAP_LINEAR;
        settings.mag_filter = nearest ? texture::filter::NEAREST : texture::filter::LINEAR;
      }
      if (const opt<size_t> wrap = word_of("wrap", { "repeat", "clamp", "mirror" }); wrap.has_value()) {
        constexpr texture::wrap kWraps[] = { texture::wrap::REPEAT, texture::wrap::CLAMP_TO_EDGE, texture::wrap::MIRRORED_REPEAT };
        settings.wrap_s = settings.wrap_t = kWraps[*wrap];
      }
      if (const opt<size_t> kind = word_of("kind", { "color", "data" }); kind.has_value()) {
        settings.content = *kind == 0 ? texture::content::COLOR : texture::content::DATA;
      }

      if (const toml::node* node = table->get("mipmaps"); node != nullptr) {
        if (const opt<bool> said = node->value<bool>(); said.has_value()) {
          settings.mipmaps = *said;
        } else {
          warnings.push_back(std::format("settings '{}': mipmaps is true or false; it is left as it was", settings_file.string()));
        }
      }
      if (const toml::node* node = table->get("anisotropy"); node != nullptr) {
        const opt<double> said = node->value<double>();
        if (said.has_value() && *said >= 1.0 && *said <= static_cast<double>(kMostAnisotropy)) {
          settings.anisotropy = static_cast<float>(*said);
        } else {
          warnings.push_back(std::format("settings '{}': anisotropy is a number from 1 to {}; it is left as it was", settings_file.string(), kMostAnisotropy));
        }
      }
      return settings;
    }

    resource_handle upload_texture_data(const std::string& name, const texture_data& data, const texture_settings& settings) {
      OTHER_ASSERT(data.valid(), "upload_texture_data called with invalid texture data for '{}'", name);
      if (!data.floats.empty()) {
        PROFILE_SECTION("texture_importer::upload_texture_data");
        return upload_pixels(name, glm::ivec2{ data.width, data.height }, texture::format::RGBA16F, data.floats.data(), data.floats.size() * sizeof(float), settings);
      }
      return upload_texture_data(name, glm::ivec2{ data.width, data.height }, data.pixels, settings);
    }

    resource_handle upload_texture_data(const std::string& name, const glm::ivec2& size, const std::span<const uint8_t> pixels, const texture_settings& settings) {
      PROFILE_SECTION("texture_importer::upload_texture_data");
      OTHER_ASSERT(size.x > 0 && size.y > 0 && !pixels.empty(), "upload_texture_data called with invalid texture data for '{}'", name);
      return upload_pixels(name, size, texture::format::RGBA8, pixels.data(), pixels.size(), settings);
    }

    bool renew_texture_data(natural_t texture_hash, const std::string& name, const texture_data& data, const texture_settings& settings) {
      if (data.floats.empty()) {
        return renew_texture_data(texture_hash, name, glm::ivec2{ data.width, data.height }, data.pixels, settings);
      }

      PROFILE_SECTION("texture_importer::renew_texture_data");
      auto* renderer = subsystem<renderer_backend>::get();
      OTHER_ASSERT(renderer != nullptr, "Renderer backend subsystem is not available in renew_texture_data");
      if (renderer->get_texture(texture_hash).id == 0) {
        CORE_LOG_ERROR("Texture '{}' is not held by the renderer: its pixels are not changed.", name);
        return false;
      }
      const resource_handle made = upload_texture_data(name, data, settings);
      if (made.id == 0) {
        return false;
      }
      renderer->replace_texture(texture_hash, made);
      return true;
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
      if (text->get_content() != settings.content) {
        text->set_content(settings.content);
      }
      if (text->get_anisotropy() != settings.anisotropy) {
        text->set_anisotropy(settings.anisotropy);
      }
      return text->update({ 0, 0, size.x, size.y }, pixels.data(), pixels.size());
    }

  }  // namespace texture_importer
}  // namespace other
