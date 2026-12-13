/**
 * \file scripting/dotnet_bindings/texture_bindings.cpp
 **/
#include "scripting/dotnet_bindings/texture_bindings.hpp"

#include <cstring>
#include <span>
#include <string_view>

#include "core/logger.hpp"
#include "core/profiler.hpp"
#include "core/subsystem.hpp"
#include "file/path_helpers.hpp"

#include "gpu_resource/texture_importer.hpp"
#include "renderer/renderer_backend.hpp"

#include "driver/driver.hpp"
#include "scripting/dotnet_bindings/driver_bindings.hpp"
#include "scripting/main_thread_only.hpp"
#include "scripting/script_assets.hpp"
#include "scripting/script_pictures.hpp"

namespace other {
  namespace bindings {
    namespace {

      std::string_view text_of(const char* text) {
        return text != nullptr ? std::string_view{ text } : std::string_view{};
      }

      /// an image read for a script, kept until the script has taken its pixels
      texture_importer::texture_data& read_image() {
        static texture_importer::texture_data image;
        return image;
      }

      texture_importer::texture_settings settings_of(int32_t filter, int32_t wrap, int32_t mipmaps) {
        texture_importer::texture_settings settings;
        const bool nearest = filter == 1;
        settings.min_filter = nearest ? texture::filter::NEAREST_MIPMAP_NEAREST : texture::filter::LINEAR_MIPMAP_LINEAR;
        settings.mag_filter = nearest ? texture::filter::NEAREST : texture::filter::LINEAR;
        switch (wrap) {
          case 1: settings.wrap_s = settings.wrap_t = texture::wrap::CLAMP_TO_EDGE; break;
          case 2: settings.wrap_s = settings.wrap_t = texture::wrap::MIRRORED_REPEAT; break;
          default: settings.wrap_s = settings.wrap_t = texture::wrap::REPEAT; break;
        }
        settings.mipmaps = mipmaps != 0;
        return settings;
      }

      /// null where nothing is drawn: there is no renderer to hold a texture
      asset_handler* assets_that_draw() {
        driver* host = detail::get_dotnet_native_driver_unchecked();
        if (host != nullptr && !host->rendering_enabled()) {
          return nullptr;
        }
        return subsystem<renderer_backend>::get() != nullptr ? script_assets::handler() : nullptr;
      }

    }  // namespace

    const char* native_texture_path(const char* name) {
      const asset_handler* assets = script_assets::handler();
      const std::string_view named = text_of(name);
      return returned_string(assets != nullptr && !named.empty() ? assets->memory_asset_path(asset::TEXTURE, named) : std::string{});
    }

    natural_t native_texture_apply(const char* name, int32_t width, int32_t height, const uint8_t* pixels, int32_t filter, int32_t wrap, int32_t mipmaps) {
      ASSERT_MAIN_THREAD();
      PROFILE_SECTION("bindings::native_texture_apply");
      const std::string_view named = text_of(name);
      if (named.empty() || pixels == nullptr || width <= 0 || height <= 0) {
        return 0;
      }

      asset_handler* assets = assets_that_draw();
      if (assets == nullptr) {
        CORE_LOG_WARN("Rendering is not enabled, the texture '{}' is not made", named);
        return 0;
      }
      const size_t byte_count = static_cast<size_t>(width) * static_cast<size_t>(height) * 4;
      return assets->add_texture_asset(std::string{ named }, { width, height }, std::span<const uint8_t>{ pixels, byte_count }, settings_of(filter, wrap, mipmaps));
    }

    nbool32 native_texture_apply_rect(natural_t asset_id, int32_t x, int32_t y, int32_t width, int32_t height, const uint8_t* pixels) {
      ASSERT_MAIN_THREAD();
      PROFILE_SECTION("bindings::native_texture_apply_rect");
      asset_handler* assets = assets_that_draw();
      if (assets == nullptr || asset_id == 0 || pixels == nullptr || width <= 0 || height <= 0) {
        return false;
      }
      const size_t byte_count = static_cast<size_t>(width) * static_cast<size_t>(height) * 4;
      return assets->update_texture_asset(asset_id, { x, y, width, height }, std::span<const uint8_t>{ pixels, byte_count });
    }

