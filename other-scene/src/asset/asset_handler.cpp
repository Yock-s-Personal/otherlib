/**
 * \file asset/asset_handler.cpp
 **/
#include "asset/asset_handler.hpp"

#include <filesystem>
#include <format>
#include <ranges>
#include <span>
#include <stdexcept>
#include <system_error>

#include "core/fnv.hpp"
#include "core/logger.hpp"
#include "core/profiler.hpp"
#include "core/subsystem.hpp"
#include "file/filesystem.hpp"
#include "file/path_helpers.hpp"
#include "serialization/scene_serializer.hpp"

#include "gpu_resource/material.hpp"
#include "gpu_resource/texture_importer.hpp"
#include "renderer/pipeline_definition.hpp"
#include "renderer/renderer_backend.hpp"

#include "scene/scene.hpp"

#include "tools/project_tool.hpp"

#include "asset.hpp"
#include "asset/pipelines/model_source_pipeline.hpp"
#include "asset/pipelines/texture_pipeline.hpp"
#include "audio/audio_environment.hpp"

namespace other {

  void asset_handler::begin_unload() {
    PROFILE_SECTION("asset_handler::begin_unload");
    remove_after_unload = true;
    cancel_plan();

    /// loads still in flight are unloaded as they settle. left alone they finish into
    ///  loaded_assets after this pass and all_assets_unloaded never comes true
    for (const auto& [id, context] : asset_pipelines) {
      switch (get_asset_state(id)) {
        case asset_state::LOADING:
        case asset_state::REFRESHING_UNLOAD:
        case asset_state::REFRESHING_LOAD:
          pending_unloads.push(id);
          break;

        default:
          break;
      }
    }

    for (auto it = loaded_assets.begin(); it != loaded_assets.end();) {
      /// add unloading pipelines for each asset to be unloaded
      natural_t asset_id = it->first;
      it = begin_unload(asset_id);
    }
  }

  void asset_handler::update_pipelines() {
    PROFILE_SECTION("asset_handler::update_pipelines");

    {
      PROFILE_SECTION("asset_handler::update_pipelines--poll");
      for (auto& pl : asset_pipelines) {
        pl.second.pipeline->poll();
      }
    }

    {
      PROFILE_SECTION("asset_handler::update_pipelines--completions");
      while (!successful_pipelines.empty()) {
        natural_t id = successful_pipelines.front();
        successful_pipelines.pop();

        switch (get_asset_state(id)) {
          case asset_state::LOADING:
          case asset_state::REFRESHING_LOAD:
            on_asset_loaded(id);
            break;
          case asset_state::UNLOADING:
          case asset_state::REFRESHING_UNLOAD:
            on_asset_unloaded(id);
            break;
          default:
            OTHER_ASSERT(false, "Asset ID {} in unexpected state after successful pipeline completion", id);
        }
      }

      while (!failed_pipelines.empty()) {
        natural_t id = failed_pipelines.front();
        failed_pipelines.pop();

        switch (get_asset_state(id)) {
          case asset_state::LOADING:
          case asset_state::REFRESHING_LOAD:
            on_asset_load_failed(id);
            break;
          case asset_state::UNLOADING:
          case asset_state::REFRESHING_UNLOAD:
            on_asset_unload_failed(id);
            break;
          default:
            OTHER_ASSERT(false, "Asset ID {} in unexpected state after failed pipeline completion", id);
        }
      }
    }

    {
      PROFILE_SECTION("asset_handler::update_pipelines--pending-unloads");
      for (size_t remaining = pending_unloads.size(); remaining > 0; --remaining) {
        const natural_t id = pending_unloads.front();
        pending_unloads.pop();

        if (asset_loaded(id)) {
          unload_asset(id);
          continue;
        }

        switch (get_asset_state(id)) {
          case asset_state::LOADING:
          case asset_state::REFRESHING_UNLOAD:
          case asset_state::REFRESHING_LOAD:
            /// still in flight
            pending_unloads.push(id);
            break;
          default:
            /// failed, already unloading/unloaded, or gone
            break;
        }
      }
    }

    /// after the unloads: what is being taken down is not loaded again first
    begin_replacements();
  }

  void asset_handler::resolve_roots(std::span<const filepath> roots) {
    PROFILE_SECTION("asset_handler::resolve_roots");
    /// clean slate: resolve() rebuilds domains and root_ids; pending refresh marks from
    //  a previous project must not leak into the new plan (stable_ids are deterministic)
    needs_refresh.clear();
    /// reading what the roots name takes a while (a scene's file is read whole), and the
    ///  build is a process that needs none of it: it runs meanwhile
    early_builds.clear();
    for (const filepath& root : roots) {
      if (asset::get_type_from_extension(root.extension().string()) == asset::SCRIPT_PROJECT) {
        const filepath project = std::filesystem::absolute(root);
        early_builds.emplace_back(project, build_script_project(project));
      }
    }
    serialization::drop_kept_scene_documents();
    snapshot = resolver.resolve(roots);
    execute_plan();
  }

