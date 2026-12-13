/**
 * \file renderer/sky_light.hpp
 * what the sky's light is made from. a pipeline keeps the light as cubes: one whose
 * levels are the sky as a surface of a roughness mirrors it, and one of the light from all
 * round that a matt surface takes. passes make them (sky-light.comp) when the sky is
 * another one, and the shading reads them (scene-lighting.glsl)
 **/
#ifndef OTHER_RENDERER_RENDERER_SKY_LIGHT_HPP
#define OTHER_RENDERER_RENDERER_SKY_LIGHT_HPP

#include <cstdint>

#include <glm/glm.hpp>

#include "core/defines.hpp"

#include "renderer/gpu_structs.hpp"

namespace other {

  /// what the sky's light is made from. it is made again when any of this is another;
  ///  how far the picture is turned and how strong it is are not in it, they are applied
  ///  where the light is read
  struct sky_light_source {
    /// the picture's texture, 0 for a sky of three colours
    natural_t picture = 0;
    glm::vec3 zenith{ 0.f };
    glm::vec3 horizon{ 0.f };
    glm::vec3 ground{ 0.f };

    bool operator==(const sky_light_source&) const = default;
  };

  /// a sky with a picture is its picture alone: its colours are not drawn, and changing
  ///  one makes nothing again
  inline sky_light_source sky_light_source_of(const gpu::simulation_environment_buffer& sky, const natural_t picture) {
    if (picture != 0) {
      return { .picture = picture };
    }
    return { .picture = 0, .zenith = glm::vec3(sky.zenith_color), .horizon = glm::vec3(sky.horizon_color), .ground = glm::vec3(sky.ground_color) };
  }

}  // namespace other

#endif  // OTHER_RENDERER_RENDERER_SKY_LIGHT_HPP
