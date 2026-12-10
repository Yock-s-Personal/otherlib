/**
 * \file asset/asset_pipeline.cpp
 **/
#include "asset/asset_pipeline.hpp"

#include <charconv>
#include <filesystem>

#include "core/job_system.hpp"
#include "core/profiler.hpp"
#include "file/filesystem.hpp"
#include "file/path_helpers.hpp"
#include "serialization/animation_serializer.hpp"
#include "serialization/scene_serializer.hpp"

#include "gpu_resource/material.hpp"
#include "gpu_resource/texture_importer.hpp"
#include "model/model_source.hpp"
#include "renderer/pipeline_definition.hpp"
#include "script/scripting_environment.hpp"

#include "scene/scene.hpp"

#include "tools/project_tool.hpp"

#include "asset/asset.hpp"
#include "asset/asset_handler.hpp"
#include "asset/pipelines/animation_graph_pipeline.hpp"
#include "asset/pipelines/animation_pipeline.hpp"
#include "asset/pipelines/asset_declaration_pipeline.hpp"
#include "asset/pipelines/audio_pipeline.hpp"
#include "asset/pipelines/font_pipeline.hpp"
#include "asset/pipelines/material_pipeline.hpp"
#include "asset/pipelines/model_source_pipeline.hpp"
#include "asset/pipelines/rendering_pipeline_pipeline.hpp"
#include "asset/pipelines/scene_pipeline.hpp"
#include "asset/pipelines/script_file_pipeline.hpp"
#include "asset/pipelines/script_pipeline.hpp"
#include "asset/pipelines/script_project_pipeline.hpp"
#include "asset/pipelines/script_source_pipeline.hpp"
#include "asset/pipelines/stub_pipeline.hpp"
#include "asset/pipelines/texture_pipeline.hpp"
#include "audio/audio_environment.hpp"
#include "audio/audio_import.hpp"
#include "text/font_source.hpp"

namespace other {

  namespace detail {

    task load_texture(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline);
    task load_audio(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline);
    task load_stub_asset(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline);
    task load_prefab(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline);
    task load_animation(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline);
    task load_model_source(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline);
    task load_script_project(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline);
    task load_script_source(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline);
    task load_script_file(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline);
    task load_script(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline);
    task load_scene(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline);
    task load_rendering_pipeline(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline);
    task load_asset_declaration(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline);
    task load_material(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline);
    task load_font(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline);
    task load_animation_graph(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline);
    task empty_loader(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline);

    task unload_texture(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline);
    task unload_audio(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline);
    task unload_stub_asset(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline);
    task unload_animation(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline);
    task unload_model_source(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline);
    task unload_script_project(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline);
    task unload_script_source(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline);
    task unload_script_file(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline);
    task unload_script(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline);
    task unload_scene(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline);
    task unload_rendering_pipeline(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline);
    task unload_asset_declaration(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline);
    task unload_material(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline);
    task unload_font(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline);
    task unload_animation_graph(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline);
    task empty_unloader(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline);

  }  // namespace detail

  std::array<asset_pipeline::loading_table::loader_fn_t, static_cast<size_t>(asset::NUM_ASSET_TYPES)> asset_pipeline::loading_table::loaders = {
    detail::load_texture,
    detail::load_model_source,
    detail::load_animation,
    detail::load_script_project,
    detail::load_script_source,
    detail::load_script_file,
    detail::load_script,
    detail::load_audio,
    detail::load_scene,
    detail::load_stub_asset,  // INPUT_MAP: asset model undefined; runtime input_map exists
    detail::load_rendering_pipeline,
    detail::load_asset_declaration,
    detail::load_material,
    detail::load_font,
    detail::load_prefab,
    detail::load_animation_graph,
    detail::load_stub_asset,  // SURFACE_GRAPH: the editor's alone, nothing loads one
    detail::empty_loader,
  };

  std::array<asset_pipeline::loading_table::loader_fn_t, static_cast<size_t>(asset::NUM_ASSET_TYPES)> asset_pipeline::loading_table::unloaders = {
    detail::unload_texture,
    detail::unload_model_source,
    detail::unload_animation,
    detail::unload_script_project,
    detail::unload_script_source,
    detail::unload_script_file,
    detail::unload_script,
    detail::unload_audio,
    detail::unload_scene,
    detail::unload_stub_asset,
    detail::unload_rendering_pipeline,
    detail::unload_asset_declaration,
    detail::unload_material,
    detail::unload_font,
    detail::unload_stub_asset,
    detail::unload_animation_graph,
    detail::unload_stub_asset,
    detail::empty_unloader,
  };

  bool asset_pipeline::is_extension_supported(const std::string_view extension) {
    return std::ranges::find_if(kAssetExtensions, [extension](const auto& ext) { return ext.extension == extension; }) != kAssetExtensions.end();
  }

  scope<asset_pipeline> asset_pipeline::get_asset_pipeline(event_system* events, asset_handler* handler, asset::type type) {
    switch (type) {
      case asset::TEXTURE: return make_scope<texture_pipeline>(events, handler);
      case asset::ANIMATION: return make_scope<animation_pipeline>(events, handler);
      case asset::AUDIO: return make_scope<audio_pipeline>(events, handler);
      case asset::INPUT_MAP: return make_scope<stub_pipeline>(events, handler);
      case asset::MODEL_SOURCE: return make_scope<model_source_pipeline>(events, handler);
      case asset::SCRIPT_PROJECT: return make_scope<script_project_pipeline>(events, handler);
      case asset::SCRIPT_SOURCE: return make_scope<script_source_pipeline>(events, handler);
      case asset::SCRIPT_FILE: return make_scope<script_file_pipeline>(events, handler);
      case asset::SCRIPT: return make_scope<script_pipeline>(events, handler);
      case asset::SCENE: return make_scope<scene_pipeline>(events, handler, nullptr);
      case asset::RENDERING_PIPELINE: return make_scope<rendering_pipeline_pipeline>(events, handler);
      case asset::ASSET_DECLARATION: return make_scope<asset_declaration_pipeline>(events, handler);
      case asset::MATERIAL: return make_scope<material_pipeline>(events, handler);
      case asset::FONT: return make_scope<font_pipeline>(events, handler);
      case asset::PREFAB: return make_scope<stub_pipeline>(events, handler);
      case asset::ANIMATION_GRAPH: return make_scope<animation_graph_pipeline>(events, handler);
      case asset::SURFACE_GRAPH: return make_scope<stub_pipeline>(events, handler);
      default:
        OTHER_ASSERT(false, "No asset pipeline for asset type {}", type);
    }
  }

  scope<asset_pipeline> asset_pipeline::get_model_source_pipeline(event_system* events, asset_handler* handler, const std::string& name, const std::span<const vertex> vertices, const std::span<const index> indices, const std::span<const mesh_part> parts) {
    PROFILE_SECTION("asset_pipeline::get_model_source_pipeline");
    CORE_LOG_DEBUG("Building model source pipeline for model '{}', vertex count {}, index count {}", name, vertices.size(), indices.size());
    scope<model_source_pipeline> pl = make_scope<model_source_pipeline>(events, handler);
    pl->data = build(name, vertices, indices, parts);
    return pl;
  }

  scope<asset_pipeline> asset_pipeline::get_texture_pipeline(event_system* events, asset_handler* handler, const glm::ivec2& size, const std::span<const uint8_t> pixels, const texture_importer::texture_settings& settings) {
    PROFILE_SECTION("asset_pipeline::get_texture_pipeline");
    scope<texture_pipeline> pl = make_scope<texture_pipeline>(events, handler);
    pl->data.width = size.x;
    pl->data.height = size.y;
    pl->data.source_channels = 4;
    pl->data.pixels.assign(pixels.begin(), pixels.end());
    pl->settings = settings;
    return pl;
  }

  scope<asset_pipeline> asset_pipeline::get_scene_pipeline(event_system* events, asset_handler* handler, scene* scene_ptr) {
    return make_scope<scene_pipeline>(events, handler, scene_ptr);
  }

