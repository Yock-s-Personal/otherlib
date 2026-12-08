/**
 * \file math/frustum.cpp
 **/
#include "math/frustum.hpp"

#include <cmath>

namespace other {

  void frustum::set_plane(size_t index, const plane& p) {
    if (index >= kPlaneCount) {
      CORE_LOG_ERROR("Frustum plane index out of bounds: {}", index);
      return;
    }
    planes[index] = p;
  }

  void frustum::extract_from_matrix(const glm::mat4& matrix) {
    /// a point is shown when each of its clip x, y and z is between -w and w: a side is the
    ///  matrix's fourth row with one of the other three added or taken away
    const auto row = [&matrix](const int32_t r) -> glm::vec4 {
      return glm::vec4{ matrix[0][r], matrix[1][r], matrix[2][r], matrix[3][r] };
    };
    const glm::vec4 last = row(3);
    const auto side = [&](const size_t index, const glm::vec4& of) {
      const glm::vec3 way{ of };
      const float length = glm::length(way);
      plane p;
      if (length < 1e-12f) {
        /// no such side: every point is on its inner face
        p.normal = glm::vec3(0.f);
        p.distance = -1.f;
      } else {
        p.normal = way / length;
        p.distance = -of.w / length;
      }
      planes[index] = p;
    };
    side(LEFT_PLANE, last + row(0));
    side(RIGHT_PLANE, last - row(0));
    side(BOTTOM_PLANE, last + row(1));
    side(TOP_PLANE, last - row(1));
    side(NEAR_PLANE, last + row(2));
    side(FAR_PLANE, last - row(2));
  }

  void frustum::set_from_box(const bounding_box& box) {
    const auto side = [this](const size_t index, const glm::vec3& way, const float distance) {
      plane p;
      p.normal = way;
      p.distance = distance;
      planes[index] = p;
    };
    side(LEFT_PLANE, { 1.f, 0.f, 0.f }, box.min.x);
    side(RIGHT_PLANE, { -1.f, 0.f, 0.f }, -box.max.x);
    side(BOTTOM_PLANE, { 0.f, 1.f, 0.f }, box.min.y);
    side(TOP_PLANE, { 0.f, -1.f, 0.f }, -box.max.y);
    side(NEAR_PLANE, { 0.f, 0.f, 1.f }, box.min.z);
    side(FAR_PLANE, { 0.f, 0.f, -1.f }, -box.max.z);
  }

  void frustum::set_from_camera(const glm::vec3& position, const glm::vec3& forward, const glm::vec3& up, float fov_y, float aspect_ratio, float near_plane, float far_plane) {
    const glm::vec3 right = glm::normalize(glm::cross(forward, up));
    float hh = tan(fov_y * 2.0f) * far_plane;
    float hw = hh * aspect_ratio;
    const glm::vec3 front_mult_far = forward * far_plane;

    set_plane(TOP_PLANE, plane{ position, glm::cross(right, glm::normalize(front_mult_far - up * hh)) });
    set_plane(BOTTOM_PLANE, plane{ position, glm::cross(glm::normalize(front_mult_far + up * hh), right) });
    set_plane(RIGHT_PLANE, plane{ position, glm::cross(glm::normalize(front_mult_far - right * hw), up) });
    set_plane(LEFT_PLANE, plane{ position, glm::cross(up, glm::normalize(front_mult_far + right * hw)) });
    set_plane(NEAR_PLANE, plane{ position + near_plane * forward, forward });
    set_plane(FAR_PLANE, plane{ position + front_mult_far, -forward });
  }

  bool frustum::contains(const bounding_box& box) const {
    bool contains_min = contains(box.min);
    bool contains_max = contains(box.max);
    return contains_min || contains_max;
  }

  bool frustum::contains(const glm::vec3& point) const {
    for (const plane& p : planes) {
      if (!p.is_facing_point(point)) {
        return false;
      }
    }
    return true;
  }

  bool frustum::intersects(const glm::vec3& center, const glm::vec3& half_size) const {
    /// every instance of every view, every frame: plain numbers, which an unoptimised
    ///  build does not pay a call for
    for (const plane& p : planes) {
      const float reach = half_size.x * std::abs(p.normal.x) + half_size.y * std::abs(p.normal.y) + half_size.z * std::abs(p.normal.z);
      const float inside = p.normal.x * center.x + p.normal.y * center.y + p.normal.z * center.z - p.distance;
      if (inside < -reach) {
        return false;
      }
    }
    return true;
  }

  bounding_box frustum::get_containing_aabb() const {
    bounding_box box;
    for (const plane& p : planes) {
      auto corners = p.get_corner_points();
      for (const glm::vec3& corner : corners) {
        box.min = glm::min(box.min, corner);
        box.max = glm::max(box.max, corner);
      }
    }
    return box;
  }

}  // namespace other