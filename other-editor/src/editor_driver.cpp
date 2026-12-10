/**
 * \file editor_driver.cpp
 **/
#include "editor_driver.hpp"

#include <algorithm>
#include <cmath>

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_keycode.h>
#include <glm/gtc/constants.hpp>

#include "core/profiler.hpp"
#include "file/path_helpers.hpp"
#include "serialization/scene_serializer.hpp"
#include "thread/thread_safety.hpp"

#include "gpu_resource/texture.hpp"
#include "model/vertex.hpp"
#include "renderer/colors.hpp"
#include "renderer/probe_grid.hpp"
#include "renderer/renderer_backend.hpp"
#include "script/scripting_environment.hpp"

#include "object/camera_component.hpp"
#include "object/light_component.hpp"
#include "object/physics_component.hpp"
#include "object/post_volume_component.hpp"
#include "object/probe_grid_component.hpp"
#include "object/reflection_probe_component.hpp"
#include "object/render_component.hpp"
#include "object/scene_object.hpp"
#include "scene/object_transforms.hpp"
#include "scene/scene.hpp"

#include "driver/systems/project_system.hpp"
#include "driver/systems/scene_system.hpp"
#include "driver/systems/vm_system.hpp"
#include "scripting/game_input.hpp"
#include "ui/render-pipeline-ui/render_pipeline_editor.hpp"
#include "ui/render-pipeline-ui/render_pipeline_viewer.hpp"
#include "ui/viewport/viewport.hpp"

#include "services/editor_bindings.hpp"
#include "services/editor_lua.hpp"

namespace other {