  scope<asset_pipeline> asset_pipeline::get_rendering_pipeline_pipeline(event_system* events, asset_handler* handler, const pipeline_definition& definition) {
    return make_scope<rendering_pipeline_pipeline>(events, handler, definition);
  }

  void asset_pipeline::set_asset_data(asset* asset_ptr) {
    OTHER_ASSERT(asset_ptr != nullptr, "Asset pointer is null in set_asset_data");
    this->asset_ptr = asset_ptr;
    pipeline_state.success = true;
  }

  void asset_pipeline::start_load(job_system& jobs, asset* asset_ptr, asset_pipeline::on_asset_loaded on_success, asset_pipeline::on_asset_load_failed on_failure) {
    OTHER_ASSERT(asset_ptr != nullptr, "Asset pointer is null in start_load");
    OTHER_ASSERT(on_success != nullptr, "on_success callback is null in start_load");
    OTHER_ASSERT(on_failure != nullptr, "on_failure callback is null in start_load");
    CORE_LOG_DEBUG("Starting load pipeline for asset ID: {}", asset_ptr->id);

    if (pipeline_state.loading) {
      CORE_LOG_WARN("Pipeline is already loading for asset ID: {}", asset_ptr->id);
      return;
    }

    /// \todo look up custom asset loader if need be (will have to reference symbol in plugin)

    pipeline_state.loading = true;
    error_message = "";
    start_load_operation(
      jobs, asset_ptr, on_success, on_failure,
      loading_table::loaders[asset_ptr->asset_type]);
  }

  void asset_pipeline::start_unload(job_system& jobs, asset* asset_ptr, asset_pipeline::on_asset_loaded on_success, asset_pipeline::on_asset_load_failed on_failure) {
    CORE_LOG_DEBUG("Starting unload pipeline for asset ID: {}", asset_ptr->id);

    if (pipeline_state.unloading) {
      CORE_LOG_WARN("Pipeline is already unloading for asset ID: {}", asset_ptr->id);
      return;
    }
    /// \todo add a flag to immediately unload after loading completes
    else if (pipeline_state.loading) {
      CORE_LOG_WARN("Pipeline is currently loading for asset ID: {}. Cannot unload while loading.", asset_ptr->id);
      return;
    }

    /// \todo look up custom asset unloader if need be (will have to reference symbol in plugin)

    pipeline_state.unloading = true;
    error_message = "";
    start_load_operation(
      jobs, asset_ptr, on_success, on_failure,
      loading_table::unloaders[asset_ptr->asset_type]);
  }

  void asset_pipeline::poll() {
    if (!pipeline_state.loading && !pipeline_state.unloading) {
      return;
    }

    if (pipeline_state.success) {
      pipeline_complete(asset_ptr);
    } else if (pipeline_state.failure) {
      pipeline_failed(asset_ptr, error_message);
    }

    if (pipeline_state.success || pipeline_state.failure) {
      reset();
    }
  }

  void asset_pipeline::start_load_operation(job_system& jobs, asset* asset_ptr, on_asset_loaded on_success, on_asset_load_failed on_failure, loading_table::loader_fn_t function) {
    OTHER_ASSERT(asset_ptr != nullptr, "Asset pointer is null");
    OTHER_ASSERT(function != nullptr, "Loader function pointer is null");
    OTHER_ASSERT(handler != nullptr, "Asset handler pointer is null");
    PROFILE_SECTION("asset_pipeline::start_load_operation");

    on_success_callback = on_success;
    on_failure_callback = on_failure;
    this->asset_ptr = asset_ptr;

    CORE_LOG_TRACE("Posting asset load operation for asset: [{}]", asset_ptr->id);
    jobs.post_coroutine(function(handler, asset_ptr, &asset_pipeline::pipeline_finished, &asset_pipeline::pipeline_failed, this));
  }

  void asset_pipeline::pipeline_finished() {
    pipeline_state.success = true;
  }

  void asset_pipeline::pipeline_failed(const std::string_view err_msg) {
    error_message = std::string(err_msg);
    pipeline_state.failure = true;
  }

  void asset_pipeline::reset() {
    pipeline_state.success = false;
    pipeline_state.failure = false;

    pipeline_state.loading = false;
    pipeline_state.unloading = false;
  }

  void asset_pipeline::pipeline_complete(asset* asset_ptr) {
    OTHER_ASSERT(asset_ptr != nullptr, "Asset pointer is null in pipeline_complete");
    OTHER_ASSERT(pipeline_state.loading || pipeline_state.unloading, "Pipeline is not in loading or unloading state in pipeline_complete");
    PROFILE_SECTION("asset_pipeline::pipeline_complete");
    CORE_LOG_TRACE("Pipeline complete for asset ID: {}", asset_ptr->id);

    std::string event_name = "";
    if (pipeline_state.loading) {
      event_name = "asset-loaded";
    } else if (pipeline_state.unloading) {
      event_name = "asset-unloaded";
    }

    get_events().trigger_event(get_asset_event_name(asset_ptr->asset_type, event_name), asset_ptr->id);
    /// and one for a load of any kind, for a script that waits on what it asked for
    if (pipeline_state.loading) {
      get_events().trigger_event(kAssetLoadedEvent, asset_ptr->id);
    }

    /// \todo remove this
    if (on_success_callback != nullptr) {
      on_success_callback(asset_ptr);
    }
  }

  void asset_pipeline::pipeline_failed(asset* asset_ptr, const std::string_view error_message) {
    OTHER_ASSERT(asset_ptr != nullptr, "Asset pointer is null in pipeline_failed");
    OTHER_ASSERT(pipeline_state.loading || pipeline_state.unloading, "Pipeline is not in loading or unloading state in pipeline_failed");
    PROFILE_SECTION("asset_pipeline::pipeline_failed");

    std::string event_name = "";
    if (pipeline_state.loading) {
      event_name = "asset-load-failed";
    } else if (pipeline_state.unloading) {
      event_name = "asset-unload-failed";
    }

    /// \todo remove this
    if (on_failure_callback != nullptr) {
      on_failure_callback(asset_ptr, error_message);
    }
    get_events().trigger_event(get_asset_event_name(asset_ptr->asset_type, event_name), asset_ptr->id);
    if (pipeline_state.loading) {
      get_events().trigger_event(kAssetLoadFailedEvent, asset_ptr->id);
    }
  }

  namespace detail {

    void verify_parameters(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline) {
      OTHER_ASSERT(handler != nullptr, "Asset handler pointer is null in pipeline function");
      OTHER_ASSERT(asset_ptr != nullptr, "Asset pointer is null in pipeline function");
      OTHER_ASSERT(on_success != nullptr, "on_success callback is null in pipeline function");
      OTHER_ASSERT(on_failure != nullptr, "on_failure callback is null in pipeline function");
      OTHER_ASSERT(pipeline != nullptr, "Pipeline pointer is null in pipeline function");
    }

    template <typename T, typename Fn, typename... Args>
    void call_pipeline_fn(void* pipeline, Fn function, Args&&... args) {
      OTHER_ASSERT(pipeline != nullptr, "Pipeline pointer is null in call_pipeline_fn");
      (reinterpret_cast<T*>(pipeline)->*function)(std::forward<Args>(args)...);
    }

