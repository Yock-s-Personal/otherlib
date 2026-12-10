/**
 * \file tests/scene/asset_tests.cpp
 **/
#include "asset_tests.hpp"

#include <array>
#include <deque>
#include <fstream>
#include <map>
#include <numeric>
#include <set>
#include <vector>

#include <asio/asio.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "core/fnv.hpp"
#include "core/named_values.hpp"
#include "file/filesystem.hpp"
#include "serialization/animation_serializer.hpp"

#include "gpu_resource/material.hpp"
#include "gpu_resource/renderer_resource.hpp"
#include "gpu_resource/texture_importer.hpp"
#include "model/model_importer.hpp"
#include "model/model_source.hpp"
#include "renderer/renderer.hpp"
#include "renderer/renderer_backend.hpp"

#include "object/animation_component.hpp"
#include "object/camera_component.hpp"
#include "object/post_effects_component.hpp"
#include "object/render_component.hpp"
#include "scene/object_tags.hpp"
#include "scene/scene.hpp"

#include "driver/driver_mounts.hpp"
#include "driver/systems/scene_system.hpp"
#include "render/pipeline_declarations.hpp"
#include "scripting/scene_for_bindings.hpp"
#include "scripting/script_audio.hpp"

#include "asset/asset.hpp"
#include "asset/asset_handler.hpp"
#include "audio/audio_environment.hpp"
#include "audio/audio_test_fixtures.hpp"
#include "mock_rendering_api.hpp"

namespace other {

  TEST_F(asset_tests, asset_type_from_extension) {
    EXPECT_EQ(asset::get_type_from_extension(".jpg"), asset::TEXTURE);
    EXPECT_EQ(asset::get_type_from_extension(".png"), asset::TEXTURE);
    EXPECT_EQ(asset::get_type_from_extension(".jpeg"), asset::TEXTURE);
    EXPECT_EQ(asset::get_type_from_extension(".tga"), asset::TEXTURE);
    EXPECT_EQ(asset::get_type_from_extension(".bmp"), asset::TEXTURE);
    EXPECT_EQ(asset::get_type_from_extension(".fbx"), asset::MODEL_SOURCE);
    EXPECT_EQ(asset::get_type_from_extension(".obj"), asset::MODEL_SOURCE);
    EXPECT_EQ(asset::get_type_from_extension(".gltf"), asset::MODEL_SOURCE);
    EXPECT_EQ(asset::get_type_from_extension(".glb"), asset::MODEL_SOURCE);
    EXPECT_EQ(asset::get_type_from_extension(".dae"), asset::MODEL_SOURCE);
    EXPECT_EQ(asset::get_type_from_extension(".3ds"), asset::MODEL_SOURCE);
    EXPECT_EQ(asset::get_type_from_extension(".omdl"), asset::MODEL_SOURCE);
    /// the dead .omesh format no longer classifies
    EXPECT_EQ(asset::get_type_from_extension(".omesh"), asset::EMPTY);
    EXPECT_EQ(asset::get_type_from_extension(".oanim"), asset::ANIMATION);
    /// .anim never had a producer or consumer; the row was replaced by .oanim
    EXPECT_EQ(asset::get_type_from_extension(".anim"), asset::EMPTY);
    EXPECT_EQ(asset::get_type_from_extension(".csproj"), asset::SCRIPT_PROJECT);
    EXPECT_EQ(asset::get_type_from_extension(".dll"), asset::SCRIPT_SOURCE);
    EXPECT_EQ(asset::get_type_from_extension(".so"), asset::SCRIPT_SOURCE);
    EXPECT_EQ(asset::get_type_from_extension(".cs"), asset::SCRIPT_FILE);
    EXPECT_EQ(asset::get_type_from_extension(".mp3"), asset::AUDIO);
    EXPECT_EQ(asset::get_type_from_extension(".wav"), asset::AUDIO);
    /// scenes are declarative documents; lua files are behavior-hook scripts
    EXPECT_EQ(asset::get_type_from_extension(".lua"), asset::SCRIPT_FILE);
    EXPECT_EQ(asset::get_type_from_extension(".oscn"), asset::SCENE);
    EXPECT_EQ(asset::get_type_from_extension(".oscnb"), asset::SCENE);
    EXPECT_EQ(asset::get_type_from_extension(".os"), asset::SCRIPT);
    /// a material and a pipeline are files of declarations; the TOML each once was is no asset
    EXPECT_EQ(asset::get_type_from_extension(".oass"), asset::ASSET_DECLARATION);
    EXPECT_EQ(asset::get_type_from_extension(".omat"), asset::EMPTY);
    EXPECT_EQ(asset::get_type_from_extension(".toml"), asset::EMPTY);
    EXPECT_EQ(asset::get_type_from_extension(".oprefab"), asset::PREFAB);
    EXPECT_EQ(asset::get_type_from_extension(".oprefabb"), asset::PREFAB);
    EXPECT_EQ(asset::get_type_from_extension(".unknown"), asset::EMPTY);
    /// regression: the extension table once value-initialized a trailing slot, making
    ///  the empty extension classify as TEXTURE (type 0)
    EXPECT_EQ(asset::get_type_from_extension(""), asset::EMPTY);
  }

  TEST_F(asset_tests, supported_extensions) {
    auto texture_exts = asset::get_supported_extensions(asset::TEXTURE);
    EXPECT_NE(std::find(texture_exts.begin(), texture_exts.end(), ".jpg"), texture_exts.end());
    EXPECT_NE(std::find(texture_exts.begin(), texture_exts.end(), ".png"), texture_exts.end());

    auto model_source_exts = asset::get_supported_extensions(asset::MODEL_SOURCE);
    EXPECT_NE(std::find(model_source_exts.begin(), model_source_exts.end(), ".fbx"), model_source_exts.end());
    EXPECT_NE(std::find(model_source_exts.begin(), model_source_exts.end(), ".obj"), model_source_exts.end());

    auto script_project_exts = asset::get_supported_extensions(asset::SCRIPT_PROJECT);
    EXPECT_NE(std::find(script_project_exts.begin(), script_project_exts.end(), ".csproj"), script_project_exts.end());

    auto script_source_exts = asset::get_supported_extensions(asset::SCRIPT_SOURCE);
    EXPECT_NE(std::find(script_source_exts.begin(), script_source_exts.end(), ".dll"), script_source_exts.end());
    EXPECT_NE(std::find(script_source_exts.begin(), script_source_exts.end(), ".so"), script_source_exts.end());

    auto script_file_exts = asset::get_supported_extensions(asset::SCRIPT_FILE);
    EXPECT_NE(std::find(script_file_exts.begin(), script_file_exts.end(), ".cs"), script_file_exts.end());
    EXPECT_NE(std::find(script_file_exts.begin(), script_file_exts.end(), ".lua"), script_file_exts.end());

    auto audio_exts = asset::get_supported_extensions(asset::AUDIO);
    EXPECT_NE(std::find(audio_exts.begin(), audio_exts.end(), ".mp3"), audio_exts.end());
    EXPECT_NE(std::find(audio_exts.begin(), audio_exts.end(), ".wav"), audio_exts.end());

    auto scene_exts = asset::get_supported_extensions(asset::SCENE);
    EXPECT_NE(std::find(scene_exts.begin(), scene_exts.end(), ".oscn"), scene_exts.end());
    EXPECT_NE(std::find(scene_exts.begin(), scene_exts.end(), ".oscnb"), scene_exts.end());
    EXPECT_EQ(std::find(scene_exts.begin(), scene_exts.end(), ".lua"), scene_exts.end());

    auto material_exts = asset::get_supported_extensions(asset::MATERIAL);
    /// a material has no ending of its own: it is what a file of declarations declares
    EXPECT_TRUE(material_exts.empty());

    auto animation_exts = asset::get_supported_extensions(asset::ANIMATION);
    EXPECT_NE(std::find(animation_exts.begin(), animation_exts.end(), ".oanim"), animation_exts.end());
    EXPECT_EQ(animation_exts.size(), 1u);
  }

  MATCHER(IsLoadingOrLoaded, "") {
    /// could be any of the following depending on what the computer is doing
    return arg == asset_state::LOADING || arg == asset_state::LOADED;
  }

  namespace {

    /// the driver's asset_system registers these at boot; the bare handler in these
    ///  tests fires them on every pipeline completion regardless
    void register_asset_events(event_system& events) {
      for (asset::type type : { asset::TEXTURE, asset::MODEL_SOURCE, asset::ANIMATION, asset::SCRIPT_PROJECT,
                                asset::SCRIPT_SOURCE, asset::SCRIPT_FILE, asset::SCRIPT, asset::AUDIO,
                                asset::SCENE, asset::INPUT_MAP, asset::RENDERING_PIPELINE, asset::MATERIAL }) {
        events.register_event(get_asset_event_name(type, "asset-loaded"));
        events.register_event(get_asset_event_name(type, "asset-unloaded"));
        events.register_event(get_asset_event_name(type, "asset-load-failed"));
        events.register_event(get_asset_event_name(type, "asset-unload-failed"));
      }
    }

    void initialize_test_filesystem(event_system& events) {
      register_asset_events(events);

      auto* fs = subsystem<file_system>::get();
      OTHER_ASSERT(fs != nullptr, "File system subsystem not available for setting up mock rendering API.");
      fs->initialize_file_events(events);
      constexpr std::array kDefaultMounts = {
        driver_mounts::kAssetMount,
        driver_mounts::kSceneMount,
        driver_mounts::kScriptMount,
      };
      fs->initialize_directory_structure(kDefaultMounts);
    }

    /// mock for N model uploads (each = one mesh create + vertex/index buffer pair); each
    ///  resource must be a FRESH object (a shared static aliases ref counts and trips asserts)
    void set_up_mock_rendering_api_for_model_uploads(event_system& events, int model_count) {
      using ::testing::_;
      scope<mock_rendering_api> mock_api = make_scope<mock_rendering_api>();
      EXPECT_CALL(*mock_api, on_initialize(_)).Times(1);
      EXPECT_CALL(*mock_api, shutdown_ui_context()).Times(1);
      EXPECT_CALL(*mock_api, on_shutdown(_)).Times(1);

      EXPECT_CALL(*mock_api, create_mesh_resource(_, _))
        .Times(model_count)
        .WillRepeatedly(testing::Invoke([](const resource_handle& handle, resource_type) -> mesh* {
          static ostd::deque<mesh> meshes;  /// stable addresses; callers hold the pointer
          return &meshes.emplace_back(handle);
        }));
      EXPECT_CALL(*mock_api, destroy_mesh_resource(_))
        .Times(testing::AnyNumber());
      EXPECT_CALL(*mock_api, bind_mesh_resource(_))
        .Times(testing::AnyNumber());
      EXPECT_CALL(*mock_api, unbind_mesh_resource(_))
        .Times(testing::AnyNumber());

      EXPECT_CALL(*mock_api, create_buffer_resource(_, _))
        .Times(2 * model_count)
        .WillRepeatedly(testing::Invoke([](const resource_handle& handle, resource_type) -> gpu_buffer* {
          static ostd::deque<gpu_buffer> buffers;  /// stable addresses; callers hold the pointer
          return &buffers.emplace_back(handle);
        }));
      EXPECT_CALL(*mock_api, destroy_buffer_resource(_))
        .Times(testing::AnyNumber());
      EXPECT_CALL(*mock_api, bind_buffer_resource(_, _))
        .Times(testing::AnyNumber());
      EXPECT_CALL(*mock_api, unbind_buffer_resource(_))
        .Times(testing::AnyNumber());
      EXPECT_CALL(*mock_api, set_mesh_vertex_attributes(_, _))
        .Times(testing::AnyNumber());
      EXPECT_CALL(*mock_api, buffer_data(_, _, _, _))
        .Times(testing::AnyNumber());

      subsystem<renderer_backend>::get()->force_set_backend(std::move(mock_api));
      initialize_test_filesystem(events);
    }

    void shutdown_mock_rendering_api() {
      subsystem<renderer_backend>::get()->unload_backend();
      subsystem<renderer_backend>::shutdown();
    }

    struct dtor {
      ~dtor() {
        shutdown_mock_rendering_api();
      }
    };