    nbool32 native_texture_read_file(const char* path, int32_t* out_width, int32_t* out_height) {
      ASSERT_MAIN_THREAD();
      PROFILE_SECTION("bindings::native_texture_read_file");
      *out_width = 0;
      *out_height = 0;
      const std::string_view asked = text_of(path);
      const asset_path found = find_asset_path(asked);
      if (!found.found()) {
        CORE_LOG_ERROR("No image was read for a texture: the path '{}' {}", asked, found.problem.empty() ? std::string{ "leads nowhere" } : found.problem);
        return false;
      }

      /// why an image was not read is said where it is read
      read_image() = texture_importer::load_texture_data(found.resolved);
      if (read_image().valid() && read_image().pixels.empty()) {
        CORE_LOG_ERROR("No image was read for a texture: '{}' is a picture of floats, and a script is given the bytes of one", asked);
        read_image() = {};
      }
      if (!read_image().valid()) {
        read_image() = {};
        return false;
      }
      *out_width = read_image().width;
      *out_height = read_image().height;
      return true;
    }

    void native_texture_take_read(uint8_t* out_pixels, int32_t byte_count) {
      ASSERT_MAIN_THREAD();
      texture_importer::texture_data& image = read_image();
      if (out_pixels != nullptr && byte_count > 0 && static_cast<size_t>(byte_count) == image.pixels.size()) {
        std::memcpy(out_pixels, image.pixels.data(), image.pixels.size());
      }
      image = {};
    }

    nbool32 native_texture_release(natural_t asset_id) {
      ASSERT_MAIN_THREAD();
      asset_handler* assets = script_assets::handler();
      const asset* held = assets != nullptr && asset_id != 0 ? assets->get_asset(asset_id) : nullptr;
      /// a file's texture is let go by what holds it
      if (held == nullptr || held->asset_type != asset::TEXTURE || !held->load_path.empty()) {
        return false;
      }
      assets->unload_asset(asset_id);
      return true;
    }

    nbool32 native_texture_read_back(natural_t asset_id, nbool32 depth) {
      ASSERT_MAIN_THREAD();
      if (assets_that_draw() == nullptr) {
        CORE_LOG_WARN("Rendering is not enabled, no texture is read back");
        return false;
      }
      if (!script_pictures::read_back(asset_id, depth != 0)) {
        CORE_LOG_ERROR("Asset {} is no texture a script made: nothing is read back.", asset_id);
        return false;
      }
      return true;
    }

    int32_t native_texture_take_read_back(natural_t asset_id, uint8_t* out_pixels, int32_t byte_count, float* out_depth, int32_t depth_count) {
      ASSERT_MAIN_THREAD();
      PROFILE_SECTION("bindings::native_texture_take_read_back");
      if (out_pixels == nullptr || byte_count <= 0 || depth_count < 0 || (out_depth == nullptr && depth_count > 0)) {
        return 2;
      }
      const std::span<float> depth = out_depth != nullptr ? std::span<float>{ out_depth, static_cast<size_t>(depth_count) } : std::span<float>{};
      switch (script_pictures::take_read(asset_id, std::span<uint8_t>{ out_pixels, static_cast<size_t>(byte_count) }, depth)) {
        case script_pictures::read_state::WAITING: return 0;
        case script_pictures::read_state::CAME: return 1;
        default: return 2;
      }
    }

    nbool32 native_screen_capture(const char* path) {
      ASSERT_MAIN_THREAD();
      PROFILE_SECTION("bindings::native_screen_capture");
      if (assets_that_draw() == nullptr) {
        CORE_LOG_WARN("Rendering is not enabled, the game's picture is not written to '{}'", text_of(path));
        return false;
      }
      const std::string why = script_pictures::capture(text_of(path));
      if (!why.empty()) {
        CORE_LOG_ERROR("The game's picture is not written: {}", why);
        return false;
      }
      return true;
    }

    int32_t native_screen_capturing() {
      ASSERT_MAIN_THREAD();
      return static_cast<int32_t>(script_pictures::capturing());
    }

  }  // namespace bindings
}  // namespace other