  void editor_driver::on_system_initialization() {
    PROFILE_SECTION("editor_driver::on_system_initialization");
    bindings::set_editor_services(&context);
    context.driver_ptr = this;
    context.send_playback_command = [this](const std::string_view command) {
      trigger_event("scene.playback-command", value{ std::string{ command } });
    };
    context.save_scene = [this]() -> bool {
      return save_active_scene();
    };
    context.save_scene_copy = [this](const filepath& file) -> bool {
      return save_active_scene_copy(file);
    };
    context.show_folder_dialog = [this]() {
      /// answered on the dialog's own thread, with nothing when it was cancelled
      const auto picked = [](void* userdata, const char* const* filelist, int32_t filter) -> void {
        if (userdata != nullptr && filelist != nullptr && filelist[0] != nullptr) {
          static_cast<editor_context*>(userdata)->folder_was_picked(filelist[0]);
        }
        if (userdata != nullptr) {
          static_cast<editor_context*>(userdata)->dialog_closed();
        }
      };
      get_kernel().get_core_system<rendering_system>().show_open_folder_dialog(picked, &context, 0);
    };
    context.show_file_dialog = [this]() {
      const auto picked = [](void* userdata, const char* const* filelist, int32_t filter) -> void {
        if (userdata != nullptr && filelist != nullptr && filelist[0] != nullptr) {
          static_cast<editor_context*>(userdata)->file_was_picked(filelist[0]);
        }
        if (userdata != nullptr) {
          static_cast<editor_context*>(userdata)->dialog_closed();
        }
      };
      get_kernel().get_core_system<rendering_system>().show_open_file_dialog(picked, &context, 0);
    };
    context.begin_asset_load = [this](const std::string_view path) -> natural_t {
      return begin_asset_load(filepath{ path });
    };
    context.list_scenes = [this](ostd::vector<editor_services::scene_listing>& listed) {
      auto& kernel = get_kernel();
      const project& current_project = kernel.get_core_system<project_system>().get_project();
      const natural_t starting_scene_id = current_project.get_starting_scene_id();
      const scene* active = get_active_scene();
      auto& graph = kernel.get_core_system<scene_system>().get_scene_graph();
      /// two of the project's names can be one scene's: the first is what it is listed as
      for (const project::scene& entry : current_project.get_scenes()) {
        if (entry.scene_id == 0 || std::ranges::contains(listed, entry.scene_id, &editor_services::scene_listing::id)) {
          continue;
        }
        listed.push_back({
          .id = entry.scene_id,
          .name = entry.name,
          .scene_name = entry.path.filename().stem().string(),
          .active = active != nullptr && active->id == entry.scene_id,
          .starting = starting_scene_id != 0 && starting_scene_id == entry.scene_id,
          .loaded = entry.load_state == scene_load_state::LOADED && graph.has_scene(entry.scene_id),
        });
      }
      /// one loaded from a file by hand is none of the project's, and has its file's name
      for (const auto& node : graph) {
        if (node.value == nullptr || std::ranges::contains(listed, node.value->id, &editor_services::scene_listing::id)) {
          continue;
        }
        const scene& s = *node.value;
        listed.push_back({ .id = s.id, .name = s.name, .scene_name = s.name, .active = active != nullptr && active->id == s.id, .starting = false, .loaded = true });
      }
    };
    /// a small picture is a texture of the editor's own, never an asset
    context.thumbnails.upload = [this](const thumbnail_cache::pixels& made, uint64_t& out_handle) -> natural_t {
      static natural_t count = 0;
      renderer& draws = get_renderer();
      const resource_handle handle = draws.create_resource(std::format("editor-thumbnail-{}", ++count), resource_type::TEXTURE);
      if (handle.id == 0) {
        return 0;
      }
      texture& picture = draws.get_resource<texture>(handle);
      picture.set_type(texture::tex_type::TEXTURE_2D)
        .set_format(texture::format::RGBA8)
        .set_size(static_cast<uint32_t>(made.width), static_cast<uint32_t>(made.height))
        .set_generate_mips(false)
        .set_filter(texture::filter::LINEAR, texture::filter::LINEAR)
        .set_wrap_mode(texture::wrap::CLAMP_TO_EDGE, texture::wrap::CLAMP_TO_EDGE)
        .set_data(const_cast<uint8_t*>(made.rgba.data()), made.rgba.size());
      picture.finalize_texture();
      /// the pixels are the cache's: nothing is left pointing at them
      picture.data = nullptr;
      picture.data_size = 0;
      out_handle = handle.id;
      return static_cast<natural_t>(picture.get_imgui_texture_id());
    };
    context.thumbnails.release = [this](uint64_t handle) {
      get_renderer().destroy_resource(resource_handle{ handle, resource_type::TEXTURE });
    };
    /// the pictures of materials and models: read off the frame, and drawn here one a
    ///  frame, in a frame that has room for one
    context.picture_state.enabled = get_config_value<bool>("editor.asset-pictures", true);
    context.pictures.finishes_a_frame = 1;
    context.pictures.make = [](const filepath& file) -> prepared_picture {
      return asset_pictures::prepare(file);
    };
    context.pictures.may_finish = [this]() -> bool {
      return picture_drawer.has_room();
    };
    context.pictures.finish = [this](prepared_picture& made) -> finished_picture {
      return picture_drawer.finish(*this, context, preview, made);
    };
    context.pictures.release = [this](uint64_t handle) {
      get_renderer().destroy_resource(resource_handle{ handle, resource_type::TEXTURE });
    };
    /// the material editor's copy: what a pipeline has materials say, the textures a
    ///  copy names, the copy drawn on the ball, and a saved one handed to the engine
    context.preview.enabled = get_config_value<bool>("editor.material-preview", true);
    context.graph_preview.enabled = get_config_value<bool>("editor.animation-graph-preview", true);
    context.materials.layout = [this]() -> const material_layout* {
      const render_pipeline* draws = get_renderer().get_pipeline("default-instancing");
      return draws != nullptr && draws->get_definition().materials.has_value() ? &*draws->get_definition().materials : nullptr;
    };
    context.materials.resolve_textures = [this](material& mat, const filepath& file) {
      /// as the engine does when it loads a material: a texture is another asset, named
      ///  from where the material's file is
      auto& assets = get_kernel().get_core_system<asset_system>().get_asset_manager();
      auto* files = subsystem<file_system>::get();
      mat.texture_hashes.clear();
      std::error_code ec;
      const filepath whole = std::filesystem::absolute(file, ec);
      for (const auto& [slot, written] : mat.texture_paths) {
        if (written.empty()) {
          continue;
        }
        filepath texture = resolve_relative(whole, written);
        if (!std::filesystem::exists(texture, ec)) {
          continue;
        }
        if (files != nullptr && files->deep_search_for_mount(texture).is_valid()) {
          texture = absolute_of(virtualize(texture));
        }
        if (const natural_t id = assets->load_asset(texture); id != 0) {
          mat.texture_hashes[slot] = assets->get_asset_hash(id);
        }
      }
      /// and its own shader, read as the engine reads it when it loads the material
      mat.surface_hash = 0;
      if (renderer_backend* backend = subsystem<renderer_backend>::get(); backend != nullptr && !mat.surface_path.empty()) {
        mat.surface_hash = backend->load_surface_shader(resolve_relative(whole, mat.surface_path));
      }
    };
    context.materials.surface_of = [](natural_t hash) -> const surface_shader* {
      renderer_backend* backend = subsystem<renderer_backend>::get();
      return backend != nullptr ? backend->get_surface_shader(hash) : nullptr;
    };
    context.materials.show = [this](const material& mat) {
      if (renderer_backend* backend = subsystem<renderer_backend>::get(); backend != nullptr) {
        backend->update_material(material_preview::material_handle(), mat);
      }
      context.preview.stale = true;
    };
    context.materials.apply = [this](const filepath& file, const material& mat) {
      /// the engine reads the file again when it notices it was written; until then what
      ///  is drawn with the material would be drawn with what the file was
      renderer_backend* backend = subsystem<renderer_backend>::get();
      const natural_t id = get_asset_id_from_path(file);
      const natural_t handle = id != 0 ? get_asset_hash(id) : 0;
      if (backend != nullptr && handle != 0 && backend->get_material(handle) != nullptr) {
        backend->update_material(handle, mat);
      }
    };
    /// where an animation graph's nodes are drawn is kept with the open project
    context.animation_graphs.data_folder = [this]() -> filepath {
      const opt<filepath>& project_file = get_kernel().get_core_system<project_system>().get_project_file();
      return project_file.has_value() ? editor_data_folder(*project_file) : filepath{};
    };
    /// the scene graph as the editor changes it: the open project takes the file as it
    ///  was just written, without waiting to notice that it changed
    context.scene_graph.file_was_written = [this]() {
      get_kernel().get_core_system<project_system>().project_file_changed();
    };
    context.scene_graph.has_function = [this](const transition_function& function) -> bool {
      return get_kernel().get_core_system<scene_system>().has_transition_function(function);
    };
    context.scene_graph.list_functions = [this](transition_function::language written_in, ostd::vector<std::string>& listed) {
      auto& kernel = get_kernel();
      switch (written_in) {
        case transition_function::language::LUA: {
          auto& projects = kernel.get_core_system<project_system>();
          if (projects.has_project_lua() && projects.get_project_lua().is_open()) {
            listed.append_range(projects.get_project_lua().functions());
          }
        } break;

        case transition_function::language::OCMD: {
          if (!kernel.has_core_system<vm_system>()) {
            break;
          }
          for (const callable_block& block : kernel.get_core_system<vm_system>().project_program().blocks()) {
            if (block.kind == callable_kind::FUNCTION && !std::ranges::contains(listed, block.key)) {
              listed.push_back(block.key);
            }
          }
          std::ranges::sort(listed);
        } break;

        /// C#'s are listed in C#, where they are found
        default: break;
      }
    };
    context.scene_graph.list_handlers = [this](ostd::vector<scene_graph_service::script_handler>& listed) {
      auto& kernel = get_kernel();
      if (!kernel.has_core_system<vm_system>()) {
        return;
      }
      for (const callable_block& block : kernel.get_core_system<vm_system>().project_program().blocks()) {
        if (block.kind == callable_kind::SCENE_EXIT || block.kind == callable_kind::SCENE_ENTER) {
          listed.push_back({ .on_enter = block.kind == callable_kind::SCENE_ENTER, .scene = block.key, .other = block.other });
        }
      }
    };
    context.scene_graph.standing_of = [this](const std::string_view name) -> scene_graph_service::scene_standing {
      auto& kernel = get_kernel();
      auto& projects = kernel.get_core_system<project_system>();
      if (!projects.has_project()) {
        return {};
      }
      const natural_t id = projects.get_project().scene_id_of(name);
      const scene* active = get_active_scene();
      return { .active = active != nullptr && id != 0 && active->id == id, .loaded = projects.get_project().load_state_of(name) };
    };
    if (subsystem<scripting_environment>::inert) {
      return;
    }

    /// the editor's C# API is loaded before the modules written against it, and its
    ///  bindings are the editor's own to make: the engine bound its own when it started
    auto* env = subsystem<scripting_environment>::get();
    OTHER_ASSERT(env != nullptr, "Scripting environment is not initialized.");
    const std::string api_path = get_config_value<std::string>("scripting.editor-api", "");
    ref<assembly> api = api_path.empty() ? nullptr : env->load_dotnet_module(api_path);
    if (api == nullptr) {
      CORE_LOG_ERROR("The editor's C# API was not loaded from scripting.editor-api ('{}'): the editor's C# windows will not work.", api_path);
      return;
    }
    api->driver_module = true;

    const size_t refused = bindings::bind_editor_functions(env->get_dotnet_host());
    if (refused > 0) {
      OTHER_CRITICAL_FAILURE("{} of the editor's functions could not be bound to OtherEditor.dll. The error above each says how its native and C# declarations differ.", refused);
    }
    editor_api_bound = true;

    /// what a project's own editor scripts are built against
    std::error_code ec;
    const filepath started_in = std::filesystem::current_path(ec);
    const auto engine_file = [&](const std::string_view key) -> filepath {
      const filepath named{ perform_tag_replacement(get_config_value<std::string>(key, "")) };
      return named.empty() || named.is_absolute() ? named : (started_in / named).lexically_normal();
    };
    context.project_editor_scripts.set_engine({
      .other_cs = engine_file("scripting.other-csharp"),
      .bindings = engine_file("scripting.dotnet-bindings"),
      .editor_api = engine_file("scripting.editor-api"),
      .configuration = get_project_build_config_string(),
      .working_folder = started_in,
    });
  }

