/**
 * \file renderer/light_shadows.hpp
 * the shadow maps of the lamps that have one: which lamps a view gives one, where each
 * one's map is in the one texture, and what it is drawn with
 **/
#ifndef OTHER_RENDERER_RENDERER_LIGHT_SHADOWS_HPP
#define OTHER_RENDERER_RENDERER_LIGHT_SHADOWS_HPP

#include <array>
#include <cstdint>
#include <span>

#include <glm/glm.hpp>

#include "math/frustum.hpp"

#include "renderer/gpu_structs.hpp"

namespace other {

  /// the same number is in scene-lighting.glsl
  constexpr uint32_t kMostShadowedLights = 16;
  /// how near a lamp its map begins: nothing nearer it casts
  constexpr float kLightShadowNear = 0.05f;
  /// a lamp's map is this much wider than its cone, and no wider than this many degrees:
  ///  a wider cone is shadowed in its middle. the same numbers are in scene-lighting.glsl
  constexpr float kLightShadowMargin = 1.05f;
  constexpr float kWidestLightShadow = 160.f;

  struct shadowed_light {
    /// which of the frame's lights it is
    uint32_t light = 0;
    /// world to the lamp's own clip space: what its part of the texture is drawn with
    glm::mat4 light_space{ 1.f };
    /// world to where its map is in the texture, before the divide: x and y its place
    ///  there, z its depth
    glm::mat4 to_map{ 1.f };
  };

  struct light_shadows {
    std::array<shadowed_light, kMostShadowedLights> lights;
    uint32_t count = 0;
    /// how many parts a side the texture is cut into
    uint32_t grid = 1;
  };

  /// from where a view looks, what it sees, and how many lamps it may give a map
  struct light_shadow_view {
    /// null: every lamp's reach is taken as seen
    const frustum* seen = nullptr;
    glm::vec3 eye{ 0.f };
    uint32_t most = 4;
  };

  /// how many parts a side the texture is cut into for as many maps: by how many there
  ///  may be and not by how many there are, so a map's size does not change as lamps come
  ///  and go
  uint32_t light_shadow_grid(uint32_t most);

  /// where a map is in the texture: its corner and its size, as shares of the texture
  glm::vec4 light_shadow_cell(uint32_t index, uint32_t grid);

  /// half the width of a spot light's map in radians, from the cosine of half its cone's
  ///  width (gpu::light::cone_edge)
  float spot_shadow_half_width(float cone_edge);

  /// from the lamp along the way it shines, from kLightShadowNear to its range
  glm::mat4 spot_light_space(const gpu::light& light);

  /// of the spot lights that cast (casts has 1 at their place) and whose reach touches
  ///  what the view sees, the nearest to its eye, each with its map's matrices
  light_shadows choose_light_shadows(std::span<const gpu::light> lights, std::span<const uint8_t> casts, const light_shadow_view& view);

}  // namespace other

#endif  // OTHER_RENDERER_RENDERER_LIGHT_SHADOWS_HPP
