/**
 * \file renderer/shadow_cascades.hpp
 * the sun's shadow map as several maps in one texture, each over a slice of what a camera
 * sees: a near slice has small texels and a far one large
 **/
#ifndef OTHER_RENDERER_RENDERER_SHADOW_CASCADES_HPP
#define OTHER_RENDERER_RENDERER_SHADOW_CASCADES_HPP

#include <array>
#include <cstdint>

#include <glm/glm.hpp>

namespace other {

  /// the same number is in scene-lighting.glsl
  constexpr uint32_t kMostCascades = 4;
  /// the share of a cascade's reach, at its far end, that is blended into the next: the
  ///  next cascade covers it too. the same number is in scene-lighting.glsl
  constexpr float kCascadeBlend = 0.1f;

  struct shadow_cascade {
    /// world to the cascade's own clip space: what its part of the map is drawn with
    glm::mat4 light_space{ 1.f };
    /// world to where the cascade is in the texture: x and y its place there, z its depth
    glm::mat4 to_map{ 1.f };
    /// how far along the camera's forward it shades to
    float reach = 0.f;
  };

  struct shadow_cascades {
    std::array<shadow_cascade, kMostCascades> cascades;
    uint32_t count = 0;
  };

  /// what the cascades are fitted to
  struct cascade_view {
    glm::mat4 view{ 1.f };
    glm::mat4 projection{ 1.f };
    /// towards the sun
    glm::vec3 to_sun{ 0.f, 1.f, 0.f };
    /// how far along the camera's forward the last cascade shades to
    float distance = 100.f;
    /// how far towards the sun from a cascade a thing still casts into it
    float caster_reach = 100.f;
    /// the whole texture's size, for a cascade to be moved by whole texels of its part
    glm::ivec2 map_size{ 0 };
  };

  /// where a cascade is in the texture: its corner and its size, as shares of the texture.
  ///  one cascade has the whole of it, more have a quarter each
  glm::vec4 cascade_cell(uint32_t index, uint32_t count);

  /// how far along the camera's forward a cascade shades to: each reaches 2.6 times as far
  ///  as the one before, and the last to the distance
  float cascade_reach(uint32_t index, uint32_t count, float distance);

  /// a sphere round each slice of the view, so that a cascade is the same size however the
  ///  camera is turned, moved by whole texels, so that a shadow's edge stays on its texels
  shadow_cascades fit_shadow_cascades(const cascade_view& seen, uint32_t count);

}  // namespace other

#endif  // OTHER_RENDERER_RENDERER_SHADOW_CASCADES_HPP