    task load_texture(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline) {
      verify_parameters(handler, asset_ptr, on_success, on_failure, pipeline);

      /// made in memory: there is no file, and its pixels came with the pipeline
      const bool made = asset_ptr->load_path.empty();
      const filepath source_path = made ? asset_ptr->virtual_path : asset_ptr->absolute_path;
      texture_importer::texture_data data;
      texture_importer::texture_settings settings;
      ostd::vector<std::string> warnings;
      ostd::vector<natural_t> dependencies = {};
      if (made) {
        texture_pipeline* made_by = reinterpret_cast<texture_pipeline*>(pipeline);
        if (!made_by->data.valid()) {
          call_pipeline_fn<texture_pipeline>(pipeline, on_failure, std::format("Texture '{}' was made by a script: there is no file to load it from again", source_path.string()));
          co_return;
        }
        asset_ptr->path_hash = FNV(asset_ptr->virtual_path.string());
        data = std::move(made_by->data);
        settings = made_by->settings;
      } else {
        if (!std::filesystem::exists(source_path)) {
          call_pipeline_fn<texture_pipeline>(pipeline, on_failure, std::format("Texture file does not exist: {}", source_path.string()));
          co_return;
        }
        CORE_LOG_DEBUG("Loading texture from file: {}", source_path.string());

        ref<job> decode_job = handler->get_job_system().submit(
          {
            .name = std::format("Decode Texture Asset {}", asset_ptr->id),
            .priority = job::priority::LOW,
            .thread_affinity = job::affinity::WORKER_THREAD,
          },
          [&data, &settings, &warnings, source_path]() {
            /// local to this coroutine; the upload job depends on this one, so no concurrent access
            data = texture_importer::load_texture_data(source_path);
            settings = texture_importer::read_texture_settings(source_path, warnings);
          });
        dependencies.push_back(decode_job->id);
      }

      ref<job> upload_job = handler->get_job_system().submit(
        {
          .name = std::format("Upload Texture Asset {}", asset_ptr->id),
          .priority = job::priority::LOW,
          /// gpu upload must happen on the thread owning the gl context
          .thread_affinity = job::affinity::MAIN_THREAD,
        },
        [asset_ptr, d = &data, s = &settings, w = &warnings, source_path]() {
          OTHER_ASSERT(asset_ptr != nullptr, "Asset pointer is null in upload texture job");
          for (const std::string& warning : *w) {
            CORE_LOG_WARN("texture '{}': {}", source_path.string(), warning);
          }
          if (!d->valid()) {
            throw std::runtime_error(std::format("Failed to decode texture asset: {}", source_path.string()));
          }

          const std::string name = source_path.filename().stem().string();
          resource_handle handle = texture_importer::upload_texture_data(name, *d, *s);
          if (handle.id == 0) {
            throw std::runtime_error(std::format("Failed to upload texture asset: {}", source_path.string()));
          }

          subsystem<renderer_backend>::get()->add_texture(asset_ptr->path_hash, handle);
          CORE_LOG_DEBUG("Texture loaded and registered: {} with hash {}", source_path.string(), asset_ptr->path_hash);
        },
        dependencies);

      do {
        co_await task::yield();
      } while (!upload_job->done());

      if (upload_job->get_status() == job::status::COMPLETED) {
        call_pipeline_fn<texture_pipeline>(pipeline, on_success);
      } else {
        call_pipeline_fn<texture_pipeline>(pipeline, on_failure, std::format("Failed to load texture asset: {}", source_path.string()));
      }
    }

    task load_stub_asset(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline) {
      verify_parameters(handler, asset_ptr, on_success, on_failure, pipeline);

      CORE_LOG_WARN("No {} backend yet; asset '{}' is tracked but carries no runtime data", asset_ptr->asset_type, asset_ptr->load_path.string());
      co_await task::yield();
      call_pipeline_fn<stub_pipeline>(pipeline, on_success);
      co_return;
    }

    /// a prefab is tracked as a file and holds nothing here: its document is read where
    ///  it is laid down (serialization::prefab_library), and read again when it is written
    task load_prefab(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline) {
      verify_parameters(handler, asset_ptr, on_success, on_failure, pipeline);
      co_await task::yield();
      call_pipeline_fn<stub_pipeline>(pipeline, on_success);
      co_return;
    }

    task load_audio(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline) {
      verify_parameters(handler, asset_ptr, on_success, on_failure, pipeline);

      /// made in memory: the audio was given it where it was made, and there is no file to read
      if (asset_ptr->load_path.empty()) {
        co_await task::yield();
        if (subsystem<audio_environment>::inert || subsystem<audio_environment>::get()->get_clip(asset_ptr->path_hash) != nullptr) {
          call_pipeline_fn<audio_pipeline>(pipeline, on_success);
        } else {
          call_pipeline_fn<audio_pipeline>(pipeline, on_failure, std::format("Sound '{}' was made by a script: there is no file to load it from again", asset_ptr->virtual_path.string()));
        }
        co_return;
      }

      const filepath source_path = asset_ptr->absolute_path;
      if (!std::filesystem::exists(source_path)) {
        call_pipeline_fn<audio_pipeline>(pipeline, on_failure, std::format("Audio file does not exist: {}", source_path.string()));
        co_return;
      }
      CORE_LOG_DEBUG("Loading audio from file: {}", source_path.string());

      audio_import_result imported;
      ref<job> decode_job = handler->get_job_system().submit(
        {
          .name = std::format("Decode Audio Asset {}", asset_ptr->id),
          .priority = job::priority::LOW,
          /// standalone decoder instance, never the engine - safe off the main thread
          .thread_affinity = job::affinity::WORKER_THREAD,
        },
        [&imported, source_path]() {
          PROFILE_SECTION("load_audio--decode");
          /// local to this coroutine; the register job depends on this one, so no concurrent access
          imported = import_audio(source_path);
        });

      ref<job> register_job = handler->get_job_system().submit(
        {
          .name = std::format("Register Audio Asset {}", asset_ptr->id),
          .priority = job::priority::LOW,
          /// the clip registry is main-thread-owned state
          .thread_affinity = job::affinity::MAIN_THREAD,
        },
        [asset_ptr, r = &imported]() {
          OTHER_ASSERT(asset_ptr != nullptr, "Asset pointer is null in register audio job");
          if (!r->success()) {
            throw std::runtime_error(r->error);
          }
          for (const std::string& warning : r->warnings) {
            CORE_LOG_WARN("audio '{}': {}", asset_ptr->load_path.string(), warning);
          }

          if (subsystem<audio_environment>::inert) {
            /// minimal profiles: tracked-no-payload, the stub's contract preserved
            CORE_LOG_WARN("Audio environment inert; asset '{}' is tracked but carries no runtime data", asset_ptr->load_path.string());
            return;
          }
          subsystem<audio_environment>::get()->add_clip(asset_ptr->path_hash, std::move(*r->clip));
          CORE_LOG_DEBUG("Audio clip loaded and registered: {} with hash {}", asset_ptr->load_path.string(), asset_ptr->path_hash);
        },
        std::array{ decode_job->id });

      do {
        co_await task::yield();
      } while (!register_job->done());

      if (register_job->get_status() == job::status::COMPLETED) {
        call_pipeline_fn<audio_pipeline>(pipeline, on_success);
      } else if (!imported.error.empty()) {
        call_pipeline_fn<audio_pipeline>(pipeline, on_failure, imported.error);
      } else {
        call_pipeline_fn<audio_pipeline>(pipeline, on_failure, std::format("Failed to load audio asset: {}", source_path.string()));
      }
    }

