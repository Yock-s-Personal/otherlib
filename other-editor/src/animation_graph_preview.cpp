/**
 * \file animation_graph_preview.cpp
 **/
#include "animation_graph_preview.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <span>

#include <glm/glm.hpp>

#include "core/logger.hpp"
#include "core/profiler.hpp"
#include "core/subsystem.hpp"
#include "file/path_helpers.hpp"

#include "gpu_resource/texture.hpp"
#include "model/animation_limits.hpp"
#include "model/model_source.hpp"
#include "renderer/renderer.hpp"
#include "renderer/renderer_backend.hpp"

#include "object/animation_component.hpp"
#include "object/render_component.hpp"
#include "scene/scene.hpp"

#include "driver/driver.hpp"
#include "driver/systems/rendering_system.hpp"
#include "scripting/script_assets.hpp"

#include "asset/asset_handler.hpp"
#include "material_preview.hpp"
#include "services/asset_picture.hpp"
#include "services/editor_services.hpp"

namespace other {
  namespace {

    constexpr std::string_view kView = "animation-graph-preview";
    constexpr std::string_view kPipeline = "default-instancing";
    /// where the camera is from the model, which is put to fit a ball of radius 1
    constexpr float kDistance = 3.2f;
    /// a window that asked for the picture within this many frames is showing it
    constexpr uint64_t kAskedWithin = 3;
    /// the most of the clock one frame moves the preview on by: a frame that took long,
    ///  or the first after the window was hidden, does not jump it
    constexpr float kLongestStep = 0.1f;

  }  // namespace

  void animation_graph_preview::pipeline_loaded(driver& host) {
    PROFILE_SECTION("animation_graph_preview::pipeline_loaded");
    if (view_id != 0) {
      return;
    }
    auto& rendering = host.get_kernel().get_core_system<rendering_system>();
    view_id = rendering.register_viewport(kView, { .name = std::string{ kView }, .render_pipeline_name = std::string{ kPipeline }, .cam = &eye });
    if (view_id == 0) {
      return;
    }
    /// it is drawn when asked for here, and never with the scene's views; and it is not
    ///  the game's picture, which the game's UI is laid out for
    rendering.get_viewport(view_id).visible = false;
    rendering.get_viewport(view_id).game_ui = false;
    drawn_into = 0;
  }

  void animation_graph_preview::pipeline_unloaded(driver& host) {
    if (view_id == 0) {
      return;
    }
    host.get_kernel().get_core_system<rendering_system>().remove_viewport(view_id);
    view_id = 0;
    drawn_into = 0;
  }

  void animation_graph_preview::stop(driver& host) {
    pipeline_unloaded(host);
    asset_handler* assets = script_assets::handler();
    release_model(assets);
    release_clips(assets);
  }

  void animation_graph_preview::hold_model(asset_handler& assets, const std::string& model_path) {
    if (held_path == model_path) {
      return;
    }
    release_model(&assets);
    held_path = model_path;
    held_why.clear();
    const asset_path found = find_asset_path(model_path);
    if (!found.found()) {
      held_why = std::format("The model '{}' {}.", model_path, found.problem.empty() ? std::string{ "leads nowhere" } : found.problem);
      return;
    }
    held_model = assets.hold_asset(found.resolved, asset::MODEL_SOURCE, &held_why);
  }

  void animation_graph_preview::release_model(asset_handler* assets) {
    if (held_model != 0 && assets != nullptr) {
      assets->release_hold(held_model);
    }
    held_model = 0;
    held_path.clear();
    held_why.clear();
  }

  void animation_graph_preview::release_clips(asset_handler* assets) {
    for (const auto& [named, id] : held_clips) {
      if (id != 0 && assets != nullptr) {
        assets->release_hold(id);
      }
    }
    held_clips.clear();
    held_for.clear();
  }

  const animation_clip* animation_graph_preview::file_clip(asset_handler& assets, const renderer_backend& backend, const filepath& graph_file, const std::string& from_the_graph) {
    auto found = held_clips.find(from_the_graph);
    if (found == held_clips.end()) {
      const filepath file = (graph_file.parent_path() / from_the_graph).lexically_normal();
      std::string why;
      const natural_t id = assets.hold_asset(file, asset::ANIMATION, &why);
      if (id == 0) {
        CORE_LOG_WARN("[EDITOR] The animation graph's preview has no clip '{}': {}. A state that plays it stays as the model was made.", from_the_graph, why);
      }
      found = held_clips.insert({ from_the_graph, id }).first;
    }
    const natural_t id = found->second;
    return id != 0 && assets.asset_loaded(id) ? backend.get_animation(assets.get_asset_hash(id)) : nullptr;
  }

