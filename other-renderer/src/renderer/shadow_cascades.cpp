/**
 * \file renderer/shadow_cascades.cpp
 **/
#include "renderer/shadow_cascades.hpp"

#include <algorithm>
#include <cmath>

#include <glm/gtc/matrix_transform.hpp>

#include "core/profiler.hpp"

namespace other {

  namespace {

    constexpr float kReachStep = 2.6f;
    /// a cascade is this much wider than its slice: it is moved by up to half a texel, and
    ///  a place is looked up a few texels round where it is
    constexpr float kMargin = 1.01f;

  }  // namespace

  glm::vec4 cascade_cell(uint32_t index, uint32_t count) {
    if (count <= 1) {
      return { 0.f, 0.f, 1.f, 1.f };
    }
    return { static_cast<float>(index % 2) * 0.5f, static_cast<float>(index / 2) * 0.5f, 0.5f, 0.5f };
  }

  float cascade_reach(uint32_t index, uint32_t count, float distance) {
    if (count == 0 || index + 1 >= count) {
      return distance;
    }
    return distance / std::pow(kReachStep, static_cast<float>(count - 1 - index));
  }

  shadow_cascades fit_shadow_cascades(const cascade_view& seen, uint32_t count) {
    PROFILE_SECTION("fit_shadow_cascades");
    shadow_cascades fitted;
    fitted.count = std::clamp<uint32_t>(count, 1, kMostCascades);

    const glm::mat4 camera_world = glm::inverse(seen.view);
    const glm::vec3 eye = glm::vec3(camera_world[3]);
    const glm::vec3 forward = -glm::normalize(glm::vec3(camera_world[2]));
    /// how far a corner of the view is from its middle, one unit along the forward. from
    ///  the projection alone, so the cascades' sizes do not change as the camera turns
    const float across = 1.f / std::max(std::abs(seen.projection[0][0]), 1e-4f);
    const float over = 1.f / std::max(std::abs(seen.projection[1][1]), 1e-4f);
    const float corner = std::sqrt(across * across + over * over);
    /// a view that does not narrow is as wide far off as near
    const bool flat = std::abs(seen.projection[3][3]) > 0.5f;

    /// laid out by the world and not by the camera: which way is up in the map is a world axis
    const glm::vec3 to_sun = glm::normalize(seen.to_sun);
    const glm::vec3 world_up = std::abs(to_sun.y) > 0.99f ? glm::vec3(0.f, 0.f, 1.f) : glm::vec3(0.f, 1.f, 0.f);
    const glm::vec3 right = glm::normalize(glm::cross(-to_sun, world_up));
    const glm::vec3 up = glm::cross(right, -to_sun);

    for (uint32_t i = 0; i < fitted.count; ++i) {
      shadow_cascade& cascade = fitted.cascades[i];
      cascade.reach = cascade_reach(i, fitted.count, seen.distance);
      /// from where the one before begins to blend into it
      const float from = i == 0 ? 0.f : fitted.cascades[i - 1].reach * (1.f - kCascadeBlend);
      const float to = cascade.reach;

      /// the smallest sphere round the slice has its middle on the forward, as far from
      ///  the slice's near corners as from its far ones
      const float near_corner = flat ? corner : from * corner;
      const float far_corner = flat ? corner : to * corner;
      const float deep = std::max(to - from, 1e-4f);
      const float along = std::clamp((deep * deep + far_corner * far_corner - near_corner * near_corner) / (2.f * deep), 0.f, deep);
      const float radius = kMargin * std::sqrt(std::max(along * along + near_corner * near_corner, (deep - along) * (deep - along) + far_corner * far_corner));
      glm::vec3 center = eye + forward * (from + along);

      const glm::vec4 cell = cascade_cell(i, fitted.count);
      const glm::vec2 cell_texels = glm::vec2(seen.map_size) * glm::vec2(cell.z, cell.w);
      if (cell_texels.x >= 1.f && cell_texels.y >= 1.f && radius > 0.f) {
        const glm::vec2 texel = glm::vec2(2.f * radius) / cell_texels;
        const glm::vec2 placed{ glm::dot(center, right), glm::dot(center, up) };
        const glm::vec2 held = glm::round(placed / texel) * texel;
        center += right * (held.x - placed.x) + up * (held.y - placed.y);
      }

      /// drawn from far enough towards the sun that what stands between it and the slice casts
      const float back = radius + std::max(seen.caster_reach, 0.f);
      const glm::mat4 light_view = glm::lookAt(center + to_sun * back, center, world_up);
      const glm::mat4 light_projection = glm::ortho(-radius, radius, -radius, radius, 0.f, back + radius);
      cascade.light_space = light_projection * light_view;

      /// clip's -1 to 1 to the cascade's part of the texture, and its depth to 0 to 1
      glm::mat4 to_cell{ 1.f };
      to_cell[0][0] = cell.z * 0.5f;
      to_cell[1][1] = cell.w * 0.5f;
      to_cell[2][2] = 0.5f;
      to_cell[3] = glm::vec4(cell.x + cell.z * 0.5f, cell.y + cell.w * 0.5f, 0.5f, 1.f);
      cascade.to_map = to_cell * cascade.light_space;
    }
    return fitted;
  }

}  // namespace other
