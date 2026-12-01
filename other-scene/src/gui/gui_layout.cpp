/**
 * \file gui/gui_layout.cpp
 **/
#include "gui/gui_layout.hpp"

namespace other {
  namespace gui {

    float unit_in_pixels(const ui_canvas_component& canvas, const glm::vec2& view_size) {
      if (canvas.reference_height <= 0.f || view_size.y <= 0.f) {
        return 1.f;
      }
      return view_size.y / canvas.reference_height;
    }

    rect canvas_rect(const ui_canvas_component& canvas, const glm::vec2& view_size) {
      const float unit = unit_in_pixels(canvas, view_size);
      return { .min = glm::vec2{ 0.f }, .max = canvas.size * view_size / unit };
    }

    rect child_rect(const rect& parent, const ui_rect_component& child) {
      const glm::vec2 size = parent.size();
      return {
        .min = parent.min + child.anchor_min * size + child.offset_min,
        .max = parent.min + child.anchor_max * size + child.offset_max,
      };
    }

    glm::mat4 canvas_to_clip(const ui_canvas_component& canvas, const glm::vec2& view_size) {
      if (view_size.x <= 0.f || view_size.y <= 0.f) {
        return glm::mat4{ 1.f };
      }
      /// a unit is so many pixels, and the view's pixels are from -1 to 1 across and up
      const glm::vec2 scale = 2.f * unit_in_pixels(canvas, view_size) / view_size;
      const glm::vec2 corner = canvas.position * 2.f - 1.f;

      glm::mat4 to_clip{ 1.f };
      to_clip[0][0] = scale.x;
      to_clip[1][1] = scale.y;
      to_clip[3][0] = corner.x;
      to_clip[3][1] = corner.y;
      return to_clip;
    }

    glm::vec2 view_to_canvas(const ui_canvas_component& canvas, const glm::vec2& view_size, const glm::vec2& view_point) {
      return (view_point - canvas.position * view_size) / unit_in_pixels(canvas, view_size);
    }

  }  // namespace gui
}  // namespace other
