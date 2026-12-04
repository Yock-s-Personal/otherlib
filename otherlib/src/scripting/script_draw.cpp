/**
 * \file scripting/script_draw.cpp
 **/
#include "scripting/script_draw.hpp"

#include "core/profiler.hpp"

#include "model/model_source.hpp"
#include "renderer/camera.hpp"
#include "renderer/render_stream.hpp"
#include "renderer/renderer.hpp"

#include "object/camera_component.hpp"
#include "object/grid_component.hpp"
#include "object/render_component.hpp"
#include "scene/scene.hpp"

#include "driver/driver.hpp"
#include "scripting/other_abi.hpp"
#include "scripting/script_camera.hpp"

namespace other {
  namespace detail {
    namespace {

      render_stream* draw_streams_for_bindings = nullptr;

    }  // namespace

    void set_draw_streams_for_bindings(render_stream* streams) {
      draw_streams_for_bindings = streams;
    }

  }  // namespace detail

  namespace script_draw {
    namespace {

      /// none where streams stand in for it: they are counted, and nothing draws them
      renderer* renderer_or_none() {
        if (detail::draw_streams_for_bindings != nullptr) {
          return nullptr;
        }
        driver* host = abi::oe_get_registry().get_driver();
        return host != nullptr ? &host->get_renderer() : nullptr;
      }

      struct place {
        render_stream* streams = nullptr;
        draw_stream_set set = builtin_scene_streams::kSet;
      };

      /// a driver without a debug view never registers its streams: those shapes are dropped
      place place_of(const uint32_t target) {
        render_stream* streams = detail::draw_streams_for_bindings;
        if (streams == nullptr) {
          renderer* drawn_by = renderer_or_none();
          streams = drawn_by != nullptr ? &drawn_by->get_draw_streams() : nullptr;
        }

        place found = {};
        switch (target) {
          case kScene: found.set = builtin_scene_streams::kSet; break;
          case kDebugOccluded: found.set = builtin_debug_occluded_streams::kSet; break;
          default: found.set = builtin_debug_streams::kSet; break;
        }
        if (streams != nullptr && streams->element_size(found.set.lines) != 0) {
          found.streams = streams;
        }
        return found;
      }

    }  // namespace

    debug_draw sink(const uint32_t target) {
      const place found = place_of(target);
      return debug_draw{ found.streams, found.set };
    }

    drawn mesh(const natural_t object, const glm::mat4& placed, const glm::vec4& tint, const bool wireframe, const uint32_t target) {
      PROFILE_SECTION("script_draw::mesh");
      scene* active = abi::oe_scene_or_none();
      if (active == nullptr) {
        return drawn::NO_SCENE;
      }
      if (!active->has_object(object)) {
        return drawn::NO_OBJECT;
      }
      const render_component* held = active->try_get_component<render_component>(object);
      if (held == nullptr) {
        return drawn::NO_COMPONENT;
      }
      /// the model's load has not landed yet
      if (held->obj_model.source == nullptr || !held->obj_model.source->uploaded()) {
        return drawn::NOTHING;
      }

      /// only a driver with a debug view has a stream of meshes
      const place found = place_of(target);
      if (found.streams == nullptr || found.streams->element_size(found.set.meshes) == 0) {
        return drawn::NOTHING;
      }
      debug_draw draw{ found.streams, found.set };
      draw.mesh(held->obj_model.source->get_mesh_handle(), placed, tint, wireframe, held->obj_model.bone_matrices);
      return drawn::YES;
    }

    drawn grid(const natural_t object, const uint32_t target) {
      PROFILE_SECTION("script_draw::grid");
      scene* active = abi::oe_scene_or_none();
      if (active == nullptr) {
        return drawn::NO_SCENE;
      }
      if (!active->has_object(object)) {
        return drawn::NO_OBJECT;
      }
      const grid_component* held = active->try_get_component<grid_component>(object);
      if (held == nullptr) {
        return drawn::NO_COMPONENT;
      }
      if (held->extent == 0 || held->cell_size <= 0.f) {
        return drawn::NOTHING;
      }

      const glm::mat4 world = active->get_world_transform(object);
      debug_draw draw = sink(target);

      /// spherical grids have no procedural pass yet, their line shell rides the overlay streams
      renderer* drawn_by = renderer_or_none();
      if (drawn_by != nullptr && target == kScene && held->coordinate_system != GRID_COORDINATES_SPHERICAL) {
        /// cylindrical grids stack one procedural plane per layer
        const uint32_t layer_count = grid_draw_layer_count(*held);
        for (uint32_t layer = 0; layer < layer_count; ++layer) {
          drawn_by->submit_grid(make_grid_draw_data(*held, world, layer));
        }
        if (held->coordinate_system == GRID_COORDINATES_CYLINDRICAL) {
          /// the quads cannot draw the verticals between layers, those ride the scene line stream
          emit_grid_shell_lines(draw, *held, world);
        }
        return drawn::YES;
      }

      emit_grid_lines(draw, *held, world);
      return drawn::YES;
    }

    drawn frustum(const natural_t camera_object, const glm::vec4& color, const uint32_t target) {
      PROFILE_SECTION("script_draw::frustum");
      scene* active = abi::oe_scene_or_none();
      if (active == nullptr) {
        return drawn::NO_SCENE;
      }
      if (!active->has_object(camera_object)) {
        return drawn::NO_OBJECT;
      }
      const camera_component* held = active->try_get_component<camera_component>(camera_object);
      if (held == nullptr) {
        return drawn::NO_COMPONENT;
      }

      /// a copy: asking a camera for its matrices works them out into it
      camera seen_through = held->camera;
      const glm::vec2 view = script_camera::view_size();
      const glm::ivec2 picture = view.x > 0.f && view.y > 0.f ? glm::ivec2(view) : glm::ivec2(seen_through.image_size);
      const glm::mat4 projection = seen_through.get_projection_matrix(picture);
      debug_draw draw = sink(target);
      draw.frustum(glm::inverse(projection * seen_through.get_view_matrix()), color);
      return drawn::YES;
    }

  }  // namespace script_draw
}  // namespace other