  bool animation_graph_preview::draw(driver& host, editor_services& editor) {
    graph_preview_state& state = editor.graph_preview;
    animation_graph_editor_service& graphs = editor.animation_graphs;
    ++state.frame;
    const auto now = std::chrono::steady_clock::now();
    const float passed = std::min(std::chrono::duration<float>(now - last).count(), kLongestStep);
    last = now;

    asset_handler* assets = script_assets::handler();
    if (!graphs.is_open() || graphs.file() != held_for) {
      /// what was held was held for another graph's file
      release_clips(assets);
      held_for = graphs.is_open() ? graphs.file() : filepath{};
    }
    if (!graphs.is_open()) {
      release_model(assets);
      state.followed = false;
      state.says.clear();
      state.texture = 0;
      drawn_model = nullptr;
      return false;
    }
    /// nothing is held, moved on or drawn until a window shows the picture
    if (!state.enabled || view_id == 0 || state.asked + kAskedWithin < state.frame) {
      return false;
    }
    const renderer_backend* backend = subsystem<renderer_backend>::get();
    if (backend == nullptr || assets == nullptr) {
      return false;
    }
    auto& rendering = host.get_kernel().get_core_system<rendering_system>();
    viewport& view = rendering.get_viewport(view_id);
    if (view.id != view_id || view.pipeline == nullptr || !view.pipeline->is_valid()) {
      return false;
    }
    view.visible = false;

    PROFILE_SECTION("animation_graph_preview::draw");
    scene* active = editor.current_selection.scene_ptr;
    const auto file_of = [assets](const natural_t asset) -> opt<filepath> {
      return assets->get_local_asset_path(asset);
    };

    const model_source* shown = nullptr;
    std::span<const glm::mat4> bones;
    natural_t material_asset = 0;
    /// whether what is shown is another picture in the next frame
    bool moves = false;

    /// an object of the game that plays, as the game has it
    state.followed = false;
    if (const opt<animation_graph_editor_service::live_graph> live = graphs.live(active, editor.current_selection.objects, file_of); live.has_value()) {
      const render_component* render = active->try_get_component<render_component>(live->object);
      if (render != nullptr && render->obj_model.source != nullptr) {
        shown = render->obj_model.source.raw_ptr();
        bones = render->obj_model.bone_matrices;
        material_asset = render->material_asset_id;
        moves = true;
        state.followed = true;
        state.says = std::format("'{}', as the game has it.", active->get_object(live->object).name);
      }
    }

    /// or the copy played on its own, on the model that was picked for it
    if (shown == nullptr) {
      if (!graphs.preview_model().empty()) {
        hold_model(*assets, graphs.preview_model());
        const ref<model_source> held = held_model != 0 && assets->asset_loaded(held_model) ? backend->get_model_source(assets->get_asset_hash(held_model)) : nullptr;
        if (held == nullptr) {
          /// no picture of what was shown before is left up
          state.says = held_model != 0 ? std::string{ "The model is being loaded." } : held_why;
          state.texture = 0;
          drawn_model = nullptr;
          return false;
        }
        /// the renderer keeps it for as long as the asset is held
        shown = held.raw_ptr();
        state.says.clear();
      } else {
        /// none was picked: the model of the first object of the scene that runs the graph
        release_model(assets);
        if (active != nullptr) {
          active->each_component<animation_component, render_component>([&](const auto& handle, const animation_component& animation, const render_component& render) -> void {
            if (shown != nullptr || animation.graph_asset_id == 0 || render.obj_model.source == nullptr) {
              return;
            }
            const opt<filepath> file = file_of(animation.graph_asset_id);
            if (file.has_value() && graphs.is_file(*file)) {
              shown = render.obj_model.source.raw_ptr();
              material_asset = render.material_asset_id;
              state.says = std::format("The model of '{}', which runs this graph in the scene.", active->get_object(handle.id).name);
            }
          });
        }
        if (shown == nullptr) {
          state.says = "Pick a model to see the graph on.";
          state.texture = 0;
          drawn_model = nullptr;
          return false;
        }
      }

      const skeleton& skel = shown->source_data().skel;
      const graph_player::clip_finder find = [&](const graph_clip& clip) -> const animation_clip* {
        return clip.path.empty() ? shown->find_clip(clip.name) : file_clip(*assets, *backend, graphs.file(), clip.path);
      };
      if (skel.empty()) {
        state.says = "This model has no skeleton, so the graph has nothing to move.";
      } else if (graphs.preview_advance(passed, skel, find, made)) {
        palette.resize(skel.joints.size());
        build_palette(skel, made, std::span<glm::mat4>{ palette.data(), palette.size() });
        bones = palette;
        moves = graphs.preview_playing();
      } else {
        state.says = "The graph has something wrong, so it is not played.";
      }
    }

    const auto& parts = shown->source_data().submeshes;
    if (!shown->uploaded() || parts.empty() || parts.size() > renderer::kMaxDrawCalls) {
      return false;
    }
    /// held, it is drawn again only when what it shows is not what was drawn
    const bool as_drawn = shown == drawn_model && graphs.revision() == drawn_revision && view.texture.id == drawn_into;
    if (!moves && !state.stale && as_drawn) {
      return false;
    }

    const float yaw = glm::radians(state.yaw);
    const float pitch = glm::radians(glm::clamp(state.pitch, -85.f, 85.f));
    eye.look(glm::vec3{ std::cos(pitch) * std::sin(yaw), std::sin(pitch), std::cos(pitch) * std::cos(yaw) } * kDistance, glm::vec3{ 0.f });

    render_data data;
    material_preview::clear_day(data);
    data.primary_camera = &eye;

    /// drawn with what an object of a scene would be: the material it was given, and
    ///  otherwise each part with the one the model came with
    const material* given = nullptr;
    natural_t given_key = 0;
    if (material_asset != 0 && assets->asset_exists(material_asset)) {
      given_key = assets->get_asset_hash(material_asset);
      given = backend->get_material(given_key);
    }
    const ostd::vector<material>& own = shown->imported_materials();
    const glm::mat4 placed = asset_pictures::placement(shown->source_data().bounds);
    for (uint32_t i = 0; i < parts.size(); ++i) {
      const submesh& part = parts[i];
      const mesh_key key = {
        .model_source_handle = shown->get_mesh_handle(),
        .render_state = render_polygon_mode::POLYGON_MODE_FILL,
        .draw_mode = mesh::primitive_type::TRIANGLES,
        .submesh_index = i,
        .material_key = given_key,
      };
      const size_t index = data.num_draw_calls++;
      data.mesh_keys.emplace_back() = key;
      data.draw_calls.emplace_back() = draw_call{
        .mesh_handle = shown->get_mesh_handle(),
        .submesh_index = i,
        .instance_count = 1,
        .vertex_offset = part.base_vertex,
        .vertex_count = part.vert_cnt,
        .index_offset = part.base_idx,
        .index_count = part.idx_cnt,
        .line_thickness = 1.f,
      };
      data.draw_materials.emplace_back() = given != nullptr || part.material_index >= own.size() ? given : &own[part.material_index];
      draw_instance_tints tints = {};
      tints.tints[0] = glm::vec4(1.f);
      data.draw_tints.emplace_back() = tints;
      gpu::model_matrix_buffer matrices = {};
      matrices.model_matrices[0] = placed;
      data.model_buffers.emplace_back() = matrices;
      /// the one pose is in the view's palettes once, and every rigged part's one instance has it
      gpu::bone_range_buffer& moved = data.bone_buffers.emplace_back();
      moved = gpu::bone_range_buffer{};
      if (part.rigged && !bones.empty()) {
        if (data.palettes.empty()) {
          const std::span<const glm::mat4> kept = bones.first(std::min(bones.size(), kMaxBones));
          data.palettes.insert(data.palettes.end(), kept.begin(), kept.end());
        }
        moved.ranges[0] = glm::ivec4{ 0, static_cast<int32_t>(data.palettes.size()), 0, 0 };
      }
      data.mesh_indices.insert({ key, index });
    }

    renderer& draws = host.get_renderer();
    draws.render_view(view, data);

    drawn_into = view.texture.id;
    drawn_model = shown;
    drawn_revision = graphs.revision();
    state.stale = false;
    ++state.draws;
    state.texture = static_cast<natural_t>(draws.get_texture_id(view.texture));
    state.size = draws.get_resource<texture>(view.texture).get_size();
    return true;
  }

}  // namespace other