    /// standalone .oanim clips; embedded clips ride their model_source instead
    task load_animation(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline) {
      verify_parameters(handler, asset_ptr, on_success, on_failure, pipeline);

      /// made in memory: the renderer was given it where it was made, and there is no file to read
      if (asset_ptr->load_path.empty()) {
        co_await task::yield();
        if (subsystem<renderer_backend>::get()->get_animation(asset_ptr->path_hash) != nullptr) {
          call_pipeline_fn<animation_pipeline>(pipeline, on_success);
        } else {
          call_pipeline_fn<animation_pipeline>(pipeline, on_failure, std::format("Animation clip '{}' was made by a script: there is no file to load it from again", asset_ptr->virtual_path.string()));
        }
        co_return;
      }

      const filepath source_path = asset_ptr->absolute_path;
      if (!std::filesystem::exists(source_path)) {
        call_pipeline_fn<animation_pipeline>(pipeline, on_failure, std::format("Animation clip file does not exist: {}", source_path.string()));
        co_return;
      }
      CORE_LOG_DEBUG("Loading animation clip from file: {}", source_path.string());

      serialization::clip_parse_result parsed;
      ref<job> parse_job = handler->get_job_system().submit(
        {
          .name = std::format("Parse Animation Asset {}", asset_ptr->id),
          .priority = job::priority::LOW,
          /// pure cpu binary parse, keep it off the main thread
          .thread_affinity = job::affinity::WORKER_THREAD,
        },
        [&parsed, source_path]() {
          /// local to this coroutine; the register job depends on this one, so no concurrent access
          parsed = serialization::load_animation_clip(source_path);
        });

      ref<job> register_job = handler->get_job_system().submit(
        {
          .name = std::format("Register Animation Asset {}", asset_ptr->id),
          .priority = job::priority::LOW,
          /// the clip registry is main-thread-owned state
          .thread_affinity = job::affinity::MAIN_THREAD,
        },
        [asset_ptr, p = &parsed]() {
          OTHER_ASSERT(asset_ptr != nullptr, "Asset pointer is null in register animation job");
          if (!p->success()) {
            throw std::runtime_error(p->error);
          }

          subsystem<renderer_backend>::get()->add_animation(asset_ptr->path_hash, std::move(*p->clip));
          CORE_LOG_DEBUG("Animation clip loaded and registered: {} with hash {}", asset_ptr->load_path.string(), asset_ptr->path_hash);
        },
        std::array{ parse_job->id });

      do {
        co_await task::yield();
      } while (!register_job->done());

      if (register_job->get_status() == job::status::COMPLETED) {
        call_pipeline_fn<animation_pipeline>(pipeline, on_success);
      } else if (!parsed.error.empty()) {
        call_pipeline_fn<animation_pipeline>(pipeline, on_failure, parsed.error);
      } else {
        call_pipeline_fn<animation_pipeline>(pipeline, on_failure, std::format("Failed to load animation asset: {}", source_path.string()));
      }
    }

    /// promotes the importer's value-sets to plain materials owned by the model_source (derived
    ///  data, not assets/files); gltf textures are resolver-declared (dedupes), legacy formats get a lazy kick-off here
    static ostd::vector<material> build_imported_materials(const model_data& data, std::span<texture_importer::texture_data> inside, asset* asset_ptr, asset_handler* handler) {
      PROFILE_SECTION("build_imported_materials");
      ostd::vector<material> out;
      if (data.materials.empty()) {
        return out;
      }

      /// a texture the model's file carries is made once, as an asset in memory named
      ///  after the model, and is every material's that names it. 0: it could not be made
      ostd::vector<natural_t> made(inside.size(), 0);
      const auto embedded = [&](const std::string_view authored) -> natural_t {
        const std::string_view digits = authored.substr(authored.find(':') + 1);
        size_t at = 0;
        if (std::from_chars(digits.data(), digits.data() + digits.size(), at).ec != std::errc{} || at >= inside.size()) {
          return 0;
        }
        if (made[at] != 0 || !inside[at].valid()) {
          return made[at];
        }
        const std::string name = std::format("{}-{:08x}-texture-{}", data.name, asset_ptr->path_hash & 0xffffffffu, at);
        if (handler->add_texture_asset(name, { inside[at].width, inside[at].height }, inside[at].pixels, {}) != 0) {
          made[at] = FNV(handler->memory_asset_path(asset::type::TEXTURE, name));
        }
        /// the asset has its own copy of the pixels
        inside[at].pixels = {};
        return made[at];
      };

      auto* fs = subsystem<file_system>::get();
      out.reserve(data.materials.size());
      for (const imported_material& imp : data.materials) {
        material& mat = out.emplace_back();
        mat.name = imp.name;

        const auto set_param = [&mat](std::string_view name, material_value value) {
          const natural_t hash = FNV(name);
          mat.params[hash] = value;
          mat.param_names[hash] = std::string{ name };
        };
        set_param("base_color", material_value::from(imp.base_color));
        set_param("emissive_color", material_value::from(imp.emissive_color));
        set_param("roughness", material_value::from(imp.roughness));
        set_param("metalness", material_value::from(imp.metalness));
        set_param("emissive_strength", material_value::from(imp.emissive_strength));
        set_param("normal_strength", material_value::from(imp.normal_strength));
        set_param("occlusion_strength", material_value::from(imp.occlusion_strength));
        set_param("alpha_cutoff", material_value::from(imp.alpha_cutoff));
        set_param("alpha_mode", material_value::from(static_cast<int32_t>(imp.alpha)));
        set_param("two_sided", material_value::from(imp.two_sided));
        set_param("unlit", material_value::from(imp.unlit));

        const auto set_slot = [&](std::string_view slot_name, const std::string& authored) {
          if (authored.empty()) {
            return;
          }
          if (authored.starts_with("embedded:")) {
            const natural_t texture_hash = embedded(authored);
            if (texture_hash == 0) {
              CORE_LOG_WARN("model '{}': the texture inside it that '{}' names is not there or is no image; slot binds a 1x1 fallback", asset_ptr->load_path.string(), authored);
              return;
            }
            const natural_t hash = FNV(slot_name);
            mat.texture_paths[hash] = authored;
            mat.texture_hashes[hash] = texture_hash;
            return;
          }
          filepath abs = resolve_relative(asset_ptr->absolute_path, authored);
          if (!std::filesystem::exists(abs)) {
            CORE_LOG_WARN("model '{}': texture '{}' does not exist; slot binds a 1x1 fallback", asset_ptr->load_path.string(), abs.string());
            return;
          }
          if (fs != nullptr && fs->deep_search_for_mount(abs).is_valid()) {
            abs = absolute_of(virtualize(abs));  /// canonical form, byte-identical with resolver dispatch
          }
          /// held, not only loaded: no scene's file names it, so it goes when the model does
          std::string why;
          const natural_t texture_id = handler->hold_asset(abs, asset::type::TEXTURE, &why, /*by_script=*/false);
          if (texture_id == 0) {
            CORE_LOG_WARN("model '{}': texture '{}' could not begin loading ({}); slot binds a 1x1 fallback", asset_ptr->load_path.string(), abs.string(), why);
            return;
          }
          asset_ptr->held_assets.push_back(texture_id);
          const natural_t hash = FNV(slot_name);
          mat.texture_paths[hash] = authored;
          mat.texture_hashes[hash] = handler->get_asset_hash(texture_id);
        };
        set_slot("base_color", imp.base_color_texture);
        set_slot("normal", imp.normal_texture);
        set_slot("metallic_roughness", imp.metallic_roughness_texture);
        set_slot("emissive", imp.emissive_texture);
        set_slot("occlusion", imp.occlusion_texture);
      }
      return out;
    }

