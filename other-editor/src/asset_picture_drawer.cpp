/**
 * \file asset_picture_drawer.cpp
 **/
#include "asset_picture_drawer.hpp"

#include <chrono>
#include <cmath>
#include <format>

#include <glm/glm.hpp>

#include "core/fnv.hpp"
#include "core/logger.hpp"
#include "core/profiler.hpp"
#include "core/subsystem.hpp"

#include "gpu_resource/texture.hpp"
#include "model/model_source.hpp"
#include "renderer/renderer.hpp"
#include "renderer/renderer_backend.hpp"

#include "scene/scene.hpp"

#include "driver/driver.hpp"
#include "driver/systems/rendering_system.hpp"

#include "material_preview.hpp"
#include "services/editor_services.hpp"

namespace other {
  namespace {

    constexpr std::string_view kView = "asset-pictures";
    constexpr std::string_view kPipeline = "default-instancing";
    /// where the camera is from what is drawn, which fits a ball of radius 1: as the
    ///  material editor's ball is first seen
    constexpr float kDistance = 2.7f;
    constexpr float kYaw = 35.f;
    constexpr float kPitch = 18.f;

    /// a small image as a texture a material is drawn with for one frame
    resource_handle texture_of(renderer& draws, const picture_pixels& image, size_t index) {
      const resource_handle handle = draws.create_resource(std::format("editor-picture-texture-{}", index), resource_type::TEXTURE);
      if (handle.id == 0) {
        return {};
      }
      texture& made = draws.get_resource<texture>(handle);
      made.set_type(texture::tex_type::TEXTURE_2D)
        .set_format(texture::format::RGBA8)
        .set_size(static_cast<uint32_t>(image.width), static_cast<uint32_t>(image.height))
        .set_generate_mips(false)
        .set_filter(texture::filter::LINEAR, texture::filter::LINEAR)
        .set_wrap_mode(texture::wrap::REPEAT, texture::wrap::REPEAT)
        .set_data(const_cast<uint8_t*>(image.rgba.data()), image.rgba.size());
      made.finalize_texture();
      made.data = nullptr;
      made.data_size = 0;
      return handle;
    }

    void add_draw(render_data& data, const resource_handle& mesh, uint32_t submesh_index, const submesh& part, const material* drawn_with, natural_t material_key, const glm::mat4& placed) {
      const mesh_key key = {
        .model_source_handle = mesh,
        .render_state = render_polygon_mode::POLYGON_MODE_FILL,
        .draw_mode = mesh::primitive_type::TRIANGLES,
        .submesh_index = submesh_index,
        .material_key = material_key,
      };
      const size_t index = data.num_draw_calls++;
      data.mesh_keys.emplace_back() = key;
      data.draw_calls.emplace_back() = draw_call{
        .mesh_handle = mesh,
        .submesh_index = submesh_index,
        .instance_count = 1,
        .vertex_offset = part.base_vertex,
        .vertex_count = part.vert_cnt,
        .index_offset = part.base_idx,
        .index_count = part.idx_cnt,
        .line_thickness = 1.f,
      };
      data.draw_materials.emplace_back() = drawn_with;
      draw_instance_tints tints = {};
      tints.tints[0] = glm::vec4(1.f);
      data.draw_tints.emplace_back() = tints;
      gpu::model_matrix_buffer matrices = {};
      matrices.model_matrices[0] = placed;
      data.model_buffers.emplace_back() = matrices;
      data.bone_buffers.emplace_back() = gpu::bone_matrix_buffer{};
      data.mesh_indices.insert({ key, index });
    }

  }  // namespace

  void asset_picture_drawer::pipeline_loaded(driver& host) {
    PROFILE_SECTION("asset_picture_drawer::pipeline_loaded");
    if (view_id != 0) {
      return;
    }
    auto& rendering = host.get_kernel().get_core_system<rendering_system>();
    view_id = rendering.register_viewport(kView, { .name = std::string{ kView }, .render_pipeline_name = std::string{ kPipeline }, .cam = &eye });
    if (view_id != 0) {
      /// not the game's picture: the game's UI is laid out for another
      rendering.get_viewport(view_id).game_ui = false;
      /// it is drawn when a picture is, and never with the scene's views
      rendering.get_viewport(view_id).visible = false;
    }
    const uint32_t limit = host.get_config_value<uint32_t>("application.frame-rate-limit", 120);
    allowed_ms = limit > 0 ? 1000.f / static_cast<float>(limit) : 0.f;
  }

  void asset_picture_drawer::pipeline_unloaded(driver& host) {
    if (view_id == 0) {
      return;
    }
    host.get_kernel().get_core_system<rendering_system>().remove_viewport(view_id);
    view_id = 0;
  }

  void asset_picture_drawer::stop(driver& host) {
    pipeline_unloaded(host);
  }

  void asset_picture_drawer::frame(driver& host, editor_services& editor, bool ball_drawn) {
    asset_picture_state& state = editor.picture_state;
    drawn_this_frame = false;
    room = false;
    if (state.enabled && view_id != 0 && !ball_drawn) {
      /// while the scene plays the frame is the game's; and a frame whose own work is
      ///  already more than the frame rate allows has no room for more
      const scene* active = host.get_active_scene();
      const frame_statistics::summary& lately = host.get_frame_statistics().latest();
      const bool playing = active != nullptr && active->is_playing();
      const bool behind = allowed_ms > 0.f && lately.update_ms + lately.render_ms > allowed_ms;
      room = !playing && !behind;
    }

    editor.pictures.tick();
    if (!room && editor.pictures.waiting_to_finish() > 0) {
      ++state.put_off;
    }
    if (drawn_this_frame && ball_drawn) {
      ++state.with_the_ball;
    }
  }

