/**
 * \file tests/scene/asset_hold_tests.hpp
 **/
#ifndef OTHER_TESTS_SCENE_ASSET_HOLD_TESTS_HPP
#define OTHER_TESTS_SCENE_ASSET_HOLD_TESTS_HPP

#include <chrono>
#include <filesystem>
#include <format>
#include <fstream>
#include <string>

#include <asio/asio.hpp>
#include <gmock/gmock.h>

#include "core/job_system.hpp"
#include "event/event_system.hpp"
#include "file/filesystem.hpp"
#include "serialization/animation_serializer.hpp"

#include "renderer/renderer_backend.hpp"

#include "driver/driver_mounts.hpp"
#include "render/pipeline_declarations.hpp"

#include "asset/asset.hpp"
#include "asset/asset_handler.hpp"
#include "mock_rendering_api.hpp"
#include "other_test.hpp"

namespace other {

  /// an asset handler as a driver has one, with no driver: its jobs and events, a renderer
  ///  that makes nothing, and a mounted folder of files no renderer is needed for
  struct asset_rig {
    static constexpr std::string_view kMount = "heldassets";

    asio::io_context io;
    job_system jobs{ io };
    event_system events{ io };
    scope<asset_handler> handler = nullptr;
    filepath folder;

    asset_rig() {
      jobs.initialize(config_table::load_from_source("[application.async]\nworker_count = 2\n"));
      handler = make_scope<asset_handler>(events, jobs);

      using ::testing::_;
      scope<mock_rendering_api> api = make_scope<mock_rendering_api>();
      EXPECT_CALL(*api, on_initialize(_)).Times(1);
      EXPECT_CALL(*api, shutdown_ui_context()).Times(1);
      EXPECT_CALL(*api, on_shutdown(_)).Times(1);
      subsystem<renderer_backend>::get()->force_set_backend(std::move(api));

      /// a driver's asset system says how a file of declarations is read, and registers
      ///  these, when it starts
      register_declaration_readers();
      for (const asset::type kind : { asset::ANIMATION, asset::MATERIAL, asset::INPUT_MAP, asset::TEXTURE, asset::MODEL_SOURCE, asset::AUDIO }) {
        for (const std::string_view what : { "asset-loaded", "asset-unloaded", "asset-load-failed", "asset-unload-failed" }) {
          events.register_event(get_asset_event_name(kind, what));
        }
      }
      events.register_event(kAssetLoadedEvent);
      events.register_event(kAssetLoadFailedEvent);

      file_system* fs = subsystem<file_system>::get();
      fs->initialize_file_events(events);
      constexpr std::array kMounts = { driver_mounts::kAssetMount, driver_mounts::kSceneMount, driver_mounts::kScriptMount };
      fs->initialize_directory_structure(kMounts);

      folder = std::filesystem::temp_directory_path() / "other-asset-hold-tests";
      std::error_code ec;
      std::filesystem::remove_all(folder, ec);
      std::filesystem::create_directories(folder);
      /// an asset's lasting id is worked out against the mounts
      EXPECT_NE(fs->mount_directory(kMount, folder), nullptr);
    }

    ~asset_rig() {
      handler = nullptr;
      subsystem<file_system>::get()->unmount(kMount);
      subsystem<renderer_backend>::get()->unload_backend();
      subsystem<renderer_backend>::shutdown();
      std::error_code ec;
      std::filesystem::remove_all(folder, ec);
    }

    asset_rig(const asset_rig&) = delete;
    asset_rig& operator=(const asset_rig&) = delete;

    /// a clip of one track, written as <name>.oanim
    filepath clip(const std::string_view name) const {
      animation_clip made;
      made.name = name;
      made.duration = 1.f;
      joint_track& track = made.joint_tracks.emplace_back();
      track.joint_name = "root";
      track.joint_name_hash = FNV("root");
      track.position_keyframes.push_back({ 0.f, glm::vec3(0.f) });
      track.position_keyframes.push_back({ 1.f, glm::vec3(0.f, 1.f, 0.f) });
      const ostd::vector<uint8_t> bytes = serialization::serialize_animation_clip(made);
      const filepath file = folder / std::format("{}.oanim", name);
      std::ofstream{ file, std::ios::binary | std::ios::trunc }.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
      return file;
    }

    /// a material that says a roughness and a colour, written as <name>.oass
    filepath material(const std::string_view name, const float roughness) const {
      const filepath file = folder / std::format("{}.oass", name);
      std::ofstream{ file, std::ios::trunc } << std::format("material {} {{\n  base_color = [0.8, 0.85, 0.9, 1.0]\n  roughness = {}\n}}\n", name, roughness);
      return file;
    }

    /// a file with a clip's ending that is no clip: its load fails
    filepath broken_clip(const std::string_view name) const {
      const filepath file = folder / std::format("{}.oanim", name);
      std::ofstream{ file, std::ios::trunc } << "this is no clip";
      return file;
    }

    /// what the loop of a driver does for assets, until done says so. false after five seconds
    bool pump(auto&& done) {
      const auto began = std::chrono::steady_clock::now();
      while (!done() && std::chrono::steady_clock::now() - began < std::chrono::seconds{ 5 }) {
        step();
      }
      return done();
    }

    void step() {
      io.poll();
      jobs.poll();
      handler->update_pipelines();
    }

    bool loaded(const natural_t id) {
      return pump([this, id]() -> bool { return handler->get_asset_state(id) != asset_state::LOADING; }) && handler->get_asset_state(id) == asset_state::LOADED;
    }
    bool unloaded(const natural_t id) {
      return pump([this, id]() -> bool { return !handler->asset_loaded(id) && !handler->asset_loading(id); });
    }
  };

  class asset_hold_tests : public other_test {
   protected:
    /// a scene is made, to have a component that names an asset
    bool script_and_physics() const override { return true; }
  };

}  // namespace other

#endif  // OTHER_TESTS_SCENE_ASSET_HOLD_TESTS_HPP
