/**
 * \file driver/systems/rendering_system.cpp
 **/
#include "driver/systems/rendering_system.hpp"

#include <algorithm>
#include <chrono>

#include <SDL3/SDL_dialog.h>

#include "file/path_helpers.hpp"
#include "math/euler.hpp"

#include "gpu_resource/framebuffer.hpp"
#include "renderer/gpu_structs.hpp"

#include "object/camera_component.hpp"

#include "driver/driver.hpp"
#include "driver/environment_registry.hpp"
#include "driver/systems/asset_system.hpp"
#include "driver/systems/scene_system.hpp"
#include "driver/systems/scripting_system.hpp"
#include "render/default_pass_executor_resolver.hpp"
#include "scripting/game_input.hpp"
#include "scripting/script_pictures.hpp"
#include "ui/field_ui.hpp"
#include "ui/folder_dialog.hpp"
#include "ui/inspector_widgets.hpp"

#include "asset/pipelines/rendering_pipeline_pipeline.hpp"

namespace other {
  namespace detail {

    void file_dialog(SDL_FileDialogType type, SDL_Window* parent, rendering_system::file_dialog_callback_fn callback_fn, void* user_data, uint32_t props) {
      SDL_ShowFileDialogWithProperties(type, callback_fn, user_data, props);
    }

    render_graph::pass_executor make_noop(const pipeline_pass_definition&, render_pipeline*);
    render_graph::pass_executor make_draw_scene(const pipeline_pass_definition&, render_pipeline*);
    render_graph::pass_executor make_draw_scene_transparent(const pipeline_pass_definition&, render_pipeline*);
    render_graph::pass_executor make_draw_scene_transparent_summed(const pipeline_pass_definition&, render_pipeline*);
    render_graph::pass_executor make_draw_scene_own_light(const pipeline_pass_definition&, render_pipeline*);
    render_graph::pass_executor make_fullscreen_quad(const pipeline_pass_definition& def, render_pipeline* pl);
    render_graph::pass_executor make_compute_dispatch(const pipeline_pass_definition& def, render_pipeline* pl);
    render_graph::pass_executor make_window_sized_compute_dispatch(const pipeline_pass_definition& def, render_pipeline* pl);
    render_graph::pass_executor make_voxelize(const pipeline_pass_definition& def, render_pipeline* pl);
    render_graph::pass_executor make_downsample_chain(const pipeline_pass_definition& def, render_pipeline* pl);
    render_graph::pass_executor make_debug_overlay(const pipeline_pass_definition& def, render_pipeline* pl);
    render_graph::pass_executor make_debug_overlay_blit(const pipeline_pass_definition& def, render_pipeline* pl);
    render_graph::pass_executor make_debug_overlay_occluded(const pipeline_pass_definition& def, render_pipeline* pl);
    render_graph::pass_executor make_debug_meshes(const pipeline_pass_definition& def, render_pipeline* pl);
    render_graph::pass_executor make_debug_outlined_meshes(const pipeline_pass_definition& def, render_pipeline* pl);
    render_graph::pass_executor make_scene_overlay(const pipeline_pass_definition& def, render_pipeline* pl);
    render_graph::pass_executor make_scene_grids(const pipeline_pass_definition& def, render_pipeline* pl);
    render_graph::pass_executor make_debug_grids(const pipeline_pass_definition& def, render_pipeline* pl);
    render_graph::pass_executor make_game_ui(const pipeline_pass_definition& def, render_pipeline* pl);
    render_graph::pass_executor make_world_canvases(const pipeline_pass_definition& def, render_pipeline* pl);
    bool draws_a_canvas(const render_data& data, bool things_of_the_world);

    void upload_camera_buffer_per_frame(render_pipeline& r, const render_data& d, resource_handle h);
    void upload_light_buffer_per_frame(render_pipeline& r, const render_data& d, resource_handle h);
    void upload_simulation_environment_buffer_per_frame(render_pipeline& r, const render_data& d, resource_handle h);
    void upload_palette_buffer_per_frame(render_pipeline& r, const render_data& d, resource_handle h);
    void upload_instance_buffer_per_frame(render_pipeline& r, const render_data& d, resource_handle h);
    void upload_instance_before_buffer_per_frame(render_pipeline& r, const render_data& d, resource_handle h);
    void upload_palette_before_buffer_per_frame(render_pipeline& r, const render_data& d, resource_handle h);

    inline void no_op_upload_per_frame(render_pipeline&, const render_data&, resource_handle) {}

  }  // namespace detail

  void rendering_system::initialize(driver_kernel* kernel) {
    PROFILE_SECTION("rendering_system::initialize");
    renderer_ptr = make_scope<renderer>(get_driver().configuration());
    set_render_scale(static_cast<float>(get_driver().get_config_value<double>("rendering.render-scale", 1.0)));
    watch_shaders = get_driver().get_config_value<bool>("filesystem.watch-assets", false);
    shader_watch_interval = get_driver().get_config_value<double>("filesystem.watch-interval-ms", 250.0) / 1000.0;
    renderer_ptr->set_render_scale(wanted_render_scale);
    register_builtin_resource_tags();
    register_builtin_render_executors();
    register_builtin_draw_streams();

    configure_pipelines(kernel);

    driver_ui_ptr = make_scope<driver_ui>(&get_driver());
    driver_ui_ptr->initialize();

    auto open_windows = get_driver().configuration().get_value<ostd::vector<std::string>>("ui.open-windows", ostd::vector<std::string>{});
    for (const auto& window_name : open_windows) {
      value val = window_name;
      sibling<event_driver_system>(*kernel).handle_open_ui_window_event(kernel, val);
    }

    auto& events = *get_driver().get_event_system();

    events.register_event("ls.windows");
    events.add_listener("ls.windows", [this](const value& data) { handle_ls_windows_event(&get_driver().get_kernel(), data); });
    events.register_event("ls.menus");
    events.add_listener("ls.menus", [this](const value& data) { handle_ls_menus_event(&get_driver().get_kernel(), data); });

    events.add_listener("rendering-pipeline.asset-loaded", [this](const value& data) { handle_rendering_pipeline_asset_loaded_event(&get_driver().get_kernel(), data); });
    events.add_listener("rendering-pipeline.asset-unloaded", [this](const value& data) { handle_rendering_pipeline_asset_unloaded_event(&get_driver().get_kernel(), data); });

    register_field_widgets();
    register_component_widgets();
  }

  void rendering_system::late_initialize(driver_kernel* kernel) {
    PROFILE_SECTION("rendering_system::late_initialize");
    auto register_interfaces_in_registry = [this](environment_registry& reg) {
      reg.register_interface<ui_window>(
        [this](scope<ui_window> s, plugin_param_view params) {
          auto name = params.get_or("name", "Unnamed Window");
          return driver_ui_ptr->register_window(name, std::move(s), ui::window_source::PLUGIN);
        },
        [this](natural_t id) { driver_ui_ptr->unregister_window(id); },
        ui_window_args(get_driver().get_event_system().get()),
        interface_cardinality::MULTIPLE  // don't want too many
      );
      reg.register_interface<pass_executor_resolver>(
        [this](scope<pass_executor_resolver> s) {
          renderer_ptr->initialize_pass_resolver(s.get());
          return 0;
        },
        [this](natural_t id) {
          renderer_ptr->initialize_pass_resolver(nullptr);
        },
        no_args(),
        interface_cardinality::SINGLE  //
      );
    };
    register_interfaces_in_registry(kernel->driver_registry());
    register_interfaces_in_registry(kernel->project_registry());
  }

  void rendering_system::on_driver_ready(driver_kernel* kernel) {
    OTHER_ASSERT(renderer_ptr != nullptr, "Renderer is not initialized in rendering system on_driver_ready.");
    PROFILE_SECTION("rendering_system::on_driver_ready");

    {
      ui::menu view = {
        .name = "View",
        .dynamic_sub_menus = [this]() { get_driver().get_ui()->available_ui_window_menu(); }
      };
      get_driver().get_ui()->register_main_menu_bar_menu(view);
    }
  }

  void rendering_system::tick(driver_kernel* kernel, double dt) {
    OTHER_ASSERT(renderer_ptr != nullptr, "Renderer is not initialized in rendering system tick.");
    PROFILE_SECTION("rendering_system::tick");
    if (!watch_shaders) {
      return;
    }
    shader_watch_waited += dt;
    if (shader_watch_waited < shader_watch_interval) {
      return;
    }
    shader_watch_waited = 0.0;
    renderer_ptr->reload_changed_shaders();
  }

  void rendering_system::shutdown(driver_kernel* kernel) {
    OTHER_ASSERT(driver_ui_ptr != nullptr, "Driver UI is not initialized in rendering system shutdown.");
    PROFILE_SECTION("rendering_system::shutdown");

    renderer_ptr->shutdown();

    driver_ui_ptr->shutdown();
    driver_ui_ptr = nullptr;

    pass_resolver_ptr = nullptr;
    renderer_ptr = nullptr;
  }

  opt<glm::vec2> rendering_system::game_picture_size() const {
    /// a driver with no views draws the game to the window
    if (viewports.empty()) {
      const glm::ivec2 window = renderer_ptr->get_window_size();
      return window.x > 0 && window.y > 0 ? opt<glm::vec2>{ glm::vec2(window) } : std::nullopt;
    }
    for (const viewport& view : viewports) {
      if (view.game_ui && view.visible && view.cam != nullptr) {
        const glm::ivec2 size = view.size.x > 0 && view.size.y > 0 ? view.size : renderer_ptr->get_window_size();
        return size.x > 0 && size.y > 0 ? opt<glm::vec2>{ glm::vec2(size) } : std::nullopt;
      }
    }
    /// the game's own view is not shown, and another view shows the game's UI in the
    ///  world: it is laid out for the game's picture as that was when last shown
    for (const viewport& view : viewports) {
      if (view.game_ui) {
        const glm::ivec2 size = view.size.x > 0 && view.size.y > 0 ? view.size : renderer_ptr->get_window_size();
        return size.x > 0 && size.y > 0 ? opt<glm::vec2>{ glm::vec2(size) } : std::nullopt;
      }
    }
    return std::nullopt;
  }

