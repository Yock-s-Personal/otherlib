/**
 * \file renderer/light_shadows.hpp
 * the shadow maps of the lamps that have one: which lamps a view gives one, where each
 * one's maps are in the one texture, and what each is drawn with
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
  /// a point light has a map each way along each axis; a spot light has one
  constexpr uint32_t kPointShadowFaces = 6;
  constexpr uint32_t kMostLightShadowMaps = kMostShadowedLights * kPointShadowFaces;
  /// how near a lamp its map begins: nothing nearer it casts
  constexpr float kLightShadowNear = 0.05f;
  /// a spot light's map is this much wider than its cone, and no wider than this many
  ///  degrees: a wider cone is shadowed in its middle. the same numbers are in
  ///  scene-lighting.glsl
  constexpr float kLightShadowMargin = 1.05f;
  constexpr float kWidestLightShadow = 160.f;
  /// the tangent of half the width of one of a point light's maps. a quarter turn's is 1:
  ///  the little more is so the texels read round a place at a map's edge are its own.
  ///  the same number is in scene-lighting.glsl
  constexpr float kPointShadowWiden = 1.02f;

  /// one drawing of the lamps' pass
  struct light_shadow_map {
    /// world to the map's own clip space: what its part of the texture is drawn with
    glm::mat4 light_space{ 1.f };
    /// its part of the texture in texels: its corner and its size
    glm::ivec4 cell{ 0 };
  };

  struct shadowed_light {
    /// which of the frame's lights it is
    uint32_t light = 0;
    /// its maps among light_shadows::maps: one of a spot light, of a point light those of
    ///  its six the view sees the reach of
    uint32_t first_map = 0;
    uint32_t map_count = 0;
    /// a spot light's: world to where its map is in the texture, before the divide: x and
    ///  y its place there, z its depth. a point light's place is found from where it is
    glm::mat4 to_map{ 1.f };
  };

  struct light_shadows {
    std::array<shadowed_light, kMostShadowedLights> lights;
    std::array<light_shadow_map, kMostLightShadowMaps> maps;
    uint32_t count = 0;
    uint32_t map_count = 0;
    /// how many parts a side the texture is cut into: a part a lamp
    uint32_t grid = 1;
  };

  /// from where a view looks, what it sees, and how many lamps it may give a map
  struct light_shadow_view {
    /// null: every lamp's reach is taken as seen
    const frustum* seen = nullptr;
    glm::vec3 eye{ 0.f };
    uint32_t most = 4;
    /// the texture's size in texels
    glm::ivec2 map_size{ 2048 };
  };

  /// how many parts a side the texture is cut into for as many lamps: by how many there
  ///  may be and not by how many there are, so a map's size does not change as lamps come
  ///  and go
  uint32_t light_shadow_grid(uint32_t most);

  /// a lamp's part of the texture in whole texels: its corner and its size. the shader
  ///  does the same sum
  glm::ivec4 light_shadow_cell(uint32_t index, uint32_t grid, const glm::ivec2& map_size);

  /// the part of a point light's part that one of its six maps has: three across, two down
  glm::ivec4 point_shadow_cell(const glm::ivec4& lamp_cell, uint32_t face);

  /// half the width of a spot light's map in radians, from the cosine of half its cone's
  ///  width (gpu::light::cone_edge)
  float spot_shadow_half_width(float cone_edge);

  /// from the lamp along the way it shines, from kLightShadowNear to its range
  glm::mat4 spot_light_space(const gpu::light& light);

  /// from the lamp along an axis: +x, -x, +y, -y, +z, -z. the shader finds a place's map
  ///  and where it is there from these six, so the two change together
  glm::mat4 point_light_space(const gpu::light& light, uint32_t face);

  /// of the spot and point lights that cast (casts has 1 at their place) and whose reach
  ///  touches what the view sees, the nearest to its eye, each with its maps
  light_shadows choose_light_shadows(std::span<const gpu::light> lights, std::span<const uint8_t> casts, const light_shadow_view& view);

}  // namespace other

#endif  // OTHER_RENDERER_RENDERER_LIGHT_SHADOWS_HPP
