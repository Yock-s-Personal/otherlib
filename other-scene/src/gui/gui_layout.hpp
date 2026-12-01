/**
 * \file gui/gui_layout.hpp
 * the arithmetic of game UI: where a canvas is in a view, what a unit is inside it, and a
 * rectangle from its parent's. nothing here knows a scene or a renderer
 **/
#ifndef OTHER_SCENE_GUI_GUI_LAYOUT_HPP
#define OTHER_SCENE_GUI_GUI_LAYOUT_HPP

#include <glm/glm.hpp>

#include "object/ui_canvas_component.hpp"
#include "object/ui_rect_component.hpp"

namespace other {
  namespace gui {

    /// in a canvas's units, from the canvas's bottom left, y up
    struct rect {
      glm::vec2 min{ 0.f };
      glm::vec2 max{ 0.f };

      glm::vec2 size() const { return max - min; }
      /// nothing of it would be seen: no width or no height, or turned inside out
      bool empty() const { return max.x <= min.x || max.y <= min.y; }
      bool contains(const glm::vec2& point) const { return point.x >= min.x && point.x < max.x && point.y >= min.y && point.y < max.y; }

      bool operator==(const rect&) const = default;
    };

    /// how many of the view's pixels one unit of a canvas is. 1 for a canvas in pixels,
    ///  and for a view with no height
    float unit_in_pixels(const ui_canvas_component& canvas, const glm::vec2& view_size);

    /// the canvas's own rectangle: from (0, 0) to its size in its units. what its children
    ///  are laid out in
    rect canvas_rect(const ui_canvas_component& canvas, const glm::vec2& view_size);

    /// a rectangle from its parent's, by its anchors and offsets
    rect child_rect(const rect& parent, const ui_rect_component& child);

    /// from a canvas's units to the clip space of the view's picture, x right and y up.
    ///  one of the two places the screen comes into a canvas
    glm::mat4 canvas_to_clip(const ui_canvas_component& canvas, const glm::vec2& view_size);

    /// a point of the view, in its pixels from its bottom left, as a point of the canvas.
    ///  the other place the screen comes in
    glm::vec2 view_to_canvas(const ui_canvas_component& canvas, const glm::vec2& view_size, const glm::vec2& view_point);

  }  // namespace gui
}  // namespace other

#endif  // OTHER_SCENE_GUI_GUI_LAYOUT_HPP