    constexpr static size_t kNumWorkers = 4;
    constexpr static std::string_view kConfig =
      R"(
[application.async]
worker_count = {}
)";

  }  // namespace

  TEST_F(asset_tests, simple_async_load) {
    dtor ___destructor_guard;

    job_system jobs{ io_context };
    event_system events{ io_context };

    config_table cfg = config_table::load_from_source(std::format(kConfig, kNumWorkers));
    jobs.initialize(cfg);

    scope<asset_handler> handler = make_scope<asset_handler>(events, jobs);

    set_up_mock_rendering_api_for_model_uploads(events, 1);

    filepath test_file_path = "tests/resources/models/suzanne3.fbx";
    ASSERT_EQ(std::filesystem::exists(test_file_path), true)
      << "Test asset file does not exist: "
      << test_file_path.string();

    natural_t asset_id = handler->load_asset(test_file_path);
    EXPECT_NE(asset_id, 0);
    ASSERT_EQ(handler->get_num_assets_in_flight(), 1);
    EXPECT_EQ(handler->get_num_loading_assets(), 1);
    EXPECT_EQ(handler->get_num_loaded_assets(), 0);
    EXPECT_EQ(handler->get_num_pending_unloads(), 0);
    EXPECT_TRUE(handler->asset_exists(asset_id));
    EXPECT_TRUE(handler->asset_loading(asset_id));
    EXPECT_FALSE(handler->asset_loaded(asset_id));

    /// no io-context polling yet so should still be loading
    EXPECT_THAT(handler->get_asset_state(asset_id), asset_state::LOADING);
    std::chrono::seconds load_timeout{ 5 };

    auto start_time = std::chrono::steady_clock::now();
    while (handler->get_asset_state(asset_id) == asset_state::LOADING &&
           std::chrono::steady_clock::now() - start_time < load_timeout) {
      io_context.poll();
      jobs.poll();
      handler->update_pipelines();
    }
    ASSERT_LT(std::chrono::steady_clock::now() - start_time, load_timeout) << "Timed out waiting for asset to load";

    io_context.poll();
    jobs.poll();

    EXPECT_EQ(handler->get_asset_state(asset_id), asset_state::LOADED);
    ASSERT_EQ(handler->get_num_assets_in_flight(), 1);
    EXPECT_EQ(handler->get_num_loading_assets(), 0);
    EXPECT_EQ(handler->get_num_loaded_assets(), 1);
    EXPECT_EQ(handler->get_num_pending_unloads(), 0);
    EXPECT_TRUE(handler->asset_exists(asset_id));
    EXPECT_FALSE(handler->asset_loading(asset_id));
    EXPECT_TRUE(handler->asset_loaded(asset_id));

    /// registry state is the load contract: the model source is reachable while loaded
    const natural_t model_hash = handler->get_asset_hash(asset_id);
    EXPECT_NE(subsystem<renderer_backend>::get()->get_model_source(model_hash), nullptr);

    handler->unload_asset(asset_id);
    EXPECT_EQ(handler->get_asset_state(asset_id), asset_state::UNLOADING);
    ASSERT_EQ(handler->get_num_assets_in_flight(), 1);
    EXPECT_EQ(handler->get_num_loading_assets(), 1);
    EXPECT_EQ(handler->get_num_loaded_assets(), 0);
    EXPECT_EQ(handler->get_num_pending_unloads(), 0);
    EXPECT_TRUE(handler->asset_exists(asset_id));
    EXPECT_TRUE(handler->asset_loading(asset_id));
    EXPECT_FALSE(handler->asset_loaded(asset_id));

    start_time = std::chrono::steady_clock::now();
    while (handler->get_asset_state(asset_id) == asset_state::UNLOADING &&
           std::chrono::steady_clock::now() - start_time < load_timeout) {
      io_context.poll();
      jobs.poll();
      handler->update_pipelines();
    }
    ASSERT_LT(std::chrono::steady_clock::now() - start_time, load_timeout) << "Timed out waiting for asset to unload";

    handler->update_pipelines();

    EXPECT_EQ(handler->get_asset_state(asset_id), asset_state::UNLOADED)
      << std::format("expected asset {} to be in state UNLOADED, is actually in state: {}", asset_id, handler->get_asset_state(asset_id));
    /// the loaded asset now exists and a pipeline unloading the asset also exists
    ASSERT_EQ(handler->get_num_assets_in_flight(), 0);
    EXPECT_EQ(handler->get_num_loading_assets(), 0);
    EXPECT_EQ(handler->get_num_loaded_assets(), 0);
    EXPECT_EQ(handler->get_num_pending_unloads(), 0);
    EXPECT_TRUE(handler->asset_exists(asset_id));
    EXPECT_FALSE(handler->asset_loading(asset_id));
    EXPECT_FALSE(handler->asset_loaded(asset_id));

    /// unload must drop the registry entry (and with it the gpu resources)
    EXPECT_EQ(subsystem<renderer_backend>::get()->get_model_source(model_hash), nullptr);

    ASSERT_NO_FATAL_FAILURE(handler->begin_unload());
    EXPECT_EQ(handler->get_num_assets_in_flight(), 0);
    EXPECT_EQ(handler->get_num_loading_assets(), 0);
    EXPECT_EQ(handler->get_num_loaded_assets(), 0);

    handler = nullptr;
  }

  namespace {

    void set_up_mock_rendering_api_for_texture(event_system& events) {
      static texture test_texture;

      using ::testing::_;
      scope<mock_rendering_api> mock_api = make_scope<mock_rendering_api>();
      EXPECT_CALL(*mock_api, on_initialize(_)).Times(1);
      EXPECT_CALL(*mock_api, shutdown_ui_context()).Times(1);
      EXPECT_CALL(*mock_api, on_shutdown(_)).Times(1);

      EXPECT_CALL(*mock_api, create_texture_resource(_, _))
        .Times(1)
        .WillOnce(testing::Return(&test_texture));
      EXPECT_CALL(*mock_api, set_texture_filter(_, _, _)).Times(1);
      EXPECT_CALL(*mock_api, set_texture_wrap_mode(_, _, _, _)).Times(1);
      EXPECT_CALL(*mock_api, upload_texture(_, _, _, _, _, _, _, _, _)).Times(1);
      /// unload_texture must actually destroy the gpu resource
      EXPECT_CALL(*mock_api, destroy_texture_resource(_)).Times(1);

      subsystem<renderer_backend>::get()->force_set_backend(std::move(mock_api));
      initialize_test_filesystem(events);
    }

    void set_up_mock_rendering_api_and_expect_no_resource_creation(event_system& events) {
      using ::testing::_;
      scope<mock_rendering_api> mock_api = make_scope<mock_rendering_api>();
      EXPECT_CALL(*mock_api, on_initialize(_)).Times(1);
      EXPECT_CALL(*mock_api, shutdown_ui_context()).Times(1);
      EXPECT_CALL(*mock_api, on_shutdown(_)).Times(1);

      subsystem<renderer_backend>::get()->force_set_backend(std::move(mock_api));
      initialize_test_filesystem(events);
    }

    void pump_until(asio::io_context& io_context, job_system& jobs, asset_handler& handler, auto&& done) {
      const std::chrono::seconds timeout{ 5 };
      const auto start_time = std::chrono::steady_clock::now();
      while (!done() && std::chrono::steady_clock::now() - start_time < timeout) {
        io_context.poll();
        jobs.poll();
        handler.update_pipelines();
      }
      ASSERT_TRUE(done()) << "Timed out pumping asset pipelines";
    }

    /// a mesh as a script makes one: so many triangles side by side
    struct made_mesh {
      std::vector<vertex> vertices;
      std::vector<index> indices;
    };

    made_mesh make_triangles(uint32_t count) {
      made_mesh made;
      for (uint32_t i = 0; i < count; ++i) {
        const float left = static_cast<float>(i);
        for (const glm::vec3& corner : { glm::vec3{ left, 0.f, 0.f }, glm::vec3{ left + 1.f, 0.f, 0.f }, glm::vec3{ left, 1.f, 0.f } }) {
          made.vertices.emplace_back().position = corner;
        }
        made.indices.push_back({ .v0 = i * 3, .v1 = i * 3 + 1, .v2 = i * 3 + 2 });
      }
      return made;
    }

    size_t vertices_held(natural_t hash) {
      const ref<model_source> source = subsystem<renderer_backend>::get()->get_model_source(hash);
      return source != nullptr ? source->source_data().vertices.size() : 0;
    }

  }  // namespace

  /// a script makes its mesh in OnStart, so each play of a scene makes it again under the
  ///  same name. the second was a second asset with the first's path: the editor died.
  ///  made again once loaded, it is the renderer's within the call: it is never away
  TEST_F(asset_tests, mesh_made_again_under_its_name_takes_the_place_of_the_first) {
    dtor ___destructor_guard;

    job_system jobs{ io_context };
    event_system events{ io_context };
    config_table cfg = config_table::load_from_source(std::format(kConfig, kNumWorkers));
    jobs.initialize(cfg);

    scope<asset_handler> handler = make_scope<asset_handler>(events, jobs);
    set_up_mock_rendering_api_for_model_uploads(events, 2);

    const made_mesh first = make_triangles(1);
    const natural_t id = handler->add_model_source_asset("planet", first.vertices, first.indices);
    ASSERT_NE(id, 0);
    pump_until(io_context, jobs, *handler, [&] { return handler->get_asset_state(id) != asset_state::LOADING; });
    ASSERT_EQ(handler->get_asset_state(id), asset_state::LOADED);
    const natural_t hash = handler->get_asset_hash(id);
    ASSERT_NE(hash, 0);
    EXPECT_EQ(vertices_held(hash), 3u);
    /// as an object drawn with it has it
    model drawn = subsystem<renderer_backend>::get()->get_model_source(hash)->produce_model();
    ASSERT_TRUE(drawn.source->uploaded());

    const made_mesh second = make_triangles(2);
    EXPECT_EQ(handler->add_model_source_asset("planet", second.vertices, second.indices), id);
    /// with nothing run between
    EXPECT_EQ(handler->get_asset_state(id), asset_state::LOADED);
    EXPECT_EQ(vertices_held(hash), 6u);
    EXPECT_EQ(handler->get_asset_hash(id), hash);
    EXPECT_EQ(handler->get_num_assets_in_flight(), 1);
    /// the model still has the first, whole, with nothing of it left in the renderer
    EXPECT_FALSE(drawn.source->uploaded());
    EXPECT_EQ(drawn.source->source_data().vertices.size(), 3u);
    drawn = {};

    /// one with no triangles does not take the place of one that has
    EXPECT_EQ(handler->add_model_source_asset("planet", {}, {}), 0u);
    EXPECT_EQ(vertices_held(hash), 6u);

    handler->begin_unload();
    pump_until(io_context, jobs, *handler, [&] { return handler->all_assets_unloaded(); });
    EXPECT_EQ(vertices_held(hash), 0u);

    handler = nullptr;
  }

  /// a mesh in parts is a submesh for each, with the part's triangles, its box and its
  ///  material's asset. a part that runs past the end is cut, and one with nothing is left out
  TEST_F(asset_tests, mesh_built_in_parts_has_a_submesh_for_each_part) {
    const made_mesh made = make_triangles(3);

    const model_data whole = build("whole", made.vertices, made.indices);
    ASSERT_EQ(whole.submeshes.size(), 1u);
    EXPECT_EQ(whole.submeshes[0].idx_cnt, 9u);
    EXPECT_TRUE(whole.submesh_material_assets.empty());

    const mesh_part parts[] = {
      { .first_triangle = 0, .triangle_count = 1, .material_asset = 0 },
      { .first_triangle = 1, .triangle_count = 7, .material_asset = 42 },
      { .first_triangle = 3, .triangle_count = 1, .material_asset = 43 },
    };
    const model_data parted = build("parted", made.vertices, made.indices, parts);
    ASSERT_TRUE(parted.valid());
    ASSERT_EQ(parted.submeshes.size(), 2u);
    ASSERT_EQ(parted.nodes.size(), 1u);
    EXPECT_EQ(parted.nodes[0].sub_meshes.size(), 2u);
    EXPECT_EQ(parted.submeshes[0].base_idx, 0u);
    EXPECT_EQ(parted.submeshes[0].idx_cnt, 3u);
    EXPECT_EQ(parted.submeshes[1].base_idx, 3u);
    EXPECT_EQ(parted.submeshes[1].idx_cnt, 6u) << "cut to the two triangles that are left";
    EXPECT_EQ(parted.submeshes[1].base_vertex, 0u);
    /// the triangles are side by side along x, one unit each
    EXPECT_FLOAT_EQ(parted.submeshes[0].bounds.max.x, 1.f);
    EXPECT_FLOAT_EQ(parted.submeshes[1].bounds.min.x, 1.f);
    EXPECT_FLOAT_EQ(parted.submeshes[1].bounds.max.x, 3.f);
    ASSERT_EQ(parted.submesh_material_assets.size(), 2u);
    EXPECT_EQ(parted.submesh_material_assets[0], 0u);
    EXPECT_EQ(parted.submesh_material_assets[1], 42u);

    /// parts with no material at all: as a mesh that has none
    const mesh_part bare[] = { { .first_triangle = 0, .triangle_count = 2 }, { .first_triangle = 2, .triangle_count = 1 } };
    const model_data unpainted = build("unpainted", made.vertices, made.indices, bare);
    EXPECT_EQ(unpainted.submeshes.size(), 2u);
    EXPECT_TRUE(unpainted.submesh_material_assets.empty());
  }

  /// two objects with one script make the same name in one frame: the first is not loaded yet
  TEST_F(asset_tests, mesh_made_again_while_the_first_still_loads_is_the_one_kept) {
    dtor ___destructor_guard;

    job_system jobs{ io_context };
    event_system events{ io_context };
    config_table cfg = config_table::load_from_source(std::format(kConfig, kNumWorkers));
    jobs.initialize(cfg);

    scope<asset_handler> handler = make_scope<asset_handler>(events, jobs);
    /// the first and the last: the one between them is never given to the renderer
    set_up_mock_rendering_api_for_model_uploads(events, 2);

    const made_mesh first = make_triangles(1);
    const made_mesh second = make_triangles(2);
    const made_mesh third = make_triangles(3);
    const natural_t id = handler->add_model_source_asset("planet", first.vertices, first.indices);
    ASSERT_NE(id, 0);
    EXPECT_EQ(handler->add_model_source_asset("planet", second.vertices, second.indices), id);
    EXPECT_EQ(handler->add_model_source_asset("planet", third.vertices, third.indices), id);
    EXPECT_EQ(handler->get_num_assets_in_flight(), 1);

    pump_until(io_context, jobs, *handler, [&] { return handler->get_asset_state(id) == asset_state::LOADED && vertices_held(handler->get_asset_hash(id)) == 9u; });
    EXPECT_EQ(handler->get_num_assets_in_flight(), 1);
    const natural_t hash = handler->get_asset_hash(id);

    handler->begin_unload();
    pump_until(io_context, jobs, *handler, [&] { return handler->all_assets_unloaded(); });
    EXPECT_EQ(vertices_held(hash), 0u);

    handler = nullptr;
  }

  TEST_F(asset_tests, texture_async_load_and_unload) {
    dtor ___destructor_guard;

    job_system jobs{ io_context };
    event_system events{ io_context };
    config_table cfg = config_table::load_from_source(std::format(kConfig, kNumWorkers));
    jobs.initialize(cfg);

    scope<asset_handler> handler = make_scope<asset_handler>(events, jobs);
    set_up_mock_rendering_api_for_texture(events);

    filepath test_file_path = "tests/resources/textures/checker4x4.png";
    ASSERT_TRUE(std::filesystem::exists(test_file_path)) << "Test texture does not exist: " << test_file_path.string();

    natural_t asset_id = handler->load_asset(test_file_path);
    ASSERT_NE(asset_id, 0);
    pump_until(io_context, jobs, *handler, [&] { return handler->get_asset_state(asset_id) != asset_state::LOADING; });
    ASSERT_EQ(handler->get_asset_state(asset_id), asset_state::LOADED);

    /// decoded, uploaded, and registered on the backend under the asset's path hash
    resource_handle texture_handle = subsystem<renderer_backend>::get()->get_texture(handler->get_asset_hash(asset_id));
    EXPECT_NE(texture_handle.id, 0u);
    EXPECT_EQ(texture_handle.type, resource_type::TEXTURE);

    handler->unload_asset(asset_id);
    pump_until(io_context, jobs, *handler, [&] { return handler->get_asset_state(asset_id) != asset_state::UNLOADING; });
    EXPECT_EQ(handler->get_asset_state(asset_id), asset_state::UNLOADED);
    EXPECT_EQ(subsystem<renderer_backend>::get()->get_texture(handler->get_asset_hash(asset_id)).id, 0u);

    handler = nullptr;
  }

  namespace {

    /// what the mock was asked of the textures a script made
    struct made_texture_calls {
      int created = 0;
      int destroyed = 0;
      std::vector<glm::ivec4> written;
    };

    made_texture_calls& texture_calls() {
      static made_texture_calls calls;
      return calls;
    }

    void set_up_mock_rendering_api_for_made_textures(event_system& events) {
      texture_calls() = {};

      using ::testing::_;
      scope<mock_rendering_api> mock_api = make_scope<mock_rendering_api>();
      EXPECT_CALL(*mock_api, on_initialize(_)).Times(1);
      EXPECT_CALL(*mock_api, shutdown_ui_context()).Times(1);
      EXPECT_CALL(*mock_api, on_shutdown(_)).Times(1);

      EXPECT_CALL(*mock_api, create_texture_resource(_, _))
        .Times(testing::AnyNumber())
        .WillRepeatedly(testing::Invoke([](const resource_handle& handle, resource_type) -> texture* {
          static std::deque<texture> textures;  /// stable addresses; callers hold the pointer
          ++texture_calls().created;
          return &textures.emplace_back(handle);
        }));
      EXPECT_CALL(*mock_api, destroy_texture_resource(_))
        .Times(testing::AnyNumber())
        .WillRepeatedly(testing::Invoke([](const resource_handle&) -> void { ++texture_calls().destroyed; }));
      EXPECT_CALL(*mock_api, set_texture_filter(_, _, _)).Times(testing::AnyNumber());
      EXPECT_CALL(*mock_api, set_texture_wrap_mode(_, _, _, _)).Times(testing::AnyNumber());
      EXPECT_CALL(*mock_api, upload_texture(_, _, _, _, _, _, _, _, _)).Times(testing::AnyNumber());
      EXPECT_CALL(*mock_api, update_texture(_, _, _, _, _, _, _))
        .Times(testing::AnyNumber())
        .WillRepeatedly(testing::Invoke([](const resource_handle&, texture::tex_type, texture::format, const glm::ivec4& rect, bool, const void*, size_t) -> void {
          texture_calls().written.push_back(rect);
        }));

      subsystem<renderer_backend>::get()->force_set_backend(std::move(mock_api));
      initialize_test_filesystem(events);
    }

    std::vector<uint8_t> pixels_of(int32_t width, int32_t height, uint8_t value) {
      return std::vector<uint8_t>(static_cast<size_t>(width) * static_cast<size_t>(height) * 4, value);
    }

  }  // namespace

  TEST_F(asset_tests, texture_made_by_a_script_is_held_and_let_go) {
    dtor ___destructor_guard;

    job_system jobs{ io_context };
    event_system events{ io_context };
    config_table cfg = config_table::load_from_source(std::format(kConfig, kNumWorkers));
    jobs.initialize(cfg);

    scope<asset_handler> handler = make_scope<asset_handler>(events, jobs);
    set_up_mock_rendering_api_for_made_textures(events);
    renderer_backend* renderer = subsystem<renderer_backend>::get();

    const std::vector<uint8_t> pixels = pixels_of(2, 2, 255);
    const natural_t id = handler->add_texture_asset("checker", { 2, 2 }, pixels, {});
    ASSERT_NE(id, 0);
    /// not loaded yet: a rectangle of it has nowhere to go
    EXPECT_FALSE(handler->update_texture_asset(id, { 0, 0, 2, 2 }, pixels));
    pump_until(io_context, jobs, *handler, [&] { return handler->get_asset_state(id) != asset_state::LOADING; });
    ASSERT_EQ(handler->get_asset_state(id), asset_state::LOADED);

    const natural_t hash = handler->get_asset_hash(id);
    ASSERT_NE(hash, 0);
    EXPECT_NE(renderer->get_texture(hash).id, 0u);

    /// it has no file, and a path by which a material or a UI image can name it
    const asset* held = handler->get_asset_by_virtual_path("assets://textures/checker.texture");
    ASSERT_NE(held, nullptr);
    EXPECT_EQ(held->id, id);
    EXPECT_TRUE(held->load_path.empty());
    /// which is how the copy a scene keeps over a play finds it again
    EXPECT_TRUE(asset::is_memory_path("assets://textures/checker.texture"));
    EXPECT_TRUE(asset::is_memory_path("assets://models/ground.modelsource"));
    EXPECT_TRUE(asset::is_memory_path("assets://materials/own.material"));
    EXPECT_FALSE(asset::is_memory_path("assets/textures/checker.png"));
    EXPECT_FALSE(asset::is_memory_path("assets/materials/own.oass"));
    EXPECT_FALSE(asset::is_memory_path(""));
    EXPECT_EQ(handler->memory_asset_at("assets://textures/checker.texture"), id);
    EXPECT_EQ(handler->memory_asset_at("assets://textures/never-made.texture"), 0u);

    /// bytes that are not the size's: nothing is made of them
    EXPECT_EQ(handler->add_texture_asset("short", { 2, 2 }, std::span<const uint8_t>{ pixels }.first(8), {}), 0);
    EXPECT_EQ(handler->get_num_assets_in_flight(), 1);

    handler->unload_asset(id);
    pump_until(io_context, jobs, *handler, [&] { return handler->get_asset_state(id) == asset_state::UNLOADED; });
    EXPECT_EQ(renderer->get_texture(hash).id, 0u);
    EXPECT_EQ(texture_calls().created, 1);
    EXPECT_EQ(texture_calls().destroyed, 1);
    /// let go, it is no asset: asked for by its path it is none, and no error
    EXPECT_EQ(handler->memory_asset_at("assets://textures/checker.texture"), 0u);

    handler = nullptr;
  }

  /// made again in the frame it was made: the first is not loaded yet
  TEST_F(asset_tests, texture_made_again_while_the_first_still_loads_is_the_one_kept) {
    dtor ___destructor_guard;

    job_system jobs{ io_context };
    event_system events{ io_context };
    config_table cfg = config_table::load_from_source(std::format(kConfig, kNumWorkers));
    jobs.initialize(cfg);

    scope<asset_handler> handler = make_scope<asset_handler>(events, jobs);
    set_up_mock_rendering_api_for_made_textures(events);
    renderer_backend* renderer = subsystem<renderer_backend>::get();

    const natural_t id = handler->add_texture_asset("checker", { 2, 2 }, pixels_of(2, 2, 1), {});
    ASSERT_NE(id, 0);
    EXPECT_EQ(handler->add_texture_asset("checker", { 2, 2 }, pixels_of(2, 2, 2), {}), id);
    EXPECT_EQ(handler->add_texture_asset("checker", { 2, 2 }, pixels_of(2, 2, 3), {}), id);
    EXPECT_EQ(handler->get_num_assets_in_flight(), 1);

    pump_until(io_context, jobs, *handler, [&] { return handler->get_asset_state(id) == asset_state::LOADED && !texture_calls().written.empty(); });
    /// the newest was written over the first where it is: the one between them never reached the renderer
    EXPECT_EQ(texture_calls().created, 1);
    ASSERT_EQ(texture_calls().written.size(), 1u);
    EXPECT_EQ(texture_calls().written.front(), glm::ivec4(0, 0, 2, 2));
    EXPECT_EQ(handler->get_num_assets_in_flight(), 1);

    handler->begin_unload();
    pump_until(io_context, jobs, *handler, [&] { return handler->all_assets_unloaded(); });
    EXPECT_EQ(texture_calls().destroyed, 1);

    handler = nullptr;
  }

  /// a texture changed each frame: nothing drawn with it may be without it for a frame
  TEST_F(asset_tests, texture_made_again_once_loaded_is_changed_where_it_is) {
    dtor ___destructor_guard;

    job_system jobs{ io_context };
    event_system events{ io_context };
    config_table cfg = config_table::load_from_source(std::format(kConfig, kNumWorkers));
    jobs.initialize(cfg);

    scope<asset_handler> handler = make_scope<asset_handler>(events, jobs);
    set_up_mock_rendering_api_for_made_textures(events);
    renderer_backend* renderer = subsystem<renderer_backend>::get();

    const natural_t id = handler->add_texture_asset("checker", { 2, 2 }, pixels_of(2, 2, 1), {});
    ASSERT_NE(id, 0);
    pump_until(io_context, jobs, *handler, [&] { return handler->get_asset_state(id) != asset_state::LOADING; });
    ASSERT_EQ(handler->get_asset_state(id), asset_state::LOADED);
    const natural_t hash = handler->get_asset_hash(id);
    const auto first = renderer->get_texture(hash).id;
    ASSERT_NE(first, 0u);

    EXPECT_EQ(handler->add_texture_asset("checker", { 2, 2 }, pixels_of(2, 2, 2), {}), id);
    EXPECT_EQ(handler->get_asset_state(id), asset_state::LOADED);
    EXPECT_EQ(renderer->get_texture(hash).id, first);
    ASSERT_EQ(texture_calls().written.size(), 1u);
    EXPECT_EQ(texture_calls().written.back(), glm::ivec4(0, 0, 2, 2));

    /// a rectangle of it
    const std::vector<uint8_t> band = pixels_of(1, 2, 3);
    EXPECT_TRUE(handler->update_texture_asset(id, { 1, 0, 1, 2 }, band));
    ASSERT_EQ(texture_calls().written.size(), 2u);
    EXPECT_EQ(texture_calls().written.back(), glm::ivec4(1, 0, 1, 2));

    /// one that is not inside it, and bytes that are not the rectangle's
    EXPECT_FALSE(handler->update_texture_asset(id, { 1, 0, 2, 2 }, pixels_of(2, 2, 3)));
    EXPECT_FALSE(handler->update_texture_asset(id, { 0, 0, 2, 2 }, band));
    EXPECT_EQ(texture_calls().written.size(), 2u);

    /// sampled another way, it is still the texture it was
    EXPECT_EQ(handler->add_texture_asset("checker", { 2, 2 }, pixels_of(2, 2, 4), { .min_filter = texture::filter::NEAREST, .mag_filter = texture::filter::NEAREST }), id);
    EXPECT_EQ(renderer->get_texture(hash).id, first);
    EXPECT_EQ(texture_calls().created, 1);
    EXPECT_EQ(texture_calls().destroyed, 0);

    handler->begin_unload();
    pump_until(io_context, jobs, *handler, [&] { return handler->all_assets_unloaded(); });
    EXPECT_EQ(texture_calls().destroyed, 1);

    handler = nullptr;
  }

  /// a texture's storage is made once, so another size is another texture under the same hash
  TEST_F(asset_tests, texture_made_again_with_a_new_size_takes_the_place_of_the_first) {
    dtor ___destructor_guard;

    job_system jobs{ io_context };
    event_system events{ io_context };
    config_table cfg = config_table::load_from_source(std::format(kConfig, kNumWorkers));
    jobs.initialize(cfg);

    scope<asset_handler> handler = make_scope<asset_handler>(events, jobs);
    set_up_mock_rendering_api_for_made_textures(events);
    renderer_backend* renderer = subsystem<renderer_backend>::get();

    const natural_t id = handler->add_texture_asset("checker", { 2, 2 }, pixels_of(2, 2, 1), {});
    ASSERT_NE(id, 0);
    pump_until(io_context, jobs, *handler, [&] { return handler->get_asset_state(id) != asset_state::LOADING; });
    ASSERT_EQ(handler->get_asset_state(id), asset_state::LOADED);
    const natural_t hash = handler->get_asset_hash(id);
    const auto first = renderer->get_texture(hash).id;
    ASSERT_NE(first, 0u);

    EXPECT_EQ(handler->add_texture_asset("checker", { 4, 4 }, pixels_of(4, 4, 2), {}), id);
    EXPECT_EQ(handler->get_asset_state(id), asset_state::LOADED);
    const auto second = renderer->get_texture(hash).id;
    EXPECT_NE(second, 0u);
    EXPECT_NE(second, first);
    EXPECT_EQ(texture_calls().created, 2);
    EXPECT_EQ(texture_calls().destroyed, 1);
    EXPECT_TRUE(texture_calls().written.empty());

    /// with no mipmaps it is other storage too
    EXPECT_EQ(handler->add_texture_asset("checker", { 4, 4 }, pixels_of(4, 4, 3), { .mipmaps = false }), id);
    EXPECT_NE(renderer->get_texture(hash).id, second);
    EXPECT_EQ(texture_calls().created, 3);
    EXPECT_EQ(texture_calls().destroyed, 2);
    EXPECT_EQ(handler->get_num_assets_in_flight(), 1);

    handler->begin_unload();
    pump_until(io_context, jobs, *handler, [&] { return handler->all_assets_unloaded(); });
    EXPECT_EQ(renderer->get_texture(hash).id, 0u);
    EXPECT_EQ(texture_calls().destroyed, 3);

    handler = nullptr;
  }

  /// a script sets a value of the material it made in the call after it made it
  TEST_F(asset_tests, material_made_by_a_script_is_the_renderers_at_once) {
    dtor ___destructor_guard;

    job_system jobs{ io_context };
    event_system events{ io_context };
    config_table cfg = config_table::load_from_source(std::format(kConfig, kNumWorkers));
    jobs.initialize(cfg);

    scope<asset_handler> handler = make_scope<asset_handler>(events, jobs);
    set_up_mock_rendering_api_and_expect_no_resource_creation(events);
    renderer_backend* renderer = subsystem<renderer_backend>::get();

    material glow;
    glow.params[FNV("roughness")] = material_value::from(0.5f);
    const natural_t id = handler->add_material_asset("glow", glow);
    ASSERT_NE(id, 0);
    /// its hash is of its path, known before its load has run: so is the path
    const natural_t hash = handler->get_asset_hash(id);
    EXPECT_EQ(hash, FNV("assets://materials/glow.material"));
    EXPECT_EQ(handler->memory_asset_path(asset::type::MATERIAL, "glow"), "assets://materials/glow.material");
    ASSERT_NE(renderer->get_material(hash), nullptr);
    EXPECT_EQ(renderer->get_material(hash)->name, "glow");

    pump_until(io_context, jobs, *handler, [&] { return handler->get_asset_state(id) != asset_state::LOADING; });
    ASSERT_EQ(handler->get_asset_state(id), asset_state::LOADED);
    ASSERT_NE(renderer->get_material(hash), nullptr);

    /// made again it is the same asset, with the values given
    glow.params[FNV("roughness")] = material_value::from(0.25f);
    EXPECT_EQ(handler->add_material_asset("glow", glow), id);
    EXPECT_NEAR(renderer->get_material(hash)->params.at(FNV("roughness")).data.x, 0.25f, 1e-6f);
    EXPECT_EQ(handler->get_num_assets_in_flight(), 1);

    handler->unload_asset(id);
    pump_until(io_context, jobs, *handler, [&] { return handler->get_asset_state(id) == asset_state::UNLOADED; });
    EXPECT_EQ(renderer->get_material(hash), nullptr);

    handler = nullptr;
  }

  TEST_F(asset_tests, material_async_load_and_unload) {
    dtor ___destructor_guard;

    job_system jobs{ io_context };
    event_system events{ io_context };
    config_table cfg = config_table::load_from_source(std::format(kConfig, kNumWorkers));
    jobs.initialize(cfg);

    scope<asset_handler> handler = make_scope<asset_handler>(events, jobs);
    /// materials are pure cpu parameter sets: no gpu resource is ever created for one
    set_up_mock_rendering_api_and_expect_no_resource_creation(events);

    const filepath mat_dir = std::filesystem::temp_directory_path() / "other-material-asset-tests";
    std::filesystem::remove_all(mat_dir);
    std::filesystem::create_directories(mat_dir);
    register_declaration_readers();
    const filepath hull = mat_dir / "hull.oass";
    {
      std::ofstream out(hull);
      out << "material hull {\n"
             "  base_color = [0.8, 0.85, 0.9, 1.0]\n"
             "  roughness = 0.35\n"
             "}\n";
    }
    /// what a material once was is no asset: nothing is loaded for it
    const filepath old = mat_dir / "old.omat";
    {
      std::ofstream out(old);
      out << "asset-type = \"material\"\nname = \"old\"\n\n[params]\nroughness = 0.35\n";
    }
    /// stable ids virtualize against the mount table, so the temp dir must be mounted
    ASSERT_NE(subsystem<file_system>::get()->mount_directory("materialassets", mat_dir), nullptr);

    EXPECT_EQ(handler->load_asset(old), 0);
    EXPECT_EQ(handler->get_num_assets_in_flight(), 0u);

    natural_t asset_id = handler->load_asset(hull);
    ASSERT_NE(asset_id, 0);
    pump_until(io_context, jobs, *handler, [&] { return handler->get_asset_state(asset_id) != asset_state::LOADING; });
    ASSERT_EQ(handler->get_asset_state(asset_id), asset_state::LOADED);

    /// parsed and registered on the backend under the asset's path hash
    const natural_t material_hash = handler->get_asset_hash(asset_id);
    const material* mat = subsystem<renderer_backend>::get()->get_material(material_hash);
    ASSERT_NE(mat, nullptr);
    EXPECT_EQ(mat->name, "hull");
    EXPECT_EQ(mat->key, material_hash);
    EXPECT_EQ(mat->revision, 1u);
    ASSERT_EQ(mat->params.size(), 2u);
    EXPECT_FLOAT_EQ(mat->params.at(FNV("roughness")).data.x, 0.35f);

    handler->unload_asset(asset_id);
    pump_until(io_context, jobs, *handler, [&] { return handler->get_asset_state(asset_id) != asset_state::UNLOADING; });
    EXPECT_EQ(handler->get_asset_state(asset_id), asset_state::UNLOADED);
    EXPECT_EQ(subsystem<renderer_backend>::get()->get_material(material_hash), nullptr);

    /// reload = the refresh sequence's unload/load halves; the revision must keep climbing
    /// so pipeline pack caches can never alias a stale blob
    natural_t reloaded_id = handler->load_asset(hull);
    ASSERT_NE(reloaded_id, 0);
    pump_until(io_context, jobs, *handler, [&] { return handler->get_asset_state(reloaded_id) != asset_state::LOADING; });
    ASSERT_EQ(handler->get_asset_state(reloaded_id), asset_state::LOADED);
    const material* reloaded = subsystem<renderer_backend>::get()->get_material(material_hash);
    ASSERT_NE(reloaded, nullptr);
    EXPECT_EQ(reloaded->revision, 2u);

    handler->unload_asset(reloaded_id);
    pump_until(io_context, jobs, *handler, [&] { return handler->get_asset_state(reloaded_id) != asset_state::UNLOADING; });

    handler = nullptr;
    std::error_code ec;
    std::filesystem::remove_all(mat_dir, ec);
  }

  TEST_F(asset_tests, animation_async_load_and_unload) {
    dtor ___destructor_guard;

    job_system jobs{ io_context };
    event_system events{ io_context };
    config_table cfg = config_table::load_from_source(std::format(kConfig, kNumWorkers));
    jobs.initialize(cfg);

    scope<asset_handler> handler = make_scope<asset_handler>(events, jobs);
    /// clips are pure cpu keyframe data: no gpu resource is ever created for one
    set_up_mock_rendering_api_and_expect_no_resource_creation(events);

    animation_clip clip;
    clip.name = "walk";
    clip.duration = 1.5f;
    joint_track& track = clip.joint_tracks.emplace_back();
    track.joint_name = "root";
    track.joint_name_hash = FNV("root");
    track.position_keyframes.push_back({ 0.f, glm::vec3(0.f) });
    track.position_keyframes.push_back({ 1.5f, glm::vec3(0.f, 1.f, 0.f) });
    track.rotation_keyframes.push_back({ 0.f, glm::quat(1.f, 0.f, 0.f, 0.f) });

    const filepath anim_dir = std::filesystem::temp_directory_path() / "other-animation-asset-tests";
    std::filesystem::remove_all(anim_dir);
    std::filesystem::create_directories(anim_dir);
    const filepath oanim = anim_dir / "walk.oanim";
    {
      const ostd::vector<uint8_t> bytes = serialization::serialize_animation_clip(clip);
      std::ofstream out(oanim, std::ios::binary);
      out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    }
    /// stable ids virtualize against the mount table, so the temp dir must be mounted
    ASSERT_NE(subsystem<file_system>::get()->mount_directory("animationassets", anim_dir), nullptr);

    natural_t asset_id = handler->load_asset(oanim);
    ASSERT_NE(asset_id, 0);
    pump_until(io_context, jobs, *handler, [&] { return handler->get_asset_state(asset_id) != asset_state::LOADING; });
    ASSERT_EQ(handler->get_asset_state(asset_id), asset_state::LOADED);

    /// parsed and registered on the backend under the asset's path hash
    const natural_t clip_hash = handler->get_asset_hash(asset_id);
    const animation_clip* loaded = subsystem<renderer_backend>::get()->get_animation(clip_hash);
    ASSERT_NE(loaded, nullptr);
    EXPECT_EQ(loaded->name, "walk");
    EXPECT_FLOAT_EQ(loaded->duration, 1.5f);
    ASSERT_EQ(loaded->joint_tracks.size(), 1u);
    EXPECT_EQ(loaded->joint_tracks[0].joint_name_hash, FNV("root"));
    EXPECT_EQ(loaded->joint_tracks[0].position_keyframes.size(), 2u);

    handler->unload_asset(asset_id);
    pump_until(io_context, jobs, *handler, [&] { return handler->get_asset_state(asset_id) != asset_state::UNLOADING; });
    EXPECT_EQ(handler->get_asset_state(asset_id), asset_state::UNLOADED);
    EXPECT_EQ(subsystem<renderer_backend>::get()->get_animation(clip_hash), nullptr);

    handler = nullptr;
    std::error_code ec;
    std::filesystem::remove_all(anim_dir, ec);
  }

  TEST_F(asset_tests, backendless_types_load_as_tracked_stubs) {
    dtor ___destructor_guard;

    job_system jobs{ io_context };
    event_system events{ io_context };
    config_table cfg = config_table::load_from_source(std::format(kConfig, kNumWorkers));
    jobs.initialize(cfg);

    scope<asset_handler> handler = make_scope<asset_handler>(events, jobs);
    set_up_mock_rendering_api_and_expect_no_resource_creation(events);

    /// input-map has no runtime backend yet; loading must succeed as a tracked
    /// stub, not abort in empty_loader (animation and audio graduated to real loaders)
    const filepath stub_dir = std::filesystem::temp_directory_path() / "other-asset-stub-tests";
    std::filesystem::create_directories(stub_dir);
    const filepath stub_file = stub_dir / "controls.oinputmap";
    {
      std::ofstream out(stub_file);
      out << "stub";
    }
    /// stable ids virtualize against the mount table, so the stub dir must be mounted
    ASSERT_NE(subsystem<file_system>::get()->mount_directory("stubassets", stub_dir), nullptr);

    natural_t asset_id = handler->load_asset(stub_file);
    ASSERT_NE(asset_id, 0) << stub_file.string();
    pump_until(io_context, jobs, *handler, [&] { return handler->get_asset_state(asset_id) != asset_state::LOADING; });
    EXPECT_EQ(handler->get_asset_state(asset_id), asset_state::LOADED) << stub_file.string();

    handler = nullptr;
    std::error_code ec;
    std::filesystem::remove_all(stub_dir, ec);
  }

  TEST_F(asset_tests, audio_async_load_unload_reload) {
    dtor ___destructor_guard;

    job_system jobs{ io_context };
    event_system events{ io_context };
    config_table cfg = config_table::load_from_source(std::format(kConfig, kNumWorkers));
    jobs.initialize(cfg);

    scope<asset_handler> handler = make_scope<asset_handler>(events, jobs);
    /// audio clips live on the audio environment: no gpu resource is ever created
    set_up_mock_rendering_api_and_expect_no_resource_creation(events);

    auto* env = subsystem<audio_environment>::get();
    ASSERT_NE(env, nullptr);
    audio_config audio_cfg{};
    audio_cfg.force_pump_mode = true;
    ASSERT_TRUE(env->initialize(audio_cfg));
    /// full destroy, not just shutdown(): minimal profile never owns audio, and clip_revisions
    ///  is high-water - only a fresh instance keeps revision assertions valid under --gtest_repeat
    struct env_guard {
      ~env_guard() { subsystem<audio_environment>::shutdown(); }
    } ___env_guard;

    const filepath audio_dir = std::filesystem::temp_directory_path() / "other-audio-asset-tests";
    std::filesystem::remove_all(audio_dir);
    std::filesystem::create_directories(audio_dir);
    const filepath wav = audio_dir / "tone.wav";
    ASSERT_TRUE(write_test_wav(wav, 0.25f, 8000, 1));
    {
      std::ofstream sidecar(audio_dir / "tone.wav.odecl.toml");
      sidecar << "schema-version = 1\n"
                 "[audio]\n"
                 "loop = true\n"
                 "volume = 0.5\n";
    }
    /// stable ids virtualize against the mount table, so the temp dir must be mounted
    ASSERT_NE(subsystem<file_system>::get()->mount_directory("audioassets", audio_dir), nullptr);

    natural_t asset_id = handler->load_asset(wav);
    ASSERT_NE(asset_id, 0);
    pump_until(io_context, jobs, *handler, [&] { return handler->get_asset_state(asset_id) != asset_state::LOADING; });
    ASSERT_EQ(handler->get_asset_state(asset_id), asset_state::LOADED);

    /// decoded on a worker, registered on the environment under the asset's path
    /// hash, with the sidecar folded into clip metadata (never into samples)
    const natural_t clip_hash = handler->get_asset_hash(asset_id);
    const audio_clip* clip = env->get_clip(clip_hash);
    ASSERT_NE(clip, nullptr);
    EXPECT_EQ(clip->channels, 1u);
    EXPECT_EQ(clip->sample_rate, 8000u);
    EXPECT_EQ(clip->frames, 2000u);
    EXPECT_EQ(clip->pcm.size(), 2000u);
    EXPECT_TRUE(clip->default_loop);
    EXPECT_FLOAT_EQ(clip->default_gain, 0.5f);
    EXPECT_EQ(env->clip_revision(clip_hash), 1u);

    /// disk edit -> refresh runs unload-then-load; the revision bumps so bound
    /// voices can detect the swap
    ASSERT_TRUE(write_test_wav(wav, 0.5f, 8000, 1));
    handler->reload_asset(asset_id);
    pump_until(io_context, jobs, *handler, [&] {
      return handler->get_asset_state(asset_id) == asset_state::LOADED && env->clip_revision(clip_hash) == 2u;
    });
    clip = env->get_clip(clip_hash);
    ASSERT_NE(clip, nullptr);
    EXPECT_EQ(clip->frames, 4000u);

    handler->unload_asset(asset_id);
    pump_until(io_context, jobs, *handler, [&] { return handler->get_asset_state(asset_id) != asset_state::UNLOADING; });
    EXPECT_EQ(handler->get_asset_state(asset_id), asset_state::UNLOADED);
    EXPECT_EQ(env->get_clip(clip_hash), nullptr);
    /// high-water: revision survives remove
    EXPECT_EQ(env->clip_revision(clip_hash), 2u);

    handler = nullptr;
    std::error_code ec;
    std::filesystem::remove_all(audio_dir, ec);
  }

  TEST_F(asset_tests, a_sound_made_from_samples_is_held_under_its_name_and_made_again) {
    dtor ___destructor_guard;

    job_system jobs{ io_context };
    event_system events{ io_context };
    config_table cfg = config_table::load_from_source(std::format(kConfig, kNumWorkers));
    jobs.initialize(cfg);

    scope<asset_handler> handler = make_scope<asset_handler>(events, jobs);
    set_up_mock_rendering_api_and_expect_no_resource_creation(events);

    auto* env = subsystem<audio_environment>::get();
    ASSERT_NE(env, nullptr);
    audio_config audio_cfg{};
    audio_cfg.force_pump_mode = true;
    ASSERT_TRUE(env->initialize(audio_cfg));
    struct env_guard {
      ~env_guard() { subsystem<audio_environment>::shutdown(); }
    } ___env_guard;

    /// the audio has it within the call, before the asset is loaded
    const natural_t id = handler->add_audio_asset("tone", make_test_clip(0.25f, 8000, 1));
    ASSERT_NE(id, 0u);
    const natural_t clip_hash = handler->get_asset_hash(id);
    const audio_clip* clip = env->get_clip(clip_hash);
    ASSERT_NE(clip, nullptr);
    EXPECT_EQ(clip->frames, 2000u);
    EXPECT_FLOAT_EQ(clip->seconds, 0.25f);
    pump_until(io_context, jobs, *handler, [&] { return handler->get_asset_state(id) != asset_state::LOADING; });
    ASSERT_EQ(handler->get_asset_state(id), asset_state::LOADED);

    /// it has no file, and a path by which a source can name it
    const asset* held = handler->get_asset_by_virtual_path("assets://audio/tone.audioclip");
    ASSERT_NE(held, nullptr);
    EXPECT_EQ(held->id, id);
    EXPECT_TRUE(held->load_path.empty());
    EXPECT_TRUE(asset::is_memory_path("assets://audio/tone.audioclip"));
    EXPECT_FALSE(asset::is_memory_path("assets/audio/tone.wav"));
    EXPECT_EQ(handler->memory_asset_at("assets://audio/tone.audioclip"), id);

    /// made again under its name: the same asset, the new samples, and what played the first stopped
    voice_params params{};
    params.clip_hash = clip_hash;
    params.spatial = false;
    const voice_id voice = env->start_voice(params);
    ASSERT_NE(voice, 0u);
    EXPECT_EQ(handler->add_audio_asset("tone", make_test_clip(0.5f, 8000, 2)), id);
    EXPECT_FALSE(env->voice_alive(voice));
    clip = env->get_clip(clip_hash);
    ASSERT_NE(clip, nullptr);
    EXPECT_EQ(clip->frames, 4000u);
    EXPECT_EQ(clip->channels, 2u);
    EXPECT_EQ(env->clip_revision(clip_hash), 2u);

    /// samples that are not the frames said are refused, and the one held is as it was
    audio_clip wrong = make_test_clip(0.25f, 8000, 1);
    wrong.frames = 1999;
    EXPECT_EQ(handler->add_audio_asset("tone", std::move(wrong)), 0u);
    clip = env->get_clip(clip_hash);
    ASSERT_NE(clip, nullptr);
    EXPECT_EQ(clip->frames, 4000u);

    handler->unload_asset(id);
    pump_until(io_context, jobs, *handler, [&] { return handler->get_asset_state(id) != asset_state::UNLOADING; });
    EXPECT_EQ(handler->get_asset_state(id), asset_state::UNLOADED);
    EXPECT_EQ(env->get_clip(clip_hash), nullptr);

    handler = nullptr;
  }

  TEST_F(asset_tests, a_failed_load_is_remembered_until_the_file_is_loaded_again) {
    dtor ___destructor_guard;

    job_system jobs{ io_context };
    event_system events{ io_context };
    config_table cfg = config_table::load_from_source(std::format(kConfig, kNumWorkers));
    jobs.initialize(cfg);

    scope<asset_handler> handler = make_scope<asset_handler>(events, jobs);
    set_up_mock_rendering_api_and_expect_no_resource_creation(events);

    auto* env = subsystem<audio_environment>::get();
    ASSERT_NE(env, nullptr);
    audio_config audio_cfg{};
    audio_cfg.force_pump_mode = true;
    ASSERT_TRUE(env->initialize(audio_cfg));
    struct env_guard {
      ~env_guard() { subsystem<audio_environment>::shutdown(); }
    } ___env_guard;

    const filepath audio_dir = std::filesystem::temp_directory_path() / "other-failed-load-tests";
    std::filesystem::remove_all(audio_dir);
    std::filesystem::create_directories(audio_dir);
    ASSERT_NE(subsystem<file_system>::get()->mount_directory("failedloads", audio_dir), nullptr);
    const filepath wav = audio_dir / "tone.wav";
    const auto break_file = [](const filepath& file) {
      std::ofstream broken(file, std::ios::binary | std::ios::trunc);
      broken << "this is no sound";
    };
    break_file(wav);

    /// a file the handler was never asked for has nothing to load again
    EXPECT_FALSE(handler->load_failed(wav));
    EXPECT_FALSE(handler->load_again(wav));
    EXPECT_TRUE(handler->get_failed_loads().empty());

    uint64_t changes = handler->tables_changed_count();
    ASSERT_NE(handler->load_asset(wav), 0);
    pump_until(io_context, jobs, *handler, [&] { return handler->load_failed(wav); });
    ASSERT_EQ(handler->get_failed_loads().size(), 1u);
    EXPECT_EQ(handler->get_failed_loads()[0].kind, asset::AUDIO);
    EXPECT_TRUE(std::filesystem::equivalent(handler->get_failed_loads()[0].path, wav));
    /// it is no asset of the handler's, which is why it has to be remembered
    EXPECT_EQ(handler->get_asset_id_from_path(wav), 0);
    EXPECT_GT(handler->tables_changed_count(), changes);

    /// still broken: it is asked for anew, is not a failure while it is on its way, and
    ///  is remembered once
    ASSERT_TRUE(handler->load_again(wav));
    EXPECT_FALSE(handler->load_failed(wav));
    pump_until(io_context, jobs, *handler, [&] { return handler->load_failed(wav); });
    EXPECT_EQ(handler->get_failed_loads().size(), 1u);

    /// mended on the disk and loaded again: it is an asset, and no failure
    ASSERT_TRUE(write_test_wav(wav, 0.25f, 8000, 1));
    ASSERT_TRUE(handler->load_again(wav));
    const natural_t asset_id = handler->get_asset_id_from_path(wav);
    ASSERT_NE(asset_id, 0);
    pump_until(io_context, jobs, *handler, [&] { return handler->get_asset_state(asset_id) != asset_state::LOADING; });
    ASSERT_EQ(handler->get_asset_state(asset_id), asset_state::LOADED);
    EXPECT_FALSE(handler->load_failed(wav));
    EXPECT_TRUE(handler->get_failed_loads().empty());
    const natural_t clip_hash = handler->get_asset_hash(asset_id);
    ASSERT_NE(env->get_clip(clip_hash), nullptr);
    EXPECT_EQ(env->get_clip(clip_hash)->frames, 2000u);

    /// one that is loaded is loaded again as a change of its file loads it
    ASSERT_TRUE(write_test_wav(wav, 0.5f, 8000, 1));
    ASSERT_TRUE(handler->load_again(wav));
    pump_until(io_context, jobs, *handler, [&] {
      const audio_clip* clip = env->get_clip(clip_hash);
      return handler->get_asset_state(asset_id) == asset_state::LOADED && clip != nullptr && clip->frames == 4000u;
    });
    EXPECT_TRUE(handler->get_failed_loads().empty());

    /// what failed is forgotten with the project it failed in
    const filepath other_wav = audio_dir / "gone.wav";
    break_file(other_wav);
    ASSERT_NE(handler->load_asset(other_wav), 0);
    pump_until(io_context, jobs, *handler, [&] { return handler->load_failed(other_wav); });
    changes = handler->tables_changed_count();
    handler->forget_failed_loads();
    EXPECT_FALSE(handler->load_failed(other_wav));
    EXPECT_TRUE(handler->get_failed_loads().empty());
    EXPECT_GT(handler->tables_changed_count(), changes);
    EXPECT_FALSE(handler->load_again(other_wav));

    handler->unload_asset(asset_id);
    pump_until(io_context, jobs, *handler, [&] { return handler->get_asset_state(asset_id) != asset_state::UNLOADING; });
    handler = nullptr;
    std::error_code ec;
    std::filesystem::remove_all(audio_dir, ec);
  }

  TEST_F(asset_tests, unload_requested_while_loading_defers_and_drains) {
    dtor ___destructor_guard;

    job_system jobs{ io_context };
    event_system events{ io_context };
    config_table cfg = config_table::load_from_source(std::format(kConfig, kNumWorkers));
    jobs.initialize(cfg);

    scope<asset_handler> handler = make_scope<asset_handler>(events, jobs);
    set_up_mock_rendering_api_for_model_uploads(events, 1);

    filepath test_file_path = "tests/resources/models/suzanne3.fbx";
    ASSERT_TRUE(std::filesystem::exists(test_file_path));

    natural_t asset_id = handler->load_asset(test_file_path);
    ASSERT_NE(asset_id, 0);
    ASSERT_EQ(handler->get_asset_state(asset_id), asset_state::LOADING);

    /// loading a path already in flight folds into the existing pipeline
    EXPECT_EQ(handler->load_asset(test_file_path), asset_id);
    EXPECT_EQ(handler->get_num_loading_assets(), 1);

    /// unload during load defers; the load must not be torn down mid-flight
    handler->unload_asset(asset_id);
    EXPECT_EQ(handler->get_num_pending_unloads(), 1);
    EXPECT_EQ(handler->get_asset_state(asset_id), asset_state::LOADING);

    /// once the load settles, update_pipelines drains the deferred unload to completion
    pump_until(io_context, jobs, *handler, [&] { return handler->get_asset_state(asset_id) == asset_state::UNLOADED; });
    EXPECT_EQ(handler->get_num_pending_unloads(), 0);
    EXPECT_FALSE(handler->asset_loaded(asset_id));
    EXPECT_EQ(handler->get_num_loaded_assets(), 0);

    handler = nullptr;
  }

  /// a full unload (driver shutdown) that begins mid-load must take the in-flight asset
  ///  down too; it used to finish into the loaded set after the pass and all_assets_unloaded
  ///  never came true
  TEST_F(asset_tests, full_unload_during_load_still_reaches_all_unloaded) {
    dtor ___destructor_guard;

    job_system jobs{ io_context };
    event_system events{ io_context };
    config_table cfg = config_table::load_from_source(std::format(kConfig, kNumWorkers));
    jobs.initialize(cfg);

    scope<asset_handler> handler = make_scope<asset_handler>(events, jobs);
    set_up_mock_rendering_api_for_model_uploads(events, 1);

    filepath test_file_path = "tests/resources/models/suzanne3.fbx";
    ASSERT_TRUE(std::filesystem::exists(test_file_path));

    const natural_t asset_id = handler->load_asset(test_file_path);
    ASSERT_NE(asset_id, 0);
    ASSERT_EQ(handler->get_asset_state(asset_id), asset_state::LOADING);

    handler->begin_unload();
    EXPECT_EQ(handler->get_num_pending_unloads(), 1);
    EXPECT_FALSE(handler->all_assets_unloaded());

    pump_until(io_context, jobs, *handler, [&] { return handler->all_assets_unloaded(); });
    EXPECT_EQ(handler->get_num_pending_unloads(), 0);
    EXPECT_EQ(handler->get_num_loaded_assets(), 0);

    handler = nullptr;
  }

  /// a load that begins after the full unload has (a material that settles during shutdown
  ///  asks for its texture) is taken down when it settles; it used to stay loaded for good
  TEST_F(asset_tests, a_load_begun_during_a_full_unload_is_unloaded_too) {
    dtor ___destructor_guard;

    job_system jobs{ io_context };
    event_system events{ io_context };
    config_table cfg = config_table::load_from_source(std::format(kConfig, kNumWorkers));
    jobs.initialize(cfg);

    scope<asset_handler> handler = make_scope<asset_handler>(events, jobs);
    set_up_mock_rendering_api_for_model_uploads(events, 1);

    filepath test_file_path = "tests/resources/models/suzanne3.fbx";
    ASSERT_TRUE(std::filesystem::exists(test_file_path));

    handler->begin_unload();
    EXPECT_TRUE(handler->all_assets_unloaded());

    const natural_t asset_id = handler->load_asset(test_file_path);
    ASSERT_NE(asset_id, 0);
    ASSERT_EQ(handler->get_asset_state(asset_id), asset_state::LOADING);
    EXPECT_EQ(handler->get_num_pending_unloads(), 1);
    EXPECT_FALSE(handler->all_assets_unloaded());

    pump_until(io_context, jobs, *handler, [&] { return handler->all_assets_unloaded(); });
    EXPECT_EQ(handler->get_num_pending_unloads(), 0);
    EXPECT_EQ(handler->get_num_loaded_assets(), 0);

    handler = nullptr;
  }

  /// a project that resets mid-load unmounts its root while the plan is live. once cancelled,
  ///  children still finish but their parent is never dispatched; it used to be dispatched
  ///  through a virtual path under the mount that had just gone
  TEST_F(asset_tests, cancelled_plan_dispatches_no_parent) {
    dtor ___destructor_guard;

    job_system jobs{ io_context };
    event_system events{ io_context };
    config_table cfg = config_table::load_from_source(std::format(kConfig, kNumWorkers));
    jobs.initialize(cfg);

    scope<asset_handler> handler = make_scope<asset_handler>(events, jobs);
    set_up_mock_rendering_api_and_expect_no_resource_creation(events);

    const filepath project_root = std::filesystem::temp_directory_path() / "other-asset-tests" / "cancel-proj";
    std::filesystem::remove_all(project_root.parent_path());
    std::filesystem::create_directories(project_root / "scripts");
    const filepath csproj = project_root / "CancelProj.csproj";
    std::ofstream(csproj) << "<Project Sdk=\"Microsoft.NET.Sdk\">\n  <PropertyGroup>\n    <OutputType>Library</OutputType>\n  </PropertyGroup>\n</Project>";
    std::ofstream(project_root / "scripts" / "a.cs") << "class A {}";
    std::ofstream(project_root / "scripts" / "b.cs") << "class B {}";

    auto* fs = subsystem<file_system>::get();
    ASSERT_NE(fs, nullptr);
    ASSERT_NE(fs->mount_directory("cancelproj", project_root, mount_scope::PROJECT), nullptr);

    /// the two sources go out at once; the csproj waits on both, its assembly on the csproj
    const std::array roots{ csproj };
    handler->resolve_roots(roots);
    ASSERT_EQ(handler->get_num_loading_assets(), 2u);

    handler->cancel_plan();
    pump_until(io_context, jobs, *handler, [&] { return handler->get_num_loading_assets() == 0; });

    EXPECT_EQ(handler->get_num_loaded_assets(), 2u);
    EXPECT_EQ(handler->get_asset_id_from_path(csproj), 0u) << "the csproj was dispatched after the plan was cancelled";

    handler->begin_unload();
    pump_until(io_context, jobs, *handler, [&] { return handler->all_assets_unloaded(); });

    handler = nullptr;
    fs->unmount("cancelproj");
    std::error_code ec;
    std::filesystem::remove_all(project_root.parent_path(), ec);
  }

  /// asset machinery + the script environment: prepare_render_data tests need live scenes
  ///  (script_component hooks) AND models loaded through the real pipeline
  class animation_draw_tests : public asset_tests {
   protected:
    bool script_and_physics() const override { return true; }
  };

  namespace {

    opt<size_t> find_draw(const render_data& data, resource_handle source_handle) {
      for (size_t i = 0; i < data.mesh_keys.size(); ++i) {
        if (data.mesh_keys[i].model_source_handle.id == source_handle.id) {
          return i;
        }
      }
      return std::nullopt;
    }

    /// the matrices one instance of a draw is posed by; none for an instance that is not posed
    std::span<const glm::mat4> pose_of(const render_data& data, size_t draw, size_t instance) {
      const glm::ivec4 range = data.instances_of(data.draw_calls[draw])[instance].place;
      if (range.y <= 0) {
        return {};
      }
      EXPECT_LE(static_cast<size_t>(range.x) + static_cast<size_t>(range.y), data.palettes.size());
      return std::span<const glm::mat4>{ data.palettes.data(), data.palettes.size() }.subspan(static_cast<size_t>(range.x), static_cast<size_t>(range.y));
    }

  }  // namespace

  /// each posed object's instance points at its own palette, non-destructively, and an
  ///  instance of what is not posed points at none
  TEST_F(animation_draw_tests, bone_buffers_per_draw) {
    dtor ___destructor_guard;

    job_system jobs{ io_context };
    event_system events{ io_context };
    config_table cfg = config_table::load_from_source(std::format(kConfig, kNumWorkers));
    jobs.initialize(cfg);

    scope<asset_handler> handler = make_scope<asset_handler>(events, jobs);
    set_up_mock_rendering_api_for_model_uploads(events, 3);

    /// two copies of the rigged glb = two distinct assets = two distinct draws; one static model
    const filepath rig_dir = std::filesystem::temp_directory_path() / "other-bone-draw-tests";
    std::filesystem::remove_all(rig_dir);
    std::filesystem::create_directories(rig_dir);
    std::filesystem::copy_file("tests/resources/models/bone-test-2-1.glb", rig_dir / "rig_a.glb");
    std::filesystem::copy_file("tests/resources/models/bone-test-2-1.glb", rig_dir / "rig_b.glb");
    ASSERT_NE(subsystem<file_system>::get()->mount_directory("bonedrawassets", rig_dir), nullptr);

    const filepath rig_a_path = rig_dir / "rig_a.glb";
    const filepath rig_b_path = rig_dir / "rig_b.glb";
    const filepath static_path = "tests/resources/models/suzanne3.fbx";
    const natural_t rig_a_id = handler->load_asset(rig_a_path);
    const natural_t rig_b_id = handler->load_asset(rig_b_path);
    const natural_t static_id = handler->load_asset(static_path);
    ASSERT_NE(rig_a_id, 0);
    ASSERT_NE(rig_b_id, 0);
    ASSERT_NE(static_id, 0);
    pump_until(io_context, jobs, *handler, [&] {
      return handler->asset_loaded(rig_a_id) && handler->asset_loaded(rig_b_id) && handler->asset_loaded(static_id);
    });

    scene s("Bone Draw Scene");
    const auto add_render_object = [&s](const char* name, natural_t asset_id) -> natural_t {
      scene_object& obj = s.create_object(name);
      render_component render = {};
      render.model_asset_id = asset_id;
      s.add_component<render_component>(&obj, std::move(render));
      return obj.id;
    };
    const natural_t rig_a_obj = add_render_object("RigA", rig_a_id);
    const natural_t rig_b_obj = add_render_object("RigB", rig_b_id);
    add_render_object("Static", static_id);

    /// first prepare produces the model instances; no palettes exist yet
    render_data first = s.prepare_render_data(handler);
    ASSERT_EQ(first.draw_calls.size(), 5u);  /// 1 + 1 rigged submeshes + 3 static submeshes
    EXPECT_TRUE(first.palettes.empty());
    for (size_t i = 0; i < first.draw_calls.size(); ++i) {
      EXPECT_TRUE(pose_of(first, i, 0).empty());
    }

    /// distinct palettes, written the way the animation tick writes them
    render_component* rig_a_render = s.try_get_component<render_component>(rig_a_obj);
    render_component* rig_b_render = s.try_get_component<render_component>(rig_b_obj);
    ASSERT_NE(rig_a_render, nullptr);
    ASSERT_NE(rig_b_render, nullptr);
    rig_a_render->obj_model.bone_matrices = {
      glm::translate(glm::mat4(1.f), glm::vec3(1.f, 0.f, 0.f)),
      glm::translate(glm::mat4(1.f), glm::vec3(2.f, 0.f, 0.f)),
    };
    rig_b_render->obj_model.bone_matrices = {
      glm::translate(glm::mat4(1.f), glm::vec3(0.f, 3.f, 0.f)),
      glm::translate(glm::mat4(1.f), glm::vec3(0.f, 4.f, 0.f)),
    };

    render_data data = s.prepare_render_data(handler);
    ASSERT_EQ(data.draw_calls.size(), 5u);

    renderer_backend* backend = subsystem<renderer_backend>::get();
    const opt<size_t> rig_a_draw = find_draw(data, backend->get_model_source(handler->get_asset_hash(rig_a_id))->get_mesh_handle());
    const opt<size_t> rig_b_draw = find_draw(data, backend->get_model_source(handler->get_asset_hash(rig_b_id))->get_mesh_handle());
    const opt<size_t> static_draw = find_draw(data, backend->get_model_source(handler->get_asset_hash(static_id))->get_mesh_handle());
    ASSERT_TRUE(rig_a_draw.has_value());
    ASSERT_TRUE(rig_b_draw.has_value());
    ASSERT_TRUE(static_draw.has_value());

    /// each object's instance is posed by ITS OWN palette, and the frame holds each once
    const std::span<const glm::mat4> rig_a_pose = pose_of(data, *rig_a_draw, 0);
    const std::span<const glm::mat4> rig_b_pose = pose_of(data, *rig_b_draw, 0);
    ASSERT_EQ(rig_a_pose.size(), 2u);
    ASSERT_EQ(rig_b_pose.size(), 2u);
    EXPECT_EQ(rig_a_pose[0], rig_a_render->obj_model.bone_matrices[0]);
    EXPECT_EQ(rig_a_pose[1], rig_a_render->obj_model.bone_matrices[1]);
    EXPECT_EQ(rig_b_pose[0], rig_b_render->obj_model.bone_matrices[0]);
    EXPECT_EQ(rig_b_pose[1], rig_b_render->obj_model.bone_matrices[1]);
    EXPECT_NE(rig_a_pose[0], rig_b_pose[0]);
    EXPECT_EQ(data.palettes.size(), 4u);

    /// the static draw is untouched by every other entity's palette
    EXPECT_TRUE(pose_of(data, *static_draw, 0).empty());

    /// the fill is NOT destructive: the palette survives for the next frame's prepare
    EXPECT_EQ(rig_a_render->obj_model.bone_matrices.size(), 2u);

    /// a live palette drives the object's AABB: union of each joint's bind-space bounds through
    ///  its palette matrix, then the world transform - follows the animation, not the bind pose
    {
      const model_data& src = rig_a_render->obj_model.source->source_data();
      bounding_box expected = bounding_box::empty;
      for (size_t i = 0; i < src.skel.joints.size(); ++i) {
        bounding_box joint_bounds = src.skel.joints[i].influenced_bounds;
        if (joint_bounds == bounding_box::empty) {
          continue;
        }
        expected = bounding_box::expand_to_include(expected, joint_bounds.transform(rig_a_render->obj_model.bone_matrices[i]));
      }
      ASSERT_FALSE(expected == bounding_box::empty);
      expected = expected.transform(s.get_world_transform(rig_a_obj));

      const bounding_box animated = s.get_bounding_box(rig_a_obj);
      EXPECT_FLOAT_EQ(animated.min.x, expected.min.x);
      EXPECT_FLOAT_EQ(animated.min.y, expected.min.y);
      EXPECT_FLOAT_EQ(animated.min.z, expected.min.z);
      EXPECT_FLOAT_EQ(animated.max.x, expected.max.x);
      EXPECT_FLOAT_EQ(animated.max.y, expected.max.y);
      EXPECT_FLOAT_EQ(animated.max.z, expected.max.z);

      /// and it is genuinely different from the static bind bounds (the palettes translate)
      bounding_box static_box = src.bounds;
      static_box = static_box.transform(s.get_world_transform(rig_a_obj));
      EXPECT_FALSE(animated == static_box);

      /// the instance's own bound, which each view tests, is where the pose has put it: it
      ///  holds the posed box and is away from where the part was modelled
      const draw_call& call = data.draw_calls[*rig_a_draw];
      ASSERT_LT(call.base_instance, data.bounds.size());
      const instance_bound posed = data.bounds[call.base_instance];
      ASSERT_TRUE(posed.bounded());
      for (int32_t axis = 0; axis < 3; ++axis) {
        EXPECT_LE(posed.center[axis] - posed.half_size[axis], animated.min[axis] + 1e-3f) << axis;
        EXPECT_GE(posed.center[axis] + posed.half_size[axis], animated.max[axis] - 1e-3f) << axis;
      }
      const instance_bound modelled = bound_in_world(src.submeshes[call.submesh_index].bounds, s.get_world_transform(rig_a_obj));
      ASSERT_TRUE(modelled.bounded());
      EXPECT_GT(glm::distance(posed.center, modelled.center), 0.5f);

      /// before it was posed its bound was the part's own box
      const opt<size_t> unposed_draw = find_draw(first, backend->get_model_source(handler->get_asset_hash(rig_a_id))->get_mesh_handle());
      ASSERT_TRUE(unposed_draw.has_value());
      const instance_bound unposed = first.bounds[first.draw_calls[*unposed_draw].base_instance];
      EXPECT_NEAR(glm::distance(unposed.center, modelled.center), 0.f, 1e-4f);
      EXPECT_NEAR(glm::distance(unposed.half_size, modelled.half_size), 0.f, 1e-4f);
    }

    handler = nullptr;
    std::error_code ec;
    std::filesystem::remove_all(rig_dir, ec);
  }

  /// the game's picture is the main camera's, and each camera's that is ticked to draw to
  ///  the screen: in their order, each with its rectangle, its layers and what it clears to
  TEST_F(animation_draw_tests, the_cameras_of_the_screen_are_the_main_one_and_those_ticked_in_their_order) {
    dtor ___destructor_guard;

    job_system jobs{ io_context };
    event_system events{ io_context };
    config_table cfg = config_table::load_from_source(std::format(kConfig, kNumWorkers));
    jobs.initialize(cfg);
    scope<asset_handler> handler = make_scope<asset_handler>(events, jobs);

    scene s("Screen Cameras");
    scene_object& main = s.create_object("Main");
    scene_object& map = s.create_object("Map");
    scene_object& unticked = s.create_object("Unticked");
    scene_object& drawing = s.create_object("Drawing");
    for (scene_object* one : { &main, &map, &unticked, &drawing }) {
      s.add_component<camera_component>(one);
    }

    /// no main camera: nothing is the game's picture, whatever is ticked
    s.get_component<camera_component>(&map)->on_screen = true;
    EXPECT_EQ(s.prepare_render_data(handler).screen_camera_count, 0u);
    s.get_component<camera_component>(&map)->on_screen = false;

    /// as a scene saved before has it: the main camera alone, the whole picture, every
    ///  layer, the sky
    ASSERT_TRUE(s.add_object_tag(main.id, object_tags::kMainCamera));
    render_data data = s.prepare_render_data(handler);
    ASSERT_EQ(data.screen_camera_count, 1u);
    EXPECT_EQ(data.screen_cameras[0].cam, &s.get_component<camera_component>(&main)->camera);
    EXPECT_TRUE(data.screen_cameras[0].main);
    EXPECT_EQ(data.screen_cameras[0].rectangle, glm::vec4(0.f, 0.f, 1.f, 1.f));
    EXPECT_EQ(data.screen_cameras[0].layers, ~0u);
    EXPECT_EQ(data.screen_cameras[0].clear, glm::vec4(0.f));

    /// one ticked, and one ticked that draws into a texture: that one is not of the screen
    camera_component* held = s.get_component<camera_component>(&map);
    held->on_screen = true;
    held->rectangle = { 0.7f, 0.f, 0.3f, 0.3f };
    held->order = -1;
    held->draws_layers = 2;
    held->clear = static_cast<uint32_t>(camera_clear::COLOR);
    held->clear_color = { 0.1f, 0.2f, 0.3f, 0.5f };
    s.get_component<camera_component>(&drawing)->on_screen = true;
    s.get_component<camera_component>(&drawing)->target_asset_id = 99;

    data = s.prepare_render_data(handler);
    ASSERT_EQ(data.screen_camera_count, 2u);
    /// the lower order is drawn first
    EXPECT_EQ(data.screen_cameras[0].cam, &held->camera);
    EXPECT_FALSE(data.screen_cameras[0].main);
    EXPECT_EQ(data.screen_cameras[0].rectangle, glm::vec4(0.7f, 0.f, 0.3f, 0.3f));
    EXPECT_EQ(data.screen_cameras[0].layers, 2u);
    EXPECT_EQ(data.screen_cameras[0].clear, glm::vec4(0.1f, 0.2f, 0.3f, 1.f));
    EXPECT_TRUE(data.screen_cameras[1].main);

    held->order = 3;
    data = s.prepare_render_data(handler);
    ASSERT_EQ(data.screen_camera_count, 2u);
    EXPECT_TRUE(data.screen_cameras[0].main);
    EXPECT_EQ(data.screen_cameras[1].cam, &held->camera);

    handler = nullptr;
  }

  /// objects of one model in one material are one draw, and each of its instances is still
  ///  posed by its own object's palette: they used all to be drawn as the last one gathered
  TEST_F(animation_draw_tests, instances_of_one_draw_keep_their_own_palettes) {
    dtor ___destructor_guard;

    job_system jobs{ io_context };
    event_system events{ io_context };
    config_table cfg = config_table::load_from_source(std::format(kConfig, kNumWorkers));
    jobs.initialize(cfg);

    scope<asset_handler> handler = make_scope<asset_handler>(events, jobs);
    set_up_mock_rendering_api_for_model_uploads(events, 1);

    const natural_t rig_id = handler->load_asset(filepath{ "tests/resources/models/bone-test-2-1.glb" });
    ASSERT_NE(rig_id, 0);
    pump_until(io_context, jobs, *handler, [&] { return handler->asset_loaded(rig_id); });

    constexpr size_t kCopies = 3;
    scene s("Shared Draw Scene");
    natural_t objects[kCopies] = {};
    for (size_t i = 0; i < kCopies; ++i) {
      scene_object& obj = s.create_object(std::format("Rig{}", i));
      render_component render = {};
      render.model_asset_id = rig_id;
      /// the tint says which object an instance of the draw is
      render.tint = glm::vec4(static_cast<float>(i), 0.f, 0.f, 1.f);
      s.add_component<render_component>(&obj, std::move(render));
      objects[i] = obj.id;
    }

    /// the first prepare makes the models; then each is posed as the tick would pose it
    ASSERT_EQ(s.prepare_render_data(handler).draw_calls.size(), 1u);
    for (size_t i = 0; i < kCopies; ++i) {
      render_component* render = s.try_get_component<render_component>(objects[i]);
      ASSERT_NE(render, nullptr);
      const float along = static_cast<float>(i + 1);
      render->obj_model.bone_matrices = {
        glm::translate(glm::mat4(1.f), glm::vec3(along, 0.f, 0.f)),
        glm::translate(glm::mat4(1.f), glm::vec3(0.f, along, 0.f)),
      };
    }

    render_data data = s.prepare_render_data(handler);
    ASSERT_EQ(data.draw_calls.size(), 1u);
    ASSERT_EQ(data.draw_calls[0].instance_count, kCopies);
    EXPECT_EQ(data.palettes.size(), kCopies * 2);

    bool seen[kCopies] = {};
    for (size_t slot = 0; slot < kCopies; ++slot) {
      const size_t which = static_cast<size_t>(data.instances_of(data.draw_calls[0])[slot].tint.x);
      ASSERT_LT(which, kCopies);
      seen[which] = true;
      const render_component* render = s.try_get_component<render_component>(objects[which]);
      const std::span<const glm::mat4> pose = pose_of(data, 0, slot);
      ASSERT_EQ(pose.size(), 2u);
      EXPECT_EQ(pose[0], render->obj_model.bone_matrices[0]);
      EXPECT_EQ(pose[1], render->obj_model.bone_matrices[1]);
    }
    EXPECT_TRUE(seen[0] && seen[1] && seen[2]);

    handler = nullptr;
  }

  /// whether an instance is posed is its own: one with no palette, in a draw with one that
  ///  has, is drawn as it was modelled
  TEST_F(animation_draw_tests, an_unposed_instance_beside_a_posed_one_stays_unposed) {
    dtor ___destructor_guard;

    job_system jobs{ io_context };
    event_system events{ io_context };
    config_table cfg = config_table::load_from_source(std::format(kConfig, kNumWorkers));
    jobs.initialize(cfg);

    scope<asset_handler> handler = make_scope<asset_handler>(events, jobs);
    set_up_mock_rendering_api_for_model_uploads(events, 1);

    const natural_t rig_id = handler->load_asset(filepath{ "tests/resources/models/bone-test-2-1.glb" });
    ASSERT_NE(rig_id, 0);
    pump_until(io_context, jobs, *handler, [&] { return handler->asset_loaded(rig_id); });

    scene s("Mixed Draw Scene");
    natural_t objects[2] = {};
    for (size_t i = 0; i < 2; ++i) {
      scene_object& obj = s.create_object(i == 0 ? "Posed" : "Unposed");
      render_component render = {};
      render.model_asset_id = rig_id;
      render.tint = glm::vec4(static_cast<float>(i), 0.f, 0.f, 1.f);
      s.add_component<render_component>(&obj, std::move(render));
      objects[i] = obj.id;
    }

    ASSERT_EQ(s.prepare_render_data(handler).draw_calls.size(), 1u);
    render_component* posed = s.try_get_component<render_component>(objects[0]);
    ASSERT_NE(posed, nullptr);
    posed->obj_model.bone_matrices = {
      glm::translate(glm::mat4(1.f), glm::vec3(1.f, 0.f, 0.f)),
      glm::translate(glm::mat4(1.f), glm::vec3(2.f, 0.f, 0.f)),
    };

    render_data data = s.prepare_render_data(handler);
    ASSERT_EQ(data.draw_calls.size(), 1u);
    ASSERT_EQ(data.draw_calls[0].instance_count, 2u);
    EXPECT_EQ(data.palettes.size(), 2u);
    for (size_t slot = 0; slot < 2; ++slot) {
      const bool is_posed = data.instances_of(data.draw_calls[0])[slot].tint.x == 0.f;
      EXPECT_EQ(pose_of(data, 0, slot).size(), is_posed ? 2u : 0u);
    }

    handler = nullptr;
  }

  /// each part of a mesh a script made is drawn with its own material, the component's own
  ///  is drawn in place of them all, and the mesh made again is drawn in the very next
  ///  picture: there is none without it
  TEST_F(animation_draw_tests, a_mesh_in_parts_is_drawn_with_each_parts_material_and_is_never_away) {
    dtor ___destructor_guard;

    job_system jobs{ io_context };
    event_system events{ io_context };
    config_table cfg = config_table::load_from_source(std::format(kConfig, kNumWorkers));
    jobs.initialize(cfg);

    scope<asset_handler> handler = make_scope<asset_handler>(events, jobs);
    set_up_mock_rendering_api_for_model_uploads(events, 2);
    renderer_backend* backend = subsystem<renderer_backend>::get();

    const natural_t grass = handler->add_material_asset("grass", material{});
    const natural_t paint = handler->add_material_asset("paint", material{});
    ASSERT_NE(grass, 0u);
    ASSERT_NE(paint, 0u);
    pump_until(io_context, jobs, *handler, [&] { return handler->asset_loaded(grass) && handler->asset_loaded(paint); });
    const material* grass_material = backend->get_material(handler->get_asset_hash(grass));
    const material* paint_material = backend->get_material(handler->get_asset_hash(paint));
    ASSERT_NE(grass_material, nullptr);
    ASSERT_NE(paint_material, nullptr);

    const made_mesh first = make_triangles(2);
    const mesh_part parts[] = {
      { .first_triangle = 0, .triangle_count = 1, .material_asset = 0 },
      { .first_triangle = 1, .triangle_count = 1, .material_asset = grass },
    };
    const natural_t mesh_id = handler->add_model_source_asset("field", first.vertices, first.indices, parts);
    ASSERT_NE(mesh_id, 0u);
    pump_until(io_context, jobs, *handler, [&] { return handler->asset_loaded(mesh_id); });

    scene s("Parts Scene");
    scene_object& obj = s.create_object("Field");
    const natural_t object_id = obj.id;
    render_component made = {};
    made.model_asset_id = mesh_id;
    s.add_component<render_component>(&obj, std::move(made));

    {
      const render_data data = s.prepare_render_data(handler);
      ASSERT_EQ(data.draw_calls.size(), 2u);
      for (size_t draw = 0; draw < 2; ++draw) {
        const bool second_part = data.draw_calls[draw].submesh_index == 1;
        EXPECT_EQ(data.draw_calls[draw].index_count, 3u);
        EXPECT_EQ(data.draw_calls[draw].index_offset, second_part ? 3u : 0u);
        EXPECT_EQ(data.draw_materials[draw], second_part ? grass_material : nullptr);
      }
    }

    /// the component's own material, over both
    render_component* render = s.try_get_component<render_component>(object_id);
    ASSERT_NE(render, nullptr);
    render->material_asset_id = paint;
    {
      const render_data data = s.prepare_render_data(handler);
      ASSERT_EQ(data.draw_calls.size(), 2u);
      EXPECT_EQ(data.draw_materials[0], paint_material);
      EXPECT_EQ(data.draw_materials[1], paint_material);
    }
    render->material_asset_id = 0;

    /// made again as one part of three triangles, and drawn at once
    const made_mesh second = make_triangles(3);
    ASSERT_EQ(handler->add_model_source_asset("field", second.vertices, second.indices), mesh_id);
    {
      const render_data data = s.prepare_render_data(handler);
      ASSERT_EQ(data.draw_calls.size(), 1u);
      EXPECT_EQ(data.draw_calls[0].index_count, 9u);
      EXPECT_EQ(data.draw_materials[0], nullptr);
    }

    handler = nullptr;
  }

  /// a model taken off a component stays off: the draw used to put the old one back with an
  ///  error, so the asset was named for good and a script could never let it go
  TEST_F(animation_draw_tests, a_model_taken_off_a_component_stays_off_and_is_put_back_by_its_id) {
    dtor ___destructor_guard;

    job_system jobs{ io_context };
    event_system events{ io_context };
    config_table cfg = config_table::load_from_source(std::format(kConfig, kNumWorkers));
    jobs.initialize(cfg);

    scope<asset_handler> handler = make_scope<asset_handler>(events, jobs);
    set_up_mock_rendering_api_for_model_uploads(events, 1);

    const natural_t model_id = handler->load_asset(filepath{ "tests/resources/models/suzanne3.fbx" });
    ASSERT_NE(model_id, 0);
    pump_until(io_context, jobs, *handler, [&] {
      return handler->asset_loaded(model_id);
    });

    scene s("Cleared Model Scene");
    scene_object& obj = s.create_object("Shown");
    const natural_t object_id = obj.id;
    render_component made = {};
    made.model_asset_id = model_id;
    s.add_component<render_component>(&obj, std::move(made));

    const size_t drawn = s.prepare_render_data(handler).draw_calls.size();
    ASSERT_GT(drawn, 0u);

    render_component* render = s.try_get_component<render_component>(object_id);
    ASSERT_NE(render, nullptr);
    render->model_asset_id = 0;
    EXPECT_EQ(s.prepare_render_data(handler).draw_calls.size(), 0u);
    EXPECT_EQ(render->model_asset_id, 0u);
    EXPECT_EQ(s.prepare_render_data(handler).draw_calls.size(), 0u);

    render->model_asset_id = model_id;
    EXPECT_EQ(s.prepare_render_data(handler).draw_calls.size(), drawn);

    handler = nullptr;
  }

  /// what a component's ids came to is kept between frames, and asked again when the asset
  ///  tables or the renderer's change: a model unloaded is not drawn from what was kept
  TEST_F(animation_draw_tests, a_model_unloaded_is_not_drawn_and_one_loaded_again_is) {
    dtor ___destructor_guard;

    job_system jobs{ io_context };
    event_system events{ io_context };
    config_table cfg = config_table::load_from_source(std::format(kConfig, kNumWorkers));
    jobs.initialize(cfg);

    scope<asset_handler> handler = make_scope<asset_handler>(events, jobs);
    set_up_mock_rendering_api_for_model_uploads(events, 2);

    const filepath model_path = "tests/resources/models/suzanne3.fbx";
    const natural_t model_id = handler->load_asset(model_path);
    ASSERT_NE(model_id, 0);
    pump_until(io_context, jobs, *handler, [&] {
      return handler->asset_loaded(model_id);
    });

    scene s("Kept Model Scene");
    scene_object& obj = s.create_object("Shown");
    const natural_t object_id = obj.id;
    render_component made = {};
    made.model_asset_id = model_id;
    s.add_component<render_component>(&obj, std::move(made));

    const size_t drawn = s.prepare_render_data(handler).draw_calls.size();
    ASSERT_GT(drawn, 0u);

    /// nothing has changed, so nothing is asked again and the same is drawn
    renderer_backend* backend = subsystem<renderer_backend>::get();
    const uint64_t tables = handler->tables_changed_count();
    const uint64_t resources = backend->resources_changed_count();
    EXPECT_EQ(s.prepare_render_data(handler).draw_calls.size(), drawn);
    EXPECT_EQ(handler->tables_changed_count(), tables);
    EXPECT_EQ(backend->resources_changed_count(), resources);

    handler->unload_asset(model_id);
    EXPECT_NE(handler->tables_changed_count(), tables);
    EXPECT_EQ(s.prepare_render_data(handler).draw_calls.size(), 0u);
    pump_until(io_context, jobs, *handler, [&] { return handler->get_asset_state(model_id) != asset_state::UNLOADING; });
    EXPECT_NE(backend->resources_changed_count(), resources);
    EXPECT_EQ(s.prepare_render_data(handler).draw_calls.size(), 0u);

    const natural_t again = handler->load_asset(model_path);
    ASSERT_NE(again, 0);
    pump_until(io_context, jobs, *handler, [&] {
      return handler->asset_loaded(again);
    });
    render_component* render = s.try_get_component<render_component>(object_id);
    ASSERT_NE(render, nullptr);
    render->model_asset_id = again;
    EXPECT_EQ(s.prepare_render_data(handler).draw_calls.size(), drawn);

    handler = nullptr;
  }

  /// however many copies of a model there are, each of its parts is one draw, and a draw's
  ///  instances are side by side in the frame's list
  TEST_F(animation_draw_tests, many_copies_are_one_draw_a_part_with_their_instances_side_by_side) {
    dtor ___destructor_guard;

    job_system jobs{ io_context };
    event_system events{ io_context };
    config_table cfg = config_table::load_from_source(std::format(kConfig, kNumWorkers));
    jobs.initialize(cfg);

    scope<asset_handler> handler = make_scope<asset_handler>(events, jobs);
    set_up_mock_rendering_api_for_model_uploads(events, 1);

    const filepath model_path = "tests/resources/models/suzanne3.fbx";
    const natural_t model_id = handler->load_asset(model_path);
    ASSERT_NE(model_id, 0);
    pump_until(io_context, jobs, *handler, [&] {
      return handler->asset_loaded(model_id);
    });

    constexpr size_t kInstances = 250;
    scene s("Instances Scene");
    for (size_t i = 0; i < kInstances; ++i) {
      scene_object& obj = s.create_object(std::format("Instance{}", i));
      render_component render = {};
      render.model_asset_id = model_id;
      /// the tint tags each instance, so a lost or doubled one shows below
      render.tint = glm::vec4(static_cast<float>(i), 0.f, 0.f, 1.f);
      s.add_component<render_component>(&obj, std::move(render));
    }

    const render_data data = s.prepare_render_data(handler);

    /// 3 submeshes
    ASSERT_EQ(data.num_draw_calls, 3u);
    ASSERT_EQ(data.draw_calls.size(), 3u);
    ASSERT_EQ(data.mesh_keys.size(), 3u);
    ASSERT_EQ(data.instances.size(), 3 * kInstances);
    /// the pipeline's own values are first in the frame's materials, whatever is drawn
    ASSERT_FALSE(data.materials.empty());
    EXPECT_EQ(data.materials[0], nullptr);

    std::vector<float> expected_tags(kInstances);
    std::iota(expected_tags.begin(), expected_tags.end(), 0.f);
    std::vector<bool> taken(data.instances.size(), false);
    for (size_t i = 0; i < data.draw_calls.size(); ++i) {
      const draw_call& call = data.draw_calls[i];
      EXPECT_EQ(call.instance_count, kInstances);
      EXPECT_GT(call.index_count, 0u);
      EXPECT_EQ(call.submesh_index, data.mesh_keys[i].submesh_index);

      /// no two draws have a place of the list between them
      std::vector<float> tags;
      for (uint32_t at = call.base_instance; at < call.base_instance + call.instance_count; ++at) {
        ASSERT_LT(at, taken.size());
        EXPECT_FALSE(taken[at]);
        taken[at] = true;
        tags.push_back(data.instances[at].tint.x);
        /// not posed, and drawn with its draw's material
        const glm::ivec4 place = data.instances[at].place;
        EXPECT_EQ(place.x, 0);
        EXPECT_EQ(place.y, 0);
        ASSERT_LT(static_cast<size_t>(place.z), data.materials.size());
        EXPECT_EQ(data.materials[place.z], data.draw_materials[i]);
      }
      /// and every copy is in each draw once
      std::ranges::sort(tags);
      EXPECT_EQ(tags, expected_tags);
    }

    handler = nullptr;
  }

  /// beside each instance is its box in the world: its part's own box where its object's
  ///  matrix puts it. a view draws the instances whose boxes may be in it, each at the
  ///  level of its part that the draw carries, and not under the size its object says
  TEST_F(animation_draw_tests, each_instance_keeps_a_bound_where_its_object_is) {
    dtor ___destructor_guard;

    job_system jobs{ io_context };
    event_system events{ io_context };
    config_table cfg = config_table::load_from_source(std::format(kConfig, kNumWorkers));
    jobs.initialize(cfg);

    scope<asset_handler> handler = make_scope<asset_handler>(events, jobs);
    set_up_mock_rendering_api_for_model_uploads(events, 1);

    const filepath model_path = "tests/resources/models/suzanne3.fbx";
    const natural_t model_id = handler->load_asset(model_path);
    ASSERT_NE(model_id, 0);
    pump_until(io_context, jobs, *handler, [&] {
      return handler->asset_loaded(model_id);
    });

    struct placed {
      glm::vec3 position;
      glm::vec3 scale;
      glm::vec3 turned;
    };
    const std::array<placed, 3> places = {
      placed{ { 0.f, 0.f, 0.f }, { 1.f, 1.f, 1.f }, { 0.f, 0.f, 0.f } },
      placed{ { 400.f, 0.f, -70.f }, { 2.f, 2.f, 2.f }, { 0.f, 45.f, 0.f } },
      placed{ { -50.f, 120.f, 30.f }, { 1.f, -3.f, 0.5f }, { 20.f, 0.f, 70.f } },
    };
    scene s("Bounds Scene");
    std::array<natural_t, 3> objects{};
    for (size_t i = 0; i < places.size(); ++i) {
      scene_object& obj = s.create_object(std::format("Placed{}", i));
      objects[i] = obj.id;
      render_component render = {};
      render.model_asset_id = model_id;
      /// the tint says which object an instance is of
      render.tint = glm::vec4(static_cast<float>(i), 0.f, 0.f, 1.f);
      /// the second is not drawn where it covers under a quarter of a view's height
      render.hidden_below = i == 1 ? 0.25f : 0.f;
      s.add_component<render_component>(&obj, std::move(render));

      transform moved = s.get_transform(obj.id);
      moved.local_position = places[i].position;
      moved.local_scale = places[i].scale;
      moved.set_local_rotation(places[i].turned);
      s.set_transform(obj.id, moved);
    }

    const render_data data = s.prepare_render_data(handler);
    ASSERT_EQ(data.draw_calls.size(), 6u);  /// 3 submeshes, and the mirrored object's are draws of their own
    ASSERT_EQ(data.instances.size(), 9u);
    ASSERT_EQ(data.bounds.size(), data.instances.size());

    const model_data& model = subsystem<renderer_backend>::get()->get_model_source(handler->get_asset_hash(model_id))->source_data();
    const std::span<const submesh> parts = model.submeshes;
    bool levelled = false;
    for (const draw_call& call : data.draw_calls) {
      ASSERT_LT(call.submesh_index, parts.size());
      /// a draw has its part's coarser levels, for a view to choose among
      const submesh& part = parts[call.submesh_index];
      ASSERT_EQ(call.level_count, part.level_count);
      for (uint32_t level = 0; level < part.level_count; ++level) {
        EXPECT_EQ(call.levels[level].base_idx, part.levels[level].base_idx);
        EXPECT_EQ(call.levels[level].idx_cnt, part.levels[level].idx_cnt);
        EXPECT_EQ(call.levels[level].error, part.levels[level].error);
        levelled = true;
      }
      for (uint32_t at = call.base_instance; at < call.base_instance + call.instance_count; ++at) {
        const size_t object = static_cast<size_t>(data.instances[at].tint.x);
        ASSERT_LT(object, objects.size());
        const glm::mat4 world = s.get_world_transform(objects[object]);
        const instance_bound expected = bound_in_world(part.bounds, world);
        const instance_bound& bound = data.bounds[at];
        ASSERT_TRUE(bound.bounded());
        EXPECT_NEAR(glm::distance(bound.center, expected.center), 0.f, 1e-3f) << "object " << object << " part " << call.submesh_index;
        EXPECT_NEAR(glm::distance(bound.half_size, expected.half_size), 0.f, 1e-3f) << "object " << object << " part " << call.submesh_index;
        /// how far away the whole model is the size its object is drawn down to
        const float hides_past = object == 1 ? glm::length(bound_in_world(model.bounds, world).half_size) / 0.25f : 0.f;
        EXPECT_NEAR(bound.hides_past, hides_past, 1e-3f) << "object " << object << " part " << call.submesh_index;
      }
    }
    EXPECT_TRUE(levelled);

    handler = nullptr;
  }

  /// more different things than the 1,024 draws a frame used to hold: each is drawn, with
  ///  its own material
  TEST_F(animation_draw_tests, more_draws_than_there_used_to_be_room_for_are_all_kept) {
    dtor ___destructor_guard;

    job_system jobs{ io_context };
    event_system events{ io_context };
    config_table cfg = config_table::load_from_source(std::format(kConfig, kNumWorkers));
    jobs.initialize(cfg);

    scope<asset_handler> handler = make_scope<asset_handler>(events, jobs);
    set_up_mock_rendering_api_for_model_uploads(events, 1);
    renderer_backend* backend = subsystem<renderer_backend>::get();

    const made_mesh one = make_triangles(1);
    const natural_t mesh_id = handler->add_model_source_asset("leaf", one.vertices, one.indices);
    ASSERT_NE(mesh_id, 0u);
    pump_until(io_context, jobs, *handler, [&] { return handler->asset_loaded(mesh_id); });

    constexpr size_t kDraws = 1500;
    std::vector<natural_t> paints(kDraws);
    for (size_t i = 0; i < kDraws; ++i) {
      paints[i] = handler->add_material_asset(std::format("paint-{}", i), material{});
      ASSERT_NE(paints[i], 0u);
    }
    pump_until(io_context, jobs, *handler, [&] { return std::ranges::all_of(paints, [&](const natural_t paint) -> bool { return handler->asset_loaded(paint); }); });

    scene s("Many Draws Scene");
    for (size_t i = 0; i < kDraws; ++i) {
      scene_object& obj = s.create_object(std::format("Leaf{}", i));
      render_component render = {};
      render.model_asset_id = mesh_id;
      render.material_asset_id = paints[i];
      s.add_component<render_component>(&obj, std::move(render));
    }

    const render_data data = s.prepare_render_data(handler);
    ASSERT_EQ(data.draw_calls.size(), kDraws);
    ASSERT_EQ(data.instances.size(), kDraws);
    /// the pipeline's own values first, then each material once
    ASSERT_EQ(data.materials.size(), kDraws + 1);
    std::set<const material*> drawn_with;
    for (size_t i = 0; i < kDraws; ++i) {
      const draw_call& call = data.draw_calls[i];
      ASSERT_EQ(call.instance_count, 1u);
      const gpu::instance& drawn = data.instances[call.base_instance];
      ASSERT_GT(drawn.place.z, 0);
      ASSERT_LT(static_cast<size_t>(drawn.place.z), data.materials.size());
      /// an instance's material is its draw's
      EXPECT_EQ(data.materials[drawn.place.z], data.draw_materials[i]);
      drawn_with.insert(data.draw_materials[i]);
    }
    EXPECT_EQ(drawn_with.size(), kDraws);
    for (const natural_t paint : paints) {
      EXPECT_TRUE(drawn_with.contains(backend->get_material(handler->get_asset_hash(paint))));
    }

    handler = nullptr;
  }

  /// how far a thing moved: a frame carries where each instance was the frame before, at
  ///  the instance's own place, once a Post Effects of the scene asks for motion blur
  TEST_F(animation_draw_tests, a_frame_says_where_each_thing_was_the_frame_before_once_a_scene_asks) {
    dtor ___destructor_guard;

    job_system jobs{ io_context };
    event_system events{ io_context };
    config_table cfg = config_table::load_from_source(std::format(kConfig, kNumWorkers));
    jobs.initialize(cfg);

    scope<asset_handler> handler = make_scope<asset_handler>(events, jobs);
    set_up_mock_rendering_api_for_model_uploads(events, 1);

    const made_mesh one = make_triangles(1);
    const natural_t mesh_id = handler->add_model_source_asset("leaf", one.vertices, one.indices);
    ASSERT_NE(mesh_id, 0u);
    pump_until(io_context, jobs, *handler, [&] { return handler->asset_loaded(mesh_id); });

    scene s("Moving Scene");
    scene_object& still = s.create_object("Still");
    scene_object& mover = s.create_object("Mover");
    for (scene_object* obj : { &still, &mover }) {
      render_component render = {};
      render.model_asset_id = mesh_id;
      s.add_component<render_component>(obj, std::move(render));
    }
    s.set_transform(still.id, transform(glm::vec3(0.f, 5.f, 0.f)));
    s.set_transform(mover.id, transform(glm::vec3(1.f, 0.f, 0.f)));
    const auto place_of = [](const render_data& data, const std::span<const glm::mat4> matrices, const float height) -> glm::vec3 {
      for (size_t at = 0; at < data.instances.size(); ++at) {
        if (data.instances[at].model[3].y == height) {
          return glm::vec3(matrices[at][3]);
        }
      }
      ADD_FAILURE() << "no instance at height " << height;
      return glm::vec3(0.f);
    };

    /// no Post Effects asks: nothing is kept of the frame before
    EXPECT_TRUE(s.prepare_render_data(handler).instances_before.empty());

    scene_object& finish = s.create_object("Post");
    post_effects_component& post = s.add_component<post_effects_component>(&finish);
    post.motion_blur = 0.5f;

    /// the first frame that asks: nothing has moved
    const render_data first = s.prepare_render_data(handler);
    ASSERT_EQ(first.instances.size(), 2u);
    ASSERT_EQ(first.instances_before.size(), 2u);
    EXPECT_EQ(place_of(first, first.instances_before, 0.f), glm::vec3(1.f, 0.f, 0.f));

    s.set_transform(mover.id, transform(glm::vec3(4.f, 0.f, 0.f)));
    const render_data second = s.prepare_render_data(handler);
    ASSERT_EQ(second.instances_before.size(), 2u);
    EXPECT_EQ(place_of(second, second.instances_before, 0.f), glm::vec3(1.f, 0.f, 0.f));
    EXPECT_EQ(place_of(second, second.instances_before, 5.f), glm::vec3(0.f, 5.f, 0.f));

    /// it stands: the frame before it was where it is
    const render_data third = s.prepare_render_data(handler);
    EXPECT_EQ(place_of(third, third.instances_before, 0.f), glm::vec3(4.f, 0.f, 0.f));

    /// hidden for a frame and shown somewhere else: it was not drawn the frame before,
    ///  so it has not moved, and is not blurred across the picture
    s.get_component<render_component>(&mover)->visible = false;
    EXPECT_EQ(s.prepare_render_data(handler).instances.size(), 1u);
    s.get_component<render_component>(&mover)->visible = true;
    s.set_transform(mover.id, transform(glm::vec3(-9.f, 0.f, 0.f)));
    const render_data shown = s.prepare_render_data(handler);
    EXPECT_EQ(place_of(shown, shown.instances_before, 0.f), glm::vec3(-9.f, 0.f, 0.f));

    handler = nullptr;
  }

  /// tick and draw fill composed end-to-end: embedded clip resolved, sampled by scene::update,
  ///  landing in the draw's bone buffer; play/stop snapshot restores the pre-play clock
  TEST_F(animation_draw_tests, animation_tick_feeds_draw_palette) {
    dtor ___destructor_guard;

    job_system jobs{ io_context };
    event_system events{ io_context };
    config_table cfg = config_table::load_from_source(std::format(kConfig, kNumWorkers));
    jobs.initialize(cfg);

    scope<asset_handler> handler = make_scope<asset_handler>(events, jobs);
    set_up_mock_rendering_api_for_model_uploads(events, 1);

    const filepath rig_path = "tests/resources/models/bone-test-2-1.glb";
    const natural_t rig_id = handler->load_asset(rig_path);
    ASSERT_NE(rig_id, 0);
    pump_until(io_context, jobs, *handler, [&] { return handler->asset_loaded(rig_id); });

    scene s("Tick Draw Scene");
    scene_object& dancer = s.create_object("Dancer");
    {
      render_component render = {};
      render.model_asset_id = rig_id;
      s.add_component<render_component>(&dancer, std::move(render));

      animation_component anim = {};
      anim.clip_name = "ArmatureAction";
      anim.time = 0.4f;
      s.add_component<animation_component>(&dancer, std::move(anim));
    }

    /// first prepare produces the model; the tick needs obj_model.source resolved
    render_data first = s.prepare_render_data(handler);
    ASSERT_EQ(first.draw_calls.size(), 1u);
    EXPECT_TRUE(pose_of(first, 0, 0).empty());

    s.play();
    s.update(0.1, handler);

    render_component* render = s.try_get_component<render_component>(s.find_object(std::string_view{ "Dancer" })->id);
    animation_component* anim = s.try_get_component<animation_component>(s.find_object(std::string_view{ "Dancer" })->id);
    ASSERT_NE(render, nullptr);
    ASSERT_NE(anim, nullptr);

    /// the tick resolved the embedded clip, advanced the clock, and built the palette
    ASSERT_NE(anim->clip, nullptr);
    EXPECT_EQ(anim->clip->name, "ArmatureAction");
    EXPECT_FLOAT_EQ(anim->time, 0.5f);
    ASSERT_EQ(render->obj_model.bone_matrices.size(), 2u);

    render_data data = s.prepare_render_data(handler);
    ASSERT_EQ(data.draw_calls.size(), 1u);
    const std::span<const glm::mat4> pose = pose_of(data, 0, 0);
    ASSERT_EQ(pose.size(), 2u);
    EXPECT_EQ(pose[0], render->obj_model.bone_matrices[0]);
    EXPECT_EQ(pose[1], render->obj_model.bone_matrices[1]);

    /// stop's restore rewinds the clock to the pre-play serialized time; runtime state
    ///  is rebuilt (not resurrected) by the next tick
    s.stop();
    animation_component* restored = s.try_get_component<animation_component>(s.find_object(std::string_view{ "Dancer" })->id);
    ASSERT_NE(restored, nullptr);
    EXPECT_FLOAT_EQ(restored->time, 0.4f);
    EXPECT_EQ(restored->clip, nullptr);

    handler = nullptr;
  }

  /// a joint that is held is put over its clip by the hold's weight, poses a model that
  ///  has no clip, and the model stands as it was made once the joint is let go
  TEST_F(animation_draw_tests, a_held_joint_is_put_over_its_clip_and_poses_a_model_with_none) {
    dtor ___destructor_guard;

    job_system jobs{ io_context };
    event_system events{ io_context };
    config_table cfg = config_table::load_from_source(std::format(kConfig, kNumWorkers));
    jobs.initialize(cfg);

    scope<asset_handler> handler = make_scope<asset_handler>(events, jobs);
    set_up_mock_rendering_api_for_model_uploads(events, 1);

    const natural_t rig_id = handler->load_asset(filepath{ "tests/resources/models/bone-test-2-1.glb" });
    ASSERT_NE(rig_id, 0);
    pump_until(io_context, jobs, *handler, [&] { return handler->asset_loaded(rig_id); });

    scene s("Held Joint Scene");
    scene_object& dancer = s.create_object("Dancer");
    const natural_t dancer_id = dancer.id;
    {
      render_component render = {};
      render.model_asset_id = rig_id;
      s.add_component<render_component>(&dancer, std::move(render));

      animation_component anim = {};
      anim.clip_name = "ArmatureAction";
      anim.time = 0.4f;
      s.add_component<animation_component>(&dancer, std::move(anim));
    }
    s.prepare_render_data(handler);
    s.play();
    s.update(0.1, handler);

    render_component* render = s.try_get_component<render_component>(dancer_id);
    animation_component* anim = s.try_get_component<animation_component>(dancer_id);
    ASSERT_NE(render, nullptr);
    ASSERT_NE(anim, nullptr);
    ASSERT_NE(anim->clip, nullptr);
    const skeleton& skel = render->obj_model.source->source_data().skel;
    ASSERT_EQ(skel.joints.size(), 2u);

    const auto alike = [](const glm::quat& a, const glm::quat& b) -> bool {
      return glm::abs(glm::dot(a, b)) > 0.9999f;
    };
    const auto expect_matrices_alike = [](const glm::mat4& a, const glm::mat4& b) {
      for (glm::length_t column = 0; column < 4; ++column) {
        for (glm::length_t row = 0; row < 4; ++row) {
          EXPECT_NEAR(a[column][row], b[column][row], 1e-4f) << "column " << column << ", row " << row;
        }
      }
    };

    /// the clock stands, so the clip gives the same pose each tick
    anim->playing = false;
    s.update(0.1, handler);
    const glm::quat clips = anim->working_pose.rotations[1];
    const glm::vec3 placed = anim->working_pose.positions[1];

    /// a quarter turn, all of it the hold's
    const glm::quat held = glm::angleAxis(glm::radians(90.f), glm::vec3{ 1.f, 0.f, 0.f });
    ASSERT_FALSE(alike(clips, held));
    anim->held_joints.push_back({ .joint_name_hash = skel.joints[1].name_hash, .rotation_held = true, .rotation = held });
    s.update(0.1, handler);
    EXPECT_TRUE(alike(anim->working_pose.rotations[1], held));
    EXPECT_EQ(anim->working_pose.positions[1], placed) << "only its turn is held";
    /// what is drawn is the pose with the hold in it, and a joint's place in the model is the same sum
    ASSERT_EQ(render->obj_model.bone_matrices.size(), 2u);
    expect_matrices_alike(render->obj_model.bone_matrices[1], joint_model_transform(skel, anim->working_pose, 1) * skel.joints[1].inverse_bind);

    /// half the hold's
    anim->held_joints[0].weight = 0.5f;
    s.update(0.1, handler);
    EXPECT_TRUE(alike(anim->working_pose.rotations[1], glm::normalize(glm::slerp(clips, held, 0.5f))));

    /// a joint the model has not is passed over
    anim->held_joints.push_back({ .joint_name_hash = FNV("no such joint"), .rotation_held = true, .rotation = held });
    s.update(0.1, handler);

    /// let go, it is the clip's again
    anim->held_joints.clear();
    s.update(0.1, handler);
    EXPECT_TRUE(alike(anim->working_pose.rotations[1], clips));

    /// with no clip the model is posed by the hold alone
    anim->clip_name.clear();
    anim->held_joints.push_back({ .joint_name_hash = skel.joints[1].name_hash, .rotation_held = true, .rotation = held });
    s.update(0.1, handler);
    EXPECT_EQ(anim->clip, nullptr);
    EXPECT_TRUE(alike(anim->working_pose.rotations[1], held));
    EXPECT_TRUE(alike(anim->working_pose.rotations[0], skel.joints[0].bind_rotation));
    expect_matrices_alike(render->obj_model.bone_matrices[1], joint_model_transform(skel, anim->working_pose, 1) * skel.joints[1].inverse_bind);

    /// and stands as it was made once that is let go: no matrix moves anything
    anim->held_joints.clear();
    s.update(0.1, handler);
    EXPECT_FALSE(anim->held_posed);
    expect_matrices_alike(render->obj_model.bone_matrices[0], glm::mat4{ 1.f });
    expect_matrices_alike(render->obj_model.bone_matrices[1], glm::mat4{ 1.f });

    handler = nullptr;
  }

  /// a clip that does not loop stops at its end in the pose it ended in, and is told once
  TEST_F(animation_draw_tests, a_clip_that_does_not_loop_stops_at_its_end_and_is_told_once) {
    dtor ___destructor_guard;

    job_system jobs{ io_context };
    event_system events{ io_context };
    config_table cfg = config_table::load_from_source(std::format(kConfig, kNumWorkers));
    jobs.initialize(cfg);

    scope<asset_handler> handler = make_scope<asset_handler>(events, jobs);
    set_up_mock_rendering_api_for_model_uploads(events, 1);

    const filepath rig_path = "tests/resources/models/bone-test-2-1.glb";
    const natural_t rig_id = handler->load_asset(rig_path);
    ASSERT_NE(rig_id, 0);
    pump_until(io_context, jobs, *handler, [&] { return handler->asset_loaded(rig_id); });

    events.register_event(kAnimationFinishedEvent);
    std::vector<std::pair<natural_t, std::string>> told;
    events.add_listener(kAnimationFinishedEvent, [&told](const value& data) {
      const named_values& values = data;
      const named_value* object = values.find("object");
      const named_value* clip = values.find("clip");
      ASSERT_NE(object, nullptr);
      ASSERT_NE(clip, nullptr);
      EXPECT_EQ(object->kind, value_type::ENTITY);
      EXPECT_EQ(clip->kind, value_type::STRING);
      told.emplace_back(static_cast<natural_t>(object->integer), clip->text);
    });

    scene s("Animation End Scene");
    scene_object& dancer = s.create_object("Dancer");
    const natural_t id = dancer.id;
    {
      render_component render = {};
      render.model_asset_id = rig_id;
      s.add_component<render_component>(&dancer, std::move(render));

      animation_component anim = {};
      anim.clip_name = "ArmatureAction";
      anim.looping = false;
      s.add_component<animation_component>(&dancer, std::move(anim));
    }
    s.prepare_render_data(handler);
    s.play();
    s.update(0.01, handler);

    render_component* render = s.try_get_component<render_component>(id);
    animation_component* anim = s.try_get_component<animation_component>(id);
    ASSERT_NE(anim, nullptr);
    ASSERT_NE(anim->clip, nullptr);
    const float length = anim->clip->duration;
    ASSERT_GT(length, 0.05f);
    EXPECT_TRUE(anim->playing);
    EXPECT_TRUE(s.animation_ends().empty());
    raise_animation_ends(events, s);
    EXPECT_TRUE(told.empty());

    s.update(static_cast<double>(length), handler);
    EXPECT_FALSE(anim->playing);
    EXPECT_FLOAT_EQ(anim->time, length);
    ASSERT_EQ(s.animation_ends().size(), 1u);
    raise_animation_ends(events, s);
    ASSERT_EQ(told.size(), 1u);
    EXPECT_EQ(told[0].first, id);
    EXPECT_EQ(told[0].second, "ArmatureAction");
    const ostd::vector<glm::mat4> ended_in = render->obj_model.bone_matrices;
    ASSERT_FALSE(ended_in.empty());

    /// it stays as it ended, and nothing more is told
    s.update(0.5, handler);
    EXPECT_TRUE(s.animation_ends().empty());
    raise_animation_ends(events, s);
    EXPECT_EQ(told.size(), 1u);
    EXPECT_FLOAT_EQ(anim->time, length);
    EXPECT_EQ(render->obj_model.bone_matrices, ended_in);

    /// what a script asks of it: its length, played from its start, stopped where it is
    detail::set_scene_for_bindings(&s);
    EXPECT_FLOAT_EQ(script_animation::length(id), length);
    ASSERT_TRUE(script_animation::play(id, ""));
    EXPECT_FLOAT_EQ(anim->time, 0.f);
    s.update(0.01, handler);
    EXPECT_TRUE(anim->playing);
    EXPECT_NEAR(anim->time, 0.01f, 1e-4f);
    ASSERT_TRUE(script_animation::stop(id));
    s.update(static_cast<double>(length) * 2.0, handler);
    EXPECT_NEAR(anim->time, 0.01f, 1e-4f);
    EXPECT_TRUE(s.animation_ends().empty()) << "one a script stopped has not come to its end";

    /// a clip named is that clip from its start, and one the model has not is no length
    anim->time = 0.02f;
    ASSERT_TRUE(script_animation::play(id, "ArmatureAction"));
    EXPECT_FLOAT_EQ(anim->time, 0.f);
    EXPECT_FLOAT_EQ(script_animation::length(id), length);
    anim->clip_name = "NoSuchClip";
    EXPECT_FLOAT_EQ(script_animation::length(id), 0.f);
    anim->clip_name = "ArmatureAction";
    EXPECT_FALSE(script_animation::play(987654, ""));
    EXPECT_FALSE(script_animation::stop(987654));
    EXPECT_FLOAT_EQ(script_animation::length(987654), 0.f);
    detail::set_scene_for_bindings(nullptr);

    /// played backwards its end is its start
    anim->speed = -1.f;
    anim->time = 0.02f;
    anim->playing = true;
    s.update(0.1, handler);
    EXPECT_FALSE(anim->playing);
    EXPECT_FLOAT_EQ(anim->time, 0.f);
    EXPECT_EQ(s.animation_ends().size(), 1u);

    /// and one that loops goes round and never ends
    anim->speed = 1.f;
    anim->looping = true;
    anim->playing = true;
    s.update(static_cast<double>(length) * 2.5, handler);
    EXPECT_TRUE(anim->playing);
    EXPECT_TRUE(s.animation_ends().empty());
    EXPECT_LT(anim->time, length);

    s.stop();
    handler = nullptr;
  }

  /// an object with a graph is posed by the state it is in, fades into the next at a
  ///  trigger, and its states and its end are told as events: the box that bends
  TEST_F(animation_draw_tests, a_graph_poses_its_object_and_its_states_are_told) {
    dtor ___destructor_guard;

    job_system jobs{ io_context };
    event_system events{ io_context };
    config_table cfg = config_table::load_from_source(std::format(kConfig, kNumWorkers));
    jobs.initialize(cfg);

    scope<asset_handler> handler = make_scope<asset_handler>(events, jobs);
    set_up_mock_rendering_api_for_model_uploads(events, 1);

    const filepath rig_path = "tests/resources/models/bone-test-2-1.glb";
    const natural_t rig_id = handler->load_asset(rig_path);
    ASSERT_NE(rig_id, 0);
    pump_until(io_context, jobs, *handler, [&] { return handler->asset_loaded(rig_id); });

    std::vector<std::string> told;
    for (const std::string_view name : { kAnimationStateEnteredEvent, kAnimationStateLeftEvent, kAnimationFinishedEvent }) {
      events.register_event(name);
      events.add_listener(name, [&told, name](const value& data) {
        const named_values& values = data;
        const named_value* object = values.find("object");
        const named_value* state = values.find("state");
        ASSERT_NE(object, nullptr);
        ASSERT_NE(state, nullptr);
        EXPECT_EQ(object->kind, value_type::ENTITY);
        told.push_back(std::format("{} {}", name, state->text));
      });
    }

    scene s("Graph Scene");
    scene_object& box = s.create_object("Box");
    const natural_t id = box.id;
    {
      render_component render = {};
      render.model_asset_id = rig_id;
      s.add_component<render_component>(&box, std::move(render));
      s.add_component<animation_component>(&box, animation_component{});
    }
    s.prepare_render_data(handler);
    s.play();

    render_component* render = s.try_get_component<render_component>(id);
    animation_component* anim = s.try_get_component<animation_component>(id);
    ASSERT_NE(render, nullptr);
    ASSERT_NE(anim, nullptr);
    ASSERT_NE(render->obj_model.source, nullptr);
    const auto& model = render->obj_model.source->source_data();
    ASSERT_GE(model.clips.size(), 2u);
    const animation_clip& first = model.clips[0];
    const animation_clip& second = model.clips[1];
    ASSERT_GT(first.duration, 0.f);
    ASSERT_GT(second.duration, 0.f);

    animation_graph graph;
    graph.name = "box";
    graph.parameters.push_back({ .name = "go", .kind = graph_parameter::TRIGGER });
    graph.states.push_back({ .name = "first", .clip = { .name = first.name } });
    /// a second long whatever the clip's own length is, and it does not loop
    graph.states.push_back({ .name = "second", .speed = second.duration, .looping = false, .clip = { .name = second.name } });
    graph_transition go;
    go.from = "first";
    go.to = "second";
    go.length = 0.2f;
    go.conditions.push_back({ .parameter = "go", .how = graph_condition::TRIGGERED });
    graph.transitions.push_back(go);
    graph.entry = "first";
    ASSERT_TRUE(graph.link().empty());
    anim->graph = &graph;

    const auto frame_of = [&s, &handler, &events](double seconds) -> void {
      s.update(seconds, handler);
      raise_animation_state_changes(events, s);
      raise_animation_ends(events, s);
    };
    const auto palette_of = [&model](const animation_clip& clip, float time) -> ostd::vector<glm::mat4> {
      pose made;
      made.reset_to_bind(model.skel);
      clip_binding binding;
      binding.build(clip, model.skel);
      sample_clip(clip, binding, time, made);
      ostd::vector<glm::mat4> palette(model.skel.joints.size());
      build_palette(model.skel, made, palette);
      return palette;
    };
    const auto expect_palette = [&render](const ostd::vector<glm::mat4>& expected) -> void {
      ASSERT_EQ(render->obj_model.bone_matrices.size(), expected.size());
      for (size_t i = 0; i < expected.size(); ++i) {
        for (glm::length_t c = 0; c < 4; ++c) {
          for (glm::length_t r = 0; r < 4; ++r) {
            EXPECT_NEAR(render->obj_model.bone_matrices[i][c][r], expected[i][c][r], 1e-4f) << "joint " << i << " column " << c << " row " << r;
          }
        }
      }
    };

    /// it begins in the entry state, in that state's clip's pose
    frame_of(0.01);
    ASSERT_EQ(told.size(), 1u);
    EXPECT_EQ(told[0], "animation.state-entered first");
    EXPECT_GT(anim->player.phase(), 0.f);
    expect_palette(palette_of(first, anim->player.phase() * first.duration));

    /// the trigger begins the fade, and nothing is told until it is over
    ASSERT_TRUE(anim->player.set("go", 1.f));
    frame_of(0.1);
    frame_of(0.1);
    EXPECT_EQ(told.size(), 1u);
    EXPECT_TRUE(anim->player.in_transition());
    EXPECT_NEAR(anim->player.faded(), 0.5f, 1e-3f);

    frame_of(0.15);
    ASSERT_EQ(told.size(), 3u);
    EXPECT_EQ(told[1], "animation.state-left first");
    EXPECT_EQ(told[2], "animation.state-entered second");
    EXPECT_FALSE(anim->player.in_transition());

    /// the second state comes to its end, is told once, and stays in the clip's last pose
    frame_of(1.0);
    ASSERT_EQ(told.size(), 4u);
    EXPECT_EQ(told[3], "animation.finished second");
    expect_palette(palette_of(second, second.duration));
    frame_of(0.5);
    EXPECT_EQ(told.size(), 4u);

    s.stop();
    handler = nullptr;
  }

  /// a graph in a file is an asset: the component names it, the object runs it once it is
  ///  loaded, and when the file is written again the object is begun again on what the
  ///  file says now, with the values of the parameters that kept their names
  TEST_F(animation_draw_tests, a_graph_in_a_file_drives_its_object_and_is_taken_up_again_when_written) {
    dtor ___destructor_guard;

    job_system jobs{ io_context };
    event_system events{ io_context };
    config_table cfg = config_table::load_from_source(std::format(kConfig, kNumWorkers));
    jobs.initialize(cfg);

    scope<asset_handler> handler = make_scope<asset_handler>(events, jobs);
    set_up_mock_rendering_api_for_model_uploads(events, 1);
    register_declaration_readers();

    const filepath rig_path = "tests/resources/models/bone-test-2-1.glb";
    const natural_t rig_id = handler->load_asset(rig_path);
    ASSERT_NE(rig_id, 0);
    pump_until(io_context, jobs, *handler, [&] { return handler->asset_loaded(rig_id); });

    scene s("Graph File Scene");
    scene_object& box = s.create_object("Box");
    const natural_t id = box.id;
    {
      render_component render = {};
      render.model_asset_id = rig_id;
      s.add_component<render_component>(&box, std::move(render));
      s.add_component<animation_component>(&box, animation_component{});
    }
    s.prepare_render_data(handler);
    s.play();

    render_component* render = s.try_get_component<render_component>(id);
    animation_component* anim = s.try_get_component<animation_component>(id);
    ASSERT_NE(render, nullptr);
    ASSERT_NE(anim, nullptr);
    ASSERT_NE(render->obj_model.source, nullptr);
    const auto& model = render->obj_model.source->source_data();
    ASSERT_GE(model.clips.size(), 2u);
    const animation_clip& first = model.clips[0];
    const animation_clip& second = model.clips[1];

    const filepath folder = std::filesystem::temp_directory_path() / "other-graph-asset-tests";
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder);
    auto* fs = subsystem<file_system>::get();
    ASSERT_NE(fs->mount_directory("graphassets", folder), nullptr);
    const filepath file = folder / "box.oass";
    const auto write_graph = [&](const std::string_view entry, const std::string_view parameter) -> void {
      std::ofstream out(file, std::ios::binary | std::ios::trunc);
      out << std::format("animation-graph box {{\n  entry = {}\n  parameter pace number 1.0\n  parameter {}\n  state first {{ clip = \"{}\" }}\n  state second {{ clip = \"{}\" }}\n}}\n", entry,
                         parameter, first.name, second.name);
    };
    write_graph("first", "go trigger");
    EXPECT_EQ(asset::get_type_of_file(file), asset::ANIMATION_GRAPH);

    const natural_t graph_id = handler->load_asset(file);
    ASSERT_NE(graph_id, 0);
    pump_until(io_context, jobs, *handler, [&] { return handler->get_asset_state(graph_id) != asset_state::LOADING; });
    ASSERT_TRUE(handler->asset_loaded(graph_id));
    renderer_backend* backend = subsystem<renderer_backend>::get();
    ASSERT_NE(backend, nullptr);
    const animation_graph* held = backend->get_animation_graph(handler->get_asset_hash(graph_id));
    ASSERT_NE(held, nullptr);
    EXPECT_EQ(held->name, "box");
    EXPECT_NE(held->serial, 0u);

    const auto palette_of = [&model](const animation_clip& clip, float time) -> ostd::vector<glm::mat4> {
      pose made;
      made.reset_to_bind(model.skel);
      clip_binding binding;
      binding.build(clip, model.skel);
      sample_clip(clip, binding, time, made);
      ostd::vector<glm::mat4> palette(model.skel.joints.size());
      build_palette(model.skel, made, palette);
      return palette;
    };
    const auto expect_palette = [&render](const ostd::vector<glm::mat4>& expected) -> void {
      ASSERT_EQ(render->obj_model.bone_matrices.size(), expected.size());
      for (size_t i = 0; i < expected.size(); ++i) {
        for (glm::length_t c = 0; c < 4; ++c) {
          for (glm::length_t r = 0; r < 4; ++r) {
            EXPECT_NEAR(render->obj_model.bone_matrices[i][c][r], expected[i][c][r], 1e-4f) << "joint " << i << " column " << c << " row " << r;
          }
        }
      }
    };

    /// named by the component, the graph is the one the renderer holds, and it poses the object
    anim->graph_asset_id = graph_id;
    s.update(0.01, handler);
    ASSERT_EQ(anim->graph, held);
    ASSERT_TRUE(anim->player.runs(held));
    ASSERT_EQ(s.animation_state_changes().size(), 1u);
    EXPECT_EQ(s.animation_state_changes()[0].state, "first");
    expect_palette(palette_of(first, anim->player.phase() * first.duration));
    ASSERT_TRUE(anim->player.set("pace", 3.f));

    /// written again and loaded again, it is the same graph in the same place with other contents
    write_graph("second", "lean number 0.5");
    std::filesystem::last_write_time(file, std::filesystem::last_write_time(file) + std::chrono::seconds(5));
    const uint64_t serial_before = held->serial;
    handler->reload_asset(graph_id);

    /// while it is read again the object plays on by what the renderer still holds
    ASSERT_FALSE(handler->asset_loaded(graph_id));
    s.update(0.01, handler);
    EXPECT_EQ(anim->graph, held);
    EXPECT_TRUE(anim->player.runs(held));
    EXPECT_TRUE(s.animation_state_changes().empty());

    pump_until(io_context, jobs, *handler, [&] { return handler->asset_loaded(graph_id) && held->serial != serial_before; });
    ASSERT_EQ(backend->get_animation_graph(handler->get_asset_hash(graph_id)), held);
    EXPECT_EQ(held->entry, "second");
    EXPECT_FALSE(anim->player.runs(held));

    /// the object is begun again at the entry state the file has now, its pace kept
    s.update(0.01, handler);
    ASSERT_TRUE(anim->player.runs(held));
    ASSERT_EQ(s.animation_state_changes().size(), 1u);
    EXPECT_EQ(s.animation_state_changes()[0].state, "second");
    EXPECT_TRUE(s.animation_state_changes()[0].entered);
    ASSERT_TRUE(anim->player.value("pace").has_value());
    EXPECT_FLOAT_EQ(*anim->player.value("pace"), 3.f);
    ASSERT_TRUE(anim->player.value("lean").has_value());
    EXPECT_FLOAT_EQ(*anim->player.value("lean"), 0.5f);
    EXPECT_FALSE(anim->player.value("go").has_value());
    expect_palette(palette_of(second, anim->player.phase() * second.duration));

    /// taken from the renderer, the object waits where it stands; with no graph named it
    ///  is played as a clip again
    backend->remove_animation_graph(handler->get_asset_hash(graph_id));
    EXPECT_EQ(backend->get_animation_graph(handler->get_asset_hash(graph_id)), nullptr);
    s.update(0.01, handler);
    EXPECT_EQ(anim->graph, nullptr);
    EXPECT_TRUE(s.animation_state_changes().empty());
    EXPECT_FALSE(anim->player.set("pace", 1.f));
    anim->graph_asset_id = 0;
    s.update(0.01, handler);
    EXPECT_EQ(anim->graph, nullptr);

    s.stop();
    handler = nullptr;
    fs->unmount("graphassets");
    std::error_code ec;
    std::filesystem::remove_all(folder, ec);
  }

}  // namespace other