    task load_model_source(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline) {
      verify_parameters(handler, asset_ptr, on_success, on_failure, pipeline);

      bool load_model = true;
      filepath source_path = {};
      /// made in memory: there is no file, the first time or when it is made again
      if (asset_ptr->load_path.empty()) {
        load_model = false;
        source_path = asset_ptr->virtual_path;
      } else {
        source_path = asset_ptr->absolute_path;
      }

      if (load_model && !std::filesystem::exists(source_path)) {
        call_pipeline_fn<model_source_pipeline>(pipeline, on_failure, std::format("Model source file does not exist: {}", source_path.string()));
        co_return;
      }

      model_import_result result;
      ostd::vector<natural_t> dependencies = {};

      ref<job> import_job = nullptr;
      if (load_model) {
        CORE_LOG_DEBUG("Loading model source from file: {}", source_path.string());

        import_job = handler->get_job_system().submit(
          {
            .name = std::format("Import Model Source Asset {}", asset_ptr->id),
            .priority = job::priority::LOW,
            /// pure cpu import that can take arbitrarily long, so keep it off the main thread
            .thread_affinity = job::affinity::WORKER_THREAD,
          },
          [&result, source_path]() {
            /// local to this coroutine; the store job depends on this one, so no concurrent access
            result = import(source_path);
          });

        dependencies.push_back(import_job->id);
      } else {
        CORE_LOG_DEBUG(" - finalizing model upload for model {}", asset_ptr->virtual_path.string());
        asset_ptr->path_hash = FNV(asset_ptr->virtual_path.string());
        result.data = std::move(reinterpret_cast<model_source_pipeline*>(pipeline)->data);
      }

      auto store_job = handler->get_job_system().submit(
        {
          .name = std::format("Finalize Load Model Source Asset {}", asset_ptr->id),
          .priority = job::priority::LOW,
          /// runs on main thread because the model_source constructor uploads to the gpu
          .thread_affinity = job::affinity::MAIN_THREAD,
        },
        [handler, asset_ptr, r = &result]() {
          OTHER_ASSERT(asset_ptr != nullptr, "Asset pointer is null in finalize load model source job");
          if (!r->data.has_value() || !r->data->valid()) {
            throw std::runtime_error(std::format("Failed to load model source asset {}: {}", asset_ptr->load_path.string(),
                                                 r->error.empty() ? "model data invalid" : r->error));
          }

          /// decoded pixels are not kept with the model: its materials' textures take them
          ostd::vector<texture_importer::texture_data> inside = std::move(r->data->embedded_textures);
          r->data->embedded_textures.clear();
          ref<model_source> src = make_ref<model_source>(std::move(*r->data));
          src->set_imported_materials(build_imported_materials(src->source_data(), inside, asset_ptr, handler));

          renderer_backend* renderer = subsystem<renderer_backend>::get();
          renderer->upload_model(*src);
          renderer->add_model_source(asset_ptr->path_hash, src);
          CORE_LOG_DEBUG("Model source loaded and registered: {} with hash {}", asset_ptr->load_path.string(), asset_ptr->path_hash);
        },
        dependencies);

      /// waiting on this will also wait on the import job
      do {
        co_await task::yield();
      } while (!store_job->done());
      OTHER_ASSERT(store_job->done(), "Store job for model source asset in invalid state. Status: {}", store_job->get_status());

      if (store_job->get_status() == job::status::COMPLETED) {
        call_pipeline_fn<model_source_pipeline>(pipeline, on_success);
      } else if (!result.error.empty()) {
        call_pipeline_fn<model_source_pipeline>(pipeline, on_failure, std::format("Failed to load model source asset {}: {}", source_path.string(), result.error));
      } else {
        call_pipeline_fn<model_source_pipeline>(pipeline, on_failure, std::format("Failed to finalize model source asset: {}", source_path.string()));
      }
    }

    task load_script_project(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline) {
      verify_parameters(handler, asset_ptr, on_success, on_failure, pipeline);

      filepath project_path = asset_ptr->absolute_path;
      auto& jobs = handler->get_job_system();

      ref<job> build_project_job = jobs.submit(
        {
          .name = std::format("Build .NET project '{}'", project_path.string()),
          .priority = job::priority::LOW,
          /// it waits for a process: that holds no worker
          .thread_affinity = job::affinity::BLOCKING_THREAD,
        },
        [path = project_path]() {
          /// csproj generation is a project-creation concern; the resolver refuses a
          //  missing root long before this pipeline runs
          OTHER_ASSERT(std::filesystem::exists(path), "csproj '{}' vanished between resolve and build", path.string());
          PROFILE_SECTION("load_script_project--dotnet-build");
          /// a process started from here, no managed build tool: this is not the main thread
          const int32_t result = project_tool::build_project(path);

          if (result == 0) {
            CORE_LOG_DEBUG("Successfully built .NET project '{}'", path.string());
          } else {
            throw std::runtime_error(std::format("Failed to build .NET project '{}'. Build result code: {}", path.string(), result));
          }
        });
      OTHER_ASSERT(build_project_job != nullptr, "Failed to create job for building .NET project.");

      do {
        co_await task::yield();
      } while (!build_project_job->done());

      if (build_project_job->get_status() != job::status::COMPLETED) {
        call_pipeline_fn<script_project_pipeline>(pipeline, on_failure, std::format("Loading built assembly for .NET project '{}' was cancelled.", project_path.string()));
        co_return;
      }
      CORE_LOG_DEBUG("Successfully loaded built assembly for .NET project '{}'", project_path.string());

      call_pipeline_fn<script_project_pipeline>(pipeline, on_success);
      co_return;
    }

    task load_script_source(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline) {
      verify_parameters(handler, asset_ptr, on_success, on_failure, pipeline);

      filepath script_path = asset_ptr->absolute_path;
      OTHER_ASSERT(std::filesystem::exists(script_path), "Script file does not exist: {}", script_path.string());
      if (script_path.extension() == ".dll" || script_path.extension() == ".so" /* || script_path.extension() == ".dylib" ? */) {
        CORE_LOG_DEBUG("Loading C# script from file: {}", script_path.string());

        auto* env = subsystem<scripting_environment>::get();
        OTHER_ASSERT(env != nullptr, "Scripting environment subsystem is not available.");
        // just checking it was successful, no need to do anything with the ref here
        ref<assembly> asm_ref = env->load_dotnet_module(script_path.string());
        if (!asm_ref) {
          call_pipeline_fn<script_pipeline>(pipeline, on_failure, std::format("Failed to load assembly for script asset: {}", script_path.string()));
          co_return;
        }

        CORE_LOG_DEBUG("Successfully loaded assembly for script asset: {}", script_path.string());
      } else if (script_path.extension() == ".lua") {
        CORE_LOG_DEBUG("Loading Lua script from file: {}", script_path.string());
        CORE_LOG_WARN("Lua scripting is not yet implemented, treating Lua script asset as empty for now");
      } else if (script_path.extension() == ".py") {
        CORE_LOG_DEBUG("Loading Python script from file: {}", script_path.string());
        CORE_LOG_WARN("Python scripting is not yet implemented, treating Python script asset as empty for now");
      } else {
        OTHER_ASSERT(false, "Unsupported script type for file: {}", script_path.string());
      }

      call_pipeline_fn<script_pipeline>(pipeline, on_success);
      co_return;
    }

    task load_script_file(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline) {
      verify_parameters(handler, asset_ptr, on_success, on_failure, pipeline);

      filepath script_path = asset_ptr->absolute_path;
      OTHER_ASSERT(std::filesystem::exists(script_path), "Script file does not exist: {}", script_path.string());
      CORE_LOG_DEBUG("Loading script file from file: {}", script_path.string());

      /// \todo implement loading script files (lua, py, etc)

      call_pipeline_fn<script_file_pipeline>(pipeline, on_success);
      co_return;
    }

    task load_script(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline) {
      verify_parameters(handler, asset_ptr, on_success, on_failure, pipeline);

      /// \todo implement this
      co_await task::yield();
      call_pipeline_fn<script_source_pipeline>(pipeline, on_success);
      co_return;
    }