  ref<job> asset_handler::build_script_project(const filepath& project) {
    return jobs.submit(
      {
        .name = std::format("Build .NET project '{}'", project.string()),
        .priority = job::priority::LOW,
        /// it waits for a process: that holds no worker
        .thread_affinity = job::affinity::BLOCKING_THREAD,
      },
      [path = project]() {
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
  }

  ref<job> asset_handler::take_early_build(const filepath& project) {
    for (auto begun = early_builds.begin(); begun != early_builds.end(); ++begun) {
      std::error_code failed;
      if (std::filesystem::equivalent(begun->first, project, failed)) {
        ref<job> build = std::move(begun->second);
        early_builds.erase(begun);
        return build;
      }
    }
    return nullptr;
  }

  void asset_handler::change_roots(std::span<const filepath> roots) {
    PROFILE_SECTION("asset_handler::change_roots");
    ostd::vector<natural_t> reached_before;
    reached_before.reserve(snapshot.nodes.size());
    for (const dependency_snapshot::node& n : snapshot.nodes) {
      reached_before.push_back(n.stable_id);
    }

    serialization::drop_kept_scene_documents();
    snapshot = resolver.resolve(roots);
    /// as a file that was deleted goes. one that is still loading goes when it has loaded
    for (const natural_t stable : reached_before) {
      if (snapshot.find(stable) != nullptr) {
        continue;
      }
      if (const natural_t id = runtime_id(stable); id != 0) {
        unload_asset(id);
        runtime_by_stable.erase(stable);
      }
    }
    execute_plan();
  }

  void asset_handler::re_resolve(const filepath& changed) {
    PROFILE_SECTION("asset_handler::re_resolve");
    serialization::drop_kept_scene_documents();
    const resolve_delta delta = resolver.re_resolve(snapshot, changed);
    if (delta.empty()) {
      return;
    }
    CORE_LOG_DEBUG("asset delta for '{}': {}", changed.string(), delta.to_string());

    for (const natural_t dead : delta.removed) {
      if (const natural_t id = runtime_id(dead); id != 0) {
        unload_asset(id);
        runtime_by_stable.erase(dead);
      }
    }

    for (const natural_t stable : delta.modified) {
      needs_refresh.insert(stable);
    }
    for (const natural_t stable : delta.affected_parents) {
      needs_refresh.insert(stable);
    }

    execute_plan();
  }

  void asset_handler::cancel_plan() {
    PROFILE_SECTION("asset_handler::cancel_plan");
    /// a slot that is not pending never dispatches its parents, so nothing resolves a
    ///  virtual path once the project mount is gone. the snapshot stays: unload handlers
    ///  still ask in_snapshot during teardown
    plan.pending.assign(plan.pending.size(), false);
  }

  natural_t asset_handler::load_asset(const filepath& file_path, load_completion_callback on_complete) {
    PROFILE_SECTION("asset_handler::load_asset");

    std::string extension = file_path.extension().string();
    asset::type asset_type = asset::get_type_from_extension(extension);
    std::string name = file_path.filename().string();
    if (asset_type == asset::type::EMPTY) {
      if (extension == ".omat" || extension == ".toml") {
        /// what a material and a pipeline once were
        CORE_LOG_ERROR("'{}' is an asset written as TOML, which is no longer read: a material or a pipeline is a file of declarations (.oass)", file_path.string());
      } else {
        CORE_LOG_ERROR("Unsupported asset file extension: {}", extension);
      }
      return 0;
    }

    /// whether it is held already is asked before the file is read or looked for on the
    ///  disk: a scene asks for the same few files once an object
    auto absolute_path = std::filesystem::absolute(file_path);
    natural_t hash = FNV(absolute_path.string());
    if (const auto hint = id_by_path_hash.find(hash); hint != id_by_path_hash.end()) {
      if (const auto held = loaded_assets.find(hint->second); held != loaded_assets.end() && held->second.path_hash == hash) {
        return held->second.id;
      }
      if (const auto loading = asset_pipelines.find(hint->second); loading != asset_pipelines.end() && loading->second.loading_asset.path_hash == hash) {
        if (on_complete != nullptr) {
          CORE_LOG_WARN("Asset '{}' is already loading (ID: {}); completion callback dropped", file_path.string(), hint->second);
        }
        return hint->second;
      }
    }
    if (auto itr = std::ranges::find_if(loaded_assets, [hash](const auto& pair) { return pair.second.path_hash == hash; }); itr != loaded_assets.end()) {
      id_by_path_hash[hash] = itr->second.id;
      return itr->second.id;
    }
    /// a plan-dispatched load and a direct load (scene instantiation resolving the same
    //  model) can race; a second pipeline for the same file would double-load the payload
    if (auto itr = std::ranges::find_if(asset_pipelines, [hash](const auto& pair) { return pair.second.loading_asset.path_hash == hash; }); itr != asset_pipelines.end()) {
      if (on_complete != nullptr) {
        CORE_LOG_WARN("Asset '{}' is already loading (ID: {}); completion callback dropped", file_path.string(), itr->second.loading_asset.id);
      }
      return itr->second.loading_asset.id;
    }

    if (asset_type == asset::ASSET_DECLARATION) {
      /// a file of declarations is what it declares
      asset_type = asset::get_type_from_declaration(file_path);
      if (asset_type == asset::type::EMPTY) {
        CORE_LOG_ERROR("Failed to determine asset type from declaration file: {}", file_path.string());
        return 0;
      }

      name = asset::get_name_from_declaration(file_path);
    }

    bool exists = std::filesystem::exists(file_path);
    if (!exists) {
      CORE_LOG_ERROR("Asset file does not exist: {}", file_path.string());
      return 0;
    }

    natural_t asset_id = get_next_asset_id();
    id_by_path_hash[hash] = asset_id;
    auto [it, success] = asset_pipelines.insert_or_assign(asset_id, pipeline_context{
                                                                      .pipeline = asset_pipeline::get_asset_pipeline(&events, this, asset_type),
                                                                      .loading_asset = asset{
                                                                        .asset_type = asset_type,
                                                                        .id = asset_id,
                                                                        .stable_id = stable_id_for(virtualize(absolute_path)),
                                                                        .path_hash = hash,
                                                                        .load_path = file_path,
                                                                        // clang-format off
                                                                        .virtual_path = std::format("{}{}{}/{}", default_mount, file_system::kPathSeparator, 
                                                                                                      asset::get_filesystem_directory(asset_type), name),
                                                                        // clang-format on
                                                                        .absolute_path = std::filesystem::absolute(absolute_path),
                                                                      },
                                                                      .on_complete = on_complete,
                                                                    });
    OTHER_ASSERT(it != asset_pipelines.end(), "Failed to insert asset into loading assets list");

    auto [state_it, state_inserted] = asset_states.emplace(asset_id, asset_state_machine{});
    ++table_changes;
    OTHER_ASSERT(state_inserted, "Failed to insert asset state machine for asset ID: {}", asset_id);
    CORE_LOG_DEBUG("Beginning load for asset ID: {} (Type: {}, Path: {})", asset_id, asset_type, file_path.string());

    runtime_by_stable[it->second.loading_asset.stable_id] = asset_id;
    begin_load(it, state_it);

    return asset_id;
  }

  natural_t asset_handler::load_asset(const std::string_view engine_path, load_completion_callback on_complete) {
    PROFILE_SECTION("asset_handler::load_asset");
    auto* fs = subsystem<file_system>::get();
    if (fs == nullptr) {
      CORE_LOG_ERROR("File system subsystem not available for engine path: {}", engine_path);
      return 0;
    }

    if (!fs->file_exists(engine_path)) {
      CORE_LOG_ERROR("Asset not found in file system: {}", engine_path);
      return 0;
    }

    auto file = fs->open(engine_path);
    if (file == nullptr) {
      CORE_LOG_ERROR("Failed to open file from file system: {}", engine_path);
      return 0;
    }

    return load_asset(file->absolute_path(), std::move(on_complete));
  }

  namespace {

    /// the mesh made again takes the first one's place in the renderer: an unload and a
    ///  load would leave what is drawn with it without one for the frames between
    bool renew_model_source(natural_t path_hash, model_data&& data) {
      renderer_backend* renderer = subsystem<renderer_backend>::get();
      if (renderer == nullptr || !data.valid()) {
        CORE_LOG_ERROR("Mesh '{}' is not made again: {}.", data.name, renderer == nullptr ? "there is no renderer to hold it" : "it has no triangles");
        return false;
      }
      ref<model_source> made = make_ref<model_source>(std::move(data));
      renderer->upload_model(*made);
      renderer->replace_model_source(path_hash, std::move(made));
      return true;
    }

  }  // namespace

  natural_t asset_handler::add_model_source_asset(const std::string& name, const std::span<const vertex> vertices, const std::span<const index> indices, const std::span<const mesh_part> parts) {
    PROFILE_SECTION("asset_handler::add_model_source_asset");
    CORE_LOG_DEBUG("Adding model source asset with name: {} (vertex count: {}, index count: {}, parts: {})", name, vertices.size(), indices.size(), parts.size());
    const natural_t stable = stable_id_for(std::format("mem:{}/{}", asset::get_filesystem_directory(asset::type::MODEL_SOURCE), name));
    const natural_t held = runtime_id(stable);

    /// a mesh's name is its asset, and a script makes its mesh again each time its scene is
    ///  played. a second asset would have the first one's path, which the renderer keeps it by
    if (const auto loaded = loaded_assets.find(held); loaded != loaded_assets.end()) {
      return renew_model_source(loaded->second.path_hash, build(name, vertices, indices, parts)) ? held : 0;
    }

    if (asset_loading(held) && get_asset_state(held) != asset_state::UNLOADING) {
      replacements.insert_or_assign(held, asset_pipeline::get_model_source_pipeline(&events, this, name, vertices, indices, parts));
      return held;
    }
    return add_memory_asset(asset::type::MODEL_SOURCE, stable, name, asset_pipeline::get_model_source_pipeline(&events, this, name, vertices, indices, parts));
  }

  natural_t asset_handler::add_texture_asset(const std::string& name, const glm::ivec2& size, const std::span<const uint8_t> pixels, const texture_importer::texture_settings& settings) {
    PROFILE_SECTION("asset_handler::add_texture_asset");
    if (name.empty() || size.x <= 0 || size.y <= 0 || pixels.size() != static_cast<size_t>(size.x) * static_cast<size_t>(size.y) * 4) {
      CORE_LOG_ERROR("Texture '{}' is not made: {} bytes were given for {} by {} pixels of 4 bytes each.", name, pixels.size(), size.x, size.y);
      return 0;
    }
    const natural_t stable = stable_id_for(std::format("mem:{}/{}", asset::get_filesystem_directory(asset::type::TEXTURE), name));
    const natural_t held = runtime_id(stable);

    /// loaded: changed where it is. an unload would leave what is drawn with it without one
    if (const auto loaded = loaded_assets.find(held); loaded != loaded_assets.end()) {
      return texture_importer::renew_texture_data(loaded->second.path_hash, name, size, pixels, settings) ? held : 0;
    }

    if (asset_loading(held) && get_asset_state(held) != asset_state::UNLOADING) {
      replacements.insert_or_assign(held, asset_pipeline::get_texture_pipeline(&events, this, size, pixels, settings));
      return held;
    }
    return add_memory_asset(asset::type::TEXTURE, stable, name, asset_pipeline::get_texture_pipeline(&events, this, size, pixels, settings));
  }

  natural_t asset_handler::add_material_asset(const std::string& name, material mat) {
    PROFILE_SECTION("asset_handler::add_material_asset");
    renderer_backend* renderer = subsystem<renderer_backend>::get();
    if (name.empty() || renderer == nullptr) {
      CORE_LOG_ERROR("Material '{}' is not made: {}.", name, name.empty() ? "it has no name" : "there is no renderer to hold it");
      return 0;
    }
    const natural_t stable = stable_id_for(std::format("mem:{}/{}", asset::get_filesystem_directory(asset::type::MATERIAL), name));

    /// only values, and nothing to wait for: the renderer has it before the asset is loaded
    mat.name = name;
    renderer->update_material(FNV(memory_asset_path(asset::type::MATERIAL, name)), std::move(mat));
    if (const natural_t held = runtime_id(stable); asset_loaded(held) || (asset_loading(held) && get_asset_state(held) != asset_state::UNLOADING)) {
      return held;
    }
    return add_memory_asset(asset::type::MATERIAL, stable, name, asset_pipeline::get_asset_pipeline(&events, this, asset::type::MATERIAL));
  }

  natural_t asset_handler::add_audio_asset(const std::string& name, audio_clip&& clip) {
    PROFILE_SECTION("asset_handler::add_audio_asset");
    /// more than any sound file has; a wrong number of channels is a mistake, not a sound
    constexpr uint32_t kMostChannels = 8;
    if (subsystem<audio_environment>::inert) {
      CORE_LOG_WARN("Sound '{}' is not made: no audio runs here to hold it.", name);
      return 0;
    }
    if (name.empty() || clip.channels == 0 || clip.channels > kMostChannels || clip.sample_rate == 0 || clip.frames == 0 || clip.pcm.size() != clip.frames * clip.channels) {
      CORE_LOG_ERROR("Sound '{}' is not made: {} samples were given for {} frames of {} channels at {} Hz.", name, clip.pcm.size(), clip.frames, clip.channels, clip.sample_rate);
      return 0;
    }
    audio_environment* audio = subsystem<audio_environment>::get();
    OTHER_ASSERT(audio != nullptr, "Audio environment subsystem is not available in add_audio_asset");
    clip.seconds = static_cast<float>(clip.frames) / static_cast<float>(clip.sample_rate);
    clip.streamed = false;
    const natural_t stable = stable_id_for(std::format("mem:{}/{}", asset::get_filesystem_directory(asset::type::AUDIO), name));
    const natural_t hash = FNV(memory_asset_path(asset::type::AUDIO, name));

    /// only samples, and nothing to wait for: the audio has it before the asset is loaded.
    ///  the one before is taken out first, and its voices with it
    if (audio->get_clip(hash) != nullptr) {
      audio->stop_voices_on(hash);
      audio->remove_clip(hash);
    }
    audio->add_clip(hash, std::move(clip));
    if (const natural_t held = runtime_id(stable); asset_loaded(held) || (asset_loading(held) && get_asset_state(held) != asset_state::UNLOADING)) {
      return held;
    }
    return add_memory_asset(asset::type::AUDIO, stable, name, asset_pipeline::get_asset_pipeline(&events, this, asset::type::AUDIO));
  }

  natural_t asset_handler::add_animation_asset(const std::string& name, animation_clip&& clip) {
    PROFILE_SECTION("asset_handler::add_animation_asset");
    renderer_backend* renderer = subsystem<renderer_backend>::inert ? nullptr : subsystem<renderer_backend>::get();
    if (name.empty() || renderer == nullptr || clip.joint_tracks.empty()) {
      const std::string_view why = name.empty() ? "it has no name" : (renderer == nullptr ? "there is no renderer to hold it" : "it has no keys");
      CORE_LOG_ERROR("Animation clip '{}' is not made: {}.", name, why);
      return 0;
    }
    const natural_t stable = stable_id_for(std::format("mem:{}/{}", asset::get_filesystem_directory(asset::type::ANIMATION), name));

    /// only keys, and nothing to wait for: the renderer has it before the asset is loaded
    clip.name = name;
    renderer->replace_animation(FNV(memory_asset_path(asset::type::ANIMATION, name)), std::move(clip));
    if (const natural_t held = runtime_id(stable); asset_loaded(held) || (asset_loading(held) && get_asset_state(held) != asset_state::UNLOADING)) {
      return held;
    }
    return add_memory_asset(asset::type::ANIMATION, stable, name, asset_pipeline::get_asset_pipeline(&events, this, asset::type::ANIMATION));
  }

  std::string asset_handler::memory_asset_path(asset::type kind, const std::string_view name) const {
    return std::format("{}{}{}/{}{}", default_mount, file_system::kPathSeparator, asset::get_filesystem_directory(kind), name, asset::memory_path_ending(kind));
  }

  bool asset_handler::update_texture_asset(natural_t asset_id, const glm::ivec4& rect, const std::span<const uint8_t> pixels) {
    PROFILE_SECTION("asset_handler::update_texture_asset");
    const auto loaded = loaded_assets.find(asset_id);
    if (loaded == loaded_assets.end()) {
      return false;
    }

    if (loaded->second.asset_type != asset::type::TEXTURE || !loaded->second.load_path.empty()) {
      CORE_LOG_ERROR("Asset ID {} is not a texture a script made: its pixels are not changed.", asset_id);
      return false;
    }

    if (rect.z <= 0 || rect.w <= 0 || pixels.size() != static_cast<size_t>(rect.z) * static_cast<size_t>(rect.w) * 4) {
      CORE_LOG_ERROR("Texture asset ID {} is not changed: {} bytes were given for {} by {} pixels of 4 bytes each.", asset_id, pixels.size(), rect.z, rect.w);
      return false;
    }
    return subsystem<renderer_backend>::get()->update_texture(loaded->second.path_hash, rect, pixels);
  }

  natural_t asset_handler::add_memory_asset(asset::type kind, natural_t stable, const std::string& name, scope<asset_pipeline> pipeline) {
    PROFILE_SECTION("asset_handler::add_memory_asset");
    const natural_t id = get_next_asset_id();
    /// its hash is of its path, and is known before its load has run: a material names a texture by it
    const std::string path = memory_asset_path(kind, name);

    auto [it, inserted] = asset_pipelines.emplace(id, pipeline_context{
                                                        .pipeline = std::move(pipeline),
                                                        .loading_asset = {
                                                          .asset_type = kind,
                                                          .id = id,
                                                          .stable_id = stable,
                                                          .path_hash = FNV(path),
                                                          .load_path = filepath{},
                                                          .virtual_path = path,
                                                          .absolute_path = filepath{},
                                                        },
                                                      });
    OTHER_ASSERT(inserted, "Failed to insert asset into loading assets list");

    auto [state_it, state_inserted] = asset_states.emplace(id, asset_state_machine{});
    ++table_changes;
    OTHER_ASSERT(state_inserted, "Failed to insert asset state machine for asset ID: {}", id);
    CORE_LOG_DEBUG("Beginning the load of an asset made in memory, asset ID: {} (Name: {})", id, name);

    runtime_by_stable[stable] = id;
    begin_load(it, state_it);

    return id;
  }

  natural_t asset_handler::add_scene_asset(scene* scene_ptr, opt<filepath> scene_path) {
    OTHER_ASSERT(scene_ptr != nullptr, "Scene pointer is null");
    PROFILE_SECTION("asset_handler::add_scene_asset");
    CORE_LOG_DEBUG("Adding scene asset with name: {} (scene pointer: {})", scene_path.has_value() ? scene_path->string() : "<no path>", static_cast<void*>(scene_ptr));
    natural_t scene_id = get_next_asset_id();

    filepath p = scene_path.value_or(filepath{});
    filepath absolute_path = std::filesystem::absolute(p);
    std::string name = p.filename().stem().string();
    if (name.empty()) {
      name = std::format("scene_{}", scene_id);
    }

    asset_pipelines.emplace(scene_id, pipeline_context{
                                        .pipeline = asset_pipeline::get_scene_pipeline(&events, this, scene_ptr),
                                        .loading_asset = {
                                          .asset_type = asset::type::SCENE,
                                          .id = scene_id,
                                          .stable_id = stable_id_for(std::format("mem:{}/{}", asset::get_filesystem_directory(asset::type::SCENE), name)),
                                          // loading an existing scene: 0 tells the pipeline to set scene's
                                          // asset id, so the scene can be found when load finishes
                                          .path_hash = 0,
                                          .load_path = p,
                                          .virtual_path = std::format("{}{}{}/{}", default_mount, file_system::kPathSeparator, asset::get_filesystem_directory(asset::type::SCENE), name + ".scene"),
                                          .absolute_path = absolute_path,
                                        },
                                      });
    auto it = asset_pipelines.find(scene_id);
    OTHER_ASSERT(it != asset_pipelines.end(), "Failed to insert scene asset into loading assets list");

    auto [state_it, state_inserted] = asset_states.emplace(scene_id, asset_state_machine{});
    ++table_changes;
    OTHER_ASSERT(state_inserted, "Failed to insert asset state machine for scene asset ID: {}", scene_id);
    CORE_LOG_DEBUG("Beginning add_scene_asset for asset ID: {} (Name: {})", scene_id, it->second.loading_asset.virtual_path.string());

    runtime_by_stable[it->second.loading_asset.stable_id] = scene_id;
    begin_load(it, state_it);

    return scene_id;
  }

  natural_t asset_handler::add_rendering_pipeline_asset(const std::string_view name, const pipeline_definition& definition) {
    PROFILE_SECTION("asset_handler::add_rendering_pipeline_asset");
    CORE_LOG_DEBUG("Adding rendering pipeline asset with name: {}", name);
    natural_t pl_id = get_next_asset_id();

    std::string pl_name = std::string{ name };
    auto [it, inserted] = asset_pipelines.emplace(pl_id, pipeline_context{
                                                           .pipeline = asset_pipeline::get_rendering_pipeline_pipeline(&events, this, definition),
                                                           .loading_asset = {
                                                             .asset_type = asset::type::RENDERING_PIPELINE,
                                                             .id = pl_id,
                                                             .stable_id = stable_id_for(std::format("mem:{}/{}", asset::get_filesystem_directory(asset::type::RENDERING_PIPELINE), pl_name)),
                                                             .path_hash = 0,
                                                             .load_path = filepath{},
                                                             .virtual_path = std::format("{}{}{}/{}", default_mount, file_system::kPathSeparator, asset::get_filesystem_directory(asset::type::RENDERING_PIPELINE), pl_name + ".orpl"),
                                                             .absolute_path = filepath{},
                                                           },
                                                         });
    OTHER_ASSERT(it != asset_pipelines.end(), "Failed to insert asset into loading assets list");

    auto [state_it, state_inserted] = asset_states.emplace(pl_id, asset_state_machine{});
    ++table_changes;
    OTHER_ASSERT(state_inserted, "Failed to insert asset state machine for rendering pipeline asset ID: {}", pl_id);
    CORE_LOG_DEBUG("Beginning add_rendering_pipeline_asset for asset ID: {} (Name: {})", pl_id, it->second.loading_asset.virtual_path.string());

    runtime_by_stable[it->second.loading_asset.stable_id] = pl_id;
    begin_load(it, state_it);
    return pl_id;
  }

  void asset_handler::unload_asset(natural_t asset_id) {
    PROFILE_SECTION("asset_handler::unload_asset");
    if (was_unloaded(asset_id)) {
      return;
    }
    auto state_itr = asset_states.find(asset_id);
    if (state_itr == asset_states.end()) {
      CORE_LOG_ERROR("Asset state machine not found for asset ID: {}", asset_id);
      return;
    }

    if (state_itr->second.get_current_state() == asset_state::UNLOADING) {
      CORE_LOG_DEBUG("Asset ID {} is already unloading. Ignoring duplicate unload request.", asset_id);
      return;
    }

    if (state_itr->second.get_current_state() == asset_state::LOADING) {
      pending_unloads.push(asset_id);
      return;
    }
    CORE_LOG_DEBUG("Unloading asset ID: {}", asset_id);

    state_itr->second.handle_event(asset_event::UNLOAD_REQUESTED);

    auto it = loaded_assets.find(asset_id);
    OTHER_ASSERT(it != loaded_assets.end(), "Asset not found in loaded assets map for asset ID: {}", asset_id);

    asset::type asset_type = it->second.asset_type;
    auto [pl_itr, inserted] = asset_pipelines.emplace(asset_id, pipeline_context{
                                                                  .pipeline = asset_pipeline::get_asset_pipeline(&events, this, asset_type),
                                                                  /// create a copy here? or should this be a pointer?
                                                                  .loading_asset = std::move(it->second),
                                                                });
    OTHER_ASSERT(inserted, "Failed to insert asset into loading assets list");

    loaded_assets.erase(it);
    ++table_changes;
    pl_itr->second.pipeline->start_unload(
      jobs, &pl_itr->second.loading_asset,
      std::bind_front(&asset_handler::notify_asset_unload_complete, this),
      std::bind_front(&asset_handler::notify_asset_unload_failed, this));
  }

  natural_t asset_handler::hold_asset(const filepath& file_path, asset::type kind, std::string* why, bool by_script) {
    PROFILE_SECTION("asset_handler::hold_asset");
    const auto refused = [why](std::string said) -> natural_t {
      if (why != nullptr) {
        *why = std::move(said);
      }
      return 0;
    };

    std::error_code ec;
    if (!std::filesystem::is_regular_file(file_path, ec)) {
      return refused(std::format("there is no file '{}'", file_path.generic_string()));
    }
    const asset::type file_kind = asset::get_type_of_file(file_path);
    if (file_kind != kind) {
      return refused(std::format("'{}' is {} and was asked for as {}", file_path.generic_string(), asset::kind_with_article(file_kind), asset::kind_with_article(kind)));
    }

    const bool was_known = find_asset_by_path(file_path) != nullptr;
    const natural_t id = load_asset(file_path);
    if (id == 0) {
      return refused(std::format("'{}' could not be loaded", file_path.generic_string()));
    }

    /// let go and held again before it went: it is the hold's to end as it was
    const bool was_released = std::erase(released, id) != 0;
    script_hold& held = holds[id];
    if (held.count == 0) {
      held.began_load = !was_known || was_released;
    }
    ++held.count;
    if (!by_script) {
      ++held.not_script;
    } else if (play_holds) {
      ++held.in_play;
    }
    return id;
  }

  bool asset_handler::release_hold(natural_t asset_id, bool by_script) {
    PROFILE_SECTION("asset_handler::release_hold");
    const auto found = holds.find(asset_id);
    /// a script lets go only what a script took, and an asset only what an asset took
    if (found == holds.end() || (by_script ? found->second.count == found->second.not_script : found->second.not_script == 0)) {
      return false;
    }
    script_hold& held = found->second;
    --held.count;
    if (!by_script) {
      --held.not_script;
    }
    held.in_play = std::min(held.in_play, held.count - held.not_script);
    if (held.count != 0) {
      return true;
    }

    const bool began_load = held.began_load;
    holds.erase(found);
    if (began_load) {
      released.push_back(asset_id);
      sweep_released();
    }
    return true;
  }

  size_t asset_handler::holds_on(natural_t asset_id) const {
    const auto found = holds.find(asset_id);
    return found != holds.end() ? found->second.count : 0;
  }

  void asset_handler::begin_play_holds() {
    play_holds = true;
  }

  ostd::vector<natural_t> asset_handler::drop_play_holds() {
    PROFILE_SECTION("asset_handler::drop_play_holds");
    play_holds = false;
    ostd::vector<natural_t> dropped;
    for (const auto& [id, held] : holds) {
      if (held.in_play != 0) {
        dropped.push_back(id);
      }
    }
    for (const natural_t id : dropped) {
      script_hold& held = holds.at(id);
      const uint32_t of_the_play = held.in_play;
      held.in_play = 0;
      for (uint32_t left = of_the_play; left > 0; --left) {
        release_hold(id);
      }
    }
    return dropped;
  }

  void asset_handler::sweep_released() {
    if (released.empty()) {
      return;
    }
    PROFILE_SECTION("asset_handler::sweep_released");
    for (size_t i = 0; i < released.size();) {
      const natural_t id = released[i];
      const asset* loaded = get_loaded_asset(id);
      const bool gone = loaded == nullptr && !asset_loading(id);
      /// a root's files reach it now: it is the plan's to keep and to unload
      const bool reached = loaded != nullptr && in_snapshot(loaded->stable_id);
      if (gone || reached) {
        released.erase(released.begin() + static_cast<ptrdiff_t>(i));
        continue;
      }
      if (still_named != nullptr && still_named(id)) {
        ++i;
        continue;
      }
      released.erase(released.begin() + static_cast<ptrdiff_t>(i));
      /// one still loading is unloaded when its load has settled
      unload_asset(id);
    }
  }

  void asset_handler::reload_asset(natural_t asset_id) {
    PROFILE_SECTION("asset_handler::reload_asset");
    if (!asset_loaded(asset_id)) {
      CORE_LOG_WARN("Asset ID {} is not currently loaded. Cannot reload asset that is not loaded.", asset_id);
      return;
    }
    refresh_asset(asset_id, nullptr);
  }

  void asset_handler::refresh_asset(natural_t asset_id, scope<asset_pipeline> pipeline) {
    PROFILE_SECTION("asset_handler::refresh_asset");
    auto state_it = asset_states.find(asset_id);
    if (state_it == asset_states.end()) {
      CORE_LOG_ERROR("Asset state machine not found for asset ID: {}", asset_id);
      return;
    }
    OTHER_ASSERT(state_it->second.get_current_state() == asset_state::LOADED, "Asset ID {} is not loaded, cannot refresh", asset_id);

    asset asset_to_reload;
    {
      auto it = loaded_assets.find(asset_id);
      OTHER_ASSERT(it != loaded_assets.end(), "Asset not found in loaded assets map for asset ID: {}", asset_id);
      asset_to_reload = std::move(it->second);
      loaded_assets.erase(it);
      ++table_changes;
    }

    if (pipeline == nullptr) {
      pipeline = asset_pipeline::get_asset_pipeline(&events, this, asset_to_reload.asset_type);
    }
    auto [pl_itr, inserted] = asset_pipelines.emplace(asset_id, pipeline_context{
                                                                  .pipeline = std::move(pipeline),
                                                                  .loading_asset = std::move(asset_to_reload),
                                                                });
    OTHER_ASSERT(inserted, "Failed to insert asset into loading assets list");

    state_it->second.handle_event(asset_event::REFRESH_REQUESTED, &pl_itr->second.loading_asset);

    pl_itr->second.pipeline->start_unload(
      jobs, &pl_itr->second.loading_asset,
      std::bind_front(&asset_handler::notify_asset_unload_complete, this),
      std::bind_front(&asset_handler::notify_asset_unload_failed, this));
  }

  void asset_handler::begin_replacements() {
    if (replacements.empty()) {
      return;
    }
    PROFILE_SECTION("asset_handler::begin_replacements");
    for (auto it = replacements.begin(); it != replacements.end();) {
      const natural_t id = it->first;
      if (const auto loaded = loaded_assets.find(id); loaded != loaded_assets.end()) {
        scope<asset_pipeline> pipeline = std::move(it->second);
        it = replacements.erase(it);
        if (loaded->second.asset_type == asset::type::TEXTURE) {
          /// changed where it is: an unload would leave what is drawn with it without one
          const texture_pipeline& made = static_cast<const texture_pipeline&>(*pipeline);
          texture_importer::renew_texture_data(loaded->second.path_hash, loaded->second.virtual_path.stem().string(), made.data, made.settings);
        } else if (loaded->second.asset_type == asset::type::MODEL_SOURCE && loaded->second.load_path.empty()) {
          /// a mesh a script made: as a texture, it is never away
          renew_model_source(loaded->second.path_hash, std::move(static_cast<model_source_pipeline&>(*pipeline).data));
        } else {
          refresh_asset(id, std::move(pipeline));
        }
        continue;
      }

      /// the one held is still on its way to loaded
      if (asset_loading(id) && get_asset_state(id) != asset_state::UNLOADING) {
        ++it;
        continue;
      }

      if (!remove_after_unload) {
        CORE_LOG_ERROR("What was made again for asset ID {} is not kept: the asset it was to take the place of did not load, or was unloaded.", id);
      }
      it = replacements.erase(it);
    }
  }

  bool asset_handler::load_failed(const filepath& path) const {
    return std::ranges::contains(failed_loads, FNV(std::filesystem::absolute(path).string()), &failed_load::path_hash);
  }

  void asset_handler::forget_failed_loads() {
    if (failed_loads.empty()) {
      return;
    }
    failed_loads.clear();
    ++table_changes;
  }

  bool asset_handler::load_again(const filepath& path) {
    PROFILE_SECTION("asset_handler::load_again");
    const natural_t path_hash = FNV(std::filesystem::absolute(path).string());
    if (const natural_t id = get_asset_id_by_path_hash(path_hash); id != 0) {
      const auto held = loaded_assets.find(id);
      if (held == loaded_assets.end()) {
        return false;
      }
      /// what the plan reached is resolved again, so that what it needs follows it
      if (in_snapshot(held->second.stable_id)) {
        re_resolve(filepath{ held->second.load_path });
      } else {
        reload_asset(id);
      }
      return true;
    }

    const auto failed = std::ranges::find(failed_loads, path_hash, &failed_load::path_hash);
    if (failed == failed_loads.end() || failed->kind == asset::type::SCENE) {
      return false;
    }
    /// the plan asks for what it reached again; what a scene or a script asked for by
    ///  itself is asked for here. the same file is never loaded twice over
    const filepath file = failed->path;
    re_resolve(file);
    return get_asset_id_by_path_hash(path_hash) != 0 || load_asset(file) != 0;
  }

  asset* asset_handler::get_asset(natural_t asset_id) {
    PROFILE_SECTION("asset_handler::get_asset");
    if (auto it = loaded_assets.find(asset_id); it != loaded_assets.end()) {
      return &it->second;
    }

    auto it = std::ranges::find_if(asset_pipelines, [asset_id](const auto& a) { return a.second.loading_asset.id == asset_id; });
    if (it != asset_pipelines.end()) {
      return &it->second.loading_asset;
    }

    return nullptr;
  }

  natural_t asset_handler::memory_asset_at(const std::string_view path) {
    const asset* made = get_asset_by_virtual_path(filepath{ path });
    if (made == nullptr || !made->load_path.empty() || get_asset_state(made->id) == asset_state::UNLOADING) {
      return 0;
    }
    return made->id;
  }

  asset* asset_handler::get_asset_by_virtual_path(const filepath& virtual_path) {
    PROFILE_SECTION("asset_handler::get_asset_by_virtual_path");
    if (auto it = std::ranges::find_if(loaded_assets, [&virtual_path](const auto& pair) { return pair.second.virtual_path == virtual_path; }); it != loaded_assets.end()) {
      return &it->second;
    }

    auto it = std::ranges::find_if(asset_pipelines, [&virtual_path](const auto& a) { return a.second.loading_asset.virtual_path == virtual_path; });
    if (it != asset_pipelines.end()) {
      return &it->second.loading_asset;
    }

    return nullptr;
  }

  ostd::vector<asset*> asset_handler::get_assets_of_type(asset::type type) {
    PROFILE_SECTION("asset_handler::get_assets_of_type");
    return loaded_assets |
      std::views::values |
      std::views::filter([type](asset& a) { return a.asset_type == type; }) |
      std::views::transform([](asset& a) { return &a; }) |
      std::ranges::to<ostd::vector<asset*>>();
  }

  std::span<const natural_t> asset_handler::get_all_asset_ids() const {
    return std::span<const natural_t>{ all_assets.begin(), all_assets.end() };
  }

  asset_state asset_handler::get_asset_state(natural_t asset_id) const {
    auto it = asset_states.find(asset_id);
    if (it != asset_states.end()) {
      return it->second.get_current_state();
    }
    return was_unloaded(asset_id) ? asset_state::UNLOADED : asset_state::ERROR_STATE;
  }

  natural_t asset_handler::get_asset_hash(natural_t asset_id) const {
    PROFILE_SECTION_VERBOSE("asset_handler::get_asset_hash");
    if (auto it = loaded_assets.find(asset_id); it != loaded_assets.end()) {
      return it->second.path_hash;
    }
    if (auto it = std::ranges::find_if(asset_pipelines, [asset_id](const auto& a) { return a.second.loading_asset.id == asset_id; }); it != asset_pipelines.end()) {
      if (it->second.loading_asset.id == asset_id) {
        return it->second.loading_asset.path_hash;
      }
    }

    return 0;
  }

  natural_t asset_handler::get_asset_id_from_path(const filepath& path) const {
    return get_asset_id_by_path_hash(FNV(std::filesystem::absolute(path).string()));
  }

  natural_t asset_handler::get_asset_id_by_path_hash(natural_t path_hash) const {
    PROFILE_SECTION("asset_handler::get_asset_id_by_path_hash");
    for (const auto& [id, a] : loaded_assets) {
      if (a.path_hash == path_hash) {
        return a.id;
      }
    }

    for (const auto& [id, ctx] : asset_pipelines) {
      if (ctx.loading_asset.path_hash == path_hash) {
        return ctx.loading_asset.id;
      }
    }

    return 0;
  }

  opt<filepath> asset_handler::get_local_asset_path(natural_t asset_id) const {
    PROFILE_SECTION("asset_handler::get_local_asset_path");
    if (auto it = loaded_assets.find(asset_id); it != loaded_assets.end()) {
      return it->second.absolute_path;
    }
    if (auto it = std::ranges::find_if(asset_pipelines, [asset_id](const auto& pair) { return pair.second.loading_asset.id == asset_id; }); it != asset_pipelines.end()) {
      return it->second.loading_asset.absolute_path;
    }

    return std::nullopt;
  }

  opt<filepath> asset_handler::get_virtual_asset_path(natural_t asset_id) const {
    PROFILE_SECTION("asset_handler::get_virtual_asset_path");
    if (auto it = loaded_assets.find(asset_id); it != loaded_assets.end()) {
      return it->second.virtual_path;
    }
    if (auto it = std::ranges::find_if(asset_pipelines, [asset_id](const auto& pair) { return pair.second.loading_asset.id == asset_id; }); it != asset_pipelines.end()) {
      return it->second.loading_asset.virtual_path;
    }

    return std::nullopt;
  }

  void asset_handler::begin_load(ostd::map<natural_t, pipeline_context>::iterator pipeline_it, ostd::unordered_map<natural_t, asset_state_machine>::iterator state_it) {
    OTHER_ASSERT(pipeline_it != asset_pipelines.end(), "Invalid pipeline iterator in begin_load");
    OTHER_ASSERT(state_it != asset_states.end(), "Invalid state machine iterator in begin_load");
    PROFILE_SECTION("asset_handler::begin_load");

    asset* loading_asset = &pipeline_it->second.loading_asset;

    /// asked for again: what its last load came to is no longer what is known of it
    if (!failed_loads.empty() && !loading_asset->absolute_path.empty()) {
      const natural_t path_hash = FNV(loading_asset->absolute_path.string());
      if (std::erase_if(failed_loads, [path_hash](const failed_load& failed) -> bool { return failed.path_hash == path_hash; }) > 0) {
        ++table_changes;
      }
    }

    CORE_LOG_TRACE("Executing load operation for asset ID: {}", loading_asset->id);
    state_it->second.handle_event(asset_event::LOAD_REQUESTED, loading_asset);
    pipeline_it->second.pipeline->start_load(
      jobs, &pipeline_it->second.loading_asset,
      std::bind_front(&asset_handler::notify_asset_load_complete, this),
      std::bind_front(&asset_handler::notify_asset_load_failed, this));

    if (std::ranges::find(all_assets, loading_asset->id) == all_assets.end()) {
      all_assets.push_back(loading_asset->id);
    }

    /// begun after the full unload's pass (a material that settles during shutdown asks for
    ///  its texture): nothing else would take it down, and all_assets_unloaded never came true
    if (remove_after_unload) {
      pending_unloads.push(loading_asset->id);
    }
  }

  ostd::unordered_map<natural_t, asset>::iterator asset_handler::begin_unload(natural_t asset_id) {
    PROFILE_SECTION("asset_handler::begin_unload");
    auto state_itr = asset_states.find(asset_id);
    if (state_itr == asset_states.end()) {
      CORE_LOG_ERROR("Asset state machine not found for asset ID: {}", asset_id);
      return loaded_assets.end();
    }

    if (state_itr->second.get_current_state() == asset_state::UNLOADING) {
      CORE_LOG_WARN("Asset ID: {} is already in the process of unloading.", asset_id);
      return loaded_assets.end();
    }

    CORE_LOG_DEBUG("Beginning unload for asset ID: {}", asset_id);
    CORE_LOG_DEBUG(" - asset type being unloaded: {}", get_asset(asset_id)->asset_type);

    state_itr->second.handle_event(asset_event::UNLOAD_REQUESTED);

    auto it = loaded_assets.find(asset_id);
    OTHER_ASSERT(it != loaded_assets.end(), "Asset not found in loaded assets map for asset ID: {}", asset_id);

    asset::type asset_type = it->second.asset_type;
    auto [pl_itr, success] = asset_pipelines.insert_or_assign(asset_id, pipeline_context{
                                                                          .pipeline = asset_pipeline::get_asset_pipeline(&events, this, asset_type),
                                                                          .loading_asset = std::move(it->second),
                                                                        });
    OTHER_ASSERT(pl_itr != asset_pipelines.end(), "Failed to insert asset into loading assets list");

    auto rit = loaded_assets.erase(it);
    ++table_changes;
    pl_itr->second.pipeline->start_unload(
      jobs, &pl_itr->second.loading_asset,
      std::bind_front(&asset_handler::notify_asset_unload_complete, this),
      std::bind_front(&asset_handler::notify_asset_unload_failed, this));
    return rit;
  }

  asset* asset_handler::find_asset_by_path(const filepath& file_path) const {
    PROFILE_SECTION("asset_handler::find_asset_by_path");
    natural_t hash = FNV(std::filesystem::absolute(file_path).string());

    for (const auto& [id, a] : loaded_assets) {
      if (a.path_hash == hash) {
        return const_cast<asset*>(&a);
      }
    }

    for (const auto& [key, ctx] : asset_pipelines) {
      if (ctx.loading_asset.path_hash == hash) {
        return const_cast<asset*>(&ctx.loading_asset);
      }
    }

    return nullptr;
  }

  void asset_handler::notify_asset_load_complete(asset* asset_ptr) {
    OTHER_ASSERT(asset_ptr != nullptr, "Asset pointer is null in load success callback");
    successful_pipelines.push(asset_ptr->id);
  }

  void asset_handler::notify_asset_load_failed(asset* asset_ptr, const std::string_view error_message) {
    OTHER_ASSERT(asset_ptr != nullptr, "Asset pointer is null in load failure callback");
    CORE_LOG_ERROR("Asset load failed for asset ID: {}: {}", asset_ptr->id, error_message);
    failed_pipelines.push(asset_ptr->id);
  }

  void asset_handler::notify_asset_unload_complete(asset* asset_ptr) {
    OTHER_ASSERT(asset_ptr != nullptr, "Asset pointer is null in unload success callback");
    successful_pipelines.push(asset_ptr->id);
  }

  void asset_handler::notify_asset_unload_failed(asset* asset_ptr, const std::string_view error_message) {
    OTHER_ASSERT(asset_ptr != nullptr, "Asset pointer is null in unload failure callback");
    CORE_LOG_ERROR("Asset unload failed for asset ID: {}: {}", asset_ptr->id, error_message);
    failed_pipelines.push(asset_ptr->id);
  }

  void asset_handler::on_asset_loaded(natural_t id) {
    PROFILE_SECTION("asset_handler::on_asset_loaded");
    CORE_LOG_DEBUG("Asset loaded successfully (ID: {})", id);
    auto state_itr = asset_states.find(id);
    OTHER_ASSERT(state_itr != asset_states.end(), "Asset state machine not found for asset ID: {}", id);

    auto prev_state = state_itr->second.get_current_state();
    OTHER_ASSERT(prev_state == asset_state::LOADING, "Asset ID {} completed a load outside LOADING", id);

    auto pending_itr = std::ranges::find_if(asset_pipelines, [id](const auto& a) { return a.second.loading_asset.id == id; });
    OTHER_ASSERT(pending_itr != asset_pipelines.end(), "Loaded asset not found in loading assets");

    auto [itr, success] = loaded_assets.insert({ id, std::move(pending_itr->second.loading_asset) });
    ++table_changes;
    OTHER_ASSERT(success, "Failed to insert loaded asset into loaded assets map");
    if (pending_itr->second.on_complete) {
      pending_itr->second.on_complete(&itr->second);
    }

    pending_itr->second.pipeline = nullptr;
    asset_pipelines.erase(pending_itr);

    register_asset_in_filesystem(&itr->second);
    state_itr->second.handle_event(asset_event::LOAD_COMPLETED);

    on_planned_child_loaded(itr->second.stable_id);
  }

  void asset_handler::on_asset_load_failed(natural_t id) {
    PROFILE_SECTION("asset_handler::on_asset_load_failed");
    CORE_LOG_DEBUG("Asset load failed (ID: {})", id);

    auto state_itr = asset_states.find(id);
    OTHER_ASSERT(state_itr != asset_states.end(), "Asset state machine not found for asset ID: {}", id);

    auto pending_itr = std::ranges::find_if(asset_pipelines, [id](const auto& a) { return a.second.loading_asset.id == id; });
    OTHER_ASSERT(pending_itr != asset_pipelines.end(), "Failed asset not found in loading assets");

    const natural_t stable = pending_itr->second.loading_asset.stable_id;
    const std::string error = pending_itr->second.pipeline->get_last_error();
    CORE_LOG_ERROR("Failed to load asset (ID: {}): {}", id, error);

    /// what is made in memory has no file to be tried again from
    if (const asset& failed = pending_itr->second.loading_asset; !failed.load_path.empty()) {
      const natural_t path_hash = FNV(failed.absolute_path.string());
      std::erase_if(failed_loads, [path_hash](const failed_load& known) -> bool { return known.path_hash == path_hash; });
      failed_loads.push_back({ .path = failed.absolute_path, .kind = failed.asset_type, .reason = error, .path_hash = path_hash });
    }

    pending_itr->second.pipeline = nullptr;
    asset_pipelines.erase(pending_itr);

    state_itr->second.handle_event(asset_event::LOAD_FAILED);
    asset_states.erase(state_itr);
    ++table_changes;

    // fully remove it since error occurred
    auto it = unloaded_assets.find(id);
    if (it != unloaded_assets.end()) {
      unregister_asset_in_filesystem(&it->second);
      unloaded_assets.erase(it);
    }

    runtime_by_stable.erase(stable);
    on_planned_child_failed(stable, error);
  }

  void asset_handler::on_asset_unloaded(natural_t id) {
    PROFILE_SECTION("asset_handler::on_asset_unloaded");
    CORE_LOG_DEBUG("Asset unloaded successfully (ID: {})", id);

    auto state_itr = asset_states.find(id);
    OTHER_ASSERT(state_itr != asset_states.end(), "Asset state machine not found for asset ID: {}", id);

    auto pending_itr = std::ranges::find_if(asset_pipelines, [id](const auto& a) { return a.second.loading_asset.id == id; });
    OTHER_ASSERT(pending_itr != asset_pipelines.end(), "Unloaded asset not found in loading assets");

    auto prev_state = state_itr->second.get_current_state();
    state_itr->second.handle_event(asset_event::UNLOAD_COMPLETED);

    if (prev_state == asset_state::UNLOADING) {
      if (remove_after_unload) {
        auto it = unloaded_assets.insert({ id, std::move(pending_itr->second.loading_asset) });
        OTHER_ASSERT(it.second, "Failed to insert unloaded asset into unloaded assets map");
        unregister_asset_in_filesystem(&it.first->second);

        runtime_by_stable.erase(it.first->second.stable_id);
        asset_states.erase(state_itr);
        ++table_changes;
      } else {
        /// its state record stayed for good, one more for each unload: a scene that was
        ///  left and come back to grew the program without end
        unloaded_ids.insert(std::ranges::lower_bound(unloaded_ids, id), id);
        asset_states.erase(state_itr);
      }

      pending_itr->second.pipeline = nullptr;
      asset_pipelines.erase(pending_itr);
    } else if (prev_state == asset_state::REFRESHING_UNLOAD) {
      // begin load again with the same asset data to refresh it
      begin_load(pending_itr, state_itr);
    } else {
      OTHER_ASSERT(false, "Asset ID {} in unexpected state after successful unload completion", id);
    }
  }

  void asset_handler::on_asset_unload_failed(natural_t id) {
    PROFILE_SECTION("asset_handler::on_asset_unload_failed");
    auto state_itr = asset_states.find(id);
    OTHER_ASSERT(state_itr != asset_states.end(), "Asset state machine not found for asset ID: {}", id);

    auto pending_itr = std::ranges::find_if(asset_pipelines, [id](const auto& a) { return a.second.loading_asset.id == id; });
    OTHER_ASSERT(pending_itr != asset_pipelines.end(), "Failed asset not found in loading assets");

    CORE_LOG_ERROR("Failed to unload asset (ID: {}): {}", id, pending_itr->second.pipeline->get_last_error());

    /// keep the asset alive past the pipeline erase; the iterator is dead after it
    asset failed_asset = std::move(pending_itr->second.loading_asset);
    pending_itr->second.pipeline = nullptr;
    asset_pipelines.erase(pending_itr);

    state_itr->second.handle_event(asset_event::UNLOAD_FAILED);
    asset_states.erase(state_itr);
    ++table_changes;

    // fully remove it since error occurred
    runtime_by_stable.erase(failed_asset.stable_id);
    unregister_asset_in_filesystem(&failed_asset);
    auto it = unloaded_assets.find(id);
    if (it != unloaded_assets.end()) {
      unloaded_assets.erase(it);
    }
  }

  void asset_handler::register_asset_in_filesystem(const asset* asset_ptr) {
    OTHER_ASSERT(asset_ptr != nullptr, "Asset pointer is null in register_asset_in_filesystem");
    PROFILE_SECTION("asset_handler::register_asset_in_filesystem");
    auto* fs = subsystem<file_system>::get();
    if (fs == nullptr) {
      return;
    }
    CORE_LOG_DEBUG("Registering asset in filesystem: {} (ID: {})", asset_ptr->virtual_path.string(), asset_ptr->id);

    /// generated/created assets are full virtual, where as all assets are registered under
    //    a virtual path with it's local path attached to the asset itself
    bool full_virtual_file = asset_ptr->load_path.empty();
    /// assets are first-and-foremost identified by virtual path
    OTHER_ASSERT(!asset_ptr->virtual_path.empty(), "Asset virtual path is empty for asset ID: {}", asset_ptr->id);

    /// assets must have a mount name
    resolved_path resolved = fs->resolve_path(asset_ptr->virtual_path.string());
    OTHER_ASSERT(!resolved.mount_name.empty(), "Failed to resolve mount for asset virtual path: {}", asset_ptr->virtual_path.string());

    CORE_LOG_DEBUG("Resolved path: {}", resolved);

    ref<directory> mount = fs->get_or_create_mount(default_mount);
    OTHER_ASSERT(mount != nullptr, "Failed to get or create mount '{}' for asset: {}", asset_ptr->virtual_path.string(), asset_ptr->id);

    std::string curr_virtual_path = mount->absolute_path().string() + std::string{ file_system::kPathSeparator };
    ref<directory> dir_handle = mount;
    for (const auto& piece : resolved.relative_path_components) {
      OTHER_ASSERT(dir_handle != nullptr, "Directory handle is null after creation or retrieval for piece '{}' in asset virtual path: {}", piece, asset_ptr->virtual_path.string());
      auto next = dir_handle->get_child_directory(piece);
      if (next == nullptr) {
        dir_handle = dir_handle->add_child_directory(piece);
      } else {
        dir_handle = next;
      }
      curr_virtual_path += std::format("/{}/", piece);
    }
    OTHER_ASSERT(dir_handle != nullptr, "Final directory handle is null for asset virtual path: {}", asset_ptr->virtual_path.string());

    file_type type = full_virtual_file ? file_type::VIRTUAL : file_type::LOCAL;
    ref<file_handle> file_handle = nullptr;
    if (type == file_type::LOCAL) {
      OTHER_ASSERT(!asset_ptr->load_path.empty(), "Asset load path is empty for local file registration for asset ID: {}", asset_ptr->id);
      auto file = fs->register_local_file(asset_ptr->load_path);
      OTHER_ASSERT(file != nullptr, "Failed to register local file for asset load path: {}", asset_ptr->load_path.string());
    }

    file_handle = fs->create_asset_virtual_file(asset_ptr->virtual_path.string());
    if (type == file_type::LOCAL) {
      file_handle->set_absolute_path(asset_ptr->absolute_path);
    } else {
      file_handle->set_absolute_path(asset_ptr->virtual_path);
    }
    file_handle->set_virtual_path(asset_ptr->virtual_path.string());

    OTHER_ASSERT(file_handle != nullptr, "Failed to create file handle for asset: {}", asset_ptr->virtual_path.string());
    CORE_LOG_DEBUG("Asset file registered for asset [{}] of type [{}] :\n{}", asset_ptr->id, asset_ptr->asset_type, file_handle->to_string());
    dir_handle->add_file(file_handle);
  }

  void asset_handler::unregister_asset_in_filesystem(const asset* asset_ptr) {
    OTHER_ASSERT(asset_ptr != nullptr, "Asset pointer is null in unregister_asset_in_filesystem");
    PROFILE_SECTION("asset_handler::unregister_asset_in_filesystem");

    auto* fs = subsystem<file_system>::get();
    OTHER_ASSERT(fs != nullptr, "File system subsystem not available in asset handler for unregistering asset from filesystem");

    const filepath& asset_path = asset_ptr->load_path.empty() ? asset_ptr->virtual_path : asset_ptr->load_path;
    OTHER_ASSERT(!asset_path.empty(), "Asset path is empty for asset ID: {}", asset_ptr->id);

    CORE_LOG_DEBUG("Unregistering asset from filesystem: {}", asset_path.string());
    filepath abs_asset_path = std::filesystem::absolute(asset_path);
    std::string asset_path_str = asset_path.string();

    constexpr static std::string_view kAssetMountPrefix = "assets";
    std::string dir = asset_ptr->get_filesystem_directory();

    ref<directory> mount = fs->get_mount(kAssetMountPrefix);
    OTHER_ASSERT(mount != nullptr, "Failed to get mount '{}' for asset: {}", kAssetMountPrefix, asset_path.string());

    ref<directory> dir_handle = mount->get_child_directory(dir);
    if (dir_handle == nullptr) {
      CORE_LOG_WARN("Directory '{}' not found in mount '{}' for asset: {}", dir, kAssetMountPrefix, asset_path.string());
      return;
    }

    dir_handle->remove_file_by_path(asset_path);
  }

  asset_state asset_handler::get_asset_state_by_path_hash(natural_t path_hash) const {
    PROFILE_SECTION("asset_handler::get_asset_state_by_path_hash");
    for (const auto& [id, a] : loaded_assets) {
      if (a.path_hash == path_hash) {
        return get_asset_state(id);
      }
    }

    for (const auto& ctx : asset_pipelines) {
      if (ctx.second.loading_asset.path_hash == path_hash) {
        return get_asset_state(ctx.second.loading_asset.id);
      }
    }

    return asset_state::UNLOADED;
  }

  const asset* asset_handler::get_loaded_asset(natural_t asset_id) const {
    auto it = loaded_assets.find(asset_id);
    if (it != loaded_assets.end()) {
      return &it->second;
    }
    return nullptr;
  }

  ostd::vector<natural_t> asset_handler::get_all_tracked_ids() const {
    PROFILE_SECTION("asset_handler::get_all_tracked_ids");
    ostd::vector<natural_t> ids;
    ids.reserve(loaded_assets.size() + asset_pipelines.size());

    for (const auto& [id, a] : loaded_assets) {
      ids.push_back(id);
    }

    for (const auto& ctx : asset_pipelines) {
      ids.push_back(ctx.second.loading_asset.id);
    }

    return ids;
  }

  asset_handler::pipeline_context* asset_handler::get_asset_pipeline_context(natural_t asset_id) {
    PROFILE_SECTION("asset_handler::get_asset_pipeline_context");
    for (auto& ctx : asset_pipelines) {
      if (ctx.second.loading_asset.id == asset_id) {
        return &ctx.second;
      }
    }
    return nullptr;
  }

  void asset_handler::execute_plan() {
    PROFILE_SECTION("asset_handler::execute_plan");
    plan.remaining_children.assign(snapshot.nodes.size(), 0);
    plan.failed.assign(snapshot.nodes.size(), false);
    plan.pending.assign(snapshot.nodes.size(), false);

    for (const auto& [parent, child] : snapshot.edges) {
      const dependency_snapshot::node& c = snapshot.nodes[child];
      const natural_t cid = runtime_id(c.stable_id);
      if (cid == 0 || !asset_loaded(cid) || needs_refresh.contains(c.stable_id)) {
        ++plan.remaining_children[parent];
        plan.pending[child] = true;
      }
    }

    for (uint32_t slot = 0; slot < snapshot.nodes.size(); ++slot) {
      if (plan.remaining_children[slot] == 0) {
        dispatch_slot(slot);
      }
    }
  }

  void asset_handler::dispatch_slot(uint32_t slot) {
    OTHER_ASSERT(slot < snapshot.nodes.size(), "dispatch_slot out of range: {}", slot);
    PROFILE_SECTION("asset_handler::dispatch_slot");
    if (plan.failed[slot]) {
      return;
    }

    const dependency_snapshot::node& n = snapshot.nodes[slot];
    const natural_t id = runtime_id(n.stable_id);
    if (id != 0 && !asset_loaded(id) && asset_exists(id)) {
      return;
    }

    if (id != 0 && asset_loaded(id)) {
      if (needs_refresh.erase(n.stable_id) > 0) {
        reload_asset(id);
      }
      return;
    }

    load_asset(absolute_of(n.virtual_path));
  }

  void asset_handler::on_planned_child_loaded(natural_t stable_id) {
    PROFILE_SECTION("asset_handler::on_planned_child_loaded");
    if (snapshot.nodes.empty()) {
      return;
    }

    const dependency_snapshot::node* n = snapshot.find(stable_id);
    if (n == nullptr) {
      return;
    }

    const uint32_t slot = detail::slot_of(snapshot, stable_id);
    if (slot >= plan.pending.size() || !plan.pending[slot]) {
      return;
    }
    plan.pending[slot] = false;

    for (const uint32_t parent : snapshot.reverse[slot]) {
      OTHER_ASSERT(plan.remaining_children[parent] > 0, "indegree underflow for '{}'", snapshot.nodes[parent].virtual_path);
      if (--plan.remaining_children[parent] == 0) {
        dispatch_slot(parent);
      }
    }
  }

  void asset_handler::on_planned_child_failed(natural_t stable_id, const std::string_view error_msg) {
    PROFILE_SECTION("asset_handler::on_planned_child_failed");
    if (snapshot.nodes.empty()) {
      return;
    }

    const dependency_snapshot::node* n = snapshot.find(stable_id);
    if (n == nullptr) {
      return;
    }

    /// plan bookkeeping must not be initiator-blind: a failed flat reload of a snapshot
    //  member would otherwise poison a plan that never dispatched it
    const uint32_t slot = detail::slot_of(snapshot, stable_id);
    if (slot >= plan.pending.size() || !plan.pending[slot]) {
      return;
    }
    plan.failed[slot] = true;
    plan.pending[slot] = false;

    ostd::vector<uint32_t> worklist{ slot };
    while (!worklist.empty()) {
      const uint32_t failed_slot = worklist.back();
      worklist.pop_back();
      for (const uint32_t parent : snapshot.reverse[failed_slot]) {
        if (plan.failed[parent]) {
          continue;
        }

        plan.failed[parent] = true;
        const dependency_snapshot::node& p = snapshot.nodes[parent];
        const std::string chain = std::format("{} failed: {}", p.virtual_path, error_msg);
        CORE_LOG_ERROR("{}", chain);

        events.trigger_event(get_asset_event_name(p.type, "asset-load-failed"), runtime_id(p.stable_id));
        worklist.push_back(parent);
      }
    }
  }

}  // namespace other