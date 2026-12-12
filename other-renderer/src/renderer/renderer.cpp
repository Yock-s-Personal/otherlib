/**
 * \file renderer/renderer.cpp
 **/
#include "renderer/renderer.hpp"

#include <algorithm>
#include <queue>

#include <SDL3/SDL_mouse.h>

#include "core/defines.hpp"
#include "core/engine_stats.hpp"
#include "thread/thread_safety.hpp"

#include "gpu_resource/material.hpp"
#include "gpu_resource/renderer_resource.hpp"
#include "renderer/draw_command.hpp"
#include "renderer/frame_node.hpp"
#include "renderer/gpu_structs.hpp"
#include "renderer/render_pipeline.hpp"
#include "renderer/renderer_backend.hpp"

namespace other {

  void renderer::initialize_pass_resolver(pass_executor_resolver* resolver) {
    // can be null
    pass_exec_resolver = resolver;
  }

  void renderer::rebuild_pipeline(const std::string_view pipeline_name) {
    auto itr = pipelines.find(FNV(pipeline_name));
    if (itr == pipelines.end()) {
      CORE_LOG_ERROR("Pipeline with name [{}] not found. Cannot rebuild pipeline.", pipeline_name);
      return;
    }
    if (itr->second == nullptr) {
      CORE_LOG_ERROR("Pipeline with name [{}] is null. Cannot rebuild pipeline.", pipeline_name);
      return;
    }
    itr->second->rebuild();
  }

  void renderer::shutdown() {
    PROFILE_SECTION("renderer::shutdown");
    for (auto& [_, res] : stream_meshes) {
      destroy_resource(res);
    }
    for (auto& [_, kept] : canvas_meshes) {
      destroy_resource(kept.mesh);
    }
    canvas_meshes.clear();
    for (auto& [_, res] : stream_shaders) {
      destroy_resource(res);
    }
    if (game_composite.id != 0) {
      destroy_texture(game_composite);
      game_composite = {};
    }

    for (auto& [_, pl] : pipelines) {
      if (pl != nullptr) {
        pl->shutdown_pipeline();
        arena_allocator<render_pipeline>{}.free(pl);
      }
    }
    pipelines.clear();
  }