  void editor_driver::on_early_initialize() {
    PROFILE_SECTION("editor_driver::on_early_initialize");
    auto& ui = get_ui();
    viewport_id = ui->register_window<ui::viewport>("viewport", context, *get_event_system(), get_renderer(), this);
    ui->register_window<ui::render_pipeline_viewer>("render-pipeline-viewer", context, *get_event_system());
    ui->register_window<ui::render_pipeline_editor>("render-pipeline-editor", context, *get_event_system());

    /// each state a project's Lua runs in is given the editor's services as it is made
    auto& projects = get_kernel().get_core_system<project_system>();
    if (projects.has_project_lua()) {
      projects.get_project_lua().add_binder([this](project_lua& made) { bind_editor_lua(made, context); });
    }
  }

  void editor_driver::on_initialize() {
    PROFILE_SECTION("editor_driver::on_initialize");
    CORE_LOG_INFO("Initialized editor driver.");

    auto* input_sys = subsystem<input_system>::get();
    OTHER_ASSERT(input_sys != nullptr, "Input system is null");
    input_sys->push_context("editor-controls");

    context.editor_camera.position = { 0.f, 1.f, 4.5f };
    context.editor_camera.look_at({ 0.f, 0.f, 0.f });
    context.view_camera = &context.editor_camera;
    context.camera_controller.focus_distance = glm::length(context.editor_camera.position);
    context.camera_controller.settings.move_speed = get_config_value<float>("editor.camera-move-speed", context.camera_controller.settings.move_speed);
    context.camera_controller.settings.look_sensitivity = get_config_value<float>("editor.camera-look-sensitivity", context.camera_controller.settings.look_sensitivity);
    context.snaps.move = get_config_value<float>("editor.snap-move", context.snaps.move);
    context.snaps.turn_degrees = get_config_value<float>("editor.snap-rotate", context.snaps.turn_degrees);
    context.snaps.scale = get_config_value<float>("editor.snap-scale", context.snaps.scale);
    context.view.grid = get_config_value<bool>("editor.grid", context.view.grid);

    get_event_system()->add_listener("scene.activated", [this](const value& data) {
      OTHER_ASSERT(data.type() == value_type::UINT64, "Expected scene.activated event data to be of type UINT64 representing the active scene ID.");
      context.current_selection.scene_ptr = get_active_scene();
      OTHER_ASSERT(context.current_selection.scene_ptr != nullptr, "Active scene pointer is null in scene.activated event listener.");
      context.reset_scene_edit_tracking();
      /// one that was left with edits that are not saved is not saved still. it is loaded
      ///  while it is the active one, kept or not
      const natural_t entered = data;
      if (std::erase(context.unsaved_scenes, entered) > 0) {
        context.forget_edit_history(/*now_unsaved=*/true);
        get_kernel().get_core_system<scene_system>().keep_scene(entered, false);
      }
    });
    get_event_system()->add_listener("scene.deactivated", [this](const value& data) {
      OTHER_ASSERT(data.type() == value_type::UINT64, "Expected scene.deactivated event data to be of type UINT64 representing the active scene ID.");
      /// object ids are per scene: what was selected in the scene that goes would name
      ///  unrelated objects in the one that comes
      context.current_selection.objects.clear();
      context.current_selection.scene_ptr = nullptr;
      /// its edits are only in the scene: one that is not saved stays loaded until it is
      const natural_t left = data;
      auto& projects = get_kernel().get_core_system<project_system>();
      if (context.has_unsaved_scene_edits() && projects.has_project() && projects.get_project().is_loaded() && !std::ranges::contains(context.unsaved_scenes, left)) {
        context.unsaved_scenes.push_back(left);
        get_kernel().get_core_system<scene_system>().keep_scene(left, true);
      }
      context.reset_scene_edit_tracking();
    });
    get_event_system()->add_listener("project.unloaded", [this](const value&) {
      context.unsaved_scenes.clear();
      context.opening_scene.reset();
      context.pending_scene_activation.reset();
    });

    /// undo, redo, save and the rest are commands, added by the editor's C# API now that
    ///  there is a menu bar for them: their menu items and their keys are the commands'
    if (editor_api_bound) {
      subsystem<scripting_environment>::get()->call_static_dotnet_method<void>("Other.Editor.EditorCommands", "Add");
    }

    auto& r = get_renderer();
    const ostd::vector<vertex_attribute> vtx = {
      { value_type::VEC3, "OE_position", 0, sizeof(glm::vec3) },
      { value_type::VEC4, "OE_color", 1, sizeof(glm::vec4) },
    };
    r.register_draw_stream(builtin_debug_streams::kLines, { .element_size = sizeof(debug_vertex), .max_per_frame = 1u << 16, .draw_recipe = { "debug_overlay", mesh::LINES, vtx } });
    r.register_draw_stream(builtin_debug_streams::kTris, { .element_size = sizeof(debug_vertex), .max_per_frame = 1u << 16, .draw_recipe = { "debug_overlay", mesh::TRIANGLES, vtx } });
    r.register_draw_stream(builtin_debug_streams::kPoints, { .element_size = sizeof(debug_vertex), .max_per_frame = 1u << 14, .draw_recipe = { "debug_overlay", mesh::POINTS, vtx } });
    r.register_draw_stream(builtin_debug_occluded_streams::kLines, { .element_size = sizeof(debug_vertex), .max_per_frame = 1u << 16, .draw_recipe = { "debug_overlay", mesh::LINES, vtx } });
    r.register_draw_stream(builtin_debug_occluded_streams::kTris, { .element_size = sizeof(debug_vertex), .max_per_frame = 1u << 16, .draw_recipe = { "debug_overlay", mesh::TRIANGLES, vtx } });
    r.register_draw_stream(builtin_debug_occluded_streams::kPoints, { .element_size = sizeof(debug_vertex), .max_per_frame = 1u << 14, .draw_recipe = { "debug_overlay", mesh::POINTS, vtx } });
    r.register_draw_stream(builtin_debug_streams::kMeshes, { .element_size = sizeof(debug_mesh_instance), .max_per_frame = 4096, .draw_recipe = {} });
    r.register_draw_stream(builtin_debug_streams::kMeshBones, { .element_size = sizeof(glm::mat4), .max_per_frame = kMaxBones * 64, .draw_recipe = {} });
    r.register_draw_stream(builtin_debug_outline_streams::kMeshes, { .element_size = sizeof(debug_mesh_instance), .max_per_frame = 4096, .draw_recipe = {} });
  }

