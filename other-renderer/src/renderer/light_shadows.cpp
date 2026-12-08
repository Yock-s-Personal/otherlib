/**
 * \file renderer/light_shadows.cpp
 **/
#include "renderer/light_shadows.hpp"

#include <algorithm>
#include <cmath>

#include <glm/gtc/matrix_transform.hpp>

#include "core/profiler.hpp"

namespace other {

  uint32_t light_shadow_grid(uint32_t most) {
    uint32_t grid = 1;
    while (grid * grid < std::min(most, kMostShadowedLights)) {
      ++grid;
    }
    return grid;
  }

  glm::vec4 light_shadow_cell(uint32_t index, uint32_t grid) {
    const uint32_t side = std::max<uint32_t>(grid, 1);
    const float size = 1.f / static_cast<float>(side);
    return { static_cast<float>(index % side) * size, static_cast<float>(index / side) * size, size, size };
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
      if (casts[i] == 0 || light.light_type != gpu::light::kSpot || light.range <= kLightShadowNear) {
        continue;
      }
      const glm::vec3 from = glm::vec3(light.position);
      if (view.seen != nullptr && !view.seen->intersects(from, glm::vec3(light.range))) {
        continue;
      }
      const float distance = glm::length(from - view.eye);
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
      lit.light_space = spot_light_space(lights[lit.light]);

      /// clip's -1 to 1 to the map's part of the texture, and its depth to 0 to 1. clip is
      ///  not yet divided, so what is added is added w times
      const glm::vec4 cell = light_shadow_cell(i, chosen.grid);
      glm::mat4 to_cell{ 1.f };
      to_cell[0][0] = cell.z * 0.5f;
      to_cell[1][1] = cell.w * 0.5f;
      to_cell[2][2] = 0.5f;
      to_cell[3] = glm::vec4(cell.x + cell.z * 0.5f, cell.y + cell.w * 0.5f, 0.5f, 1.f);
      lit.to_map = to_cell * lit.light_space;
    }
    return chosen;
  }

}  // namespace other