    task load_scene(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline) {
      verify_parameters(handler, asset_ptr, on_success, on_failure, pipeline);

      /// live scenes enter via add_scene_asset (path_hash == 0, scene attached); resolver-dispatched
      /// docs (path_hash != 0, no scene) only parse to validate/track - instantiation re-parses via the scene graph
      if (asset_ptr->path_hash != 0) {
        const std::string standalone_extension = asset_ptr->load_path.extension().string();
        if (!serialization::is_scene_file_extension(standalone_extension)) {
          call_pipeline_fn<scene_pipeline>(pipeline, on_failure, std::format("'{}' is not a scene document ({}/{} expected)", asset_ptr->load_path.string(), serialization::kSceneTomlExtension, serialization::kSceneBinaryExtension));
          co_return;
        }

        /// the resolver read the file whole to find what it names, a moment ago as a rule:
        ///  one it found good and that has not been written since is not read again
        opt<ostd::vector<std::string>> warnings = serialization::good_scene_file(asset_ptr->absolute_path);
        if (!warnings.has_value()) {
          serialization::scene_parse_result parsed = serialization::load_scene_document(asset_ptr->absolute_path);
          if (!parsed.success()) {
            call_pipeline_fn<scene_pipeline>(pipeline, on_failure, std::format("failed to parse scene document '{}': {}", asset_ptr->load_path.string(), parsed.error));
            co_return;
          }
          warnings = std::move(parsed.warnings);
        }
        for (const std::string& warning : *warnings) {
          CORE_LOG_WARN("scene document '{}': {}", asset_ptr->load_path.string(), warning);
        }

        co_await task::yield();
        call_pipeline_fn<scene_pipeline>(pipeline, on_success);
        co_return;
      }

      asset_ptr->path_hash = FNV(asset_ptr->virtual_path.string());
      scene* scene_ptr = reinterpret_cast<scene_pipeline*>(pipeline)->scene_ptr;
      OTHER_ASSERT(scene_ptr != nullptr, "Scene pointer is null in scene pipeline.");

      /// file-backed scenes parse their document here (pure, safe off the main thread);
      /// activation instantiates it on the main thread (scene::instantiate_pending_document)
      const std::string extension = asset_ptr->load_path.extension().string();
      if (serialization::is_scene_file_extension(extension)) {
        serialization::scene_parse_result parsed = serialization::load_scene_document(asset_ptr->absolute_path);
        if (!parsed.success()) {
          call_pipeline_fn<scene_pipeline>(pipeline, on_failure, std::format("failed to parse scene document '{}': {}", asset_ptr->load_path.string(), parsed.error));
          co_return;
        }
        for (const std::string& warning : parsed.warnings) {
          CORE_LOG_WARN("scene document '{}': {}", asset_ptr->load_path.string(), warning);
        }
        scene_ptr->source_path = asset_ptr->absolute_path;
        scene_ptr->set_pending_document(std::move(*parsed.document));
      } else if (!asset_ptr->load_path.empty()) {
        call_pipeline_fn<scene_pipeline>(pipeline, on_failure, std::format("'{}' is not a scene document ({}/{} expected)", asset_ptr->load_path.string(), serialization::kSceneTomlExtension, serialization::kSceneBinaryExtension));
        co_return;
      }

      scene_ptr->asset_id = asset_ptr->id;
      co_await task::yield();

      CORE_LOG_DEBUG("Scene [{}: {}] loaded successfully with asset ID: {}.", scene_ptr->name, scene_ptr->id, scene_ptr->asset_id);
      call_pipeline_fn<scene_pipeline>(pipeline, on_success);
      co_return;
    }

    task load_rendering_pipeline(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline) {
      verify_parameters(handler, asset_ptr, on_success, on_failure, pipeline);

      co_await task::yield();

      if (asset_ptr->path_hash == 0) {
        /// builtin rendering pipeline nothing to do
        call_pipeline_fn<rendering_pipeline_pipeline>(pipeline, on_success);
        co_return;
      }

      rendering_pipeline_pipeline* pipeline_ptr = reinterpret_cast<rendering_pipeline_pipeline*>(pipeline);

      auto definition = read_pipeline_definition_from_file(asset_ptr->load_path);
      if (definition.name.empty()) {
        call_pipeline_fn<rendering_pipeline_pipeline>(pipeline, on_failure, "Rendering pipeline definition is invalid: name is empty");
        co_return;
      }

      pipeline_ptr->definition = definition;
      call_pipeline_fn<rendering_pipeline_pipeline>(pipeline, on_success);
    }

    task load_asset_declaration(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline) {
      verify_parameters(handler, asset_ptr, on_success, on_failure, pipeline);
      /// a file of declarations is loaded as what it declares, which the handler finds out
      ///  before it makes a pipeline: nothing is loaded as a declaration itself
      call_pipeline_fn<asset_declaration_pipeline>(pipeline, on_failure, std::format("'{}' is a file of declarations and declares nothing the engine loads", asset_ptr->load_path.string()));
      co_return;
    }

    task load_material(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline) {
      verify_parameters(handler, asset_ptr, on_success, on_failure, pipeline);

      /// made in memory: the renderer was given it where it was made, and there is no file to read
      if (asset_ptr->load_path.empty()) {
        co_await task::yield();
        if (subsystem<renderer_backend>::get()->get_material(asset_ptr->path_hash) != nullptr) {
          call_pipeline_fn<material_pipeline>(pipeline, on_success);
        } else {
          call_pipeline_fn<material_pipeline>(pipeline, on_failure, std::format("Material '{}' was made by a script: there is no file to load it from again", asset_ptr->virtual_path.string()));
        }
        co_return;
      }

      const filepath source_path = asset_ptr->absolute_path;
      if (!std::filesystem::exists(source_path)) {
        call_pipeline_fn<material_pipeline>(pipeline, on_failure, std::format("Material file does not exist: {}", source_path.string()));
        co_return;
      }
      CORE_LOG_DEBUG("Loading material from file: {}", source_path.string());

      material_parse_result parsed;
      ref<job> parse_job = handler->get_job_system().submit(
        {
          .name = std::format("Parse Material Asset {}", asset_ptr->id),
          .priority = job::priority::LOW,
          /// the file is read and built off the main thread
          .thread_affinity = job::affinity::WORKER_THREAD,
        },
        [&parsed, source_path]() {
          PROFILE_SECTION("load_material--parse");
          /// local to this coroutine; the register job depends on this one, so no concurrent access
          parsed = read_material_file(source_path);
        });

      ref<job> register_job = handler->get_job_system().submit(
        {
          .name = std::format("Register Material Asset {}", asset_ptr->id),
          .priority = job::priority::LOW,
          /// registration + texture kick-offs touch main-thread-owned state
          .thread_affinity = job::affinity::MAIN_THREAD,
        },
        [handler, asset_ptr, p = &parsed]() {
          OTHER_ASSERT(asset_ptr != nullptr, "Asset pointer is null in register material job");
          if (!p->success()) {
            throw std::runtime_error(p->error);
          }
          for (const std::string& warning : p->warnings) {
            CORE_LOG_WARN("{}", warning);
          }

          auto* fs = subsystem<file_system>::get();
          OTHER_ASSERT(fs != nullptr, "File system subsystem is not available in register material job");

          material mat = std::move(*p->mat);
          /// slot paths are relative to the material's file; the texture hash is decided by the asset handler at
          //  load time - never predict it, load (idempotent) and read it back; this is the lazy kick-off for legacy/standalone materials
          for (const auto& [slot, rel] : mat.texture_paths) {
            if (rel.empty()) {
              continue;
            }
            filepath abs = resolve_relative(asset_ptr->absolute_path, rel);
            if (!std::filesystem::exists(abs)) {
              CORE_LOG_WARN("material '{}': texture '{}' does not exist; slot binds a 1x1 fallback", asset_ptr->load_path.string(), abs.string());
              continue;
            }
            if (fs->deep_search_for_mount(abs).is_valid()) {
              abs = absolute_of(virtualize(abs));  /// canonical form, byte-identical with resolver dispatch
            }
            const natural_t texture_id = handler->load_asset(abs);
            if (texture_id == 0) {
              CORE_LOG_WARN("material '{}': texture '{}' could not begin loading; slot binds a 1x1 fallback", asset_ptr->load_path.string(), abs.string());
              continue;
            }
            mat.texture_hashes[slot] = handler->get_asset_hash(texture_id);
          }

          renderer_backend* backend = subsystem<renderer_backend>::get();
          /// its own shader is no asset: it is read here, from where the material's file says
          if (!mat.surface_path.empty()) {
            mat.surface_hash = backend->load_surface_shader(resolve_relative(asset_ptr->absolute_path, mat.surface_path));
            if (mat.surface_hash == 0) {
              CORE_LOG_WARN("material '{}': its surface shader '{}' could not be read; it is drawn without it", asset_ptr->load_path.string(), mat.surface_path);
            }
          }

          /// one that stayed registered through a reload is given its new values where it is
          if (backend->get_material(asset_ptr->path_hash) != nullptr) {
            backend->update_material(asset_ptr->path_hash, std::move(mat));
          } else {
            backend->add_material(asset_ptr->path_hash, std::move(mat));
          }
          CORE_LOG_DEBUG("Material loaded and registered: {} with hash {}", asset_ptr->load_path.string(), asset_ptr->path_hash);
        },
        std::array{ parse_job->id });

      do {
        co_await task::yield();
      } while (!register_job->done());

      if (register_job->get_status() == job::status::COMPLETED) {
        call_pipeline_fn<material_pipeline>(pipeline, on_success);
      } else if (!parsed.error.empty()) {
        call_pipeline_fn<material_pipeline>(pipeline, on_failure, parsed.error);
      } else {
        call_pipeline_fn<material_pipeline>(pipeline, on_failure, std::format("Failed to load material asset: {}", source_path.string()));
      }
    }