  void editor_driver::on_build_driver_input_map(input_map& map) {
    PROFILE_SECTION("editor_driver::on_build_driver_input_map");
    /// the Scene View's camera flies with these while the right button is held over the
    ///  view: of move, 0 is to the right and 1 forward. the buttons themselves are read
    ///  as they are, since which one is held says what a drag does
    auto& ctx = map.add_context("editor-controls", true);
    ctx.add_action("move", action_value_type::AXIS_2D, false)
      // keyboard – each key contributes ±1 to one component
      .bind_key(key_code::W, modifier_flags::NONE, 1.f, 1)
      .bind_key(key_code::A, modifier_flags::NONE, -1.f, 0)
      .bind_key(key_code::S, modifier_flags::NONE, -1.f, 1)
      .bind_key(key_code::D, modifier_flags::NONE, 1.f, 0)
      // gamepad left stick
      .bind_gamepad_axis(gamepad_axis::LEFT_STICK_X, 0.5f, 1.f, 0)
      .bind_gamepad_axis(gamepad_axis::LEFT_STICK_Y, 0.5f, -1.f, 1);

    ctx.add_action("move_vertical", action_value_type::AXIS_1D)
      .bind_key(key_code::E, modifier_flags::NONE, 1.f)
      .bind_key(key_code::Q, modifier_flags::NONE, -1.f)
      .bind_gamepad_button(gamepad_button::RIGHT_BUMPER, 1.f)
      .bind_gamepad_button(gamepad_button::LEFT_BUMPER, -1.f);

    ctx.add_action("move_fast")
      .bind_key(key_code::LEFT_SHIFT, modifier_flags::NONE, 1.f);

    ctx.add_action("look", action_value_type::AXIS_2D)
      .bind_gamepad_axis(gamepad_axis::RIGHT_STICK_X, 0.5f, 1.f, 0)
      .bind_gamepad_axis(gamepad_axis::RIGHT_STICK_Y, 0.5f, 1.f, 1);
  }

  void editor_driver::on_rendering_pipeline_loaded(natural_t asset_id, render_pipeline* pipeline) {
    OTHER_ASSERT(pipeline != nullptr, "Loaded rendering pipeline is null.");
    PROFILE_SECTION("editor_driver::on_rendering_pipeline_loaded");
    const auto& definition = pipeline->get_definition();
    if (definition.name == "default-instancing") {
      auto& renderer_ptr = get_renderer();

      auto def = get_debug_overlay_pipeline_definition();
      def.name = "editor-debug-rendering";
      renderer_ptr.add_post_processing_pipeline("default-instancing", def.name, def);
      auto* source_pipeline = renderer_ptr.get_pipeline("default-instancing");
      OTHER_ASSERT(source_pipeline != nullptr, "Source pipeline 'default-instancing' not found when setting up editor debug overlay.");

      /// the overlay is drawn over the scene's picture and behind what the scene's depth
      ///  says is nearer. linked and not registered once: the scene pipeline's textures
      ///  are other textures after the window changes size
      const std::string& src_frame = source_pipeline->get_definition().display_texture_name;
      OTHER_ASSERT(!src_frame.empty(), "The default-instancing pipeline names no display texture for the editor's overlay to draw over.");
      renderer_ptr.link_texture_resource(def.name, "frame", "default-instancing", src_frame);
      renderer_ptr.link_texture_resource(def.name, "depth", "default-instancing", "scene_depth");

      viewport_id = context.register_viewport("editor-viewport", "Scene View", "editor-debug-rendering");
      /// the Scene View is the world from the editor's own camera, and not the game's
      ///  picture: the game's UI is laid out for that, and is shown here in the world
      for (viewport& view : get_kernel().get_core_system<rendering_system>().get_viewports()) {
        if (view.id == viewport_id) {
          view.game_ui = false;
        }
      }
      preview.pipeline_loaded(*this);
      graph_preview.pipeline_loaded(*this);
      picture_drawer.pipeline_loaded(*this);
    }
  }

  void editor_driver::on_rendering_pipeline_unloaded(natural_t asset_id, render_pipeline* pipeline) {
    OTHER_ASSERT(pipeline != nullptr, "Unloaded rendering pipeline is null.");
    PROFILE_SECTION("editor_driver::on_rendering_pipeline_unloaded");
    const auto& definition = pipeline->get_definition();
    if (definition.name == "default-instancing") {
      preview.pipeline_unloaded(*this);
      graph_preview.pipeline_unloaded(*this);
      picture_drawer.pipeline_unloaded(*this);
      get_renderer().remove_pipeline("editor-debug-rendering");
      context.remove_viewport(viewport_id);
    }
  }