  glm::vec2 rendering_system::game_pointer_position() const {
    for (const viewport& view : viewports) {
      if (view.game_ui && view.visible && view.cam != nullptr) {
        return view.pointer;
      }
    }
    return subsystem<input_system>::get()->get_mouse_position();
  }

  bool rendering_system::game_has_keyboard() const {
    if (viewports.empty()) {
      return true;
    }
    if (ImGui::GetCurrentContext() != nullptr && ImGui::GetIO().WantTextInput) {
      return false;
    }
    for (const viewport& view : viewports) {
      if (view.game_ui && view.visible && view.cam != nullptr) {
        return view.keyboard;
      }
    }
    return false;
  }

  bool rendering_system::game_has_pointer() const {
    if (viewports.empty()) {
      return true;
    }
    for (const viewport& view : viewports) {
      if (view.game_ui && view.visible && view.cam != nullptr) {
        return view.hovered;
      }
    }
    return false;
  }

  opt<gui::pointer> rendering_system::game_pointer() const {
    if (!game_ui_enabled) {
      return std::nullopt;
    }
    const input_system* input = subsystem<input_system>::get();
    const bool down = input->is_mouse_down(mouse_button::LEFT);
    if (viewports.empty()) {
      const glm::vec2 at = input->get_mouse_position();
      const glm::vec2 window = glm::vec2(renderer_ptr->get_window_size());
      if (at.x < 0.f || at.y < 0.f || at.x >= window.x || at.y >= window.y) {
        return std::nullopt;
      }
      return gui::pointer{ .position = at, .down = down };
    }
    for (const viewport& view : viewports) {
      if (view.game_ui && view.visible && view.cam != nullptr) {
        return view.hovered ? opt<gui::pointer>{ gui::pointer{ .position = view.pointer, .down = down } } : std::nullopt;
      }
    }
    return std::nullopt;
  }

  natural_t rendering_system::engine_font(asset_handler& assets) {
    if (engine_font_asset != 0 && assets.asset_exists(engine_font_asset)) {
      return engine_font_asset;
    }
    /// gone with whatever was unloaded since, or never asked for; and one that could not
    ///  be found is not looked for again every frame
    engine_font_asset = 0;
    if (engine_font_missing) {
      return 0;
    }
    engine_font_asset = assets.load_asset(std::string_view{ game_ui_font });
    if (engine_font_asset == 0) {
      engine_font_missing = true;
      CORE_LOG_ERROR("the game UI's font '{}' is not there; a text that names no font is not drawn", game_ui_font);
    }
    return engine_font_asset;
  }

  void rendering_system::report_game_ui(const gui::canvas_counts& counts) {
    const auto now = std::chrono::steady_clock::now();
    game_ui_report& report = ui_report;
    if (report.frames == 0) {
      report.since = now;
      report.passes_before = renderer_ptr->canvas_passes();
      report.uploads_before = renderer_ptr->canvas_uploads();
    }
    ++report.frames;
    report.walk_ms += counts.update_ms - counts.made_ms;
    report.made_ms += counts.made_ms;
    report.point_ms += counts.point_ms;
    report.made += counts.made_again;
    report.canvases = counts.canvases;
    report.elements = counts.elements;

    if (std::chrono::duration<double>(now - report.since).count() < game_ui_report_seconds) {
      return;
    }
    const renderer::canvas_pass_totals& passes = renderer_ptr->canvas_passes();
    const uint64_t drawn = passes.passes - report.passes_before.passes;
    const uint64_t draws = passes.draws - report.passes_before.draws;
    const double pass_ms = passes.milliseconds - report.passes_before.milliseconds;
    CORE_LOG_INFO("[GAME UI] {} frames, {} canvas(es) of {} element(s): walked in {:.4f} ms a frame; made again {} time(s), {:.4f} ms each; drawn {} time(s) in {:.4f} ms each with {:.1f} draw(s); handed to the GPU {} time(s); the pointer asked in {:.4f} ms a frame",
                  report.frames, report.canvases, report.elements, report.walk_ms / static_cast<double>(report.frames), report.made,
                  report.made > 0 ? report.made_ms / static_cast<double>(report.made) : 0.0, drawn, drawn > 0 ? pass_ms / static_cast<double>(drawn) : 0.0,
                  drawn > 0 ? static_cast<double>(draws) / static_cast<double>(drawn) : 0.0, renderer_ptr->canvas_uploads() - report.uploads_before,
                  report.point_ms / static_cast<double>(report.frames));
    report = {};
  }

  void rendering_system::render(driver_kernel* kernel) {
    PROFILE_SECTION("rendering_system::render");

    OTHER_ASSERT(kernel->has_core_system<scene_system>(), "Scene system is not available in driver kernel.");
    auto& scenes = sibling<scene_system>(*kernel);
    auto* active_scene = scenes.get_active_scene();

    OTHER_ASSERT(kernel->has_core_system<asset_system>(), "Asset system is not available in driver kernel.");
    auto& asset_mgr = sibling<asset_system>(*kernel).get_asset_manager();

    follow_window_size();

    /// a driver with views draws the scene into them, and one with none draws it to the
    ///  window. with views and not one of them shown, nothing would be drawn from what
    ///  the scene makes ready, so it is not made
    const bool drawn_somewhere = viewports.empty() || std::ranges::any_of(viewports, [](const viewport& view) -> bool { return view.visible && view.cam != nullptr; });

    render_data* data_ptr = nullptr;
    render_data prepared_data = {};
    if (active_scene != nullptr && drawn_somewhere) {
      PROFILE_SECTION("rendering_system::render--prepare_render_data");
      {
        OTHER_STAT_TIME("draw.prepare");
        prepared_data = active_scene->prepare_render_data(asset_mgr);
      }
      data_ptr = &prepared_data;

      if (game_ui_enabled) {
        if (const opt<glm::vec2> picture = game_picture_size(); picture.has_value()) {
          const gui::texture_lookup textures = [&asset_mgr](natural_t texture_asset_id) -> opt<resource_handle> {
            if (!asset_mgr->asset_exists(texture_asset_id) || !asset_mgr->asset_loaded(texture_asset_id)) {
              return std::nullopt;
            }
            const resource_handle texture = subsystem<renderer_backend>::get()->get_texture(asset_mgr->get_asset_hash(texture_asset_id));
            return texture.id != 0 ? opt<resource_handle>{ texture } : std::nullopt;
          };
          const gui::font_lookup fonts = [this, &asset_mgr](natural_t font_asset_id) -> const font* {
            /// a text that names none is in the engine's own, asked for when the first
            ///  such text is seen and not before
            const natural_t asset_id = font_asset_id != 0 ? font_asset_id : engine_font(*asset_mgr);
            if (asset_id == 0 || !asset_mgr->asset_exists(asset_id) || !asset_mgr->asset_loaded(asset_id)) {
              return nullptr;
            }
            return subsystem<renderer_backend>::get()->get_font(asset_mgr->get_asset_hash(asset_id));
          };
          /// where the game's picture is seen from: the scene's own camera, when it has
          ///  one. it looks along its direction, as its view matrix has it, and not along
          ///  its basis
          opt<gui::eye> seen_from = std::nullopt;
          if (const camera* game_camera = prepared_data.primary_camera; game_camera != nullptr) {
            seen_from = gui::eye{
              .position = game_camera->position,
              .forward = glm::normalize(game_camera->direction),
              .up = game_camera->up(),
              .fov = game_camera->fov,
              .near_plane = game_camera->clip.near_plane,
              .far_plane = game_camera->clip.far_plane,
            };
          }
          {
            OTHER_STAT_TIME("draw.game-ui");
            prepared_data.canvases = active_scene->canvases().update(*active_scene, *picture, textures, fonts, seen_from);
          }
          if (game_ui_report_seconds > 0.0) {
            report_game_ui(active_scene->canvases().counts());
          }
        }
      }
    }

    {
      PROFILE_SECTION("rendering_system::render--frame");
      renderer_ptr->begin_frame(data_ptr);
      get_driver().on_begin_frame(data_ptr);
      if (data_ptr != nullptr) {
        draw_camera_targets(*active_scene, *asset_mgr);
        draw_reflection_probes(*active_scene, *data_ptr);
      }

      {
        OTHER_STAT_TIME("draw.views");
        renderer_ptr->render(viewports);
      }
      script_pictures::frame_drawn(*renderer_ptr, get_driver().get_job_system(), game_picture(), camera_targets);
      get_driver().on_render();
      get_driver().on_debug_render(data_ptr);

      const bool ui_enabled = get_driver().get_config_value<bool>("ui.enable", true);
      if (ui_enabled) {
        PROFILE_SECTION("rendering_system::render--ui");
        OTHER_STAT_TIME("draw.windows");
        renderer_ptr->begin_ui_frame();
        /// ImGui draws the pointer anew each frame, so a hidden one is hidden each frame
        if (game_input::pointer_hidden_now(&get_driver())) {
          ImGui::SetMouseCursor(ImGuiMouseCursor_None);
        }
        driver_ui_ptr->render();
        get_driver().on_ui_render();
        renderer_ptr->end_ui_frame();
      }

      {
        OTHER_STAT_TIME("draw.present");
        renderer_ptr->end_frame();
      }
    }
  }

  resource_handle rendering_system::game_picture() {
    /// in views, the first shown that draws the game with its UI; else the one presented
    for (const viewport& view : viewports) {
      if (view.game_ui && view.visible && view.cam != nullptr) {
        return view.texture;
      }
    }
    if (!viewports.empty()) {
      return {};
    }
    const std::string pipeline = get_driver().get_config_value<std::string>("rendering.main-pipeline", "default-instancing");
    const render_pipeline* drawn_by = renderer_ptr->get_pipeline(pipeline);
    return drawn_by != nullptr && drawn_by->is_valid() ? drawn_by->get_screen_texture() : resource_handle{};
  }

