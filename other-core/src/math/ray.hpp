/**
 * \file math/ray.hpp
 */
#ifndef OTHER_CORE_MATH_RAY_HPP
#define OTHER_CORE_MATH_RAY_HPP

#include <glm/glm.hpp>

#include "core/defines.hpp"

namespace other {

  struct ray {
    glm::vec3 origin;
    glm::vec3 direction;

    ray(const glm::vec3& o, const glm::vec3& d)
        : origin(o), direction(glm::normalize(d)) {}

    glm::vec3 at(real_t t) const;
  };

  struct plane;
  struct bounding_box;

  /// how far along the ray it meets the plane, and where it goes into the box (0 when it
  ///  begins inside). none when it never does ahead of where it begins
  opt<float> ray_plane_distance(const ray& along, const plane& met);
  opt<float> ray_box_distance(const ray& along, const bounding_box& met);

}  // namespace other

#endif  // OTHER_CORE_MATH_RAY_HPP