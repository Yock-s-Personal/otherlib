/**
 * \file services/editor_view_bindings.cpp
 * the editor's view of the scene as Other.Editor.SceneViewport asks about it
 **/
#include "core/profiler.hpp"

#include "renderer/camera.hpp"

#include "scene/scene.hpp"

#include "gui/scene_canvases.hpp"
#include "services/editor_bindings.hpp"
#include "services/editor_services.hpp"
#include "services/scene_pick.hpp"

namespace other {
  namespace bindings {
    namespace {

      constexpr uint32_t kViewShown = 1u << 0;
      constexpr uint32_t kViewHovered = 1u << 1;
      constexpr uint32_t kViewClicked = 1u << 2;

      /// the services, when there is a view with a camera and a picture to ask about
      editor_services* viewed() {
        editor_services* editor = get_editor_services();
        if (editor == nullptr || editor->view_camera == nullptr || editor->view.size.x < 1.f || editor->view.size.y < 1.f) {
          return nullptr;
        }
        return editor;
      }

    }  // namespace

    nbool32 native_editor_view_camera(float* position, float* direction, float* focus_point) {
      editor_services* editor = get_editor_services();
      if (editor == nullptr || editor->view_camera == nullptr || position == nullptr || direction == nullptr || focus_point == nullptr) {
        return false;
      }
      const camera& cam = *editor->view_camera;
      const glm::vec3 focus = editor->camera_controller.focus_point(cam);
      for (int32_t i = 0; i < 3; ++i) {
        position[i] = cam.position[i];
        direction[i] = cam.direction[i];
        focus_point[i] = focus[i];
      }
      return true;
    }

    nbool32 native_editor_view_focus_selection() {
      editor_services* editor = get_editor_services();
      return editor != nullptr && editor->focus_view_on_selection();
    }

    void native_editor_view_orbit(float right, float down) {
      editor_services* editor = get_editor_services();
      if (editor != nullptr && editor->view_camera != nullptr) {
        editor->camera_controller.orbit(*editor->view_camera, { right, down });
      }
    }

    void native_editor_view_look_along(float x, float y, float z) {
      editor_services* editor = get_editor_services();
      if (editor != nullptr && editor->view_camera != nullptr) {
        editor->camera_controller.look_along(*editor->view_camera, { x, y, z });
      }
    }

    uint32_t native_editor_view_state(float* rectangle) {
      const editor_services* editor = get_editor_services();
      if (editor == nullptr || rectangle == nullptr) {
        return 0;
      }
      const editor_services::scene_view_state& view = editor->view;
      rectangle[0] = view.position.x;
      rectangle[1] = view.position.y;
      rectangle[2] = view.size.x;
      rectangle[3] = view.size.y;
      return (view.shown ? kViewShown : 0u) | (view.hovered ? kViewHovered : 0u) | (view.clicked ? kViewClicked : 0u);
    }

    uint32_t native_editor_game_view_state(float* rectangle) {
      const editor_services* editor = get_editor_services();
      if (editor == nullptr || rectangle == nullptr) {
        return 0;
      }
      const editor_services::game_view_state& view = editor->game_view;
      rectangle[0] = view.position.x;
      rectangle[1] = view.position.y;
      rectangle[2] = view.size.x;
      rectangle[3] = view.size.y;
      return (view.shown ? kViewShown : 0u) | (view.hovered ? kViewHovered : 0u) | (view.clicked ? kViewClicked : 0u);
    }

    natural_t native_editor_ui_element_at(float x, float y, natural_t* canvas) {
      const editor_services* editor = get_editor_services();
      scene* edited = editor != nullptr ? editor->current_selection.scene_ptr : nullptr;
      const opt<gui::found_element> found = edited != nullptr ? edited->canvases().element_at({ x, y }) : std::nullopt;
      if (canvas != nullptr) {
        *canvas = found.has_value() ? found->canvas : 0;
      }
      return found.has_value() ? found->element.object : 0;
    }