  void renderer::begin_frame(render_data* data) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("renderer::begin_frame");
    if (data != nullptr) {
      scene_data = data;
      partition_draw_calls(*data);
      rendering()->api()->set_clear_color(data->clear_color);
      OTHER_STAT_COUNT("draw.scene-draws", data->num_draw_calls);
      OTHER_STAT_COUNT("draw.gathered", data->instances.size());
      OTHER_STAT_COUNT("draw.lights", data->lights.size());
    }
    rendering()->api()->begin_frame();
  }

  void renderer::bind_frame_bindings(const render_data& data) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("renderer::bind_frame_bindings");
    for (auto& [_, pl] : pipelines) {
      if (!pl->is_valid()) {
        continue;
      }
      pl->bind_frame_resources(data);
    }
  }

  void renderer::clear(framebuffer::clear_mask_bit clear_flags, const glm::vec4& clear_color, float clear_depth, uint32_t clear_stencil) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("renderer::clear");
    if (clear_flags & framebuffer::COLOR_BIT) {
      rendering()->api()->set_clear_color(clear_color);
    }
    if (clear_flags & framebuffer::DEPTH_BIT) {
      rendering()->api()->set_clear_depth(clear_depth);
    }
    if (clear_flags & framebuffer::STENCIL_BIT) {
      rendering()->api()->set_clear_stencil(clear_stencil);
    }
    rendering()->api()->clear_viewport(clear_color, clear_flags);
  }

  void renderer::render(std::span<viewport> viewports) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("renderer::render");

    if (viewports.empty()) {
      render_game_picture();
    } else {
      render_scene_to_viewports(viewports, scene_data);
    }

    /// emptied here and not at the end of the frame: the UI is drawn after the views, and
    ///  what it asks to be drawn would be gone before any view was drawn again
    draw_streams.clear();
    pending_grids.clear();
    pending_debug_grids.clear();

    ++canvas_frame;
    if (!canvas_meshes.empty() && canvas_frame % kCanvasMeshKept == 0) {
      forget_unused_canvas_meshes();
    }
  }

  resource_handle renderer::canvas_mesh(const canvas_draw& canvas) {
    ASSERT_MAIN_THREAD();
    auto [itr, added] = canvas_meshes.try_emplace(canvas.id);
    kept_canvas_mesh& kept = itr->second;
    kept.used = canvas_frame;
    if (added) {
      kept.mesh = create_resource(std::format("__canvas.mesh.{}", canvas.id), resource_type::MESH);
      get_resource<mesh>(kept.mesh)
        .set_primitive_type(mesh::TRIANGLES)
        .add_attribute("OE_position", value_type::VEC2, 2, offsetof(canvas_vertex, position))
        .add_attribute("OE_uv", value_type::VEC2, 2, offsetof(canvas_vertex, uv))
        .add_attribute("OE_color", value_type::VEC4, 4, offsetof(canvas_vertex, color));
    }

    if ((!kept.uploaded || kept.revision != canvas.revision) && !canvas.vertices.empty()) {
      PROFILE_SECTION("renderer::canvas_mesh--upload");
      mesh& held = get_resource<mesh>(kept.mesh);
      if (canvas.vertices.size() > kept.room) {
        /// room for half as many again, so that a canvas that grows by an element at a
        ///  time is not given a buffer for each
        kept.room = std::max<size_t>(canvas.vertices.size() + canvas.vertices.size() / 2, 96);
        held
          .upload_vertex_buffer(std::format("__canvas.vertices.{}", canvas.id), gpu_buffer::usage::DYNAMIC, static_cast<uint32_t>(kept.room), nullptr,
                                kept.room * sizeof(canvas_vertex))
          .finalize_mesh();
      }
      rendering()->api()->buffer_range(held.vertex_handle(), 0, 0, canvas.vertices.size_bytes(), canvas.vertices.data());
      kept.revision = canvas.revision;
      kept.uploaded = true;
      ++canvas_upload_count;
    }
    return kept.mesh;
  }

  void renderer::forget_unused_canvas_meshes() {
    for (auto itr = canvas_meshes.begin(); itr != canvas_meshes.end();) {
      if (itr->second.used + kCanvasMeshKept < canvas_frame) {
        destroy_resource(itr->second.mesh);
        itr = canvas_meshes.erase(itr);
      } else {
        ++itr;
      }
    }
  }

  void renderer::render_view(viewport& view, render_data& data) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("renderer::render_view");
    if (view.pipeline == nullptr || view.cam == nullptr) {
      return;
    }

    render_data* scenes = scene_data;
    scene_data = &data;
    partition_draw_calls(data);
    const bool was_visible = view.visible;
    view.visible = true;
    render_scene_to_viewports(std::span<viewport>{ &view, 1 }, &data);
    view.visible = was_visible;
    scene_data = scenes;
  }

  bool renderer::render_to_texture(camera& from, const std::string_view pipeline, const resource_handle& target, const uint32_t layers, const glm::vec4& clear) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("renderer::render_to_texture");
    render_pipeline* drawn_by = get_pipeline(pipeline);
    if (scene_data == nullptr || drawn_by == nullptr || !drawn_by->is_valid() || target.id == 0) {
      return false;
    }
    const glm::ivec2 size = get_resource<texture>(target).get_size();
    if (size.x <= 0 || size.y <= 0) {
      return false;
    }
    OTHER_STAT_COUNT("draw.views-drawn", 1);
    rendering()->api()->debug_group_begin("Render Camera Target");

    /// the camera is given the texture's shape: the pipeline draws at the window's size,
    ///  and the copy brings its picture to the texture's
    const glm::vec2 shape_before = from.image_size;
    from.set_viewport_size(glm::vec2(size));
    from.calculate_matrices(size);

    camera* const scenes_camera = scene_data->primary_camera;
    scene_data->primary_camera = &from;
    scene_data->game_picture = false;
    /// the last of the places a view keeps its exposure in: it is not a view of those
    ///  drawn to the screen, and at one of theirs it would pull that view's about
    scene_data->view_index = kExposureViews - 1;
    scene_data->view_layers = layers;
    scene_data->view_clear = clear;
    render_current_scene(scene_data, drawn_by->get_name());
    scene_data->primary_camera = scenes_camera;
    scene_data->game_picture = true;
    scene_data->view_index = 0;
    scene_data->view_layers = ~0u;
    scene_data->view_clear = glm::vec4(0.f);

    const resource_handle picture = drawn_by->get_screen_texture();
    const glm::ivec2 picture_size = get_resource<texture>(picture).get_size();
    rendering()->api()->copy_texture_scaled(picture, glm::ivec4{ 0, 0, picture_size.x, picture_size.y }, target, true);

    /// the scene's own camera may be the one: it is left the shape it had
    from.set_viewport_size(shape_before);
    from.calculate_matrices(glm::ivec2(shape_before));
    rendering()->api()->debug_group_end();
    return true;
  }

  bool renderer::render_probe_face(const probe_face& face, const std::string_view pipeline, const float near_plane, const float far_plane) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("renderer::render_probe_face");
    render_pipeline* drawn_by = get_pipeline(pipeline);
    if (scene_data == nullptr || drawn_by == nullptr || !drawn_by->is_valid() || !face.active) {
      return false;
    }
    OTHER_STAT_COUNT("draw.views-drawn", 1);
    OTHER_STAT_COUNT("draw.probe-faces-drawn", 1);
    rendering()->api()->debug_group_begin("Render Probe Face");

    /// a quarter turn wide and as high: six of them are everything round the place. the
    ///  pipeline draws at the window's size, and its pass brings the picture to the cube's
    camera from;
    from.fov = 90.f;
    from.clip = { .near_plane = near_plane, .far_plane = far_plane };
    from.look(face.place, face.place + probe_face_direction(face.face));
    from.set_viewport_size(glm::vec2(1.f));
    from.calculate_matrices(glm::ivec2(1));

    camera* const scenes_camera = scene_data->primary_camera;
    scene_data->primary_camera = &from;
    scene_data->game_picture = false;
    scene_data->drawing_probe = face;
    render_current_scene(scene_data, drawn_by->get_name());
    scene_data->drawing_probe = {};
    scene_data->primary_camera = scenes_camera;
    scene_data->game_picture = true;

    rendering()->api()->debug_group_end();
    return true;
  }

  void renderer::present_texture(const resource_handle& handle) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("renderer::present_texture");
    rendering()->api()->present_texture(handle);
  }

  void renderer::end_frame() {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("renderer::end_frame");
    rendering()->api()->end_frame();
    scene_data = nullptr;
  }

  void renderer::register_draw_stream(std::string_view name, render_stream_definition defn) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("renderer::register_draw_stream");
    stream_registry.register_stream(name, defn);
    const render_stream_definition* registered = stream_registry.find(name);
    OTHER_ASSERT(registered != nullptr, "Draw stream [{}] not found immediately after registration.", name);
    draw_streams.configure_stream(this, *registered);
  }

  ostd::vector<std::string> renderer::get_pipeline_names() const {
    ostd::vector<std::string> names;
    for (const auto& [_, pl] : pipelines) {
      if (pl != nullptr && pl->is_valid()) {
        names.push_back(pl->get_name());
      }
    }
    return names;
  }

  void renderer::register_texture_resource(const std::string_view pipeline, const std::string_view name, resource_handle handle) {
    auto itr = pipelines.find(FNV(pipeline));
    if (itr == pipelines.end()) {
      CORE_LOG_ERROR("Pipeline with name [{}] not found. Cannot register texture resource [{}].", pipeline, name);
      return;
    }
    if (itr->second == nullptr) {
      CORE_LOG_ERROR("Pipeline with name [{}] is null. Cannot register texture resource [{}].", pipeline, name);
      return;
    }
    itr->second->register_texture_resource(name, handle);
  }

  void renderer::link_texture_resource(const std::string_view pipeline, const std::string_view name, const std::string_view source_pipeline, const std::string_view source_name) {
    ASSERT_MAIN_THREAD();
    std::erase_if(texture_links, [&](const texture_link& link) { return link.pipeline == pipeline && link.name == name; });
    const texture_link& link = texture_links.emplace_back(texture_link{
      .pipeline = std::string{ pipeline },
      .name = std::string{ name },
      .source_pipeline = std::string{ source_pipeline },
      .source_name = std::string{ source_name },
    });
    apply_texture_link(link);
  }

  void renderer::apply_texture_link(const texture_link& link) {
    const render_pipeline* source = get_pipeline(link.source_pipeline);
    if (source == nullptr) {
      CORE_LOG_ERROR("Pipeline [{}] not found. Cannot give its texture [{}] to pipeline [{}].", link.source_pipeline, link.source_name, link.pipeline);
      return;
    }
    const opt<resource_handle> handle = source->find_texture_by_name(link.source_name);
    if (!handle.has_value()) {
      CORE_LOG_ERROR("Pipeline [{}] has no texture [{}] to give to pipeline [{}].", link.source_pipeline, link.source_name, link.pipeline);
      return;
    }
    register_texture_resource(link.pipeline, link.name, *handle);
  }

  void renderer::remake_pipelines() {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("renderer::remake_pipelines");
    /// in the order they are drawn in, so that a pipeline is made before one that leans on it
    for (const natural_t id : pipeline_ids) {
      const auto itr = pipelines.find(id);
      if (itr == pipelines.end() || itr->second == nullptr) {
        continue;
      }
      render_pipeline* pl = itr->second;
      if (!pl->reload(pipeline_definition{ pl->get_definition() })) {
        CORE_LOG_ERROR("Pipeline [{}] is not valid after being made again.", pl->get_name());
      }
    }
    for (const texture_link& link : texture_links) {
      apply_texture_link(link);
    }
    /// the cubes the probes' light was in are other textures now
    probes.forget();
    grid_of_probes.forget();
  }

  void renderer::reload_changed_shaders() {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("renderer::reload_changed_shaders");
    ostd::vector<filepath> watched;
    for (const auto& [id, pl] : pipelines) {
      if (pl != nullptr) {
        pl->shader_files(watched);
      }
    }
    rendering()->surface_shader_files(watched);
    for (const filepath& file : shader_files.changed(watched)) {
      ++changed_shader_files;
      /// a pass builds a material's own shader anew at its next draw
      if (rendering()->reload_surface_shader(file)) {
        continue;
      }
      for (const auto& [id, pl] : pipelines) {
        if (pl != nullptr) {
          pl->rebuild_shaders_of(file);
        }
      }
    }
  }

  void renderer::register_buffer_resource(const std::string_view pipeline, const std::string_view name, resource_handle handle) {
    auto itr = pipelines.find(FNV(pipeline));
    if (itr == pipelines.end()) {
      CORE_LOG_ERROR("Pipeline with name [{}] not found. Cannot register buffer resource [{}].", pipeline, name);
      return;
    }
    if (itr->second == nullptr) {
      CORE_LOG_ERROR("Pipeline with name [{}] is null. Cannot register buffer resource [{}].", pipeline, name);
      return;
    }
    itr->second->register_buffer_resource(name, handle);
  }

  void renderer::register_shader_resource(const std::string_view pipeline, const std::string_view name, const filepath& vert_path, const filepath& geom_path, const filepath& frag_path) {
    PROFILE_SECTION("renderer::register_shader_resource");
    auto itr = pipelines.find(FNV(pipeline));
    if (itr == pipelines.end()) {
      CORE_LOG_ERROR("Pipeline with name [{}] not found. Cannot register shader resource [{}].", pipeline, name);
      return;
    }
    if (itr->second == nullptr) {
      CORE_LOG_ERROR("Pipeline with name [{}] is null. Cannot register shader resource [{}].", pipeline, name);
      return;
    }

    resource_handle handle = {};
    if (!geom_path.empty()) {
      handle = shader::create(name, vert_path, geom_path, frag_path, {});
    } else {
      handle = shader::create(name, vert_path, frag_path, {});
    }
    itr->second->register_shader_resource(name, handle);
  }

  void renderer::register_shader_resource(const std::string_view pipeline, const std::string_view name, const filepath& comp_path) {
    PROFILE_SECTION("renderer::register_shader_resource");
    auto itr = pipelines.find(FNV(pipeline));
    if (itr == pipelines.end()) {
      CORE_LOG_ERROR("Pipeline with name [{}] not found. Cannot register shader resource [{}].", pipeline, name);
      return;
    }
    if (itr->second == nullptr) {
      CORE_LOG_ERROR("Pipeline with name [{}] is null. Cannot register shader resource [{}].", pipeline, name);
      return;
    }

    resource_handle handle = shader::create(name, comp_path, {});
    itr->second->register_shader_resource(name, handle);
  }

  void renderer::register_shader_resource(const std::string_view pipeline, const std::string_view name, resource_handle handle) {
    auto itr = pipelines.find(FNV(pipeline));
    if (itr == pipelines.end()) {
      CORE_LOG_ERROR("Pipeline with name [{}] not found. Cannot register shader resource [{}].", pipeline, name);
      return;
    }
    if (itr->second == nullptr) {
      CORE_LOG_ERROR("Pipeline with name [{}] is null. Cannot register shader resource [{}].", pipeline, name);
      return;
    }
    itr->second->register_shader_resource(name, handle);
  }

  ImTextureID renderer::get_texture_id(const resource_handle& handle) {
    if (!resource_exists(handle)) {
      CORE_LOG_ERROR("Cannot get texture ID for handle {} - resource does not exist.", handle);
      return 0;
    }
    return get_resource<texture>(handle).get_imgui_texture_id();
  }

  ImTextureID renderer::get_debug_overlay_id(const std::string_view pipeline_name) {
    {
      auto itr = pipelines.find(FNV(pipeline_name));
      if (itr == pipelines.end()) {
        CORE_LOG_ERROR("Pipeline with name [{}] not found. Cannot get debug overlay texture ID.", pipeline_name);
        return 0;
      }
    }
    auto debug_pipeline_name = std::format("{}:debug-overlay", pipeline_name);
    auto itr = pipelines.find(FNV(debug_pipeline_name));
    if (itr == pipelines.end()) {
      return 0;
    }

    return itr->second->get_final_output_texture_id();
  }

  ImTextureID renderer::get_texture_id(const std::string_view pipeline, const std::string_view name) {
    auto itr = pipelines.find(FNV(pipeline));
    if (itr == pipelines.end()) {
      CORE_LOG_ERROR("Pipeline with name [{}] not found. Cannot get texture ID for resource [{}].", pipeline, name);
      return 0;
    }
    if (itr->second == nullptr) {
      CORE_LOG_ERROR("Pipeline with name [{}] is null. Cannot get texture ID for resource [{}].", pipeline, name);
      return 0;
    }
    return itr->second->get_texture_id(name);
  }

  opt<resource_handle> renderer::find_texture_resource(const std::string_view name) const {
    for (auto pl : pipelines | std::views::values) {
      OTHER_ASSERT(pl != nullptr, "Null pipeline found in renderer pipelines.");
      if (auto handle = pl->find_texture_by_name(name); handle.has_value()) {
        return handle;
      }
    }
    return {};
  }

  opt<resource_handle> renderer::find_buffer_resource(const std::string_view name) const {
    for (auto pl : pipelines | std::views::values) {
      OTHER_ASSERT(pl != nullptr, "Null pipeline found in renderer pipelines.");
      if (auto handle = pl->find_buffer_by_name(name); handle.has_value()) {
        return handle;
      }
    }
    return {};
  }

  opt<resource_handle> renderer::get_pipeline_output(const std::string_view pipeline_name) const {
    ASSERT_MAIN_THREAD();
    uint64_t hash = FNV(pipeline_name);
    auto itr = pipelines.find(hash);
    if (itr == pipelines.end()) {
      CORE_LOG_ERROR("Pipeline with name [{}] not found.", pipeline_name);
      return std::nullopt;
    }

    render_pipeline* pipeline = itr->second;
    if (!pipeline->is_valid()) {
      CORE_LOG_ERROR("Pipeline [{}] is not valid.", pipeline_name);
      return std::nullopt;
    }

    return pipeline->get_screen_texture();
  }

  resource_handle renderer::get_or_create_stream_mesh(std::string_view stream_name, const render_stream_definition& definition) {
    PROFILE_SECTION("renderer::get_or_create_stream_mesh");
    natural_t key = FNV(stream_name);
    if (auto itr = stream_meshes.find(key); itr != stream_meshes.end()) {
      return itr->second;
    }
    auto handle = create_resource(std::format("__debug.mesh.{}", stream_name), resource_type::MESH);
    auto& m = get_resource<mesh>(handle)
                .set_primitive_type(definition.draw_recipe.topology);
    for (const auto& attr : definition.draw_recipe.vertex_layout) {
      m.add_attribute(attr.name, attr.type, attr.size, attr.offset);
    }
    m.upload_vertex_buffer(std::format("{}_vertices", stream_name), gpu_buffer::usage::DYNAMIC, definition.max_per_frame, nullptr, definition.element_size * definition.max_per_frame)
      .finalize_mesh();
    stream_meshes.insert({ key, handle });
    return handle;
  }

  opt<resource_handle> renderer::get_stream_shader_handle(std::string_view shader_name) {
    natural_t key = FNV(shader_name);
    if (auto itr = stream_shaders.find(key); itr != stream_shaders.end()) {
      return itr->second;
    }
    CORE_LOG_ERROR("renderer: stream shader '{}' not registered before first draw", shader_name);
    return std::nullopt;
  }

  resource_handle renderer::copy_texture(const std::string_view pipeline_name, const resource_handle& src_handle, const std::string_view dst_name) {
    PROFILE_SECTION("renderer::copy_texture");
    auto* pl = get_pipeline(pipeline_name);
    OTHER_ASSERT(pl != nullptr, "Pipeline with name '{}' not found. Cannot copy texture.", pipeline_name);

    const std::string dst_full_name = std::format("{}:{}", pipeline_name, dst_name);

    auto& src_texture = get_resource<texture>(src_handle);
    glm::ivec2 size = src_texture.get_size();
    uint32_t mips = src_texture.get_mips();

    resource_handle handle;
    if (src_texture.get_type() == texture::tex_type::TEXTURE_CUBE) {
      handle = cube_map::create(dst_full_name, src_texture.get_format(), size.x, size.y);
    } else if (src_texture.get_type() == texture::tex_type::TEXTURE_3D) {
      glm::vec3 dimensions(size.x, size.y, src_texture.get_depth() > 0 ? src_texture.get_depth() : 1);
      handle = texture::create3d(dst_full_name, src_texture.get_format(),
                                 { src_texture.get_min_filter(), src_texture.get_mag_filter() },
                                 { src_texture.get_wrap_r(), src_texture.get_wrap_s(), src_texture.get_wrap_t() },
                                 mips, src_texture.generated_mips(), dimensions);
    } else {
      handle = texture::create(dst_full_name, src_texture.get_type(), src_texture.get_format(),
                               { src_texture.get_min_filter(), src_texture.get_mag_filter() },
                               { src_texture.get_wrap_r(), src_texture.get_wrap_s(), src_texture.get_wrap_t() },
                               mips, src_texture.generated_mips(), size.x, size.y);
    }

    return handle;
  }

  void renderer::destroy_texture(const resource_handle& handle) {
    if (!resource_exists(handle)) {
      CORE_LOG_ERROR("Cannot destroy texture with handle {} - resource does not exist.", handle);
      return;
    }
    rendering()->api()->destroy_resource(handle);
  }

  void renderer::resize_viewport_texture(const resource_handle& texture_handle, const glm::ivec2& new_size) {
    PROFILE_SECTION("renderer::resize_viewport_texture");
    if (!resource_exists(texture_handle)) {
      CORE_LOG_ERROR("Cannot resize viewport texture with handle {} - resource does not exist.", texture_handle);
      return;
    }
    auto& tex = get_resource<texture>(texture_handle);
    tex
      .set_size(new_size.x, new_size.y)
      .finalize_texture();
  }

  void renderer::begin_ui_frame() {
    ASSERT_MAIN_THREAD();
    rendering()->api()->begin_ui_frame();
  }

  void renderer::end_ui_frame() {
    ASSERT_MAIN_THREAD();
    rendering()->api()->end_ui_frame();
  }

  bool renderer::executor_resolves(const std::string_view name) const {
    if (pass_exec_resolver == nullptr) {
      return false;
    }
    return pass_exec_resolver->can_resolve_executor(name);
  }

  bool renderer::frame_binder_resolves(const resource_tag& tag) const {
    if (pass_exec_resolver == nullptr) {
      return false;
    }
    return pass_exec_resolver->can_resolve_frame_binder(tag);
  }

  render_graph::pass_executor renderer::attempt_executor_resolution(const std::string_view name, const pipeline_pass_definition& def, render_pipeline* pl) {
    OTHER_ASSERT(pl != nullptr, "Pipeline can not be null while resolving a pass executor!");

    if (pass_exec_resolver == nullptr) {
      CORE_LOG_ERROR("No pass executor resolver registered! Cannot resolve executor for pass with target [{}]", name);
      return nullptr;
    }

    return pass_exec_resolver->resolve_executor(name, def, pl);
  }

  glm::ivec2 renderer::get_window_size() {
    ASSERT_MAIN_THREAD();
    if (cached_window_size.has_value()) {
      return *cached_window_size;
    }

    SDL_Window* window = rendering()->api()->window_handle();
    if (window == nullptr) {
      CORE_LOG_ERROR("SDL window handle is null, cannot get window size.");
      return { 0, 0 };
    }

    int width, height;
    bool success = SDL_GetWindowSize(window, &width, &height);
    if (!success) {
      CORE_LOG_ERROR("Failed to get window size: {}", SDL_GetError());
      return { 0, 0 };
    }

    return { width, height };
  }

  void renderer::set_window_size(const glm::ivec2& size) {
    ASSERT_MAIN_THREAD();
    cached_window_size = size;
  }

  void renderer::set_render_scale(const float scale) {
    ASSERT_MAIN_THREAD();
    render_scale = std::clamp(scale, kLeastRenderScale, 1.f);
  }

  glm::ivec2 renderer::get_render_size() {
    return scaled_size(get_window_size(), render_scale);
  }

  glm::ivec2 renderer::scaled_size(const glm::ivec2& window, const float scale) {
    /// a window that is no size stays none: there is nothing to draw into
    if (window.x <= 0 || window.y <= 0) {
      return window;
    }
    const glm::vec2 scaled = glm::round(glm::vec2(window) * std::clamp(scale, kLeastRenderScale, 1.f));
    return glm::max(glm::ivec2(scaled), glm::ivec2{ 1, 1 });
  }

  void renderer::set_clear_color(const glm::vec4& color) {
    ASSERT_MAIN_THREAD();
    rendering()->api()->set_clear_color(color);
  }

  glm::vec2 renderer::get_mouse_position() {
    ASSERT_MAIN_THREAD();
    SDL_Window* window = rendering()->api()->window_handle();
    if (window == nullptr) {
      return {};
    }

    real_t x, y;
    SDL_MouseButtonFlags _ = SDL_GetMouseState(&x, &y);
    return { x, y };
  }

  resource_handle renderer::create_resource(const std::string& name, resource_type type) {
    ASSERT_MAIN_THREAD();
    return rendering()->api()->create_resource(name, type);
  }

  void renderer::destroy_resource(const resource_handle& handle) {
    ASSERT_MAIN_THREAD();
    rendering()->api()->destroy_resource(handle);
  }

  bool renderer::resource_exists(const resource_handle& handle) {
    ASSERT_MAIN_THREAD();
    return rendering()->api()->resource_exists(handle);
  }

  void renderer::draw_mesh(const resource_handle& mesh_handle) {
    ASSERT_MAIN_THREAD();
    mesh* m = rendering()->api()->get_resource_as<mesh>(mesh_handle);
    if (m == nullptr) {
      CORE_LOG_ERROR("Mesh resource with handle {} not found.", mesh_handle.id);
      return;
    }
    m->draw();
  }

  void renderer::add_pipeline_dependency(const std::string_view pipeline, const std::string_view depends_on) {
    uint64_t pipeline_hash = FNV(pipeline);
    uint64_t depends_on_hash = FNV(depends_on);

    auto pipeline_itr = pipelines.find(pipeline_hash);
    auto depends_on_itr = pipelines.find(depends_on_hash);
    if (pipeline_itr == pipelines.end()) {
      CORE_LOG_ERROR("Pipeline with name [{}] not found. Cannot add dependency on [{}].", pipeline, depends_on);
      return;
    }
    if (depends_on_itr == pipelines.end()) {
      CORE_LOG_ERROR("Pipeline with name [{}] not found. Cannot add dependency on [{}].", depends_on, pipeline);
      return;
    }

    if (pipeline_itr->second == nullptr) {
      CORE_LOG_ERROR("Pipeline with name [{}] is null. Cannot add dependency on [{}].", pipeline, depends_on);
      return;
    }
    if (depends_on_itr->second == nullptr) {
      CORE_LOG_ERROR("Pipeline with name [{}] is null. Cannot add dependency on [{}].", depends_on, pipeline);
      return;
    }

    auto pl_dep_itr = pipeline_dependencies.find(pipeline_hash);
    OTHER_ASSERT(pl_dep_itr != pipeline_dependencies.end(), "Pipeline dependencies entry not found for pipeline '{}'", pipeline);
    pl_dep_itr->second.push_back(depends_on_hash);
  }

  void renderer::remove_pipeline(const std::string_view name) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("renderer::remove_pipeline");
    uint64_t hash = FNV(name);
    auto itr = pipelines.find(hash);
    if (itr == pipelines.end()) {
      CORE_LOG_ERROR("Pipeline with name [{}] not found.", name);
      return;
    }

    render_pipeline* pipeline = itr->second;
    pipeline->shutdown_pipeline();
    arena_allocator<render_pipeline>{}.free(pipeline);
    pipelines.erase(itr);
    pipeline_dependencies.erase(hash);
    pipeline_ids = get_pipeline_order();
    std::erase_if(texture_links, [&](const texture_link& link) { return link.pipeline == name || link.source_pipeline == name; });
  }

  namespace {

    /// a draw is transparent when its material blends, when its material leaves it to its
    ///  base_color and that alpha < 1, or when any live instance tint alpha < 1 - the last two
    ///  fold into the packed base_color, surfacing as fragment alpha in the forward pass
    bool draw_call_is_transparent(const render_data& data, natural_t index, alpha_mode mode) {
      if (mode == alpha_mode::kBlend) {
        return true;
      }
      const material* mat = index < data.draw_materials.size() ? data.draw_materials[index] : nullptr;
      if (mat != nullptr && mode == alpha_mode::kAuto) {
        const auto it = mat->params.find(FNV("base_color"));
        if (it != mat->params.end() && it->second.value_kind == material_value::kind::VEC4 && it->second.data.a < 1.f) {
          return true;
        }
      }

      return std::ranges::any_of(data.instances_of(data.draw_calls[index]), [](const gpu::instance& drawn) -> bool { return drawn.tint.a < 1.f; });
    }

  }  // namespace

  int32_t render_data::place_of(const material* mat) {
    if (materials.empty()) {
      materials.push_back(nullptr);
      material_places.insert({ nullptr, 0 });
      filling = 0;
    }
    const auto [itr, added] = material_places.insert({ mat, static_cast<int32_t>(materials.size()) });
    if (added) {
      materials.push_back(mat);
      /// no longer what a pipeline may have sent
      filling = 0;
    }
    return itr->second;
  }

  uint32_t render_data::add_instance(const glm::mat4& model, const material* mat, const glm::vec4& tint, const glm::ivec2& pose) {
    filling = 0;
    instances.push_back({ .model = model, .tint = tint, .place = glm::ivec4{ pose.x, pose.y, place_of(mat), 0 } });
    return static_cast<uint32_t>(instances.size() - 1);
  }

  std::span<const gpu::instance> render_data::instances_of(const draw_call& call) const {
    OTHER_ASSERT(static_cast<size_t>(call.base_instance) + call.instance_count <= instances.size(), "a draw of {} instances from {} is past the frame's {}", call.instance_count,
                 call.base_instance, instances.size());
    return std::span<const gpu::instance>{ instances }.subspan(call.base_instance, call.instance_count);
  }

  void renderer::partition_draw_calls(render_data& data) {
    PROFILE_SECTION("renderer::partition_draw_calls");
    /// the data is drawn from here on, by every view there is of it
    data.filling = ++fillings;
    data.opaque_draws.clear();
    data.transparent_draws.clear();
    data.own_light_draws.clear();
    data.draw_surfaces.clear();
    data.draw_surfaces.resize(data.num_draw_calls);
    for (natural_t i = 0; i < data.num_draw_calls; ++i) {
      if (data.draw_calls[i].instance_count == 0) {
        continue;
      }
      data.draw_surfaces[i] = surface_of(i < data.draw_materials.size() ? data.draw_materials[i] : nullptr);
      (draw_call_is_transparent(data, i, data.draw_surfaces[i].alpha) ? data.transparent_draws : data.opaque_draws).push_back(i);
    }
    /// a pass changes shader where a draw's material has another shader of its own than
    ///  the draw before: those of one shader are put side by side, the plain ones first
    const auto shader_of = [&](natural_t i) -> natural_t {
      return i < data.draw_materials.size() && data.draw_materials[i] != nullptr ? data.draw_materials[i]->surface_hash : 0;
    };
    if (std::ranges::any_of(data.opaque_draws, [&](natural_t i) -> bool { return shader_of(i) != 0; })) {
      std::ranges::stable_sort(data.opaque_draws, {}, shader_of);
      /// and those a pass draws again by their own light, in the same order
      renderer_backend* backend = rendering();
      for (const natural_t i : data.opaque_draws) {
        const natural_t named = shader_of(i);
        const surface_shader* surface = named != 0 && backend != nullptr ? backend->get_surface_shader(named) : nullptr;
        if (surface != nullptr && surface->lights()) {
          data.own_light_draws.push_back(i);
        }
      }
    }
  }

  void renderer::execute_draw_calls(frame_node* current_node, draw_set set, bool every_face) {
    OTHER_ASSERT(current_node != nullptr, "Current node must not be null.");
    ASSERT_MAIN_THREAD();
    if (scene_data == nullptr || scene_data->draw_calls.empty()) {
      return;
    }
    PROFILE_SECTION("renderer::execute_draw_calls");

    auto& api = rendering()->api();
    OTHER_ASSERT(api != nullptr, "Rendering API is null in execute_draw_calls.");

    /// draw lists were partitioned in begin_frame; opaque passes (geometry, shadow, voxelize)
    ///  consume one half, the blended forward pass the other
    if (set == draw_set::kTransparent && scene_data->primary_camera != nullptr) {
      PROFILE_SECTION("renderer::execute_draw_calls--sort_transparent");
      /// painter's order against the viewport camera: farthest first, keyed by the first live
      ///  instance's translation - ordering instances within one batch is instancing-rework territory
      const glm::vec3 cam_pos = scene_data->primary_camera->position;
      std::sort(scene_data->transparent_draws.begin(), scene_data->transparent_draws.end(), [&](natural_t a, natural_t b) {
        const glm::vec3 pa = glm::vec3(scene_data->instances[scene_data->draw_calls[a].base_instance].model[3]);
        const glm::vec3 pb = glm::vec3(scene_data->instances[scene_data->draw_calls[b].base_instance].model[3]);
        const glm::vec3 da = pa - cam_pos;
        const glm::vec3 db = pb - cam_pos;
        return glm::dot(da, da) > glm::dot(db, db);
      });
    }
    const auto& draws = set == draw_set::kTransparent ? scene_data->transparent_draws : set == draw_set::kOwnLight ? scene_data->own_light_draws :
                                                                                                                     scene_data->opaque_draws;
    if (draws.empty()) {
      return;
    }

    render_pipeline* pl = get_pass_pipeline(current_node->pass->id);
    OTHER_ASSERT(pl != nullptr, "execute_draw_calls: no pipeline owns pass id {}", current_node->pass->id);

    pass_runtime& runtime = pl->get_pass_runtime(current_node->pass->id);
    const bool material_pass = pl->pass_uses_material_binding(runtime);
    if (material_pass) {
      pl->apply_material_sampler_uniforms(current_node);
    }

    /// what this view draws of the frame, for a pass that is tested against something: a
    ///  draw is then a stretch of the visible list, and the shader is told to read through it
    const culled_draws* seen = pl->culled_draws_of(runtime);
    if (current_node->pass->shader_handle.has_value()) {
      get_resource<shader>(*current_node->pass->shader_handle).set_uniform("OE_culled", static_cast<int32_t>(seen != nullptr ? 1 : 0));
    }

    /// what the draw before left set, so a run of like draws sets nothing. outside this
    ///  loop no face is left out, which every other thing that draws counts on
    bool culling = false;
    bool mirrored = false;
    /// the shader that is drawing: 0 is the pass's own, else the twin of it that has a
    ///  material's own shader in it. and the material that twin last had its values from
    const opt<resource_handle> pass_shader = current_node->pass->shader_handle;
    renderer_backend* backend = rendering();
    natural_t drawing_with = 0;
    const material* valued = nullptr;
    uint64_t instances = 0;
    uint64_t triangles = 0;
    uint64_t sent = 0;
    for (const natural_t i : draws) {
      PROFILE_SECTION("renderer::execute_draw_calls--draw");
      draw_call call = scene_data->draw_calls[i];
      OTHER_ASSERT(call.instance_count > 0, "partitioned draw {} has no live instances", i);
      /// how many of its stretch the view draws at each level, where the view has said
      const std::array<uint32_t, kMostDetailLevels + 1>* at_level = nullptr;
      if (seen != nullptr) {
        OTHER_ASSERT(i < seen->ranges.size(), "draw {} is past the {} this view was tested for", i, seen->ranges.size());
        const culled_draws::range& stretch = seen->ranges[i];
        if (stretch.count == 0) {
          continue;
        }
        call.base_instance = stretch.first;
        call.instance_count = stretch.count;
        if (seen->levels[i][0] != stretch.count) {
          at_level = &seen->levels[i];
        }
      }
      instances += call.instance_count;

      if (material_pass) {
        pl->bind_material_textures(*scene_data, i);
      }

      const material* mat = i < scene_data->draw_materials.size() ? scene_data->draw_materials[i] : nullptr;
      if (pass_shader.has_value() && (drawing_with != 0 || (mat != nullptr && mat->surface_hash != 0))) {
        const surface_shader* surface = mat != nullptr ? backend->get_surface_shader(mat->surface_hash) : nullptr;
        const opt<resource_handle> twin = surface != nullptr ? pl->surface_twin(*pass_shader, *surface) : std::nullopt;
        const natural_t wanted = twin.has_value() ? twin->id : 0;
        if (wanted != drawing_with) {
          if (twin.has_value()) {
            api->use_shader_twin(*pass_shader, *twin);
          } else {
            api->bind_shader_resource(*pass_shader);
          }
          drawing_with = wanted;
          valued = nullptr;
        }
        if (twin.has_value() && valued != mat) {
          pl->bind_surface_values(*twin, *surface, mat);
          valued = mat;
        }
      }

      const auto& key = scene_data->mesh_keys[i];
      const bool cull = !every_face && !(i < scene_data->draw_surfaces.size() && scene_data->draw_surfaces[i].two_sided);
      if (cull != culling || key.mirrored != mirrored) {
        api->set_face_culling(cull, key.mirrored);
        culling = cull;
        mirrored = key.mirrored;
      }
      if (at_level == nullptr) {
        api->execute_draw_call(key.render_state, key.draw_mode, call);
        triangles += static_cast<uint64_t>(call.index_count / 3) * call.instance_count;
        ++sent;
        continue;
      }
      /// the stretch is in the order of the levels: a draw for each that has instances,
      ///  with that level's run of the part's triangles
      draw_call part = call;
      for (uint32_t level = 0; level <= call.level_count && level <= kMostDetailLevels; ++level) {
        part.instance_count = (*at_level)[level];
        if (part.instance_count == 0) {
          continue;
        }
        if (level > 0) {
          part.index_offset = call.levels[level - 1].base_idx;
          part.index_count = call.levels[level - 1].idx_cnt;
        }
        api->execute_draw_call(key.render_state, key.draw_mode, part);
        triangles += static_cast<uint64_t>(part.index_count / 3) * part.instance_count;
        ++sent;
        part.base_instance += part.instance_count;
      }
    }
    api->end_draw_calls();
    if (drawing_with != 0) {
      api->bind_shader_resource(*pass_shader);
    }
    if (culling || mirrored) {
      api->set_face_culling(false, false);
    }
    OTHER_STAT_COUNT("draw.calls", sent);
    OTHER_STAT_COUNT("draw.instances", instances);
    OTHER_STAT_COUNT("draw.triangles", triangles);
  }

  renderer_backend* renderer::rendering() {
    ASSERT_MAIN_THREAD();
    return subsystem<renderer_backend>::get();
  }

  ostd::vector<natural_t> renderer::get_pipeline_order() const {
    PROFILE_SECTION("renderer::get_pipeline_order");
    ostd::map<natural_t, uint32_t> in_degree;
    for (const auto& [id, deps] : pipeline_dependencies) {
      in_degree[id] = deps.size();
    }

    ostd::queue<natural_t> ready;
    for (const auto& [id, degree] : in_degree) {
      if (degree == 0) {
        ready.push(id);
      }
    }

    ostd::vector<natural_t> order;
    while (!ready.empty()) {
      natural_t id = ready.front();
      ready.pop();
      order.push_back(id);

      for (const auto& [other_id, deps] : pipeline_dependencies) {
        if (std::ranges::find(deps, id) != deps.end()) {
          in_degree[other_id]--;
          if (in_degree[other_id] == 0) {
            ready.push(other_id);
          }
        }
      }
    }

    if (order.size() != pipelines.size()) {
      CORE_LOG_ERROR("Cycle detected in pipeline dependencies! Cannot determine execution order.");
      return {};
    }

    return order;
  }

  glm::ivec2 renderer::drawing_window_size() {
    return drawing_pipeline != nullptr ? drawing_pipeline->get_window_size() : get_window_size();
  }

  render_pipeline* renderer::get_pass_pipeline(natural_t pass_id) const {
    if (drawing_pipeline != nullptr && drawing_pipeline->has_pass(pass_id)) {
      return drawing_pipeline;
    }
    for (const auto& [_, pl] : pipelines) {
      if (!pl->is_valid()) {
        continue;
      }
      if (pl->has_pass(pass_id)) {
        return pl;
      }
    }
    return nullptr;
  }

  void renderer::render_current_scene(render_data* data, opt<std::string> break_on, opt<glm::ivec2> at) {
    if (pipeline_ids.empty()) {
      return;
    }

    for (natural_t pl_id : pipeline_ids) {
      PROFILE_SECTION("renderer::render--pipeline");
      auto itr = pipelines.find(pl_id);
      if (itr == pipelines.end()) {
        continue;
      }

      auto* pl = itr->second;
      if (pl == nullptr || !pl->is_valid()) {
        continue;
      }

      render_pipeline* drawn_by = pl;
      if (at.has_value()) {
        if (render_pipeline* twin = pl->twin_at(*at); twin != nullptr) {
          drawn_by = twin;
        }
      }
      rendering()->api()->debug_group_begin(std::format("Render Pipeline: {}", pl->get_name()).c_str());
      drawn_by->prepare_frame(scene_data);
      drawn_by->render_frame(this);
      rendering()->api()->debug_group_end();

      if (break_on.has_value() && pl->get_name() == *break_on) {
        break;
      }
    }
  }

  glm::ivec4 screen_rectangle_pixels(const glm::vec4& rectangle, const glm::ivec2& size) {
    const glm::vec2 from = glm::clamp(glm::vec2{ rectangle.x, rectangle.y }, glm::vec2{ 0.f }, glm::vec2{ 1.f });
    const glm::vec2 to = glm::clamp(from + glm::max(glm::vec2{ rectangle.z, rectangle.w }, glm::vec2{ 0.f }), glm::vec2{ 0.f }, glm::vec2{ 1.f });
    const glm::ivec2 first = glm::ivec2(glm::round(from * glm::vec2(size)));
    const glm::ivec2 last = glm::ivec2(glm::round(to * glm::vec2(size)));
    return { first.x, size.y - last.y, last.x - first.x, last.y - first.y };
  }

  glm::ivec2 rectangle_window_size(const glm::ivec4& place, const float render_scale) {
    const float scale = std::clamp(render_scale, renderer::kLeastRenderScale, 1.f);
    return glm::max(glm::ivec2(glm::round(glm::vec2(place.z, place.w) / scale)), glm::ivec2{ 1 });
  }

  void renderer::draw_screen_cameras(render_pipeline& drawn_by, const glm::vec2& shape, const uint32_t main_view, const resource_handle& into) {
    PROFILE_SECTION("renderer::draw_screen_cameras");
    camera* const scenes_camera = scene_data->primary_camera;
    const resource_handle picture = drawn_by.get_screen_texture();
    const glm::ivec2 picture_size = get_resource<texture>(picture).get_size();
    const uint32_t depth = get_resource<texture>(picture).depth;

    uint32_t others = 0;
    bool first = true;
    for (uint32_t i = 0; i < scene_data->screen_camera_count; ++i) {
      const screen_camera part = scene_data->screen_cameras[i];
      const glm::ivec4 place = screen_rectangle_pixels(part.rectangle, picture_size);
      if (part.cam == nullptr || place.z <= 0 || place.w <= 0) {
        continue;
      }
      /// the camera is given its rectangle's shape
      const glm::vec2 seen = glm::max(shape * glm::vec2(place.z, place.w) / glm::vec2(picture_size), glm::vec2{ 1.f });
      part.cam->set_viewport_size(seen);
      part.cam->calculate_matrices(glm::ivec2(seen));

      scene_data->primary_camera = part.cam;
      scene_data->screen_canvases = part.main;
      /// each keeps its exposure and where it was in a place of its own: the main camera
      ///  in the view's, the others from the last but one down
      scene_data->view_index = part.main ? main_view : kExposureViews - 2 - others++;
      scene_data->view_layers = part.layers;
      scene_data->view_clear = part.clear;
      if (!first) {
        OTHER_STAT_COUNT("draw.views-drawn", 1);
      }
      if (place == glm::ivec4{ 0, 0, picture_size.x, picture_size.y }) {
        render_current_scene(scene_data, drawn_by.get_name());
        const blit_data src = { .handle = picture, .level = 0, .x = 0, .y = 0, .z = 0 };
        const blit_data dest = { .handle = into, .level = 0, .x = 0, .y = 0, .z = 0 };
        rendering()->api()->blit_texture(src, dest, glm::ivec3(picture_size, depth));
      } else {
        /// a rectangle of the picture is drawn at its own size, by the pipeline's twin at it
        const glm::ivec2 own = rectangle_window_size(place, render_scale);
        render_current_scene(scene_data, drawn_by.get_name(), own);
        const render_pipeline* const twin = drawn_by.twin_at(own);
        if (twin != nullptr) {
          OTHER_STAT_COUNT("draw.views-at-own-size", 1);
        }
        /// what no camera draws to is black
        if (first) {
          rendering()->api()->clear_texture(into, glm::vec4{ 0.f, 0.f, 0.f, 1.f });
        }
        rendering()->api()->copy_texture_into(twin != nullptr ? twin->get_screen_texture() : picture, into, place);
      }
      first = false;
    }

    scene_data->primary_camera = scenes_camera;
    scene_data->screen_canvases = true;
    scene_data->view_index = 0;
    scene_data->view_layers = ~0u;
    scene_data->view_clear = glm::vec4(0.f);
  }

  void renderer::render_game_picture() {
    if (scene_data == nullptr || scene_data->screen_camera_count == 0) {
      render_current_scene(scene_data);
      return;
    }
    /// the main camera alone over the whole picture: drawn as it stands, whoever shaped it
    const screen_camera& only = scene_data->screen_cameras[0];
    if (scene_data->screen_camera_count == 1 && only.rectangle == glm::vec4{ 0.f, 0.f, 1.f, 1.f }) {
      scene_data->view_layers = only.layers;
      scene_data->view_clear = only.clear;
      render_current_scene(scene_data);
      scene_data->view_layers = ~0u;
      scene_data->view_clear = glm::vec4(0.f);
      return;
    }

    /// the last pipeline is the one whose picture is presented
    render_pipeline* drawn_by = nullptr;
    for (const natural_t id : pipeline_ids) {
      const auto itr = pipelines.find(id);
      if (itr != pipelines.end() && itr->second != nullptr && itr->second->is_valid()) {
        drawn_by = itr->second;
      }
    }
    const glm::ivec2 window = get_window_size();
    if (drawn_by == nullptr || window.x <= 0 || window.y <= 0) {
      return;
    }
    /// put together in a texture of their own, which is then the pipeline's picture
    const resource_handle picture = drawn_by->get_screen_texture();
    const glm::ivec2 picture_size = get_resource<texture>(picture).get_size();
    if (game_composite.id == 0 || game_composite_size != picture_size) {
      if (game_composite.id != 0) {
        destroy_texture(game_composite);
      }
      game_composite = copy_texture(drawn_by->get_name(), picture, "game-composite");
      game_composite_size = picture_size;
    }
    draw_screen_cameras(*drawn_by, glm::vec2(window), 0, game_composite);
    const blit_data src = { .handle = game_composite, .level = 0, .x = 0, .y = 0, .z = 0 };
    const blit_data dest = { .handle = picture, .level = 0, .x = 0, .y = 0, .z = 0 };
    rendering()->api()->blit_texture(src, dest, glm::ivec3(picture_size, get_resource<texture>(picture).depth));
  }

  void renderer::render_scene_to_viewports(std::span<viewport> viewports, render_data* data) {
    OTHER_ASSERT(viewports.size() > 0, "viewports must not be empty in render_scene_to_viewports");

    uint32_t view_index = 0;
    for (auto& vp : viewports) {
      OTHER_ASSERT(vp.pipeline != nullptr, "Viewport pipeline must not be null in render_scene_to_viewports");
      /// a view's place is its place among them all, drawn or not: a view that is hidden
      ///  for a while comes back to its own
      const uint32_t view_place = view_index++;
      /// a view nobody can see costs a whole drawing of the scene: it keeps its last picture
      if (vp.cam == nullptr || !vp.visible) {
        continue;
      }
      PROFILE_SECTION("renderer::render--viewport");
      if (vp.time_stat == engine_stats::kNone) {
        vp.time_stat = engine_stats::get().find_or_add(std::format("draw.view.{}", vp.name), engine_stats::kind::TIME);
      }
      const stat_timer view_timed{ vp.time_stat };
      OTHER_STAT_COUNT("draw.views-drawn", 1);

      rendering()->api()->debug_group_begin(std::format("Render Viewport: {}", vp.name).c_str());

      /// the game's own view is each of the scene's screen cameras in its rectangle
      if (scene_data != nullptr && vp.game_ui && scene_data->screen_camera_count > 0 && vp.cam == scene_data->primary_camera) {
        if (vp.size.x == 0 || vp.size.y == 0) {
          vp.size = get_window_size();
        }
        draw_screen_cameras(*vp.pipeline, glm::vec2(vp.size), view_place, vp.texture);
        rendering()->api()->debug_group_end();
        continue;
      }

      camera* restore_cam = nullptr;
      if (scene_data != nullptr) {
        if (vp.size.x == 0 || vp.size.y == 0) {
          glm::ivec2 window_size = get_window_size();
          vp.size = window_size;
        }
        vp.cam->set_viewport_size(vp.size);
        vp.cam->calculate_matrices(vp.size);

        restore_cam = scene_data->primary_camera;
        scene_data->primary_camera = vp.cam;
        scene_data->game_picture = vp.game_ui;
        scene_data->view_index = view_place;
      }

      render_current_scene(scene_data, vp.pipeline->get_name());

      resource_handle output_handle = vp.pipeline->get_screen_texture();
      glm::ivec2 output_size = get_resource<texture>(output_handle).get_size();
      uint32_t depth = get_resource<texture>(output_handle).depth;
      blit_data src = {
        .handle = output_handle,
        .level = 0,
        .x = 0,
        .y = 0,
        .z = 0,
      };
      blit_data dest = {
        .handle = vp.texture,
        .level = 0,
        .x = 0,
        .y = 0,
        .z = 0,
      };
      rendering()->api()->blit_texture(src, dest, glm::ivec3(output_size, depth));

      if (restore_cam != nullptr) {
        scene_data->primary_camera = restore_cam;
        scene_data->game_picture = true;
        scene_data->view_index = 0;
      }
      rendering()->api()->debug_group_end();
    }
  }

}  // namespace other