  finished_picture asset_picture_drawer::finish(driver& host, editor_services& editor, material_preview& ball_of, prepared_picture& made) {
    PROFILE_SECTION("asset_picture_drawer::finish");
    renderer_backend* backend = subsystem<renderer_backend>::get();
    if (backend == nullptr || view_id == 0 || !made.valid()) {
      return {};
    }
    auto& rendering = host.get_kernel().get_core_system<rendering_system>();
    viewport& view = rendering.get_viewport(view_id);
    if (view.id != view_id || view.pipeline == nullptr || !view.pipeline->is_valid()) {
      return {};
    }
    view.visible = false;
    renderer& draws = host.get_renderer();
    const auto begun = std::chrono::steady_clock::now();

    /// the materials are this frame's alone: each a number no file's material has, and a
    ///  revision that goes up so that a pipeline packs it and not the one before
    static uint32_t revision = 0;
    const natural_t first_key = FNV("editor://asset-picture-material");
    ostd::vector<material> materials;
    materials.reserve(made.materials.size());
    for (size_t i = 0; i < made.materials.size(); ++i) {
      material& mat = materials.emplace_back(std::move(made.materials[i]));
      mat.key = first_key + i;
      mat.revision = ++revision;
      mat.texture_hashes.clear();
    }
    /// and so are their textures, held by the renderer under names of their own for as
    ///  long as the drawing takes
    ostd::vector<natural_t> textures;
    for (size_t i = 0; i < made.images.size(); ++i) {
      const prepared_picture::image& image = made.images[i];
      if (image.material >= materials.size() || !image.pixels.valid()) {
        continue;
      }
      const resource_handle handle = texture_of(draws, image.pixels, i);
      if (handle.id == 0) {
        continue;
      }
      const natural_t name = FNV(std::format("editor://asset-picture-texture-{}", i));
      backend->add_texture(name, handle);
      textures.push_back(name);
      materials[image.material].texture_hashes[image.slot] = name;
    }

    render_data data;
    material_preview::clear_day(data);
    data.primary_camera = &eye;
    const float yaw = glm::radians(kYaw);
    const float pitch = glm::radians(kPitch);
    eye.look(glm::vec3{ std::cos(pitch) * std::sin(yaw), std::sin(pitch), std::cos(pitch) * std::cos(yaw) } * kDistance, glm::vec3{ 0.f });

    ref<model_source> model = nullptr;
    bool drawable = false;
    if (made.model.has_value()) {
      const glm::mat4 placed = asset_pictures::placement(made.model->bounds);
      model = make_ref<model_source>(std::move(*made.model));
      made.model.reset();
      backend->upload_model(*model);
      const auto& parts = model->source_data().submeshes;
      if (model->uploaded() && !parts.empty() && parts.size() <= renderer::kMaxDrawCalls) {
        for (uint32_t i = 0; i < parts.size(); ++i) {
          const bool has_material = parts[i].material_index < materials.size();
          const material* drawn_with = has_material ? &materials[parts[i].material_index] : nullptr;
          add_draw(data, model->get_mesh_handle(), i, parts[i], drawn_with, has_material ? drawn_with->key : 0, placed);
        }
        drawable = true;
      }
    } else if (const ref<model_source> ball = ball_of.ball(); ball != nullptr && !ball->source_data().submeshes.empty()) {
      add_draw(data, ball->get_mesh_handle(), 0, ball->source_data().submeshes.front(), &materials.front(), materials.front().key, glm::mat4(1.f));
      drawable = true;
    }

    finished_picture picture;
    if (drawable) {
      draws.render_view(view, data);

      /// the middle square of the view, where what was drawn is, copied small
      const glm::ivec2 size = draws.get_resource<texture>(view.texture).get_size();
      const int32_t side = std::min(size.x, size.y);
      static natural_t count = 0;
      const resource_handle kept = texture::create(std::format("editor-asset-picture-{}", ++count), texture::tex_type::TEXTURE_2D, texture::format::RGBA8,
                                                   { texture::filter::LINEAR, texture::filter::LINEAR },
                                                   { texture::wrap::CLAMP_TO_EDGE, texture::wrap::CLAMP_TO_EDGE, texture::wrap::CLAMP_TO_EDGE }, 1, false, kSide, kSide);
      if (kept.id != 0 && side > 0) {
        backend->api()->copy_texture_scaled(view.texture, glm::ivec4{ (size.x - side) / 2, (size.y - side) / 2, side, side }, kept);
        picture.texture = static_cast<natural_t>(draws.get_resource<texture>(kept).get_imgui_texture_id());
        picture.handle = kept.id;
        picture.width = kSide;
        picture.height = kSide;
        drawn_this_frame = true;
        ++editor.picture_state.drawn;
      }
    }

    for (const natural_t name : textures) {
      backend->remove_texture(name);
    }
    if (model != nullptr && model->uploaded()) {
      backend->destroy_model(*model);
    }
    editor.picture_state.spent_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begun).count();
    return picture;
  }

}  // namespace other