    nbool32 native_editor_ui_element_rect(natural_t object, natural_t* canvas, float* rectangle) {
      const editor_services* editor = get_editor_services();
      scene* edited = editor != nullptr ? editor->current_selection.scene_ptr : nullptr;
      const opt<gui::found_element> found = edited != nullptr ? edited->canvases().find_element(object) : std::nullopt;
      if (!found.has_value() || canvas == nullptr || rectangle == nullptr) {
        return false;
      }
      *canvas = found->canvas;
      rectangle[0] = found->element.area.min.x;
      rectangle[1] = found->element.area.min.y;
      rectangle[2] = found->element.area.max.x;
      rectangle[3] = found->element.area.max.y;
      return true;
    }

    nbool32 native_editor_ui_to_canvas(natural_t canvas, float x, float y, float* point) {
      const editor_services* editor = get_editor_services();
      scene* edited = editor != nullptr ? editor->current_selection.scene_ptr : nullptr;
      const opt<glm::vec2> there = edited != nullptr ? edited->canvases().to_canvas(canvas, { x, y }) : std::nullopt;
      if (!there.has_value() || point == nullptr) {
        return false;
      }
      point[0] = there->x;
      point[1] = there->y;
      return true;
    }

    nbool32 native_editor_ui_to_picture(natural_t canvas, float x, float y, float* point) {
      const editor_services* editor = get_editor_services();
      scene* edited = editor != nullptr ? editor->current_selection.scene_ptr : nullptr;
      const opt<glm::vec2> there = edited != nullptr ? edited->canvases().to_picture(canvas, { x, y }) : std::nullopt;
      if (!there.has_value() || point == nullptr) {
        return false;
      }
      point[0] = there->x;
      point[1] = there->y;
      return true;
    }

    nbool32 native_editor_view_ray(float x, float y, float* origin, float* direction) {
      const editor_services* editor = viewed();
      if (editor == nullptr || origin == nullptr || direction == nullptr) {
        return false;
      }
      const pick_ray r = view_ray(*editor->view_camera, editor->view.size, glm::vec2{ x, y } - editor->view.position);
      for (int32_t i = 0; i < 3; ++i) {
        origin[i] = r.origin[i];
        direction[i] = r.direction[i];
      }
      return true;
    }

    nbool32 native_editor_view_place(float x, float y, float z, float* place) {
      const editor_services* editor = viewed();
      if (editor == nullptr || place == nullptr) {
        return false;
      }
      const opt<glm::vec2> shown = view_place(*editor->view_camera, editor->view.size, { x, y, z });
      if (!shown.has_value()) {
        return false;
      }
      place[0] = editor->view.position.x + shown->x;
      place[1] = editor->view.position.y + shown->y;
      return true;
    }

    float native_editor_view_pixel_size(float x, float y, float z) {
      const editor_services* editor = viewed();
      return editor != nullptr ? view_units_per_pixel(*editor->view_camera, editor->view.size, { x, y, z }) : 0.f;
    }

    uint64_t native_editor_view_pick(float x, float y) {
      PROFILE_SECTION("bindings::native_editor_view_pick");
      editor_services* editor = viewed();
      return editor != nullptr ? editor->pick_in_view({ x, y }) : 0u;
    }

    nbool32 native_editor_view_grid(int32_t shown) {
      editor_services* editor = get_editor_services();
      if (editor == nullptr) {
        return false;
      }
      if (shown == 0 || shown == 1) {
        editor->view.grid = shown == 1;
      }
      return editor->view.grid;
    }

    uint64_t native_editor_view_place_model(const char* path, float x, float y) {
      editor_services* editor = viewed();
      return editor != nullptr && path != nullptr ? editor->place_model(path, { x, y }) : 0u;
    }

  }  // namespace bindings
}  // namespace other
