/**
 * \file renderer/light_shadows.cpp
 **/
#include "renderer/light_shadows.hpp"

#include <algorithm>
#include <cmath>

#include <glm/gtc/matrix_transform.hpp>

#include "core/profiler.hpp"

namespace other {

  namespace {

    struct face_way {
      glm::vec3 along;
      glm::vec3 up;
    };

    face_way way_of_face(uint32_t face) {
      switch (face) {
        case 0: return { { 1.f, 0.f, 0.f }, { 0.f, 1.f, 0.f } };
        case 1: return { { -1.f, 0.f, 0.f }, { 0.f, 1.f, 0.f } };
        case 2: return { { 0.f, 1.f, 0.f }, { 0.f, 0.f, 1.f } };
        case 3: return { { 0.f, -1.f, 0.f }, { 0.f, 0.f, 1.f } };
        case 4: return { { 0.f, 0.f, 1.f }, { 0.f, 1.f, 0.f } };
        default: return { { 0.f, 0.f, -1.f }, { 0.f, 1.f, 0.f } };
      }
    }

    /// whether a view sees any of what one of a point light's maps covers: a box round
    ///  that sixth of its reach, a little large
    bool face_is_seen(const gpu::light& light, uint32_t face, const frustum* seen) {
      if (seen == nullptr) {
        return true;
      }
      const glm::vec3 along = way_of_face(face).along;
      const glm::vec3 across = glm::vec3(1.f) - glm::abs(along);
      const glm::vec3 half = (glm::abs(along) * 0.53f + across * 0.75f) * light.range;
      return seen->intersects(glm::vec3(light.position) + along * (light.range * 0.5f), half);
    }

    bool lamp_is_seen(const gpu::light& light, const frustum* seen) {
      if (seen == nullptr) {
        return true;
      }
      if (light.light_type == gpu::light::kSpot) {
        return seen->intersects(glm::vec3(light.position), glm::vec3(light.range));
      }
      for (uint32_t face = 0; face < kPointShadowFaces; ++face) {
        if (face_is_seen(light, face, seen)) {
          return true;
        }
      }
      return false;
    }

  }  // namespace

  uint32_t light_shadow_grid(uint32_t most) {
    uint32_t grid = 1;
    while (grid * grid < std::min(most, kMostShadowedLights)) {
      ++grid;
    }
    return grid;
  }

  glm::ivec4 light_shadow_cell(uint32_t index, uint32_t grid, const glm::ivec2& map_size) {
    const int32_t side = static_cast<int32_t>(std::max<uint32_t>(grid, 1));
    const glm::ivec2 size = map_size / side;
    const int32_t at = static_cast<int32_t>(index);
    return { (at % side) * size.x, (at / side) * size.y, size.x, size.y };
  }

  glm::ivec4 point_shadow_cell(const glm::ivec4& lamp_cell, uint32_t face) {
    const glm::ivec2 size{ lamp_cell.z / 3, lamp_cell.w / 2 };
    const int32_t at = static_cast<int32_t>(std::min(face, kPointShadowFaces - 1));
    return { lamp_cell.x + (at % 3) * size.x, lamp_cell.y + (at / 3) * size.y, size.x, size.y };
  }

  float spot_shadow_half_width(float cone_edge) {
    const float half_cone = std::acos(std::clamp(cone_edge, -1.f, 1.f));
    return std::min(half_cone * kLightShadowMargin, glm::radians(kWidestLightShadow * 0.5f));
  }

  glm::mat4 spot_light_space(const gpu::light& light) {
    const glm::vec3 from = glm::vec3(light.position);
    glm::vec3 along = glm::vec3(light.direction);
    const float length = glm::length(along);
    along = length > 1e-6f ? along / length : glm::vec3(0.f, 0.f, 1.f);
    const glm::vec3 world_up = std::abs(along.y) > 0.99f ? glm::vec3(0.f, 0.f, 1.f) : glm::vec3(0.f, 1.f, 0.f);
    const float range = std::max(light.range, kLightShadowNear * 2.f);
    const glm::mat4 light_view = glm::lookAt(from, from + along, world_up);
    const glm::mat4 light_projection = glm::perspective(2.f * spot_shadow_half_width(light.cone_edge), 1.f, kLightShadowNear, range);
    return light_projection * light_view;
  }

