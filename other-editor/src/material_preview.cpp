/**
 * \file material_preview.cpp
 **/
#include "material_preview.hpp"

#include <cmath>
#include <numbers>

#include <glm/glm.hpp>

#include "core/fnv.hpp"
#include "core/logger.hpp"
#include "core/profiler.hpp"
#include "core/subsystem.hpp"

#include "gpu_resource/texture.hpp"
#include "model/model_importer.hpp"
#include "model/model_source.hpp"
#include "renderer/renderer.hpp"
#include "renderer/renderer_backend.hpp"

#include "driver/driver.hpp"
#include "driver/systems/rendering_system.hpp"

#include "services/editor_services.hpp"

namespace other {
  namespace {

    constexpr std::string_view kView = "material-preview";
    constexpr std::string_view kPipeline = "default-instancing";
    /// how far the camera is from the middle of the ball, whose radius is 1
    constexpr float kDistance = 2.7f;
    /// a picture a window stopped asking for this many frames ago is not drawn
    constexpr uint64_t kAskedWithin = 3;

    natural_t ball_handle() {
      return FNV("editor://material-preview-ball");
    }

    /// a ball of radius 1 about the origin, with what a material's textures need: where
    ///  on the picture each point is, and which way the picture runs there
    void ball_mesh(ostd::vector<vertex>& vertices, ostd::vector<index>& indices) {
      constexpr uint32_t kRings = 32;
      constexpr uint32_t kSectors = 64;
      constexpr float kPi = std::numbers::pi_v<float>;

      for (uint32_t ring = 0; ring <= kRings; ++ring) {
        const float down = kPi * static_cast<float>(ring) / kRings;
        for (uint32_t sector = 0; sector <= kSectors; ++sector) {
          const float round = 2.f * kPi * static_cast<float>(sector) / kSectors;
          vertex made;
          made.position = { std::sin(down) * std::cos(round), std::cos(down), std::sin(down) * std::sin(round) };
          made.normal = made.position;
          made.tangent = { -std::sin(round), 0.f, std::cos(round) };
          made.bitangent = glm::cross(made.normal, made.tangent);
          made.tex_coord = { static_cast<float>(sector) / kSectors, 1.f - static_cast<float>(ring) / kRings };
          vertices.push_back(made);
        }
      }
      /// each face's corners go round counter-clockwise as seen from outside the ball
      for (uint32_t ring = 0; ring < kRings; ++ring) {
        for (uint32_t sector = 0; sector < kSectors; ++sector) {
          const uint32_t here = ring * (kSectors + 1) + sector;
          const uint32_t below = here + kSectors + 1;
          indices.push_back({ here, here + 1, below });
          indices.push_back({ below, here + 1, below + 1 });
        }
      }
    }

  }  // namespace

  natural_t material_preview::material_handle() {
    return FNV("editor://material-preview");
  }