  void editor_driver::on_begin_frame(render_data* data) {
    PROFILE_SECTION("editor_driver::on_begin_frame");
    /// before the views are drawn, and whether or not there is a scene to draw in them.
    ///  one more drawing in a frame at most: the ball first, and a picture for the
    ///  browser only in a frame the ball left alone
    const bool ball_drawn = preview.draw(*this, context.preview);
    /// the graph's model is drawn every frame while it moves: its window's own cost
    const bool graph_drawn = graph_preview.draw(*this, context);
    picture_drawer.frame(*this, context, ball_drawn || graph_drawn);
    if (data == nullptr) {
      return;
    }

    auto* scene = get_active_scene();
    if (scene == nullptr) {
      return;
    }

    auto draw = get_renderer().debug();
    /// shapes that stand in the world, and are hidden by what stands in front of them
    auto in_world = get_renderer().debug_occluded();
    /// meshes that are not drawn again but have a line drawn round them
    auto outlined = get_renderer().debug_outlined();

    if (context.view.grid) {
      submit_ground_grid();
    }

    if (scene->physics_debug_rendering()) {
      PROFILE_SECTION("editor_driver::on_begin_frame--physics_debug");
      scene->sync_edit_mode_physics_poses();  /// colliders track entity edits while not playing
      if (physics_world* world = scene->physics(); world != nullptr) {
        physics_api::physics_render_debug_data physics_debug = world->get_debug_render_data();
        for (size_t i = 0; i < physics_debug.debug_lines.size(); ++i) {
          draw.line(physics_debug.debug_lines[i].start, physics_debug.debug_lines[i].end, physics_debug.debug_line_colors[i]);
        }
        for (size_t i = 0; i < physics_debug.debug_triangles.size(); ++i) {
          const auto& tri = physics_debug.debug_triangles[i];
          glm::vec4 color = physics_debug.debug_triangle_colors[i];
          color.a = 0.25f;  /// any solid geometry jolt emits reads as a tint, not a wall
          draw.triangle(tri.v0, tri.v1, tri.v2, color);
        }
      }
    }

    if (context.has_selection()) {
      PROFILE_SECTION("editor_driver::on_begin_frame--selection_overlay");
      for (const auto& obj_id : context.current_selection.objects) {
        if (!scene->is_visible(obj_id)) {
          continue;
        }

        auto& obj = scene->get_object(obj_id);
        auto world_trans = scene->get_world_transform(obj_id);

        /// what is selected has an outline round it, in the pose it is drawn in.
        ///  obj_model.source stays null until the model asset finishes its async load, and
        ///  one the renderer has let go of has nothing uploaded until the scene takes the next
        if (auto* render = scene->try_get_component<render_component>(obj.id);
            render != nullptr && render->visible && render->obj_model.source != nullptr && render->obj_model.source->uploaded()) {
          outlined.mesh(render->obj_model.source->get_mesh_handle(), world_trans, basic_colors::kWhite, false, render->obj_model.bone_matrices);
        }

        if (auto* pl_comp = scene->try_get_component<point_light_component>(obj.id);
            pl_comp != nullptr) {
          glm::vec4 world_light_pos = world_trans * glm::vec4(pl_comp->light.position, 1.f);
          in_world.sphere(glm::vec3(world_light_pos), 0.2, pl_comp->light.color, 32);
          /// how far it reaches
          in_world.sphere(glm::vec3(world_light_pos), std::max(pl_comp->light.range, 0.01f), pl_comp->light.color * glm::vec4(1.f, 1.f, 1.f, 0.35f), 32);
        }

        if (auto* probe = scene->try_get_component<reflection_probe_component>(obj.id);
            probe != nullptr) {
          /// the box its light is in, and inside it where its light is whole
          const glm::vec3 middle = glm::vec3(world_trans[3]);
          const glm::vec3 half = glm::max(probe->box_size, glm::vec3(0.01f)) * 0.5f;
          in_world.sphere(middle, 0.2, basic_colors::kWhite, 32);
          in_world.aabb(middle - half, middle + half, basic_colors::kWhite);
          const glm::vec3 whole = half - glm::vec3(std::max(probe->fade, 0.f));
          if (probe->fade > 0.f && whole.x > 0.f && whole.y > 0.f && whole.z > 0.f) {
            in_world.aabb(middle - whole, middle + whole, basic_colors::kWhite * glm::vec4(1.f, 1.f, 1.f, 0.35f));
          }
        }

        if (auto* volume = scene->try_get_component<post_volume_component>(obj.id);
            volume != nullptr) {
          /// the box a camera has its values in, and inside it where they are whole
          const glm::vec3 middle = glm::vec3(world_trans[3]);
          const glm::vec3 half = glm::max(volume->box_size, glm::vec3(0.01f)) * 0.5f;
          in_world.aabb(middle - half, middle + half, basic_colors::kWhite);
          const glm::vec3 whole = half - glm::vec3(std::max(volume->fade, 0.f));
          if (volume->fade > 0.f && whole.x > 0.f && whole.y > 0.f && whole.z > 0.f) {
            in_world.aabb(middle - whole, middle + whole, basic_colors::kWhite * glm::vec4(1.f, 1.f, 1.f, 0.35f));
          }
        }

        if (auto* grid = scene->try_get_component<probe_grid_component>(obj.id);
            grid != nullptr) {
          /// its box, and a mark where each probe stands
          const grid_source placed{
            .place = glm::vec3(world_trans[3]),
            .half_size = glm::max(grid->size, glm::vec3(0.01f)) * 0.5f,
            .counts = { grid->count_x, grid->count_y, grid->count_z },
          };
          in_world.aabb(placed.place - placed.half_size, placed.place + placed.half_size, basic_colors::kWhite);
          const glm::uvec3 cells = grid_counts(placed.counts);
          for (uint32_t slot = 0; slot < cells.x * cells.y * cells.z; ++slot) {
            in_world.sphere(grid_probe_place(placed, slot), 0.1, basic_colors::kWhite, 8);
          }
        }

        if (auto* spot = scene->try_get_component<spot_light_component>(obj.id);
            spot != nullptr) {
          /// its cone out to its range: the ring it ends on, and four edges from the light to it
          constexpr int kRingSteps = 32;
          const glm::vec3 from = glm::vec3(world_trans[3]);
          const glm::vec3 along = glm::normalize(object_transforms::forward(*scene, obj.id));
          const glm::vec3 across = glm::normalize(object_transforms::right(*scene, obj.id));
          const glm::vec3 over = glm::normalize(object_transforms::up(*scene, obj.id));
          const float half = glm::radians(std::clamp(spot->angle, 1.f, 179.f) * 0.5f);
          const float range = std::max(spot->range, 0.01f);
          const auto on_ring = [&](int step) -> glm::vec3 {
            const float turn = glm::two_pi<float>() * static_cast<float>(step) / static_cast<float>(kRingSteps);
            return from + (along * std::cos(half) + (across * std::cos(turn) + over * std::sin(turn)) * std::sin(half)) * range;
          };
          in_world.sphere(from, 0.2, spot->color, 32);
          for (int step = 0; step < kRingSteps; ++step) {
            in_world.line(on_ring(step), on_ring(step + 1), spot->color);
            if (step % (kRingSteps / 4) == 0) {
              in_world.line(from, on_ring(step), spot->color);
            }
          }
        }

        if (auto* camera_comp = scene->try_get_component<camera_component>(obj.id);
            camera_comp != nullptr) {
          camera::clip_planes save = camera_comp->camera.clip;
          constexpr camera::clip_planes debug_clip{
            .near_plane = 0.33f,
            .far_plane = 15.f,
          };
          /// render camera pose comes from camera.position/direction, not the object transform, so
          ///  inverse(view_proj) alone is the NDC->world map; image_size = the scene viewport's actual aspect
          camera_comp->camera.clip = debug_clip;
          glm::mat4 view_proj = camera_comp->camera.get_projection_matrix(glm::ivec2(camera_comp->camera.image_size)) * camera_comp->camera.get_view_matrix();
          camera_comp->camera.clip = save;
          in_world.frustum(glm::inverse(view_proj), basic_colors::kBlue);
        }
      }
    }
  }

  void editor_driver::on_render() {
    /// a view is drawn for whoever shows it, and its window says so each frame as the UI
    ///  is drawn, which is next. until then no one has: with the window that holds the
    ///  views closed no one will, and the scene is not drawn for a picture nobody sees
    for (viewport& view : get_kernel().get_core_system<rendering_system>().get_viewports()) {
      view.visible = false;
    }
  }

  void editor_driver::on_ui_render() {
    PROFILE_SECTION("editor_driver::on_ui_render");
    /// a project's Lua can add a command before the editor's own list is there
    context.commands.give_waiting();
    bindings::run_editor_frame_function();
  }

  void editor_driver::on_shutdown_request() {
    PROFILE_SECTION("editor_driver::on_shutdown_request");
    /// a compile reads the project through its mount and links against the VM's devices. the
    ///  project is unloaded next and the VM goes soon after, so the compile is waited for here
    context.compile.session.wait();
  }