  glm::mat4 point_light_space(const gpu::light& light, uint32_t face) {
    const glm::vec3 from = glm::vec3(light.position);
    const face_way way = way_of_face(face);
    const float range = std::max(light.range, kLightShadowNear * 2.f);
    const glm::mat4 light_view = glm::lookAt(from, from + way.along, way.up);
    /// square in what it sees, whatever the shape of its part of the texture
    const glm::mat4 light_projection = glm::perspective(2.f * std::atan(kPointShadowWiden), 1.f, kLightShadowNear, range);
    return light_projection * light_view;
  }

  light_shadows choose_light_shadows(std::span<const gpu::light> lights, std::span<const uint8_t> casts, const light_shadow_view& view) {
    PROFILE_SECTION("choose_light_shadows");
    light_shadows chosen;
    const uint32_t most = std::min(view.most, kMostShadowedLights);
    chosen.grid = light_shadow_grid(most);
    if (most == 0) {
      return chosen;
    }

    /// the nearest so far, nearest first: a handful, so each lamp is put in its place
    std::array<float, kMostShadowedLights> away{};
    const size_t count = std::min(lights.size(), casts.size());
    for (size_t i = 0; i < count; ++i) {
      const gpu::light& light = lights[i];
      const bool lamp = light.light_type == gpu::light::kSpot || light.light_type == gpu::light::kPoint;
      if (casts[i] == 0 || !lamp || light.range <= kLightShadowNear || !lamp_is_seen(light, view.seen)) {
        continue;
      }
      const float distance = glm::length(glm::vec3(light.position) - view.eye);
      uint32_t at = chosen.count;
      while (at > 0 && away[at - 1] > distance) {
        --at;
      }
      if (at >= most) {
        continue;
      }
      const uint32_t last = std::min(chosen.count, most - 1);
      for (uint32_t move = last; move > at; --move) {
        away[move] = away[move - 1];
        chosen.lights[move].light = chosen.lights[move - 1].light;
      }
      away[at] = distance;
      chosen.lights[at].light = static_cast<uint32_t>(i);
      chosen.count = std::min(chosen.count + 1, most);
    }

    for (uint32_t i = 0; i < chosen.count; ++i) {
      shadowed_light& lit = chosen.lights[i];
      const gpu::light& light = lights[lit.light];
      const glm::ivec4 cell = light_shadow_cell(i, chosen.grid, view.map_size);
      lit.first_map = chosen.map_count;
      if (light.light_type == gpu::light::kPoint) {
        for (uint32_t face = 0; face < kPointShadowFaces; ++face) {
          if (face_is_seen(light, face, view.seen)) {
            chosen.maps[chosen.map_count++] = { .light_space = point_light_space(light, face), .cell = point_shadow_cell(cell, face) };
          }
        }
        lit.map_count = chosen.map_count - lit.first_map;
        continue;
      }

      const glm::mat4 light_space = spot_light_space(light);
      chosen.maps[chosen.map_count++] = { .light_space = light_space, .cell = cell };
      lit.map_count = 1;

      /// clip's -1 to 1 to the map's part of the texture, and its depth to 0 to 1. clip is
      ///  not yet divided, so what is added is added w times
      const glm::vec4 part = glm::vec4(cell) / glm::vec4(view.map_size, view.map_size);
      glm::mat4 to_cell{ 1.f };
      to_cell[0][0] = part.z * 0.5f;
      to_cell[1][1] = part.w * 0.5f;
      to_cell[2][2] = 0.5f;
      to_cell[3] = glm::vec4(part.x + part.z * 0.5f, part.y + part.w * 0.5f, 0.5f, 1.f);
      lit.to_map = to_cell * light_space;
    }
    return chosen;
  }

}  // namespace other