  void rendering_system::draw_camera_targets(scene& drawn, asset_handler& assets) {
    camera_targets.clear();
    const ostd::vector<camera_component*> cameras = drawn.target_cameras();
    if (cameras.empty()) {
      return;
    }
    PROFILE_SECTION("rendering_system::draw_camera_targets");
    OTHER_STAT_TIME("draw.camera-targets");
    const std::string pipeline = get_driver().get_config_value<std::string>("rendering.main-pipeline", "default-instancing");
    if (!renderer_ptr->has_pipeline(pipeline)) {
      if (!target_pipeline_missing) {
        CORE_LOG_ERROR("A camera draws into a texture through the pipeline '{}' ([rendering] main-pipeline), and there is no such pipeline: nothing is drawn into it.", pipeline);
        target_pipeline_missing = true;
      }
      return;
    }
    for (camera_component* held : cameras) {
      const natural_t texture_asset = held->target_asset_id;
      if (!assets.asset_exists(texture_asset)) {
        /// let go by its script: the camera draws into nothing from here on
        held->target_asset_id = 0;
        continue;
      }
      camera_targets.push_back(texture_asset);
      /// applied this frame, it is the renderer's in a later one
      if (!assets.asset_loaded(texture_asset)) {
        continue;
      }
      const resource_handle texture = subsystem<renderer_backend>::get()->get_texture(assets.get_asset_hash(texture_asset));
      if (texture.id != 0 && renderer_ptr->render_to_texture(held->camera, pipeline, texture, held->draws_layers, clear_of(*held))) {
        script_pictures::target_drawn(*renderer_ptr, pipeline, texture_asset, texture, held->camera);
      }
    }
  }

  void rendering_system::draw_reflection_probes(const scene& drawn, render_data& data) {
    const std::string pipeline = get_driver().get_config_value<std::string>("rendering.main-pipeline", "default-instancing");
    const render_pipeline* drawn_by = renderer_ptr->get_pipeline(pipeline);
    /// a pipeline written before there were probes makes none, and reads none
    if (drawn_by == nullptr || !drawn_by->is_valid() || !(drawn_by->makes_probes() || drawn_by->makes_grid())) {
      return;
    }
    PROFILE_SECTION("rendering_system::draw_reflection_probes");
    probe_slots& slots = renderer_ptr->reflection_probes();
    probe_grid& grid = renderer_ptr->grid_probes();
    /// another scene's objects may have the ids and the places this one's had: what was
    ///  drawn for those is not these probes' light
    if (probes_scene != &drawn) {
      probes_scene = &drawn;
      slots.forget();
      grid.forget();
    }
    const uint64_t loaded = renderer_ptr->rendering()->resources_changed_count();
    const probe_face face = drawn_by->makes_probes() ? slots.next_face(data.probes, loaded) : probe_face{};
    data.lit_probes = slots.shaded();
    grid.update(drawn_by->makes_grid() ? data.grid : std::nullopt, loaded);
    data.lit_grid = grid.shaded();
    if (grid.cut_down() && !grid_cut_down_said) {
      CORE_LOG_WARN("[RENDERING] the scene's probe grid asks for more than the {} probes the pipeline '{}' keeps: it is drawn with fewer cells.", kMostGridProbes, pipeline);
      grid_cut_down_said = true;
    }
    if (slots.left_out() > 0 && !probes_left_out_said) {
      CORE_LOG_WARN("[RENDERING] the scene has {} reflection probes more than the {} the pipeline '{}' keeps: the last are not used.", slots.left_out(), kMostProbes, pipeline);
      probes_left_out_said = true;
    }
    /// the faces of a probe are taken into one cube whichever kind it is: one that is
    ///  begun is finished before another kind is begun, and a reflection probe goes first
    const bool grids_turn = grid.part_drawn() || !face.active;
    if (!face.active && !grid.next_face().active) {
      return;
    }
    OTHER_STAT_TIME("draw.probes");
    /// as far as the game's own camera sees, and from nearer than a wall a probe may stand by
    const float far_plane = data.primary_camera != nullptr ? data.primary_camera->clip.far_plane : 1000.f;
    if (!grids_turn) {
      if (renderer_ptr->render_probe_face(face, pipeline, 0.05f, far_plane)) {
        slots.face_drawn();
      }
      return;
    }
    for (uint32_t i = 0; i < kGridFacesAFrame; ++i) {
      const probe_face of_grid = grid.next_face();
      if (!of_grid.active || !renderer_ptr->render_probe_face(of_grid, pipeline, 0.05f, far_plane)) {
        break;
      }
      grid.face_drawn();
    }
  }

  void rendering_system::follow_window_size() {
    /// a pipeline's textures are made at the window's size. once the window has been
    ///  another size for this many frames, which is when a drag of its edge has ended,
    ///  they are made again: making them is too slow to do for each size on the way
    constexpr uint32_t kStillFrames = 12;

    const glm::ivec2 size = renderer_ptr->get_window_size();
    /// minimised: there is nothing to draw into
    if (size.x <= 0 || size.y <= 0) {
      return;
    }
    if (pipelines_window_size.x == 0) {
      pipelines_window_size = size;
    }
    /// a scale is asked for, not dragged to: nothing to wait for
    if (render_scale() != renderer_ptr->get_render_scale()) {
      renderer_ptr->set_render_scale(render_scale());
      remake_pipelines_at(size);
      return;
    }
    if (size == pipelines_window_size) {
      window_size_still_frames = 0;
      return;
    }
    if (size != awaited_window_size) {
      awaited_window_size = size;
      window_size_still_frames = 0;
      return;
    }
    if (++window_size_still_frames < kStillFrames) {
      return;
    }
    remake_pipelines_at(size);
  }

  void rendering_system::set_render_scale(const float scale) {
    wanted_render_scale = std::clamp(scale, renderer::kLeastRenderScale, 1.f);
  }