  void editor_driver::on_shutdown() {
    PROFILE_SECTION("editor_driver::on_shutdown");
    /// only a compile started after the shutdown was asked for can still be running
    context.compile.session.wait();
    /// its textures are the renderer's, which goes after this
    context.thumbnails.clear();
    context.pictures.clear();
    picture_drawer.stop(*this);
    context.materials.close();
    context.project_editor_scripts.close();
    graph_preview.stop(*this);
    preview.stop(*this);
    if (renderer_backend* backend = subsystem<renderer_backend>::get(); backend != nullptr && backend->get_material(material_preview::material_handle()) != nullptr) {
      backend->remove_material(material_preview::material_handle());
    }
    context.remove_all_viewports();
    bindings::set_editor_services(nullptr);
    context.driver_ptr = nullptr;
  }

  void editor_driver::update_running() {
    PROFILE_SECTION("editor_driver::update_running");
    auto& kernel = get_kernel();
    auto& rendering_sys = kernel.get_core_system<rendering_system>();

    auto& scenes = kernel.get_core_system<scene_system>();
    /// a scene that is unsaved is kept for that, whatever else asked for it
    const auto let_go = [this, &scenes](natural_t scene_id) -> void {
      if (!std::ranges::contains(context.unsaved_scenes, scene_id)) {
        scenes.keep_scene(scene_id, false);
      }
    };
    if (context.pending_scene_activation.has_value()) {
      const natural_t scene_id = *context.pending_scene_activation;
      context.pending_scene_activation.reset();
      /// one asked for while another was on its way takes its place
      if (context.opening_scene.has_value() && *context.opening_scene != scene_id) {
        let_go(*context.opening_scene);
        context.opening_scene.reset();
      }

      /// the scene can leave the project between the click and this update
      const bool loaded_by_hand = scenes.get_scene_graph().has_scene(scene_id) && scenes.load_state_of(scene_id) == scene_load_state::UNKNOWN;
      if (loaded_by_hand) {
        context.current_selection.objects.clear();
        scenes.set_scene_to_active(scene_id);
      } else if (scenes.load_state_of(scene_id) == scene_load_state::UNKNOWN) {
        CORE_LOG_WARN("Scene with ID {} is no longer one of the project's; not activating it.", scene_id);
      } else {
        /// only the scene in the editor is loaded: this one is loaded first, kept for it
        context.opening_scene = scene_id;
        scenes.keep_scene(scene_id, true);
      }
    }
    if (context.opening_scene.has_value()) {
      const natural_t scene_id = *context.opening_scene;
      const scene_load_state state = scenes.load_state_of(scene_id);
      if (state == scene_load_state::LOADED && scenes.get_scene_graph().has_scene(scene_id)) {
        context.opening_scene.reset();
        /// object ids are per scene, a kept selection would point at unrelated objects
        context.current_selection.objects.clear();
        scenes.set_scene_to_active(scene_id);
        /// the scene that was left is unloaded now, unless it is kept for its edits
        let_go(scene_id);
      } else if (state == scene_load_state::FAILED || state == scene_load_state::UNKNOWN) {
        CORE_LOG_ERROR("The scene with ID {} could not be loaded; the scene in the editor stays as it is.", scene_id);
        context.opening_scene.reset();
        let_go(scene_id);
      }
    }

    auto* s = get_active_scene();
    if (s != nullptr) {
      for (auto& vp : rendering_sys.get_viewports()) {
        OTHER_ASSERT(vp.pipeline != nullptr, "Viewport '{}' has null pipeline.", vp.name);
        if (vp.cam != nullptr) {
          continue;
        }

        vp.cam = s->get_primary_camera();
      }
    }

    context.keep_working_folder();
    context.thumbnails.tick();
    context.tick_selection();
    context.tick_edit_tracker();
    prefab_edits::tick(context);
    /// the graph is the file's: read again when the project's file changed, and another
    ///  graph when another project is open
    auto& projects = kernel.get_core_system<project_system>();
    const bool open = projects.has_project() && projects.get_project().is_loaded();
    context.scene_graph.follow(open ? projects.get_project_file() : std::nullopt, projects.project_file_revision());
    if (editor_api_bound) {
      editor_scripts_project scripts_of = {};
      if (open && projects.get_project_file().has_value()) {
        const project& current = projects.get_project();
        scripts_of = { .folder = projects.get_project_file()->parent_path(), .game_project = current.script_project_path(), .game_assembly = current.loaded_script_assembly() };
      }
      context.project_editor_scripts.tick(get_job_system(), scripts_of, frame_seconds());
    }
    update_input();
  }

  void editor_driver::on_scene_activated(natural_t scene_id) {
    PROFILE_SECTION("editor_driver::on_scene_activated");
    auto* s = get_kernel().get_core_system<scene_system>().get_scene(scene_id);
    OTHER_ASSERT(s != nullptr, "Activated scene with ID {} not found in scene system.", scene_id);

    context.scene_viewport_handle = context.register_viewport("scene-viewport", "Game View", "default-instancing", s->get_primary_camera());
  }

  void editor_driver::on_scene_played(natural_t scene_id) {
    context.capture_playback_selection();
  }

  void editor_driver::on_scene_stopped(natural_t scene_id) {
    context.restore_playback_selection();
  }

  void editor_driver::on_scene_deactivated(natural_t scene_id) {
    context.remove_viewport(context.scene_viewport_handle);
  }

  void editor_driver::update_input() {
    PROFILE_SECTION("editor_driver::update_input");
    auto* input_sys = subsystem<input_system>::get();
    OTHER_ASSERT(input_sys != nullptr, "Input system is null");

    const viewport& vp = context.get_viewport(viewport_id);
    if (vp.cam != &context.editor_camera) {
      return;
    }

    /// degrees a second with a gamepad's stick pushed all the way
    constexpr float kStickTurnRate = 120.f;

    const float seconds = static_cast<float>(frame_seconds());
    const glm::vec2 move = input_sys->get_action_value_2d("move");
    const glm::vec2 look = input_sys->get_action_value_2d("look");
    const bool alt = (static_cast<uint8_t>(input_sys->get_active_modifiers()) & static_cast<uint8_t>(modifier_flags::ALT)) != 0;

    const editor_camera_input in{
      .over_view = vp.hovered,
      .look_held = input_sys->is_mouse_down(mouse_button::RIGHT),
      .pan_held = input_sys->is_mouse_down(mouse_button::MIDDLE),
      .orbit_held = alt && input_sys->is_mouse_down(mouse_button::LEFT),
      .pointer_delta = input_sys->current_state().mouse.delta,
      .turn_degrees = glm::length(look) > 0.01f ? look * kStickTurnRate * seconds : glm::vec2{ 0.f, 0.f },
      .wheel = input_sys->get_mouse_scroll().y,
      .move = { move.x, input_sys->get_action_value("move_vertical"), move.y },
      .fast = input_sys->is_action_pressed("move_fast"),
      .seconds = seconds,
      .view_height = static_cast<float>(vp.size.y),
    };
    context.camera_controller.update(context.editor_camera, in);

    /// while looking round the pointer is held where it is and hidden: it would leave the
    ///  view, and the window, long before a turn is done
    const bool looking = context.camera_controller.current_drag() == editor_camera_controller::drag::LOOK;
    if (looking != pointer_held_for_look) {
      /// one hold of the window's with a game's locked pointer
      game_input::set_editor_pointer_held(looking);
      pointer_held_for_look = looking;
    }
  }

