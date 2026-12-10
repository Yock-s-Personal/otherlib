/**
 * \file scripting/script_pictures.cpp
 **/
#include "scripting/script_pictures.hpp"

#include <algorithm>
#include <format>
#include <fstream>

#include <glm/glm.hpp>

#include "core/engine_stats.hpp"
#include "core/job_system.hpp"
#include "core/logger.hpp"
#include "core/profiler.hpp"
#include "core/subsystem.hpp"
#include "data-structures/std_container.hpp"

#include "gpu_resource/texture.hpp"
#include "gpu_resource/texture_exporter.hpp"
#include "renderer/camera.hpp"
#include "renderer/gpu_structs.hpp"
#include "renderer/render_pipeline.hpp"
#include "renderer/renderer.hpp"
#include "renderer/renderer_backend.hpp"
#include "renderer/rendering_api.hpp"

#include "scripting/script_assets.hpp"

#include "asset/asset_handler.hpp"

namespace other {
  namespace script_pictures {
    namespace {

      struct capture_request {
        filepath file;
        uint64_t read = 0;
        glm::ivec2 size{ 0, 0 };
        ostd::vector<uint8_t> pixels;
        ref<job> written;
        bool failed = false;
      };

      struct texture_request {
        natural_t asset = 0;
        bool depth = false;
        bool begun = false;
        glm::ivec2 size{ 0, 0 };
        uint64_t color_read = 0;
        uint64_t depth_read = 0;
        /// the camera's, as it drew: the depth kept is reckoned back through it
        glm::mat4 projection{ 1.f };
      };

      struct asked_pictures {
        ostd::vector<capture_request> captures;
        ostd::vector<texture_request> textures;
      };

      /// built on first use: the arena is not there before main
      asked_pictures& asked() {
        static asked_pictures all;
        return all;
      }

      rendering_api* gpu() {
        renderer_backend* backend = subsystem<renderer_backend>::get();
        return backend != nullptr ? backend->api().get() : nullptr;
      }

      void let_go(const texture_request& wanted) {
        rendering_api* reads = gpu();
        if (reads == nullptr) {
          return;
        }
        if (wanted.color_read != 0) {
          reads->drop_texture_read(wanted.color_read);
        }
        if (wanted.depth_read != 0) {
          reads->drop_texture_read(wanted.depth_read);
        }
      }

      std::string path_of(const natural_t texture_asset) {
        asset_handler* assets = script_assets::handler();
        const asset* made = assets != nullptr ? assets->get_asset(texture_asset) : nullptr;
        return made != nullptr ? made->virtual_path.generic_string() : std::string{};
      }

      void begin_color(texture_request& wanted, rendering_api& reads, const resource_handle& held, const glm::ivec2& size) {
        wanted.size = size;
        wanted.begun = true;
        /// a texture a script made has its first row first, and a camera's picture is
        ///  brought into it that way up
        wanted.color_read = reads.begin_texture_read(held, size, texture_read_as::BYTES, false);
        if (wanted.color_read == 0) {
          CORE_LOG_ERROR("The texture '{}' could not be read back: the renderer has no way to here.", path_of(wanted.asset));
        }
      }

      void write_picture(const ostd::vector<uint8_t>& pixels, const glm::ivec2& size, const filepath& file) {
        PROFILE_SECTION("script_pictures::write_picture");
        const ostd::vector<uint8_t> png = texture_exporter::png_of(pixels, size, true);
        std::ofstream out{ file, std::ios::binary | std::ios::trunc };
        out.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
        out.flush();
        if (png.empty() || !out) {
          CORE_LOG_ERROR("The game's picture could not be written to '{}'.", file.generic_string());
          return;
        }
        CORE_LOG_INFO("The game's picture is written to '{}' ({} by {}).", file.generic_string(), size.x, size.y);
      }

    }  // namespace

    std::string capture(const std::string_view path) {
      PROFILE_SECTION("script_pictures::capture");
      if (gpu() == nullptr) {
        return "Nothing is drawn here: there is no picture of the game.";
      }
      std::string why;
      filepath file = script_assets::file_to_write(path, why);
      if (file.empty()) {
        return why;
      }
      asked().captures.push_back({ .file = std::move(file) });
      return {};
    }

