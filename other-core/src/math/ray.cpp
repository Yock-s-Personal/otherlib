/**
 * \file math/ray.cpp
 **/
#include "math/ray.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include "math/bounding_box.hpp"
#include "math/plane.hpp"

namespace other {

  glm::vec3 ray::at(real_t t) const {
    return origin + t * direction;
  }

  opt<float> ray_plane_distance(const ray& along, const plane& met) {
    const float facing = glm::dot(met.normal, along.direction);
    if (std::abs(facing) < 1e-6f) {
      return std::nullopt;
    }
    const float distance = (met.distance - glm::dot(met.normal, along.origin)) / facing;
    if (distance < 0.f) {
      return std::nullopt;
    }
    return distance;
  }

  opt<float> ray_box_distance(const ray& along, const bounding_box& met) {
    float nearest = 0.f;
    float farthest = std::numeric_limits<float>::max();
    for (glm::length_t axis = 0; axis < 3; ++axis) {
      const float from = along.origin[axis];
      const float way = along.direction[axis];
      /// along a side: it meets the box only from between that side and the one across
      if (std::abs(way) < 1e-8f) {
        if (from < met.min[axis] || from > met.max[axis]) {
          return std::nullopt;
        }
        continue;
      }
      float in = (met.min[axis] - from) / way;
      float out = (met.max[axis] - from) / way;
      if (in > out) {
        std::swap(in, out);
      }
      nearest = std::max(nearest, in);
      farthest = std::min(farthest, out);
      if (nearest > farthest) {
        return std::nullopt;
      }
    }
    return nearest;
  }

}  // namespace other