  void material_preview::pipeline_loaded(driver& host) {
    PROFILE_SECTION("material_preview::pipeline_loaded");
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

  void material_preview::pipeline_unloaded(driver& host) {
    if (view_id == 0) {
      return;
    }
    host.get_kernel().get_core_system<rendering_system>().remove_viewport(view_id);
    view_id = 0;
    drawn_into = 0;
  }

  bool material_preview::make_ball() {
    if (ball_made) {
      return true;
    }
    renderer_backend* backend = subsystem<renderer_backend>::get();
    if (backend == nullptr) {
      return false;
    }

    PROFILE_SECTION("material_preview::make_ball");
    ostd::vector<vertex> vertices;
    ostd::vector<index> indices;
    ball_mesh(vertices, indices);
    model_data data = build("editor-material-preview-ball", vertices, indices);
    if (!data.valid()) {
      CORE_LOG_ERROR("The ball a material is shown on in the material editor could not be made.");
      return false;
    }
    ref<model_source> ball = make_ref<model_source>(std::move(data));
    backend->upload_model(*ball);
    backend->add_model_source(ball_handle(), ball);
    ball_made = true;
    return true;
  }

  ref<model_source> material_preview::ball() {
    renderer_backend* backend = subsystem<renderer_backend>::get();
    if (backend == nullptr || !make_ball()) {
      return nullptr;
    }
    const ref<model_source> made = backend->get_model_source(ball_handle());
    return made != nullptr && made->uploaded() ? made : nullptr;
  }

  void material_preview::clear_day(render_data& data) {
    data.simulation_environment.ambient_color = data.simulation_environment.sun_color;
    data.simulation_environment.world_min = glm::vec4(-16.f, -16.f, -16.f, 1.f);
    data.simulation_environment.world_max = glm::vec4(16.f, 16.f, 16.f, 1.f);
  }

  bool material_preview::draw(driver& host, material_preview_state& state) {
    ++state.frame;
    if (!state.enabled || view_id == 0) {
      return false;
    }
    /// nothing is made or drawn until a window shows the picture
    if (state.asked + kAskedWithin < state.frame) {
      return false;
    }

    auto& rendering = host.get_kernel().get_core_system<rendering_system>();
    viewport& view = rendering.get_viewport(view_id);
    if (view.id != view_id || view.pipeline == nullptr || !view.pipeline->is_valid()) {
      return false;
    }
    view.visible = false;
    if (view.texture.id != drawn_into) {
      state.stale = true;
    }
    if (!state.stale) {
      return false;
    }

    renderer_backend* backend = subsystem<renderer_backend>::get();
    const material* shown = backend != nullptr ? backend->get_material(material_handle()) : nullptr;
    const ref<model_source> ball = shown != nullptr ? this->ball() : nullptr;
    if (ball == nullptr || ball->source_data().submeshes.empty()) {
      return false;
    }

    PROFILE_SECTION("material_preview::draw");
    const float yaw = glm::radians(state.yaw);
    const float pitch = glm::radians(glm::clamp(state.pitch, -85.f, 85.f));
    const glm::vec3 from = glm::vec3{ std::cos(pitch) * std::sin(yaw), std::sin(pitch), std::cos(pitch) * std::cos(yaw) } * kDistance;
    eye.look(from, glm::vec3{ 0.f });

    /// what a scene with a ball in it and nothing said of its sky would hand the
    ///  renderer: the clear day every scene starts with, and one thing to draw
    render_data data;
    clear_day(data);
    data.primary_camera = &eye;

    const submesh& whole = ball->source_data().submeshes.front();
    const mesh_key key = {
      .model_source_handle = ball->get_mesh_handle(),
      .render_state = render_polygon_mode::POLYGON_MODE_FILL,
      .draw_mode = mesh::primitive_type::TRIANGLES,
      .submesh_index = 0,
      .material_key = material_handle(),
    };
    data.mesh_keys.emplace_back() = key;
    data.draw_calls.emplace_back() = draw_call{
      .mesh_handle = ball->get_mesh_handle(),
      .submesh_index = 0,
      .instance_count = 1,
      .vertex_offset = whole.base_vertex,
      .vertex_count = whole.vert_cnt,
      .index_offset = whole.base_idx,
      .index_count = whole.idx_cnt,
      .line_thickness = 1.f,
    };
    data.draw_materials.emplace_back() = shown;
    draw_instance_tints tints = {};
    tints.tints[0] = glm::vec4(1.f);
    data.draw_tints.emplace_back() = tints;
    gpu::model_matrix_buffer placed = {};
    placed.model_matrices[0] = glm::mat4(1.f);
    data.model_buffers.emplace_back() = placed;
    data.bone_buffers.emplace_back() = gpu::bone_matrix_buffer{};
    data.mesh_indices.insert({ key, 0 });
    data.num_draw_calls = 1;

    renderer& draws = host.get_renderer();
    draws.render_view(view, data);

    drawn_into = view.texture.id;
    state.stale = false;
    ++state.draws;
    const glm::ivec2 size = draws.get_resource<texture>(view.texture).get_size();
    state.texture = static_cast<natural_t>(draws.get_texture_id(view.texture));
    state.size = size;
    return true;
  }

  void material_preview::stop(driver& host) {
    pipeline_unloaded(host);
    renderer_backend* backend = subsystem<renderer_backend>::get();
    if (ball_made && backend != nullptr) {
      backend->remove_model_source(ball_handle());
    }
    ball_made = false;
  }

}  // namespace other