    uint32_t capturing() {
      return static_cast<uint32_t>(asked().captures.size());
    }

    bool read_back(const natural_t texture_asset, const bool depth) {
      PROFILE_SECTION("script_pictures::read_back");
      asset_handler* assets = script_assets::handler();
      const asset* made = assets != nullptr && texture_asset != 0 ? assets->get_asset(texture_asset) : nullptr;
      /// a file's texture is the file's: its pixels are read from the file
      if (gpu() == nullptr || made == nullptr || made->asset_type != asset::TEXTURE || !made->load_path.empty()) {
        return false;
      }
      ostd::vector<texture_request>& textures = asked().textures;
      const auto before = std::ranges::find_if(textures, [texture_asset](const texture_request& wanted) -> bool { return wanted.asset == texture_asset; });
      if (before != textures.end()) {
        let_go(*before);
        textures.erase(before);
      }
      textures.push_back({ .asset = texture_asset, .depth = depth });
      return true;
    }

    read_state take_read(const natural_t texture_asset, const std::span<uint8_t> pixels, const std::span<float> depth) {
      PROFILE_SECTION("script_pictures::take_read");
      OTHER_STAT_TIME("draw.read-back");
      ostd::vector<texture_request>& textures = asked().textures;
      const auto wanted = std::ranges::find_if(textures, [texture_asset](const texture_request& one) -> bool { return one.asset == texture_asset; });
      if (wanted == textures.end()) {
        return read_state::NONE;
      }
      if (!wanted->begun) {
        return read_state::WAITING;
      }
      rendering_api* reads = gpu();
      const size_t count = static_cast<size_t>(wanted->size.x) * static_cast<size_t>(wanted->size.y);
      const bool sized = pixels.size() == count * 4 && (wanted->depth_read == 0 || depth.size() == count);
      if (reads == nullptr || wanted->color_read == 0 || !sized) {
        let_go(*wanted);
        textures.erase(wanted);
        return read_state::NONE;
      }

      /// the depth is asked after the picture and comes no sooner: once it is here both are
      if (wanted->depth_read != 0) {
        const texture_read_state depth_came = reads->take_texture_read(wanted->depth_read, std::span<uint8_t>{ reinterpret_cast<uint8_t*>(depth.data()), depth.size_bytes() });
        if (depth_came == texture_read_state::WAITING) {
          return read_state::WAITING;
        }
        wanted->depth_read = 0;
        if (depth_came != texture_read_state::CAME) {
          let_go(*wanted);
          textures.erase(wanted);
          return read_state::NONE;
        }
        for (float& kept : depth) {
          kept = depth_ahead(wanted->projection, kept);
        }
      }
      const texture_read_state came = reads->take_texture_read(wanted->color_read, pixels);
      if (came == texture_read_state::WAITING) {
        return read_state::WAITING;
      }
      textures.erase(wanted);
      return came == texture_read_state::CAME ? read_state::CAME : read_state::NONE;
    }

    void target_drawn(renderer& draws, const std::string_view pipeline, const natural_t texture_asset, const resource_handle& target, camera& from) {
      ostd::vector<texture_request>& textures = asked().textures;
      const auto wanted = std::ranges::find_if(textures, [texture_asset](const texture_request& one) -> bool { return one.asset == texture_asset && !one.begun; });
      rendering_api* reads = gpu();
      if (wanted == textures.end() || reads == nullptr) {
        return;
      }
      PROFILE_SECTION("script_pictures::target_drawn");
      OTHER_STAT_TIME("draw.read-back");
      const glm::ivec2 size = draws.get_resource<texture>(target).get_size();
      begin_color(*wanted, *reads, target, size);
      if (!wanted->depth || wanted->color_read == 0) {
        return;
      }
      const render_pipeline* drawn_by = draws.get_pipeline(pipeline);
      const opt<resource_handle> kept = drawn_by != nullptr ? drawn_by->find_texture_by_name("scene_depth") : opt<resource_handle>{};
      if (kept.has_value()) {
        /// the pipeline's own pictures have their last row first
        wanted->depth_read = reads->begin_texture_read(*kept, size, texture_read_as::FLOATS, true);
        /// how far a thing is does not turn on the picture's shape: the camera's own will do
        wanted->projection = from.to_gpu_data().projection_matrix;
      }
      if (wanted->depth_read == 0) {
        CORE_LOG_ERROR("The pipeline '{}' keeps no depth as 'scene_depth': the texture '{}' is read back without how far its pixels are.", pipeline, path_of(texture_asset));
        wanted->depth = false;
      }
    }