    /// a clip a graph names in a file of its own, begun loading, as the hash the renderer
    ///  will have it by. 0, and why in the log, for one that cannot be
    static natural_t graph_clip_asset(asset_handler* handler, const asset* graph_asset, const std::string_view rel) {
      filepath abs = resolve_relative(graph_asset->absolute_path, rel);
      if (!std::filesystem::exists(abs)) {
        CORE_LOG_WARN("animation graph '{}': the clip '{}' does not exist; a state that plays it stays in its bind pose", graph_asset->load_path.string(), abs.string());
        return 0;
      }
      if (subsystem<file_system>::get()->deep_search_for_mount(abs).is_valid()) {
        abs = absolute_of(virtualize(abs));  /// canonical form, byte-identical with resolver dispatch
      }
      const natural_t clip_id = handler->load_asset(abs);
      if (clip_id == 0) {
        CORE_LOG_WARN("animation graph '{}': the clip '{}' could not begin loading; a state that plays it stays in its bind pose", graph_asset->load_path.string(), abs.string());
        return 0;
      }
      return handler->get_asset_hash(clip_id);
    }

    task load_animation_graph(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline) {
      verify_parameters(handler, asset_ptr, on_success, on_failure, pipeline);

      const filepath source_path = asset_ptr->absolute_path;
      if (!std::filesystem::exists(source_path)) {
        call_pipeline_fn<animation_graph_pipeline>(pipeline, on_failure, std::format("Animation graph file does not exist: {}", source_path.string()));
        co_return;
      }
      CORE_LOG_DEBUG("Loading animation graph from file: {}", source_path.string());

      animation_graph_parse_result parsed;
      ref<job> parse_job = handler->get_job_system().submit(
        {
          .name = std::format("Parse Animation Graph Asset {}", asset_ptr->id),
          .priority = job::priority::LOW,
          /// the file is compiled as it is read, keep it off the main thread
          .thread_affinity = job::affinity::WORKER_THREAD,
        },
        [&parsed, source_path]() {
          PROFILE_SECTION("load_animation_graph--parse");
          /// local to this coroutine; the register job depends on this one, so no concurrent access
          parsed = read_animation_graph_file(source_path);
        });

      ref<job> register_job = handler->get_job_system().submit(
        {
          .name = std::format("Register Animation Graph Asset {}", asset_ptr->id),
          .priority = job::priority::LOW,
          /// the registry and the clips' loads are main-thread-owned state
          .thread_affinity = job::affinity::MAIN_THREAD,
        },
        [handler, asset_ptr, p = &parsed]() {
          OTHER_ASSERT(asset_ptr != nullptr, "Asset pointer is null in register animation graph job");
          if (!p->success()) {
            throw std::runtime_error(p->error);
          }
          for (const std::string& warning : p->warnings) {
            CORE_LOG_WARN("{}", warning);
          }

          animation_graph graph = std::move(*p->graph);
          for (graph_state& state : graph.states) {
            if (!state.clip.path.empty()) {
              state.clip.asset = graph_clip_asset(handler, asset_ptr, state.clip.path);
            }
            for (graph_blend_clip& blended : state.blend) {
              if (!blended.clip.path.empty()) {
                blended.clip.asset = graph_clip_asset(handler, asset_ptr, blended.clip.path);
              }
            }
          }

          /// one that stayed registered through a reload is given its new contents where it is
          subsystem<renderer_backend>::get()->set_animation_graph(asset_ptr->path_hash, std::move(graph));
          CORE_LOG_DEBUG("Animation graph loaded and registered: {} with hash {}", asset_ptr->load_path.string(), asset_ptr->path_hash);
        },
        std::array{ parse_job->id });

      do {
        co_await task::yield();
      } while (!register_job->done());

      if (register_job->get_status() == job::status::COMPLETED) {
        call_pipeline_fn<animation_graph_pipeline>(pipeline, on_success);
      } else if (!parsed.error.empty()) {
        call_pipeline_fn<animation_graph_pipeline>(pipeline, on_failure, parsed.error);
      } else {
        call_pipeline_fn<animation_graph_pipeline>(pipeline, on_failure, std::format("Failed to load animation graph asset: {}", source_path.string()));
      }
    }

    task empty_loader(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline) {
      verify_parameters(handler, asset_ptr, on_success, on_failure, pipeline);
      OTHER_ASSERT(false, "No loader implemented for asset type {} in empty_loader", asset_ptr->asset_type);
      co_return;
    }

    task load_font(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline) {
      verify_parameters(handler, asset_ptr, on_success, on_failure, pipeline);

      const filepath source_path = asset_ptr->absolute_path;
      if (!std::filesystem::exists(source_path)) {
        call_pipeline_fn<font_pipeline>(pipeline, on_failure, std::format("Font file does not exist: {}", source_path.string()));
        co_return;
      }
      CORE_LOG_DEBUG("Loading font from file: {}", source_path.string());

      loaded_font loaded;
      /// read here, on the thread that sets it, and handed to the job by value
      const filepath kept_folder = subsystem<renderer_backend>::get()->kept_fonts_folder();
      ref<job> make_job = handler->get_job_system().submit(
        {
          .name = std::format("Make Font Asset {}", asset_ptr->id),
          .priority = job::priority::LOW,
          /// read from a baked file in a millisecond, or made in a good part of a second
          .thread_affinity = job::affinity::WORKER_THREAD,
        },
        [&loaded, source_path, kept_folder]() {
          PROFILE_SECTION("load_font--make");
          /// local to this coroutine; the register job depends on this one, so no concurrent access
          loaded = load_font_file(source_path, kept_folder);
        });

      ref<job> register_job = handler->get_job_system().submit(
        {
          .name = std::format("Register Font Asset {}", asset_ptr->id),
          .priority = job::priority::LOW,
          /// the texture is made on the thread owning the gl context
          .thread_affinity = job::affinity::MAIN_THREAD,
        },
        [asset_ptr, l = &loaded]() {
          OTHER_ASSERT(asset_ptr != nullptr, "Asset pointer is null in register font job");
          for (const std::string& warning : l->warnings) {
            CORE_LOG_WARN("font '{}': {}", asset_ptr->load_path.string(), warning);
          }
          if (l->from == loaded_font::source::NONE) {
            throw std::runtime_error(l->problem);
          }

          const std::string name = std::format("__font.{}", asset_ptr->load_path.filename().string());
          subsystem<renderer_backend>::get()->add_font(asset_ptr->path_hash, name, l->data);
          constexpr std::array<std::string_view, 4> kHow = { "", "read from its baked file", "read from the fonts kept for the project", "made from its file" };
          CORE_LOG_INFO("Font loaded and registered: {}, {} glyph(s) in a texture of {} by {}, {}", asset_ptr->load_path.string(), l->data.table.glyphs.size(),
                        l->data.width, l->data.height, kHow[static_cast<size_t>(l->from)]);
        },
        std::array{ make_job->id });

      do {
        co_await task::yield();
      } while (!register_job->done());

      if (register_job->get_status() == job::status::COMPLETED) {
        call_pipeline_fn<font_pipeline>(pipeline, on_success);
      } else if (!loaded.problem.empty()) {
        call_pipeline_fn<font_pipeline>(pipeline, on_failure, loaded.problem);
      } else {
        call_pipeline_fn<font_pipeline>(pipeline, on_failure, std::format("Failed to load font asset: {}", source_path.string()));
      }
    }