  void rendering_system::remake_pipelines_at(const glm::ivec2& size) {
    PROFILE_SECTION("rendering_system::follow_window_size--remake");
    const auto begun = std::chrono::steady_clock::now();
    renderer_ptr->remake_pipelines();
    for (viewport& vp : viewports) {
      /// a view's own texture is a copy of its pipeline's last one, and must be its size
      const opt<resource_handle> output = vp.pipeline->get_final_output_texture();
      if (!output.has_value()) {
        CORE_LOG_ERROR("Pipeline '{}' has no screen texture after being made again; view '{}' keeps its old one.", vp.pipeline->get_name(), vp.name);
        continue;
      }
      renderer_ptr->destroy_texture(vp.texture);
      vp.texture = renderer_ptr->copy_texture(vp.pipeline->get_name(), *output, std::format("viewport-{}", vp.name));
    }
    pipelines_window_size = size;
    window_size_still_frames = 0;
    const double taken_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begun).count();
    const glm::ivec2 drawn = renderer_ptr->get_render_size();
    CORE_LOG_INFO("[RENDERING] the window is {}x{} and the scene is drawn at {}x{} now: the pipelines and {} views were made again in {:.0f} ms", size.x, size.y, drawn.x, drawn.y, viewports.size(), taken_ms);
  }

  void rendering_system::open_ui_window(const std::string_view name) {
    OTHER_ASSERT(driver_ui_ptr != nullptr, "Driver UI subsystem is not initialized. Cannot open UI window '{}'", name);
    driver_ui_ptr->open_window(name);
  }

  void rendering_system::close_ui_window(const std::string_view name) {
    OTHER_ASSERT(driver_ui_ptr != nullptr, "Driver UI subsystem is not initialized. Cannot close UI window '{}'", name);
    driver_ui_ptr->close_window(name);
  }

  void rendering_system::close_all_windows() {
    OTHER_ASSERT(driver_ui_ptr != nullptr, "Driver UI subsystem is not initialized. Cannot close all UI windows");
    driver_ui_ptr->close_all_windows();
  }

  ImTextureID rendering_system::get_texture_id(const resource_handle& handle) const {
    OTHER_ASSERT(renderer_ptr != nullptr, "Renderer is not initialized in rendering system get_ui_texture_id.");
    return renderer_ptr->get_texture_id(handle);
  }

  scope<renderer>& rendering_system::get_renderer() {
    OTHER_ASSERT(renderer_ptr != nullptr, "Renderer is not initialized in rendering system.");
    return renderer_ptr;
  }

  scope<driver_ui>& rendering_system::get_driver_ui() {
    OTHER_ASSERT(driver_ui_ptr != nullptr, "Driver UI is not initialized in rendering system.");
    return driver_ui_ptr;
  }

  natural_t rendering_system::register_viewport(const std::string_view name, const viewport_definition& def) {
    PROFILE_SECTION("rendering_system::register_viewport");
    natural_t id = FNV(name);
    if (std::ranges::find_if(viewports, [id](const viewport& vd) { return vd.id == id; }) != viewports.end()) {
      CORE_LOG_WARN("Viewport with name '{}' already exists.", name);
      return id;
    }

    auto* pl = renderer_ptr->get_pipeline(def.render_pipeline_name);
    if (pl == nullptr) {
      CORE_LOG_ERROR("Render pipeline '{}' specified for viewport '{}' does not exist.", def.render_pipeline_name, name);
      return 0;
    }

    opt<resource_handle> final_texture_opt = pl->get_final_output_texture();
    if (!final_texture_opt.has_value()) {
      CORE_LOG_ERROR("Pipeline {} must have a screen texture to be a valid viewport. Cannot register '{}'.", def.render_pipeline_name, name);
      return 0;
    }

    // make a unique texture for this viewport that we will blit to later to reuse the pipeline for other viewports
    resource_handle viewport_texture = get_renderer()->copy_texture(def.render_pipeline_name, *final_texture_opt, std::format("viewport-{}", name));
    viewports.push_back(viewport{
      .id = id,
      .name = std::string{ name },
      /// after the hashes is what ImGui keeps the window by, whatever it is titled
      .label = def.title.empty() ? std::string{ name } : std::format("{}###{}", def.title, name),
      .pipeline = pl,
      .cam = def.cam,
      .texture = viewport_texture,
    });
    CORE_LOG_DEBUG("Registered viewport '{}' with pipeline '{}'", name, def.render_pipeline_name);
    return id;
  }

  void rendering_system::remove_viewport(natural_t vp_id) {
    auto it = std::ranges::find_if(viewports, [vp_id](const viewport& vp) { return vp.id == vp_id; });
    if (it != viewports.end()) {
      get_renderer()->destroy_texture(it->texture);
      viewports.erase(it);
      CORE_LOG_DEBUG("Removed viewport with ID '{}'", vp_id);
    } else {
      CORE_LOG_WARN("Tried to remove viewport with ID '{}', but no matching viewport was found.", vp_id);
    }
  }

  viewport& rendering_system::get_viewport(natural_t vp_id) {
    auto it = std::ranges::find_if(viewports, [vp_id](const viewport& vp) { return vp.id == vp_id; });
    if (it != viewports.end()) {
      return *it;
    } else {
      static viewport null_viewport{
        .id = 0,
        .name = "null",
        .pipeline = nullptr,
        .cam = nullptr,
        .texture = {},
      };
      return null_viewport;
    }
  }

  void rendering_system::show_open_file_dialog(file_dialog_callback_fn callback_fn, void* user_data, uint32_t props) {
    detail::file_dialog(SDL_FILEDIALOG_OPENFILE, nullptr, callback_fn, user_data, props);
  }

  void rendering_system::show_open_folder_dialog(file_dialog_callback_fn callback_fn, void* user_data, uint32_t props) {
    /// over the main window, so that it is in front of it and the window waits for it
    renderer_backend* backend = subsystem<renderer_backend>::get();
    ui::show_folder_dialog(get_driver().get_job_system(), backend != nullptr ? backend->get_main_window() : nullptr, callback_fn, user_data);
  }

  void rendering_system::show_save_file_dialog(file_dialog_callback_fn callback_fn, void* user_data, uint32_t props) {
    detail::file_dialog(SDL_FILEDIALOG_SAVEFILE, nullptr, callback_fn, user_data, props);
  }

  void rendering_system::handle_viewport_resize_event(const value& data) {
    if (data.type() != value_type::VEC2) {
      CORE_LOG_ERROR("Invalid data type for viewport resize event. Expected VEC2.");
      return;
    }
    glm::vec2 viewport_size = data;
    get_driver().on_viewport_resize(viewport_size);
  }

  void rendering_system::register_field_widgets() {
    PROFILE_SECTION("rendering_system::register_field_widgets");
    auto& field_editors = get_driver().get_field_editors();
    field_editors.register_editor<bool>([](const std::string_view l, void* d, const ui::field_context& c) { return ui::inspector::property_bool(l, *static_cast<bool*>(d)); });
    field_editors.register_editor<int8_t>([](const std::string_view l, void* d, const ui::field_context& c) { return ui::inspector::property_int8(l, *static_cast<int8_t*>(d)); });
    field_editors.register_editor<int16_t>([](const std::string_view l, void* d, const ui::field_context& c) { return ui::inspector::property_int16(l, *static_cast<int16_t*>(d)); });
    field_editors.register_editor<int32_t>([](const std::string_view l, void* d, const ui::field_context& c) { return ui::inspector::property_int32(l, *static_cast<int32_t*>(d)); });
    field_editors.register_editor<int64_t>([](const std::string_view l, void* d, const ui::field_context& c) { return ui::inspector::property_int64(l, *static_cast<int64_t*>(d)); });
    field_editors.register_editor<uint8_t>([](const std::string_view l, void* d, const ui::field_context& c) { return ui::inspector::property_uint8(l, *static_cast<uint8_t*>(d)); });
    field_editors.register_editor<uint16_t>([](const std::string_view l, void* d, const ui::field_context& c) { return ui::inspector::property_uint16(l, *static_cast<uint16_t*>(d)); });
    field_editors.register_editor<uint32_t>([](const std::string_view l, void* d, const ui::field_context& c) { return ui::inspector::property_uint32(l, *static_cast<uint32_t*>(d)); });
    field_editors.register_editor<uint64_t>([](const std::string_view l, void* d, const ui::field_context& c) { return ui::inspector::property_uint64(l, *static_cast<uint64_t*>(d)); });
    field_editors.register_editor<float>([](const std::string_view l, void* d, const ui::field_context& c) {
      float& v = *static_cast<float*>(d);
      if (c.flags.is_color) {
        ui::inspector::begin_property_row(c.flags.display_name.empty() ? l : c.flags.display_name);
        std::string id = std::format("##{}", l);
        bool ch = ImGui::ColorEdit3(id.c_str(), &v, ImGuiColorEditFlags_Float);
        ui::inspector::end_property_row();
        return ch;
      }

      if (c.flags.has_range) {
        ui::inspector::begin_property_row(l);
        std::string id = std::format("##{}", l);
        bool ch = ImGui::SliderFloat(id.c_str(), &v, c.flags.range.x, c.flags.range.y);
        ui::inspector::end_property_row();
        return ch;
      }

      float speed = c.flags.speed.value_or(0.01f);
      return ui::inspector::property_float(l, v, speed);
    });

    field_editors.register_editor<double>([](const std::string_view label, void* d, const ui::field_context& c) {
      double& v = *static_cast<double*>(d);
      float f = static_cast<float>(v);
      if (c.flags.has_range) {
        ui::inspector::begin_property_row(label);

        std::string id = std::format("##{}", label);
        bool ch = ImGui::SliderFloat(id.c_str(), &f, c.flags.range.x, c.flags.range.y);

        ui::inspector::end_property_row();
        if (ch) {
          v = f;
        }

        return ch;
      }

      float speed = c.flags.speed.value_or(0.01f);
      if (ui::inspector::property_float(label, f, speed)) {
        v = static_cast<double>(f);
        return true;
      }

      return false;
    });

    field_editors.register_editor<glm::vec2>([](auto l, void* d, const ui::field_context& c) { return ui::inspector::property_vec2(l, *static_cast<glm::vec2*>(d), c.flags.speed.value_or(0.01f)); });
    field_editors.register_editor<glm::vec3>([](auto l, void* d, const ui::field_context& c) {
      if (c.flags.is_color) {
        return ui::inspector::property_color(l, *static_cast<glm::vec3*>(d));
      }
      return ui::inspector::property_vec3(l, *static_cast<glm::vec3*>(d), c.flags.speed.value_or(0.01f));
    });
    field_editors.register_editor<glm::vec4>([](auto l, void* d, const ui::field_context& c) {
      if (c.flags.is_color) {
        return ui::inspector::property_color(l, *static_cast<glm::vec4*>(d));
      }
      return ui::inspector::property_vec4(l, *static_cast<glm::vec4*>(d), c.flags.speed.value_or(0.01f));
    });
    field_editors.register_editor<glm::mat3>([](auto l, void* d, const ui::field_context& c) { return ui::inspector::property_mat3(l, *static_cast<glm::mat3*>(d), c.flags.speed.value_or(0.01f)); });
    field_editors.register_editor<glm::mat4>([](auto l, void* d, const ui::field_context& c) { return ui::inspector::property_mat4(l, *static_cast<glm::mat4*>(d), c.flags.speed.value_or(0.01f)); });
    field_editors.register_editor<glm::quat>([](const std::string_view label, void* d, const ui::field_context& c) {
      auto& q = *static_cast<glm::quat*>(d);

      glm::vec3 euler = euler_from_quat(q);
      if (ui::inspector::property_vec3(label, euler, c.flags.speed.value_or(0.01f))) {
        q = quat_from_euler(euler);
        return true;
      }
      return false;
    });
    field_editors.register_editor<std::string>([](const std::string_view label, void* d, const ui::field_context& c) {
      auto& s = *static_cast<std::string*>(d);

      char buf[256];
      std::strncpy(buf, s.c_str(), sizeof(buf));
      buf[sizeof(buf) - 1] = '\0';

      if (ui::inspector::property_text(label, buf, sizeof(buf))) {
        s = std::string(buf);
        return true;
      }
      return false;
    });
    field_editors.register_editor<orthonormal_basis>([](const std::string_view, void*, const ui::field_context&) {
      return false;  // intentional no-op, preserves transform.local_basis behaviour
    });

    auto scalar = [](ImGuiDataType ig) {
      return [ig](const std::string_view label, void* d, const ui::field_context&) {
        std::string id = std::format("{}##scalar", label);
        return ImGui::DragScalar(id.c_str(), ig, d, 0.1f, nullptr, nullptr, nullptr, 0);
      };
    };
    field_editors.register_value_editor(value_type::INT8, scalar(ImGuiDataType_S8), true);
    field_editors.register_value_editor(value_type::INT16, scalar(ImGuiDataType_S16), true);
    field_editors.register_value_editor(value_type::INT32, scalar(ImGuiDataType_S32), true);
    field_editors.register_value_editor(value_type::INT64, scalar(ImGuiDataType_S64), true);
    field_editors.register_value_editor(value_type::UINT8, scalar(ImGuiDataType_U8), true);
    field_editors.register_value_editor(value_type::UINT16, scalar(ImGuiDataType_U16), true);
    field_editors.register_value_editor(value_type::UINT32, scalar(ImGuiDataType_U32), true);
    field_editors.register_value_editor(value_type::UINT64, scalar(ImGuiDataType_U64), true);

    field_editors.register_editor<point_light>([](const std::string_view label, void* d, const ui::field_context& ctx) {
      point_light& pl = *reinterpret_cast<point_light*>(d);
      bool modified = false;

      ImGui::Text("%s", label.data());

      const std::string id = std::format("{}##point_light", label);
      ImGui::PushID(id.c_str());

      modified |= ui::inspector::property_vec3("Position", pl.position, ctx.flags.speed.value_or(0.01));
      modified |= ui::inspector::property_vec4("Color", pl.color, ctx.flags.speed.value_or(0.01));
      modified |= ui::inspector::property_float("Intensity", pl.intensity, ctx.flags.speed.value_or(0.01));
      modified |= ui::inspector::property_float("Range", pl.range, ctx.flags.speed.value_or(0.01));

      ImGui::PopID();
      return modified;
    });
    field_editors.register_editor<direction_light>([](const std::string_view label, void* d, const ui::field_context& ctx) {
      direction_light& dl = *reinterpret_cast<direction_light*>(d);
      bool modified = false;

      ImGui::Text("%s", label.data());

      const std::string id = std::format("{}##directional_light", label);
      ImGui::PushID(id.c_str());

      modified |= ui::inspector::property_vec3("Direction To Light", dl.direction, ctx.flags.speed.value_or(0.01));
      modified |= ui::inspector::property_vec4("Color", dl.color, ctx.flags.speed.value_or(0.01));
      modified |= ui::inspector::property_float("Intensity", dl.intensity, ctx.flags.speed.value_or(0.01));

      ImGui::PopID();
      return modified;
    });
  }

  void rendering_system::register_component_widgets() {
  }

  void rendering_system::register_builtin_resource_tags() {
    OTHER_ASSERT(renderer_ptr != nullptr, "Renderer is not initialized in register_builtin_resource_tags.");

    auto& reg = renderer_ptr->get_binding_registry();
    /// a view's own: its camera, and the lights, each told which shadow map the view gives it
    reg.register_per_view(resource_tag(resource_tag::kCameraTag), &detail::upload_camera_buffer_per_frame);
    reg.register_per_view(resource_tag(resource_tag::kLightTag), &detail::upload_light_buffer_per_frame);
    /// the frame's: the same for every camera it is drawn from, and sent once
    reg.register_per_frame(resource_tag(resource_tag::kSimulationEnvironmentTag), &detail::upload_simulation_environment_buffer_per_frame);
    reg.register_per_frame(resource_tag(resource_tag::kPaletteTag), &detail::upload_palette_buffer_per_frame);
    reg.register_per_frame(resource_tag(resource_tag::kScreenTag), &detail::no_op_upload_per_frame);
    /// no material producer here: the frame's materials are packed against the owning
    ///  pipeline's declared layout, in render_pipeline::upload_frame_materials
    reg.register_per_frame(resource_tag(resource_tag::kInstanceTag), &detail::upload_instance_buffer_per_frame);
    reg.register_per_frame(resource_tag(resource_tag::kInstanceBeforeTag), &detail::upload_instance_before_buffer_per_frame);
    reg.register_per_frame(resource_tag(resource_tag::kPaletteBeforeTag), &detail::upload_palette_before_buffer_per_frame);
  }

  void rendering_system::register_builtin_render_executors() {
    OTHER_ASSERT(renderer_ptr != nullptr, "Renderer is null while registering executors!");

    auto& reg = renderer_ptr->get_executor_registry();
    reg.register_executor("noop", &detail::make_noop);
    reg.register_executor("draw_scene", &detail::make_draw_scene);
    reg.register_executor("draw_scene_transparent", &detail::make_draw_scene_transparent);
    reg.register_executor("draw_scene_transparent_summed", &detail::make_draw_scene_transparent_summed);
    reg.register_executor("draw_scene_own_light", &detail::make_draw_scene_own_light);
    reg.register_executor("fullscreen_quad", &detail::make_fullscreen_quad);
    reg.register_executor("compute_dispatch", &detail::make_compute_dispatch);
    reg.register_executor("window_sized_compute_dispatch", &detail::make_window_sized_compute_dispatch);
    reg.register_executor("voxelize", &detail::make_voxelize);
    reg.register_executor("downsample_chain", &detail::make_downsample_chain);
    /// the bloom's two passes, the bright part of the picture and its smaller levels:
    ///  the same work under names of their own, so that they are not begun with no bloom
    reg.register_executor("bloom_source", &detail::make_fullscreen_quad);
    reg.register_executor("bloom_chain", &detail::make_downsample_chain);
    /// a camera's depth of field, and an exposure taken from the picture: the same
    ///  again, not begun for a camera with no lens or a scene that sets its exposure
    reg.register_executor("depth_of_field", &detail::make_fullscreen_quad);
    reg.register_executor("auto_exposure", &detail::make_compute_dispatch);
    /// what moved, spread along its way: the fastest movement about each place, then
    ///  the blur. neither is begun in a view with no motion blur
    reg.register_executor("motion_tiles", &detail::make_fullscreen_quad);
    reg.register_executor("motion_blur", &detail::make_fullscreen_quad);
    reg.register_executor("smaa_edges", &detail::make_fullscreen_quad);
    reg.register_executor("smaa_weights", &detail::make_fullscreen_quad);
    reg.register_executor("temporal_resolve", &detail::make_fullscreen_quad);
    reg.register_executor("temporal_keep", &detail::make_fullscreen_quad);
    reg.register_executor("debug_overlay", &detail::make_debug_overlay);
    reg.register_executor("debug_overlay_blit", &detail::make_debug_overlay_blit);
    reg.register_executor("debug_overlay_occluded", &detail::make_debug_overlay_occluded);
    reg.register_executor("debug_meshes", &detail::make_debug_meshes);
    reg.register_executor("debug_outlined_meshes", &detail::make_debug_outlined_meshes);
    reg.register_executor("scene_overlay", &detail::make_scene_overlay);
    reg.register_executor("scene_grids", &detail::make_scene_grids);
    reg.register_executor("debug_grids", &detail::make_debug_grids);
    reg.register_executor("game_ui", &detail::make_game_ui);
    reg.register_executor("world_canvases", &detail::make_world_canvases);
    /// a frame with no canvas for it: the pass is not begun
    reg.register_idle_check("game_ui", [](const render_data& data) -> bool {
      return !detail::draws_a_canvas(data, false);
    });
    /// a frame with no solid thing that has a light function: the pass is not begun
    reg.register_idle_check("draw_scene_own_light", [](const render_data& data) -> bool {
      return data.own_light_draws.empty();
    });
    reg.register_idle_check("world_canvases", [](const render_data& data) -> bool {
      return !detail::draws_a_canvas(data, true);
    });
    reg.register_idle_check("bloom_source", [](const render_data& data) -> bool {
      return !draws_bloom(data.view_post, data.drawing_probe.active);
    });
    reg.register_idle_check("bloom_chain", [](const render_data& data) -> bool {
      return !draws_bloom(data.view_post, data.drawing_probe.active);
    });
    reg.register_idle_check("depth_of_field", [](const render_data& data) -> bool {
      return data.primary_camera == nullptr || data.primary_camera->orthographic() || !draws_focus(data.primary_camera->defocus_angle, data.drawing_probe.active);
    });
    reg.register_idle_check("auto_exposure", [](const render_data& data) -> bool {
      return !meters_exposure(data.view_post, data.drawing_probe.active);
    });
    reg.register_idle_check("motion_tiles", [](const render_data& data) -> bool {
      return data.primary_camera == nullptr || !draws_motion(data.view_post, data.game_picture, data.drawing_probe.active);
    });
    reg.register_idle_check("motion_blur", [](const render_data& data) -> bool {
      return data.primary_camera == nullptr || !draws_motion(data.view_post, data.game_picture, data.drawing_probe.active);
    });
    /// the anti-aliasing a view is drawn with: the passes of the others are not begun
    reg.register_idle_check("smaa_edges", [](const render_data& data) -> bool {
      return data.view_aliasing != anti_aliasing::SMAA;
    });
    reg.register_idle_check("smaa_weights", [](const render_data& data) -> bool {
      return data.view_aliasing != anti_aliasing::SMAA;
    });
    reg.register_idle_check("temporal_resolve", [](const render_data& data) -> bool {
      return data.view_aliasing != anti_aliasing::TEMPORAL;
    });
    reg.register_idle_check("temporal_keep", [](const render_data& data) -> bool {
      return data.view_aliasing != anti_aliasing::TEMPORAL;
    });
    /// what lights a place can be behind the camera: the voxels are filled from everything
    ///  in their own box
    reg.register_cull_volume("voxelize", cull_against::LIGHTING_VOLUME);
  }

  void rendering_system::register_builtin_draw_streams() {
    OTHER_ASSERT(renderer_ptr != nullptr, "Renderer is null while registering draw streams!");

    const ostd::vector<vertex_attribute> vtx = {
      { value_type::VEC3, "OE_position", 0, sizeof(glm::vec3) },
      { value_type::VEC4, "OE_color", 1, sizeof(glm::vec4) },
    };
    renderer_ptr->register_draw_stream(builtin_scene_streams::kLines, { .element_size = sizeof(debug_vertex), .max_per_frame = 1u << 16, .draw_recipe = { "scene_overlay", mesh::LINES, vtx } });
    renderer_ptr->register_draw_stream(builtin_scene_streams::kTris, { .element_size = sizeof(debug_vertex), .max_per_frame = 1u << 16, .draw_recipe = { "scene_overlay", mesh::TRIANGLES, vtx } });
    renderer_ptr->register_draw_stream(builtin_scene_streams::kPoints, { .element_size = sizeof(debug_vertex), .max_per_frame = 1u << 14, .draw_recipe = { "scene_overlay", mesh::POINTS, vtx } });
  }

  void rendering_system::configure_pipelines(driver_kernel* kernel) {
    OTHER_ASSERT(kernel != nullptr, "Driver kernel is null in configure_pipelines.");
    OTHER_ASSERT(renderer_ptr != nullptr, "Renderer is not initialized in configure_pipelines.");
    PROFILE_SECTION("rendering_system::configure_pipelines");

    game_ui_enabled = get_driver().get_config_value<bool>("rendering.game-ui", true);
    game_ui_report_seconds = get_driver().get_config_value<double>("rendering.game-ui-report-seconds", 0.0);
    game_ui_font = get_driver().get_config_value<std::string>("rendering.game-ui-font", std::string{ kEngineGameFont });

    std::string pass_resolver = get_driver().get_config_value<std::string>("rendering.pass-resolver", "default");
    if (pass_resolver == "default" && kernel->has_core_system<scripting_system>()) {
      pass_resolver_ptr = make_scope<default_pass_executor_resolver>(&kernel->get_core_system<scripting_system>());
    } else {
      OTHER_ASSERT(false, "Pass resolver plugin lookup not implemented yet!");
    }
    OTHER_ASSERT(pass_resolver_ptr != nullptr, "Pass resolver is null!");
    renderer_ptr->initialize_pass_resolver(pass_resolver_ptr.get());

    // {
    //   auto& ass = pending_rendering_pipeline_assets.emplace_back(pipeline_asset{
    //     .asset_id = 0,
    //     .definition = get_default_instancing_pipeline(),
    //   });
    //   natural_t default_pl = get_driver().add_rendering_pipeline_asset("default-rendering-pipeline", ass.definition);
    //   ass.asset_id = default_pl;
    // }

    ostd::vector<std::string> pipeline_paths = get_driver().get_config_value<ostd::vector<std::string>>("rendering.pipelines", {});
    if (pipeline_paths.empty()) {
      CORE_LOG_WARN("No rendering pipelines specified in configuration.");
    }
    for (const auto& pipeline_path : pipeline_paths) {
      /// an entry may name a mount (engine://...); one that does not is looked for from the
      ///  working directory, as it always was
      const asset_path resolved = resolve_asset_path(pipeline_path);
      if (!resolved.found()) {
        CORE_LOG_ERROR("Rendering pipeline '{}' from the configuration was not found.", pipeline_path);
        continue;
      }

      CORE_LOG_DEBUG("Adding rendering pipeline: {}", resolved.resolved.string());
      auto& ass = pending_rendering_pipeline_assets.emplace_back(pipeline_asset{
        .asset_id = 0,
      });
      natural_t id = get_driver().begin_asset_load(resolved.resolved);
      ass.asset_id = id;
    }
  }

  void rendering_system::handle_ls_menus_event(driver_kernel* kernel, const value& data) {
    if (driver_ui_ptr == nullptr) {
      return;
    }
    get_driver().get_event_system()->trigger_event("console.output", driver_ui_ptr->menus_text());
  }

  void rendering_system::handle_ls_windows_event(driver_kernel* kernel, const value& data) {
    auto& driver_ui_ptr = get_driver().get_ui();
    OTHER_ASSERT(driver_ui_ptr != nullptr, "Driver UI is not initialized.");

    ostd::vector<std::string> open_windows = driver_ui_ptr->get_open_window_names();
    ostd::vector<std::string> windows = driver_ui_ptr->get_available_window_names() |
      std::views::filter([&open_windows](const std::string& name) { return std::ranges::find(open_windows, name) == open_windows.end(); }) |
      std::ranges::to<ostd::vector<std::string>>();

    std::stringstream ss;
    ss << "Available Driver UI Windows:\n";
    for (const auto& window_name : open_windows) {
      ss << "  - " << window_name << " (open)\n";
    }
    for (const auto& window_name : windows) {
      ss << "  - " << window_name << "\n";
    }
    auto& events = get_driver().get_event_system();
    OTHER_ASSERT(events != nullptr, "Event system is not initialized.");
    events->trigger_event("console.output", ss.str());
  }

  void rendering_system::handle_rendering_pipeline_asset_loaded_event(driver_kernel* kernel, const value& data) {
    OTHER_ASSERT(kernel != nullptr, "Kernel is null.");
    OTHER_ASSERT(renderer_ptr != nullptr, "Renderer is not initialized.");
    OTHER_ASSERT(data.type() == value_type::UINT64, "Invalid data type for rendering pipeline asset loaded event. Expected UINT64.");
    PROFILE_SECTION("rendering_system::handle_rendering_pipeline_asset_loaded_event");

    OTHER_ASSERT(kernel->has_core_system<asset_system>(), "Asset system is not initialized in the kernel.");
    auto& assets = kernel->get_core_system<asset_system>();

    natural_t asset_id = data;
    auto* asset_pipeline_ctx = assets.get_asset_pipeline_context(asset_id);
    OTHER_ASSERT(asset_pipeline_ctx != nullptr, "Asset pipeline context is not available for the given asset ID");

    auto itr = std::ranges::find(pending_rendering_pipeline_assets, asset_id, &pipeline_asset::asset_id);
    OTHER_ASSERT(itr != pending_rendering_pipeline_assets.end(), "Rendering pipeline asset loaded event for unknown asset ID: {}", asset_id);

    rendering_pipeline_pipeline* pl = dynamic_cast<rendering_pipeline_pipeline*>(asset_pipeline_ctx->pipeline.get());
    OTHER_ASSERT(pl != nullptr, "Rendering pipeline pipeline is not available for the given asset ID");

    itr->definition = pl->definition;

    CORE_LOG_DEBUG("Adding Rendering Pipeline: {}", itr->definition.name);
    renderer_ptr->add_pipeline(itr->definition.name, itr->definition);

    /// load all of it's resources that are on disk as assets (shaders/textures/etc..)
    // for (auto& resource : pl->definition.textures) {
    //   kernel->get_core_system<asset_system>().add_texture_asset(resource.seed_texture_path.value_or(""));
    // }

    // if (debug_pipeline_names.empty() && add_debug_overlay) {
    //   add_debug_overlay_to_pipeline(itr->definition.name);
    // } else if (add_debug_overlay) {
    //   auto debug_it = std::ranges::find(debug_pipeline_names, itr->definition.name);
    //   if (add_debug_overlay && debug_it != debug_pipeline_names.end()) {
    //     add_debug_overlay_to_pipeline(itr->definition.name);
    //   }
    // }

    auto* pl_ptr = renderer_ptr->get_pipeline(itr->definition.name);
    get_driver().handle_rendering_pipeline_loaded(itr->asset_id, pl_ptr);

    rendering_pipeline_assets.push_back(*itr);
    pending_rendering_pipeline_assets.erase(itr);
  }

  void rendering_system::handle_rendering_pipeline_asset_unloaded_event(driver_kernel* kernel, const value& data) {
    OTHER_ASSERT(kernel != nullptr, "Kernel is null.");
    OTHER_ASSERT(renderer_ptr != nullptr, "Renderer is not initialized.");
    OTHER_ASSERT(data.type() == value_type::UINT64, "Invalid data type for rendering pipeline asset unloaded event. Expected UINT64.");
    PROFILE_SECTION("rendering_system::handle_rendering_pipeline_asset_unloaded_event");

    natural_t asset_id = data;
    auto itr = std::ranges::find(rendering_pipeline_assets, asset_id, &pipeline_asset::asset_id);
    OTHER_ASSERT(itr != rendering_pipeline_assets.end(), "Rendering pipeline asset unloaded event for unknown asset ID: {}", asset_id);

    get_driver().handle_rendering_pipeline_unloaded(itr->asset_id, renderer_ptr->get_pipeline(itr->definition.name));
    renderer_ptr->remove_pipeline(itr->definition.name);
    rendering_pipeline_assets.erase(itr);
  }

  namespace detail {

    render_graph::pass_executor make_noop(const pipeline_pass_definition&, render_pipeline*) {
      return [](pass_context& ctx) {
      };
    }

    render_graph::pass_executor make_draw_scene(const pipeline_pass_definition& def, render_pipeline*) {
      /// a pass that draws for a shadow says so: a wall casts one whichever side the light is
      const auto told = def.executor.params.find("every_face");
      const bool every_face = told != def.executor.params.end() && told->second.type() == value_type::INT32 && static_cast<int32_t>(told->second) != 0;
      return [every_face](pass_context& ctx) {
        ctx.draw_stream(draw_set::kOpaque, every_face);
      };
    }

    /// blended forward pass over transparent draws, painter-sorted per viewport; depth-tested
    ///  against scene depth but not writing it, standard src-alpha-over blending
    render_graph::pass_executor make_draw_scene_transparent(const pipeline_pass_definition&, render_pipeline*) {
      return [](pass_context& ctx) {
        auto& api = ctx.get_renderer().rendering()->api();
        api->set_blending(true);
        api->set_depth_mask(false);

        ctx.draw_stream(draw_set::kTransparent);

        api->set_depth_mask(true);
        api->set_blending(false);
      };
    }

    /// the transparent draws summed up and not laid over one another: the pass's shader
    ///  writes each surface's share of the picture and the sum is the same whatever order
    ///  they come in. laid over one another, the near and the far side of one see-through
    ///  thing came in the order its mesh lists them, which is right from one side only
    render_graph::pass_executor make_draw_scene_transparent_summed(const pipeline_pass_definition&, render_pipeline*) {
      return [](pass_context& ctx) {
        auto& api = ctx.get_renderer().rendering()->api();
        api->set_additive_blending(true);
        api->set_depth_mask(false);

        ctx.draw_stream(draw_set::kTransparent);

        api->set_depth_mask(true);
        api->set_additive_blending(false);
      };
    }

    /// the solid things whose material has a light function of its own, drawn again where
    ///  the geometry pass left them dark: at the depth it wrote, which is not written again
    render_graph::pass_executor make_draw_scene_own_light(const pipeline_pass_definition&, render_pipeline*) {
      return [](pass_context& ctx) {
        auto& api = ctx.get_renderer().rendering()->api();
        api->set_depth_func(depth_func::DEPTH_LEQUAL);
        api->set_depth_mask(false);

        ctx.draw_stream(draw_set::kOwnLight);

        api->set_depth_mask(true);
        api->set_depth_func(depth_func::DEPTH_LESS);
      };
    }

    render_graph::pass_executor make_fullscreen_quad(const pipeline_pass_definition& def, render_pipeline* pl) {
      return [pass_name = def.name](pass_context& ctx) {
        ctx.draw_quad();
      };
    }

    render_graph::pass_executor make_compute_dispatch(const pipeline_pass_definition& def, render_pipeline* pl) {
      const auto& params = def.executor.params;
      auto groups_it = params.find("groups");
      OTHER_ASSERT(groups_it != params.end(), "compute_dispatch: pass '{}' missing 'groups' param", def.name);
      glm::vec3 groups = groups_it->second;

      shader::compute_barrier_type barrier = shader::compute_barrier_type::SHADER_IMAGE_ACCESS;
      if (auto b_it = params.find("barrier"); b_it != params.end()) {
        std::string bar_str = b_it->second;
        barrier = compute_barrier_type_from_string(bar_str);
      }
      return [g = groups, b = barrier, pass_name = def.name](pass_context& ctx) {
        ctx.dispatch(glm::uvec3(g), b);
      };
    };

    render_graph::pass_executor make_window_sized_compute_dispatch(const pipeline_pass_definition& def, render_pipeline* pl) {
      const auto& params = def.executor.params;
      auto groups_it = params.find("groups");
      OTHER_ASSERT(groups_it != params.end(), "window_sized_compute_dispatch: pass '{}' missing 'groups' param", def.name);
      glm::vec3 groups = groups_it->second;

      shader::compute_barrier_type barrier = shader::compute_barrier_type::SHADER_IMAGE_ACCESS;
      if (auto b_it = params.find("barrier"); b_it != params.end()) {
        std::string bar_str = b_it->second;
        barrier = compute_barrier_type_from_string(bar_str);
      }
      return [g = groups, b = barrier, pass_name = def.name, pl](pass_context& ctx) {
        OTHER_ASSERT(pl != nullptr, "window_sized_compute_dispatch: no render pipeline provided for pass '{}'", pass_name);
        /// what such a pass writes is a texture of the window's size, which the scale makes smaller
        const glm::ivec2 win = pl->get_render_size();
        const glm::uvec3 local = glm::uvec3(g.x, g.y, g.z);
        const glm::uvec3 groups((win.x + local.x - 1) / local.x, (win.y + local.y - 1) / local.y, 1u);
        ctx.dispatch(groups, b);
      };
    };

    render_graph::pass_executor make_voxelize(const pipeline_pass_definition& def, render_pipeline* pl) {
      return [params = def.executor.params, pl, pass_name = def.name](pass_context& ctx) {
        auto& api = ctx.get_renderer().rendering()->api();
        auto vol = pl->find_texture_by_name("voxel_texture");
        OTHER_ASSERT(vol.has_value(), "voxelize: 'voxel_texture' texture not found");

        auto voxel_dim = params.find("voxel_dim");
        OTHER_ASSERT(voxel_dim != params.end(), "voxelize: 'voxel_dim' parameter not found");
        OTHER_ASSERT(voxel_dim->second.type() == value_type::INT32, "voxelize: 'voxel_dim' parameter must be of type INT32");

        const int32_t res = static_cast<int32_t>(voxel_dim->second);
        api->set_viewport(0, 0, res, res);
        api->set_color_mask(false);
        api->set_depth_mask(false);
        api->set_depth_test(false);

        ctx.get_renderer().get_resource<texture>(*vol).bind_image(0, 0, true, 0, texture::format::RGBA16F, WRITE);
        /// a face fills its voxels whichever way it is turned
        ctx.draw_stream(draw_set::kOpaque, true);

        api->set_color_mask(true);
        api->set_depth_mask(true);
        api->set_depth_test(true);

        shader::compute_barrier_type barrier_bits = (shader::compute_barrier_type)((uint8_t)shader::SHADER_IMAGE_ACCESS | (uint8_t)shader::TEXTURE_FETCH);
        api->memory_barrier(barrier_bits);
      };
    }

    render_graph::pass_executor make_downsample_chain(const pipeline_pass_definition& def, render_pipeline* pl) {
      OTHER_ASSERT(!def.outputs.empty(), "downsample_chain: pass '{}' must declare the pyramid as an output", def.name);
      const std::string target_name = def.outputs.front().resource_name;
      opt<resource_handle> target = pl->find_texture_by_name(target_name);
      OTHER_ASSERT(target.has_value(), "downsample_chain: target texture '{}' not found for pass '{}'", target_name, def.name);

      glm::ivec2 group_size = { 8, 8 };
      if (auto it = def.executor.params.find("groups"); it != def.executor.params.end()) {
        glm::vec3 g = it->second;
        group_size = { (int32_t)g.x, (int32_t)g.y };
      }

      return [target = *target, gs = group_size, pass_name = def.name](pass_context& ctx) {
        auto& r = ctx.get_renderer();
        auto& tex = r.get_resource<texture>(target);
        const uint32_t levels = tex.mip_levels;  // public field; getter optional
        glm::ivec2 sz = tex.get_size();          // base-level size
        /// a texture of the window's size has one level when the window is a pixel across
        if (levels <= 1 && sz.x <= 1 && sz.y <= 1) {
          return;
        }
        OTHER_ASSERT(levels > 1, "downsample_chain: target of pass '{}' has <= 1 mip level", pass_name);

        const texture::format fmt = tex.get_format();
        for (uint32_t i = 0; i + 1 < levels; ++i) {
          const glm::ivec2 dst = { std::max(1, sz.x >> 1), std::max(1, sz.y >> 1) };
          tex.bind_image(0, i, true, 0, fmt, READ);       // src = i
          tex.bind_image(1, i + 1, true, 0, fmt, WRITE);  // dst = i+1
          // imageStore ignores viewport, shader self-bounds via imageSize(dst).
          ctx.dispatch({ (dst.x + gs.x - 1) / gs.x, (dst.y + gs.y - 1) / gs.y, 1u }, shader::compute_barrier_type::SHADER_IMAGE_ACCESS);
          sz = dst;
        }
        /// what reads the levels next reads them as a texture: image access alone does not order that
        r.rendering()->api()->memory_barrier(shader::compute_barrier_type::TEXTURE_FETCH);
      };
    }

    render_graph::pass_executor make_debug_overlay(const pipeline_pass_definition& def, render_pipeline* pl) {
      return [pass = def.name](pass_context& ctx) {
        ctx.draw_debug_vertices(builtin_debug_streams::kTris, mesh::TRIANGLES);
        ctx.draw_debug_vertices(builtin_debug_streams::kLines, mesh::LINES);
        ctx.draw_debug_vertices(builtin_debug_streams::kPoints, mesh::POINTS);
      };
    }

    /// a frame and its depth copied to where the debug overlay is drawn. every pixel is
    ///  written: a test for "nearer" would leave out the far ones, the sky and whatever
    ///  is seen through glass, which write no depth of their own
    render_graph::pass_executor make_debug_overlay_blit(const pipeline_pass_definition& def, render_pipeline* pl) {
      return [pass = def.name](pass_context& ctx) {
        auto& api = ctx.get_renderer().rendering()->api();
        api->set_depth_func(DEPTH_ALWAYS);
        ctx.draw_quad();
        api->set_depth_func(DEPTH_LESS);
      };
    }

    /// the debug streams that the scene hides: tested against the depth the pass's
    ///  framebuffer was given, and writing none, so that they blend over one another
    render_graph::pass_executor make_debug_overlay_occluded(const pipeline_pass_definition& def, render_pipeline* pl) {
      return [pass = def.name](pass_context& ctx) {
        auto& api = ctx.get_renderer().rendering()->api();
        api->set_blending(true);
        api->set_depth_mask(false);

        ctx.draw_debug_vertices(builtin_debug_occluded_streams::kTris, mesh::TRIANGLES);
        ctx.draw_debug_vertices(builtin_debug_occluded_streams::kLines, mesh::LINES);
        ctx.draw_debug_vertices(builtin_debug_occluded_streams::kPoints, mesh::POINTS);

        api->set_depth_mask(true);
        api->set_blending(false);
      };
    }

    /// every mesh submitted to a stream of debug_mesh_instance, with the pass's shader
    void draw_debug_mesh_stream(pass_context& ctx, const std::string_view stream) {
      const render_stream& s = ctx.get_renderer().get_draw_streams();
      const size_t n = s.count(stream);
      if (n == 0) {
        return;
      }

      const auto bytes = s.view(stream);
      OTHER_ASSERT(bytes.size() == n * sizeof(debug_mesh_instance), "{}: stream byte size {} != {} instances", stream, bytes.size(), n);

      const auto* inst = reinterpret_cast<const debug_mesh_instance*>(bytes.data());
      for (size_t i = 0; i < n; ++i) {
        ctx.draw_debug_mesh(inst[i]);
      }
    }

    render_graph::pass_executor make_debug_meshes(const pipeline_pass_definition& def, render_pipeline* pl) {
      return [pass = def.name](pass_context& ctx) {
        draw_debug_mesh_stream(ctx, builtin_debug_streams::kMeshes);
      };
    }

    /// the meshes an outline is drawn round, into whatever the pass's framebuffer is: a
    ///  mask that a later pass draws the edge of
    render_graph::pass_executor make_debug_outlined_meshes(const pipeline_pass_definition& def, render_pipeline* pl) {
      return [pass = def.name](pass_context& ctx) {
        draw_debug_mesh_stream(ctx, builtin_debug_outline_streams::kMeshes);
      };
    }

    /// dynamic draw streams rendered inside the scene pipeline; the pass framebuffer shares the
    ///   scene depth attachment so the geometry is occluded by scene geometry
    render_graph::pass_executor make_scene_overlay(const pipeline_pass_definition& def, render_pipeline* pl) {
      return [pass = def.name](pass_context& ctx) {
        auto& api = ctx.get_renderer().rendering()->api();
        api->set_blending(true);
        api->set_depth_mask(false);

        ctx.draw_debug_vertices(builtin_scene_streams::kTris, mesh::TRIANGLES);
        ctx.draw_debug_vertices(builtin_scene_streams::kLines, mesh::LINES);
        ctx.draw_debug_vertices(builtin_scene_streams::kPoints, mesh::POINTS);

        api->set_depth_mask(true);
        api->set_blending(false);
      };
    }

    /// procedural anti-aliased grids (cartesian lattice or polar rings/spokes) drawn as one
    ///   world-space quad per grid submitted to the renderer this frame
    render_graph::pass_executor make_grids(const pipeline_pass_definition& def, bool of_the_debug_overlay) {
      return [pass = def.name, of_the_debug_overlay](pass_context& ctx) {
        const auto& grids = of_the_debug_overlay ? ctx.get_renderer().get_pending_debug_grids() : ctx.get_renderer().get_pending_grids();
        if (grids.empty()) {
          return;
        }

        auto& api = ctx.get_renderer().rendering()->api();
        api->set_blending(true);
        api->set_depth_mask(false);

        for (const grid_draw_data& g : grids) {
          if (g.extent == 0 || g.cell_size <= 0.f) {
            continue;
          }

          ctx.set_uniform("OE_grid_basis_u", g.basis_u);
          ctx.set_uniform("OE_grid_basis_v", g.basis_v);
          ctx.set_uniform("OE_grid_origin", g.origin);
          ctx.set_uniform("OE_grid_line_color", g.line_color);
          ctx.set_uniform("OE_grid_major_line_color", g.major_line_color);
          ctx.set_uniform("OE_grid_axis_u_color", g.axis_u_color);
          ctx.set_uniform("OE_grid_axis_v_color", g.axis_v_color);
          ctx.set_uniform("OE_grid_cell_size", g.cell_size);
          ctx.set_uniform("OE_grid_line_width", g.line_width);
          ctx.set_uniform("OE_grid_extent", g.extent);
          ctx.set_uniform("OE_grid_major_every", g.major_line_every);
          ctx.set_uniform("OE_grid_sector_count", g.sector_count);
          ctx.set_uniform("OE_grid_polar", static_cast<uint32_t>(g.polar ? 1 : 0));
          ctx.set_uniform("OE_grid_show_axes", static_cast<uint32_t>(g.show_axes ? 1 : 0));
          ctx.draw_quad();
        }

        api->set_depth_mask(true);
        api->set_blending(false);
      };
    }

    render_graph::pass_executor make_scene_grids(const pipeline_pass_definition& def, render_pipeline* pl) {
      return make_grids(def, false);
    }

    /// the canvases that are things of the world are drawn in the world's own pass, and
    ///  every other over the finished picture
    bool draws_a_canvas(const render_data& data, bool things_of_the_world) {
      /// of the game's picture, only the main camera's part has the screen's canvases
      if (!things_of_the_world && data.game_picture && !data.screen_canvases) {
        return false;
      }
      return std::ranges::any_of(data.canvases, [things_of_the_world](const canvas_draw& canvas) -> bool {
        return (canvas.place == canvas_place::IN_WORLD) == things_of_the_world;
      });
    }

    /// canvases: each from the mesh kept for it, a draw for each run of it that shares a
    ///  texture. one of the screen is flat over the game's picture and behind nothing;
    ///  what is in the world is drawn from the farthest to the nearest, and so is one of
    ///  the screen in a view that is not the game's, which shows it in the world
    render_graph::pass_executor make_canvases(const pipeline_pass_definition& def, bool things_of_the_world) {
      struct ordered {
        float distance = 0.f;
        uint32_t index = 0;
      };
      return [pass = def.name, things_of_the_world, in_order = ostd::vector<ordered>{}](pass_context& ctx) mutable {
        const render_data& data = ctx.get_frame_data();
        if (!draws_a_canvas(data, things_of_the_world)) {
          return;
        }

        const auto began = std::chrono::steady_clock::now();
        uint32_t draws = 0;
        renderer& drawing = ctx.get_renderer();
        auto& api = drawing.rendering()->api();

        glm::mat4 world_to_clip{ 1.f };
        glm::vec3 seen_from{ 0.f };
        if (data.primary_camera != nullptr) {
          const gpu::camera_data view = data.primary_camera->to_gpu_data();
          world_to_clip = view.projection_matrix * view.view_matrix;
          seen_from = data.primary_camera->position;
        }

        in_order.clear();
        for (uint32_t i = 0; i < data.canvases.size(); ++i) {
          const canvas_draw& canvas = data.canvases[i];
          if ((canvas.place == canvas_place::IN_WORLD) != things_of_the_world || canvas.vertices.empty() || canvas.batches.empty()) {
            continue;
          }
          const bool flat = canvas.place == canvas_place::SCREEN && data.game_picture;
          in_order.push_back({ .distance = flat ? -1.f : glm::distance(seen_from, canvas.at), .index = i });
        }
        std::ranges::sort(in_order, [](const ordered& a, const ordered& b) -> bool {
          return a.distance != b.distance ? a.distance > b.distance : a.index < b.index;
        });

        /// a thing of the world is behind what is in front of it and in front of what
        ///  is behind. the game's UI is behind nothing in the game's picture; another
        ///  view shows it where it is in the world, and never in front of anything else
        ///  that is drawn here
        api->set_blending(true);
        api->set_depth_test(things_of_the_world || !data.game_picture);
        api->set_depth_mask(false);
        ctx.set_uniform("OE_canvas_texture", int32_t{ 0 });

        /// what is in the world is drawn twice: its colours with no depth written, since
        ///  all that is laid out on a canvas is at one depth and what is drawn later is
        ///  over what was drawn before; and then its depth alone, which puts it in front
        ///  of what is behind it for whatever is drawn after. the game's UI in the
        ///  game's own picture is in front of everything and has no depth to write
        constexpr uint32_t kOwnColours = 0;
        constexpr uint32_t kWorldsLight = 1;
        constexpr uint32_t kDepthAlone = 2;
        const uint32_t times = things_of_the_world || !data.game_picture ? 2 : 1;
        for (uint32_t pass_of_two = 0; pass_of_two < in_order.size() * times; ++pass_of_two) {
          const ordered& next = in_order[pass_of_two / times];
          const bool depth_alone = pass_of_two % times == 1;
          if (times == 2) {
            api->set_depth_mask(depth_alone);
            api->set_color_mask(!depth_alone);
          }
          ctx.set_uniform("OE_canvas_in_world", things_of_the_world ? kWorldsLight : depth_alone ? kDepthAlone :
                                                                                                   kOwnColours);
          const canvas_draw& canvas = data.canvases[next.index];
          const resource_handle kept = drawing.canvas_mesh(canvas);
          ctx.set_uniform("OE_canvas_to_clip", next.distance < 0.f ? canvas.to_clip : world_to_clip * canvas.to_world);
          for (const canvas_batch& batch : canvas.batches) {
            const bool textured = batch.texture.id != 0;
            const bool glyphs = textured && batch.distance_range > 0.f;
            ctx.set_uniform("OE_canvas_textured", uint32_t{ glyphs ? 2u : textured ? 1u :
                                                                                     0u });
            if (glyphs) {
              ctx.set_uniform("OE_canvas_distance_range", batch.distance_range);
            }
            if (textured) {
              api->bind_texture_resource(batch.texture, 0);
            }
            api->draw_mesh_range(kept, mesh::TRIANGLES, batch.first_vertex, batch.vertex_count);
            ++draws;
          }
        }

        api->set_color_mask(true);
        api->set_depth_mask(true);
        api->set_depth_test(true);
        api->set_blending(false);
        drawing.note_canvas_pass(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count(), draws);
      };
    }

    render_graph::pass_executor make_game_ui(const pipeline_pass_definition& def, render_pipeline* pl) {
      return make_canvases(def, false);
    }

    render_graph::pass_executor make_world_canvases(const pipeline_pass_definition& def, render_pipeline* pl) {
      return make_canvases(def, true);
    }

    /// the grids submitted for the debug overlay, in the overlay's own pass: behind
    ///   whatever the depth the pass was given says is nearer
    render_graph::pass_executor make_debug_grids(const pipeline_pass_definition& def, render_pipeline* pl) {
      return make_grids(def, true);
    }

    void upload_camera_buffer_per_frame(render_pipeline& r, const render_data& d, resource_handle h) {
      if (!d.primary_camera) {
        return;
      }

      auto gpu = d.primary_camera->to_gpu_data();
      /// the temporal anti-aliasing draws a view shifted by a part of a pixel: everything
      ///  drawn with this buffer is shifted alike, and what is culled or lit by is not
      if (d.view_shift != glm::vec2(0.f)) {
        glm::mat4 shifted{ 1.f };
        shifted[3][0] = d.view_shift.x * 2.f;
        shifted[3][1] = d.view_shift.y * 2.f;
        gpu.projection_matrix = shifted * gpu.projection_matrix;
      }
      r.upload_buffer(h, &gpu, sizeof(gpu));
    }

    void upload_light_buffer_per_frame(render_pipeline& r, const render_data& d, resource_handle h) {
      /// a frame with no light still gives the block a buffer: an upload of nothing is refused
      static const gpu::light kNoLight{};
      if (d.lights.empty()) {
        r.upload_to_handle(h, &kNoLight, sizeof(gpu::light));
        return;
      }
      /// the lights there are, and no more than the shaders are told of
      r.upload_to_handle(h, d.lights.data(), std::min(d.lights.size(), gpu::kMaxLights) * sizeof(gpu::light));
    }

    void upload_simulation_environment_buffer_per_frame(render_pipeline& r, const render_data& d, resource_handle h) {
      r.upload_to_handle(h, &d.simulation_environment, sizeof(gpu::simulation_environment_buffer));
    }

    void upload_palette_buffer_per_frame(render_pipeline& r, const render_data& d, resource_handle h) {
      /// a frame with nothing posed still gives the block a buffer: an upload of nothing is refused
      static const glm::mat4 kNoPose{ 1.f };
      if (d.palettes.empty()) {
        r.upload_to_handle(h, &kNoPose, sizeof(glm::mat4));
        return;
      }
      r.upload_to_handle(h, d.palettes.data(), d.palettes.size() * sizeof(glm::mat4));
    }

    void upload_instance_buffer_per_frame(render_pipeline& r, const render_data& d, resource_handle h) {
      /// a frame with nothing drawn still gives the block a buffer: an upload of nothing is refused
      static const gpu::instance kNothing{};
      if (d.instances.empty()) {
        r.upload_to_handle(h, &kNothing, sizeof(gpu::instance));
        return;
      }
      r.upload_to_handle(h, d.instances.data(), d.instances.size() * sizeof(gpu::instance));
    }

    void upload_instance_before_buffer_per_frame(render_pipeline& r, const render_data& d, resource_handle h) {
      /// a frame nothing is blurred in sends one matrix: the block has its buffer and no
      ///  shader reads it
      static const glm::mat4 kStill{ 1.f };
      if (d.instances.empty() || !keeps_motion(d.post, d.volumes)) {
        r.upload_to_handle(h, &kStill, sizeof(glm::mat4));
        return;
      }
      if (d.instances_before.size() == d.instances.size()) {
        r.upload_to_handle(h, d.instances_before.data(), d.instances_before.size() * sizeof(glm::mat4));
        return;
      }
      /// an instance with none has not moved
      ostd::frame_vector<glm::mat4> whole;
      whole.reserve(d.instances.size());
      for (size_t at = 0; at < d.instances.size(); ++at) {
        whole.push_back(at < d.instances_before.size() ? d.instances_before[at] : d.instances[at].model);
      }
      r.upload_to_handle(h, whole.data(), whole.size() * sizeof(glm::mat4));
    }

    void upload_palette_before_buffer_per_frame(render_pipeline& r, const render_data& d, resource_handle h) {
      static const glm::mat4 kNoPose{ 1.f };
      if (d.palettes.empty() || !keeps_motion(d.post, d.volumes)) {
        r.upload_to_handle(h, &kNoPose, sizeof(glm::mat4));
        return;
      }
      /// poses with none of the frame before have not moved: this frame's stand for them
      const bool kept = d.palettes_before.size() == d.palettes.size();
      const ostd::frame_vector<glm::mat4>& sent = kept ? d.palettes_before : d.palettes;
      r.upload_to_handle(h, sent.data(), sent.size() * sizeof(glm::mat4));
    }

  }  // namespace detail
}  // namespace other