    void frame_drawn(renderer& draws, job_system& jobs, const resource_handle& game_picture, const std::span<const natural_t> targets) {
      asked_pictures& all = asked();
      rendering_api* reads = gpu();
      if (reads == nullptr || (all.captures.empty() && all.textures.empty())) {
        return;
      }
      PROFILE_SECTION("script_pictures::frame_drawn");
      OTHER_STAT_TIME("draw.read-back");

      asset_handler* assets = script_assets::handler();
      for (texture_request& wanted : all.textures) {
        /// one a camera draws into is begun when the camera has drawn
        if (wanted.begun || std::ranges::find(targets, wanted.asset) != targets.end()) {
          continue;
        }
        if (assets == nullptr || !assets->asset_exists(wanted.asset)) {
          wanted.begun = true;
          continue;
        }
        /// applied this frame, it is the renderer's in a later one
        const resource_handle held = assets->asset_loaded(wanted.asset) ? subsystem<renderer_backend>::get()->get_texture(assets->get_asset_hash(wanted.asset)) : resource_handle{};
        if (held.id == 0) {
          continue;
        }
        if (wanted.depth) {
          CORE_LOG_ERROR("No camera draws into the texture '{}': it is read back without how far its pixels are.", path_of(wanted.asset));
          wanted.depth = false;
        }
        begin_color(wanted, *reads, held, draws.get_resource<texture>(held).get_size());
      }

      for (capture_request& shot : all.captures) {
        if (shot.written != nullptr) {
          continue;
        }
        if (shot.read == 0) {
          shot.size = game_picture.id != 0 ? draws.get_resource<texture>(game_picture).get_size() : glm::ivec2{ 0, 0 };
          /// the pipeline's picture has its last row first, and a file its first
          shot.read = shot.size.x > 0 && shot.size.y > 0 ? reads->begin_texture_read(game_picture, shot.size, texture_read_as::BYTES, true) : 0;
          if (shot.read == 0) {
            CORE_LOG_ERROR("The game's picture is not drawn anywhere it could be read from: '{}' was not written.", shot.file.generic_string());
            shot.failed = true;
            continue;
          }
          shot.pixels.resize(static_cast<size_t>(shot.size.x) * static_cast<size_t>(shot.size.y) * 4);
          continue;
        }
        const texture_read_state came = reads->take_texture_read(shot.read, shot.pixels);
        if (came == texture_read_state::WAITING) {
          continue;
        }
        if (came == texture_read_state::CAME) {
          /// made into a file and written off the main thread: it is a tenth of a second's work
          shot.written = jobs.submit(
            {
              .name = std::format("Write the game's picture '{}'", shot.file.filename().string()),
              .priority = job::priority::LOW,
              .thread_affinity = job::affinity::BLOCKING_THREAD,
            },
            [pixels = std::move(shot.pixels), size = shot.size, file = shot.file]() { write_picture(pixels, size, file); });
        }
        if (shot.written == nullptr) {
          CORE_LOG_ERROR("The game's picture did not come back from the renderer: '{}' was not written.", shot.file.generic_string());
          shot.failed = true;
        }
      }
      std::erase_if(all.captures, [](const capture_request& shot) -> bool { return shot.failed || (shot.written != nullptr && shot.written->done()); });
    }

    void end_play() {
      ostd::vector<texture_request>& textures = asked().textures;
      for (const texture_request& wanted : textures) {
        let_go(wanted);
      }
      textures.clear();
    }

  }  // namespace script_pictures
}  // namespace other
