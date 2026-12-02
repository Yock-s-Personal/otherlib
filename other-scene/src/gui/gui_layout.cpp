/**
 * \file gui/gui_layout.cpp
 **/
#include "gui/gui_layout.hpp"

#include <algorithm>
#include <cmath>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include "math/euler.hpp"

namespace other {
  namespace gui {

    namespace {

      /// the eye's right, and its up made square to where it looks
      void eye_axes(const eye& from, glm::vec3& right, glm::vec3& up) {
        right = glm::normalize(glm::cross(from.forward, from.up));
        up = glm::cross(right, from.forward);
      }

    }  // namespace

    glm::mat4 eye_to_clip(const eye& from, const glm::vec2& view_size) {
      const float aspect = view_size.y > 0.f ? view_size.x / view_size.y : 1.f;
      return glm::perspective(glm::radians(from.fov), aspect, from.near_plane, from.far_plane) * glm::lookAt(from.position, from.position + from.forward, from.up);
    }

    ray eye_ray(const eye& from, const glm::vec2& view_size, const glm::vec2& picture_point) {
      glm::vec3 right;
      glm::vec3 up;
      eye_axes(from, right, up);
      if (view_size.x <= 0.f || view_size.y <= 0.f) {
        return ray{ from.position, from.forward };
      }
      /// at one unit in front of the eye the picture is this tall
      const float tall = 2.f * std::tan(glm::radians(from.fov) * 0.5f);
      const glm::vec2 from_middle = picture_point / view_size - 0.5f;
      return ray{ from.position, from.forward + right * (from_middle.x * tall * view_size.x / view_size.y) - up * (from_middle.y * tall) };
    }

    float unit_in_pixels(const ui_canvas_component& canvas, const glm::vec2& view_size) {
      if (canvas.reference_height <= 0.f || view_size.y <= 0.f) {
        return 1.f;
      }
      return view_size.y / canvas.reference_height;
    }

    float unit_in_world(const ui_canvas_component& canvas) {
      if (canvas.reference_height <= 0.f || canvas.size.y <= 0.f) {
        return 1.f;
      }
      return canvas.size.y / canvas.reference_height;
    }

    rect canvas_rect(const ui_canvas_component& canvas, const glm::vec2& view_size) {
      if (canvas.space == canvas_space::WORLD) {
        return { .min = glm::vec2{ 0.f }, .max = canvas.size / unit_in_world(canvas) };
      }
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

    float shown_distance(const eye& from) {
      /// far enough to be clear of the eye's near plane, and near enough to be found
      constexpr float kInFront = 1.f;
      return std::max(kInFront, from.near_plane * 2.f);
    }

    glm::mat4 world_canvas_to_world(const ui_canvas_component& canvas, const glm::mat4& object_to_world) {
      const float unit = unit_in_world(canvas);
      glm::mat4 own = glm::translate(glm::mat4{ 1.f }, canvas.local_position) * glm::mat4_cast(quat_from_euler(canvas.local_rotation));
      own = glm::scale(own, canvas.local_scale * unit);
      /// its middle is where its object is, and its units are counted from its bottom left
      return object_to_world * glm::translate(own, glm::vec3{ canvas.size / unit * -0.5f, 0.f });
    }

    glm::mat4 screen_canvas_to_world(const ui_canvas_component& canvas, const glm::vec2& view_size, const opt<eye>& from) {
      const float unit = unit_in_pixels(canvas, view_size);
      const glm::vec2 corner = canvas.position * view_size;
      if (!from.has_value() || view_size.x <= 0.f || view_size.y <= 0.f) {
        return glm::translate(glm::mat4{ 1.f }, glm::vec3{ corner / unit, 0.f });
      }

      glm::vec3 right;
      glm::vec3 up;
      eye_axes(*from, right, up);
      /// a pixel of the picture is this much of the world at that distance
      const float distance = shown_distance(*from);
      const float pixel = 2.f * distance * std::tan(glm::radians(from->fov) * 0.5f) / view_size.y;
      const glm::vec3 bottom_left = from->position + from->forward * distance - right * (view_size.x * 0.5f * pixel) - up * (view_size.y * 0.5f * pixel);

      glm::mat4 to_world{ 1.f };
      to_world[0] = glm::vec4{ right * (unit * pixel), 0.f };
      to_world[1] = glm::vec4{ up * (unit * pixel), 0.f };
      to_world[2] = glm::vec4{ from->forward * -(unit * pixel), 0.f };
      to_world[3] = glm::vec4{ bottom_left + right * (corner.x * pixel) + up * (corner.y * pixel), 1.f };
      return to_world;
    }

    opt<canvas_hit> ray_to_canvas(const glm::mat4& to_world, const ray& r) {
      const glm::vec3 across{ to_world[0] };
      const glm::vec3 upward{ to_world[1] };
      const glm::vec3 corner{ to_world[3] };
      const glm::vec3 normal = glm::cross(across, upward);
      const float towards = glm::dot(r.direction, normal);
      const float size = glm::length(normal);
      if (size <= 0.f || std::abs(towards) < 1e-6f * size) {
        return std::nullopt;
      }
      const float distance = glm::dot(corner - r.origin, normal) / towards;
      if (distance <= 0.f) {
        return std::nullopt;
      }

      /// the two edges need not be square to each other under a transform that shears
      const glm::vec3 from_corner = r.origin + r.direction * distance - corner;
      const float aa = glm::dot(across, across);
      const float ab = glm::dot(across, upward);
      const float bb = glm::dot(upward, upward);
      const float pa = glm::dot(from_corner, across);
      const float pb = glm::dot(from_corner, upward);
      const float det = aa * bb - ab * ab;
      if (det <= 0.f) {
        return std::nullopt;
      }
      return canvas_hit{ .point = { (pa * bb - pb * ab) / det, (pb * aa - pa * ab) / det }, .distance = distance };
    }

  }  // namespace gui
}  // namespace other