  void editor_driver::on_create_project() {
    auto& ui = get_ui();
    ui->open_window("project-creator");
  }

  bool editor_driver::save_active_scene() {
    PROFILE_SECTION("editor_driver::save_active_scene");
    scene* s = get_active_scene();
    if (s == nullptr) {
      CORE_LOG_WARN("No active scene to save.");
      return false;
    }

    if (!s->source_path.has_value()) {
      CORE_LOG_ERROR("Scene '{}' has no scene document path to save to (in-memory scenes cannot be saved yet).", s->name);
      return false;
    }

    /// an edit still being made is closed first, so what is written is what is marked as saved
    if (context.edit_tracker.session_active) {
      context.edit_tracker.idle_frames = editor_context::scene_edit_tracker::kIdleFramesToCommit;
      context.tick_edit_tracker();
    }

    /// an instance of a prefab is written as what it has that the prefab does not
    const serialization::scene_document doc = prefab_edits::document_to_save(context, *s);
    if (!serialization::save_scene_document(doc, *s->source_path)) {
      CORE_LOG_ERROR("Failed to save scene '{}' to '{}'.", s->name, s->source_path->string());
      return false;
    }
    CORE_LOG_INFO("Saved scene '{}' to '{}' ({} objects).", s->name, s->source_path->string(), doc.objects.size());
    context.mark_scene_saved();
    return true;
  }

  bool editor_driver::save_active_scene_copy(const filepath& file) {
    PROFILE_SECTION("editor_driver::save_active_scene_copy");
    scene* s = get_active_scene();
    if (s == nullptr) {
      CORE_LOG_WARN("No active scene to save a copy of.");
      return false;
    }

    /// as a save does: what is written is the scene with the edit being made in it
    if (context.edit_tracker.session_active) {
      context.edit_tracker.idle_frames = editor_context::scene_edit_tracker::kIdleFramesToCommit;
      context.tick_edit_tracker();
    }

    const serialization::scene_document doc = prefab_edits::document_to_save(context, *s);
    if (!serialization::save_scene_document(doc, file)) {
      CORE_LOG_ERROR("Failed to save a copy of scene '{}' to '{}'.", s->name, file.string());
      return false;
    }
    CORE_LOG_INFO("Saved a copy of scene '{}' to '{}' ({} objects).", s->name, file.string(), doc.objects.size());
    return true;
  }

  void editor_driver::submit_ground_grid() {
    PROFILE_SECTION("editor_driver::submit_ground_grid");
    /// how many cells out from its middle the grid goes, and how many make a heavy line
    constexpr uint32_t kCells = 100;
    constexpr uint32_t kHeavyEvery = 10;

    /// the grid goes with the camera, a heavy line's worth at a time so that its lines
    ///  stay where they are in the world
    const float cell = context.settings.grid_granularity;
    const float heavy = cell * static_cast<float>(kHeavyEvery);
    const glm::vec3& eye = context.editor_camera.position;
    const glm::vec3 middle{ std::round(eye.x / heavy) * heavy, 0.f, std::round(eye.z / heavy) * heavy };

    get_renderer().submit_debug_grid({
      .basis_u = { 1.f, 0.f, 0.f, 0.f },
      .basis_v = { 0.f, 0.f, 1.f, 0.f },
      .origin = { middle, 1.f },
      .line_color = { 0.55f, 0.55f, 0.55f, 0.22f },
      .major_line_color = { 0.65f, 0.65f, 0.65f, 0.45f },
      .cell_size = cell,
      .line_width = context.settings.grid_line_thickness,
      .extent = kCells,
      .major_line_every = kHeavyEvery,
    });

    /// the world's X and Z axes are a grid of their own, with no lines but its two axes:
    ///  the shader draws a grid's axes through that grid's middle, and this one's middle
    ///  is the world's, however far off the camera is. so it reaches from there to the
    ///  camera and as far past it as can be seen
    constexpr float kAxisWidth = 2.5f;
    const float seen = glm::length(glm::vec2{ eye.x, eye.z }) + context.editor_camera.clip.far_plane;
    get_renderer().submit_debug_grid({
      .basis_u = { 1.f, 0.f, 0.f, 0.f },
      .basis_v = { 0.f, 0.f, 1.f, 0.f },
      .origin = { 0.f, 0.f, 0.f, 1.f },
      .line_color = { 0.f, 0.f, 0.f, 0.f },
      .major_line_color = { 0.f, 0.f, 0.f, 0.f },
      .axis_u_color = { 0.92f, 0.26f, 0.24f, 0.95f },
      .axis_v_color = { 0.25f, 0.52f, 0.96f, 0.95f },
      .cell_size = cell,
      .line_width = kAxisWidth,
      /// the shader fades a grid out over the last of its reach
      .extent = static_cast<uint32_t>(std::ceil(seen / cell / 0.8f)) + 1,
      .show_axes = true,
    });
  }