    task unload_font(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline) {
      verify_parameters(handler, asset_ptr, on_success, on_failure, pipeline);
      CORE_LOG_DEBUG("Unloading font (ID: {})", asset_ptr->id);

      auto* renderer = subsystem<renderer_backend>::get();
      OTHER_ASSERT(renderer != nullptr, "Renderer backend subsystem is not available in unload_font");

      renderer->remove_font(asset_ptr->path_hash);
      call_pipeline_fn<font_pipeline>(pipeline, on_success);
      co_return;
    }

    task unload_texture(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline) {
      verify_parameters(handler, asset_ptr, on_success, on_failure, pipeline);
      CORE_LOG_DEBUG("Unloading texture (ID: {})", asset_ptr->id);

      auto* renderer = subsystem<renderer_backend>::get();
      OTHER_ASSERT(renderer != nullptr, "Renderer backend subsystem is not available in unload_texture");

      renderer->remove_texture(asset_ptr->path_hash);
      call_pipeline_fn<texture_pipeline>(pipeline, on_success);
      co_return;
    }

    task unload_stub_asset(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline) {
      verify_parameters(handler, asset_ptr, on_success, on_failure, pipeline);
      CORE_LOG_DEBUG("Unloading {} stub asset (ID: {})", asset_ptr->asset_type, asset_ptr->id);
      call_pipeline_fn<stub_pipeline>(pipeline, on_success);
      co_return;
    }

    task unload_audio(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline) {
      verify_parameters(handler, asset_ptr, on_success, on_failure, pipeline);
      CORE_LOG_DEBUG("Unloading audio clip (ID: {})", asset_ptr->id);

      if (!subsystem<audio_environment>::inert) {
        auto* env = subsystem<audio_environment>::get();
        OTHER_ASSERT(env != nullptr, "Audio environment subsystem is not available in unload_audio");
        /// voices reading this clip's PCM die on the main thread before the buffer
        ///  is freed - the remove_clip no-live-voices contract, satisfied by order
        env->stop_voices_on(asset_ptr->path_hash);
        env->remove_clip(asset_ptr->path_hash);
      }
      call_pipeline_fn<audio_pipeline>(pipeline, on_success);
      co_return;
    }

    task unload_animation(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline) {
      verify_parameters(handler, asset_ptr, on_success, on_failure, pipeline);
      CORE_LOG_DEBUG("Unloading animation clip (ID: {})", asset_ptr->id);

      auto* renderer = subsystem<renderer_backend>::get();
      OTHER_ASSERT(renderer != nullptr, "Renderer backend subsystem is not available in unload_animation");

      renderer->remove_animation(asset_ptr->path_hash);
      call_pipeline_fn<animation_pipeline>(pipeline, on_success);
      co_return;
    }

    task unload_model_source(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline) {
      verify_parameters(handler, asset_ptr, on_success, on_failure, pipeline);
      CORE_LOG_DEBUG("Unloading model source (ID: {})", asset_ptr->id);

      auto* renderer = subsystem<renderer_backend>::get();
      OTHER_ASSERT(renderer != nullptr, "Renderer backend subsystem is not available in unload_scene");

      renderer->remove_model_source(asset_ptr->path_hash);
      /// its textures go with it, but for one something else still has
      for (const natural_t held : asset_ptr->held_assets) {
        handler->release_hold(held, /*by_script=*/false);
      }
      asset_ptr->held_assets.clear();
      call_pipeline_fn<model_source_pipeline>(pipeline, on_success);
      co_return;
    }

    task unload_script_project(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline) {
      verify_parameters(handler, asset_ptr, on_success, on_failure, pipeline);
      CORE_LOG_DEBUG("Unloading script project (ID: {})", asset_ptr->id);
      call_pipeline_fn<script_project_pipeline>(pipeline, on_success);
      co_return;
    }

    task unload_script_source(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline) {
      verify_parameters(handler, asset_ptr, on_success, on_failure, pipeline);
      CORE_LOG_DEBUG("Unloading script source (ID: {})", asset_ptr->id);
      call_pipeline_fn<script_source_pipeline>(pipeline, on_success);
      co_return;
    }

    task unload_script_file(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline) {
      verify_parameters(handler, asset_ptr, on_success, on_failure, pipeline);
      CORE_LOG_DEBUG("Unloading script file (ID: {})", asset_ptr->id);
      call_pipeline_fn<script_file_pipeline>(pipeline, on_success);
      co_return;
    }

    task unload_script(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline) {
      verify_parameters(handler, asset_ptr, on_success, on_failure, pipeline);
      CORE_LOG_DEBUG("Unloading script (ID: {})", asset_ptr->id);
      call_pipeline_fn<script_pipeline>(pipeline, on_success);
      co_return;
    }

    task unload_scene(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline) {
      verify_parameters(handler, asset_ptr, on_success, on_failure, pipeline);
      CORE_LOG_DEBUG("Unloading scene (ID: {})", asset_ptr->id);
      call_pipeline_fn<scene_pipeline>(pipeline, on_success);
      co_return;
    }

    task unload_rendering_pipeline(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline) {
      verify_parameters(handler, asset_ptr, on_success, on_failure, pipeline);
      CORE_LOG_DEBUG("Unloading rendering pipeline (ID: {})", asset_ptr->id);
      call_pipeline_fn<rendering_pipeline_pipeline>(pipeline, on_success);
      co_return;
    }

    task unload_asset_declaration(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline) {
      verify_parameters(handler, asset_ptr, on_success, on_failure, pipeline);
      call_pipeline_fn<asset_declaration_pipeline>(pipeline, on_success);
      co_return;
    }

    task unload_material(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline) {
      verify_parameters(handler, asset_ptr, on_success, on_failure, pipeline);
      CORE_LOG_DEBUG("Unloading material (ID: {})", asset_ptr->id);

      auto* renderer = subsystem<renderer_backend>::get();
      OTHER_ASSERT(renderer != nullptr, "Renderer backend subsystem is not available in unload_material");

      /// unloaded only to be loaded again, it stays as it is until its new values are read:
      ///  what is drawn with it would otherwise be drawn without it for some frames
      if (handler->get_asset_state(asset_ptr->id) != asset_state::REFRESHING_UNLOAD) {
        renderer->remove_material(asset_ptr->path_hash);
      }
      call_pipeline_fn<material_pipeline>(pipeline, on_success);
      co_return;
    }

    task unload_animation_graph(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline) {
      verify_parameters(handler, asset_ptr, on_success, on_failure, pipeline);
      CORE_LOG_DEBUG("Unloading animation graph (ID: {})", asset_ptr->id);

      auto* renderer = subsystem<renderer_backend>::get();
      OTHER_ASSERT(renderer != nullptr, "Renderer backend subsystem is not available in unload_animation_graph");

      /// unloaded only to be loaded again, it stays as it is until its new contents are
      ///  read: the objects that run it would otherwise stand still for some frames
      if (handler->get_asset_state(asset_ptr->id) != asset_state::REFRESHING_UNLOAD) {
        renderer->remove_animation_graph(asset_ptr->path_hash);
      }
      call_pipeline_fn<animation_graph_pipeline>(pipeline, on_success);
      co_return;
    }

    task empty_unloader(asset_handler* handler, asset* asset_ptr, asset_pipeline::on_load_success_fn on_success, asset_pipeline::on_load_failure_fn on_failure, void* pipeline) {
      verify_parameters(handler, asset_ptr, on_success, on_failure, pipeline);
      OTHER_ASSERT(false, "No loader implemented for asset type {} in empty_loader", asset_ptr->asset_type);
      co_return;
    }

  }  // namespace detail
}  // namespace other