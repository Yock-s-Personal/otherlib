/**
 * \file gui/gui_layout.hpp
 * the arithmetic of game UI: where a canvas is in a view or in the world, what a unit is
 * inside it, and a rectangle from its parent's. nothing here knows a scene or a renderer
 **/
#ifndef OTHER_SCENE_GUI_GUI_LAYOUT_HPP
#define OTHER_SCENE_GUI_GUI_LAYOUT_HPP

#include <glm/glm.hpp>

#include "core/defines.hpp"
#include "math/ray.hpp"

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

    /// where the game's picture is seen from: what a canvas of the screen is shown in
    ///  front of in a view that is not the game's, and what the pointer's ray leaves to
    ///  reach a canvas in the world
    struct eye {
      glm::vec3 position{ 0.f, 0.f, 0.f };
      /// of length one, and square to each other
      glm::vec3 forward{ 0.f, 0.f, -1.f };
      glm::vec3 up{ 0.f, 1.f, 0.f };
      /// how much it sees from the bottom of its picture to the top, in degrees
      float fov = 60.f;
      float near_plane = 0.1f;
      float far_plane = 1000.f;
    };

    /// from the world to the clip space of the eye's picture
    glm::mat4 eye_to_clip(const eye& from, const glm::vec2& view_size);
    /// the ray from the eye through a point of its picture, which is in the picture's
    ///  pixels from its top left
    ray eye_ray(const eye& from, const glm::vec2& view_size, const glm::vec2& picture_point);

    /// how many of the view's pixels one unit of a canvas is. 1 for a canvas in pixels,
    ///  and for a view with no height
    float unit_in_pixels(const ui_canvas_component& canvas, const glm::vec2& view_size);
    /// how much of the world one unit of a canvas in the world is, before its object and
    ///  its own scale size it
    float unit_in_world(const ui_canvas_component& canvas);

    /// the canvas's own rectangle: from (0, 0) to its size in its units. what its children
    ///  are laid out in. the view is not asked about for a canvas in the world
    rect canvas_rect(const ui_canvas_component& canvas, const glm::vec2& view_size);

    /// a rectangle from its parent's, by its anchors and offsets
    rect child_rect(const rect& parent, const ui_rect_component& child);

    /// from a canvas's units to the clip space of the view's picture, x right and y up.
    ///  one of the two places the screen comes into a canvas
    glm::mat4 canvas_to_clip(const ui_canvas_component& canvas, const glm::vec2& view_size);

    /// a point of the view, in its pixels from its bottom left, as a point of the canvas.
    ///  the other place the screen comes in
    glm::vec2 view_to_canvas(const ui_canvas_component& canvas, const glm::vec2& view_size, const glm::vec2& view_point);

    /// how far in front of the eye a canvas of the screen is shown in the world
    float shown_distance(const eye& from);

    /// from the units of a canvas in the world to the world: its object's place, its own
    ///  move, turn and size on top of that, and its middle there
    glm::mat4 world_canvas_to_world(const ui_canvas_component& canvas, const glm::mat4& object_to_world);
    /// from the units of a canvas of the screen to the world, for a view that is not the
    ///  game's: where the eye would see it exactly as the game's picture has it. with no
    ///  eye it lies at the world's origin, a unit of it a unit of the world, facing +z
    glm::mat4 screen_canvas_to_world(const ui_canvas_component& canvas, const glm::vec2& view_size, const opt<eye>& from);

    /// where a ray meets the flat thing a matrix puts in the world
    struct canvas_hit {
      /// in the canvas's units
      glm::vec2 point{ 0.f };
      /// how far along the ray
      float distance = 0.f;
    };
    /// none when the ray runs along the canvas, or the canvas is behind where it starts
    opt<canvas_hit> ray_to_canvas(const glm::mat4& to_world, const ray& r);

  }  // namespace gui
}  // namespace other

#endif  // OTHER_SCENE_GUI_GUI_LAYOUT_HPP