  pipeline_definition editor_driver::get_debug_overlay_pipeline_definition() const {
    PROFILE_SECTION("editor_driver::get_debug_overlay_pipeline_definition");
    pipeline_definition def;
    def.name = "debug-overlay";

    def.textures.push_back({ .name = "frame", .use_window_size = true, .format = texture::format::RGBA16F });
    /// frame and depth are the scene pipeline's once they are linked to it. overlay_depth
    ///  is the overlay's own copy of that depth, which its passes test against
    def.textures.push_back({ .name = "depth", .use_window_size = true, .format = texture::format::DEPTHF });
    def.textures.push_back({ .name = "debug_frame", .use_window_size = true, .format = texture::format::RGBA16F });
    def.textures.push_back({ .name = "overlay_depth", .use_window_size = true, .format = texture::format::DEPTHF });
    /// white where a selected mesh is, for the outline to be drawn round
    def.textures.push_back({ .name = "selection_mask", .use_window_size = true, .format = texture::format::R8 });
    def.buffers.push_back({ .name = "camera_buffer", .type = gpu_buffer::UNIFORM_BUFFER, .usage = gpu_buffer::DYNAMIC, .tag = resource_tag(resource_tag::kCameraTag) });
    def.shaders.push_back({ .name = "blit", .vertex_path = "engine://resources/basic-textured-quad.vert", .fragment_path = "engine://resources/debug-overlay-blit.frag" });
    def.shaders.push_back({ .name = "debug_overlay", .vertex_path = "engine://resources/debug-overlay.vert", .fragment_path = "engine://resources/debug-overlay.frag" });
    def.shaders.push_back({ .name = "debug_meshes", .vertex_path = "engine://resources/debug-mesh.vert", .fragment_path = "engine://resources/debug-overlay.frag" });
    def.shaders.push_back({ .name = "selection_outline", .vertex_path = "engine://resources/basic-textured-quad.vert", .fragment_path = "engine://resources/selection-outline.frag" });
    def.shaders.push_back({ .name = "grid", .vertex_path = "engine://resources/scene-grid.vert", .fragment_path = "engine://resources/scene-grid.frag" });

    def.passes.emplace_back() = {
      .name = "overlay-blit",
      .pass_type = render_pass::RENDER_PASS,
      .shader_name = "blit",
      .inputs = {
        { .resource_name = "frame", .uniform_name = "OE_frame", .binding = 0 },
        { .resource_name = "depth", .uniform_name = "OE_depth", .binding = 1 },
      },
      .outputs = {
        { .resource_name = "debug_frame", .attachment = framebuffer::COLOR, .access = access_flags::WRITE },
        { .resource_name = "overlay_depth", .attachment = framebuffer::DEPTH, .access = access_flags::WRITE },
      },
      .executor = { .name = "debug_overlay_blit" },
    };
    /// the ground grid: drawn over the frame and behind whatever the scene has nearer
    def.passes.emplace_back() = {
      .name = "overlay-grid",
      .shader_name = "grid",
      .inputs = {
        { .resource_name = "camera_buffer", .uniform_name = "OE_camera", .binding = 0 },
      },
      .outputs = {
        { .resource_name = "debug_frame", .attachment = framebuffer::COLOR, .access = access_flags::WRITE },
        { .resource_name = "overlay_depth", .attachment = framebuffer::DEPTH, .access = access_flags::WRITE },
      },
      .executor = { .name = "debug_grids" },
      .depends_on = { "overlay-blit" },
      .bindings = {
        { .name = "per_frame.camera_buffer", .tag = resource_tag(resource_tag::kCameraTag), .scope = binding_scope::PER_FRAME, .type = binding_type::UNIFORM_BUFFER, .binding = 0 },
      },
      .clear_flags = framebuffer::NONE,
      .override_fb_clear = true,
    };
    /// what stands in the world: behind whatever the scene has nearer. nothing is cleared,
    ///  which a pass says by overriding its framebuffer's own clear with none
    def.passes.emplace_back() = {
      .name = "overlay-occluded",
      .shader_name = "debug_overlay",
      .inputs = {
        { .resource_name = "camera_buffer", .uniform_name = "OE_camera", .binding = 0 },
      },
      .outputs = {
        { .resource_name = "debug_frame", .attachment = framebuffer::COLOR, .access = access_flags::WRITE },
        { .resource_name = "overlay_depth", .attachment = framebuffer::DEPTH, .access = access_flags::WRITE },
      },
      .executor = { .name = "debug_overlay_occluded" },
      .depends_on = { "overlay-grid" },
      .bindings = {
        { .name = "per_frame.camera_buffer", .tag = resource_tag(resource_tag::kCameraTag), .scope = binding_scope::PER_FRAME, .type = binding_type::UNIFORM_BUFFER, .binding = 0 },
      },
      .clear_flags = framebuffer::NONE,
      .override_fb_clear = true,
    };
    /// the selection's outline, in two passes: the selected meshes drawn flat into a mask
    ///  of their own, whatever is in front of them, and the mask's edge drawn over the frame
    def.passes.emplace_back() = {
      .name = "overlay-selection-mask",
      .shader_name = "debug_meshes",
      .clear_color = glm::vec4{ 0.f, 0.f, 0.f, 0.f },
      .inputs = {
        { .resource_name = "camera_buffer", .uniform_name = "OE_camera", .binding = 0 },
      },
      .outputs = {
        { .resource_name = "selection_mask", .attachment = framebuffer::COLOR, .access = access_flags::WRITE },
      },
      .executor = { .name = "debug_outlined_meshes" },
      .depends_on = { "overlay-occluded" },
      .bindings = {
        { .name = "per_frame.camera_buffer", .tag = resource_tag(resource_tag::kCameraTag), .scope = binding_scope::PER_FRAME, .type = binding_type::UNIFORM_BUFFER, .binding = 0 },
      },
      .clear_flags = static_cast<framebuffer::clear_mask_bit>(framebuffer::COLOR_BIT | framebuffer::DEPTH_BIT),
      .override_fb_clear = true,
    };
    def.passes.emplace_back() = {
      .name = "overlay-selection-outline",
      .shader_name = "selection_outline",
      .inputs = {
        { .resource_name = "selection_mask", .uniform_name = "OE_mask", .binding = 0 },
      },
      .outputs = {
        { .resource_name = "debug_frame", .attachment = framebuffer::COLOR, .access = access_flags::WRITE },
      },
      .executor = { .name = "fullscreen_quad" },
      .depends_on = { "overlay-selection-mask" },
      .uniforms = {
        { FNV("overlay-selection-outline.OE_outline_color"), { .name = "OE_outline_color", .val = context.settings.selection_outline_color } },
        { FNV("overlay-selection-outline.OE_outline_width"), { .name = "OE_outline_width", .val = context.settings.selection_outline_width } },
      },
      /// the frame is kept; the pass's own depth is cleared so that its quad is drawn
      .clear_flags = framebuffer::DEPTH_BIT,
      .override_fb_clear = true,
    };
    def.passes.emplace_back() = {
      .name = "overlay-geometry",
      .shader_name = "debug_overlay",
      .inputs = {
        { .resource_name = "camera_buffer", .uniform_name = "OE_camera", .binding = 0 },
      },
      .outputs = {
        { .resource_name = "debug_frame", .attachment = framebuffer::COLOR, .access = access_flags::WRITE },
      },
      .executor = { .name = "debug_overlay" },
      .depends_on = { "overlay-selection-outline" },
      .bindings = {
        { .name = "per_frame.camera_buffer", .tag = resource_tag(resource_tag::kCameraTag), .scope = binding_scope::PER_FRAME, .type = binding_type::UNIFORM_BUFFER, .binding = 0 },
      },
      .clear_flags = framebuffer::DEPTH_BIT,
      .override_fb_clear = true,
    };
    def.passes.emplace_back() = {
      .name = "overlay-meshes",
      .shader_name = "debug_meshes",
      .inputs = {
        { .resource_name = "camera_buffer", .uniform_name = "OE_camera", .binding = 0 },
      },
      .outputs = {
        { .resource_name = "debug_frame", .attachment = framebuffer::COLOR, .access = access_flags::WRITE },
      },
      .executor = { .name = "debug_meshes" },
      .depends_on = { "overlay-geometry" },
      .bindings = {
        { .name = "per_frame.camera_buffer", .tag = resource_tag(resource_tag::kCameraTag), .scope = binding_scope::PER_FRAME, .type = binding_type::UNIFORM_BUFFER, .binding = 0 },
      },
      .clear_flags = framebuffer::DEPTH_BIT,
      .override_fb_clear = true,
    };

    def.display_texture_name = "debug_frame";
    return def;
  }

}  // namespace other

OTHER_DRIVER(other::editor_driver);