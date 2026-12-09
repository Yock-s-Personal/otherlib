/**
 * \file object/fog_component.hpp
 * fog between a camera and what it sees: by distance, and thinner with height where it
 * is told to be. the first one found in a scene, on an object with no Post Volume, is
 * the scene's, and a scene with none has no fog. one on an object with a Post Volume is
 * for a camera in that box
 **/
#ifndef OTHER_SCENE_OBJECT_FOG_COMPONENT_HPP
#define OTHER_SCENE_OBJECT_FOG_COMPONENT_HPP

#include <glm/glm.hpp>

#include "core/defines.hpp"
#include "serialization/reflection.hpp"

namespace other {

  struct fog_component {
    glm::vec3 color = { 0.62f, 0.7f, 0.78f };
    /// one just added shows: it is what a Fog is added for
    float density = 0.02f;
    float start = 0.f;
    float height = 0.f;
    float height_falloff = 0.f;
    float max_cover = 1.f;
    float sky = 1.f;
  };

}  // namespace other

OTHER_REFLECT(
  other::fog_component,
  field(color, other::attr::serializable("Color"), other::attr::color(), other::attr::clamp<float>(0.0f, 1.0f),
        other::attr::tooltip("The colour things fade to. It is the fog's own: the sun and the sky do not light it.")),
  field(density, other::attr::serializable("Density"), other::attr::clamp<float>(0.0f, 10.0f),
        other::attr::tooltip("About how much of what is behind it a metre of fog hides. At 0 there is no fog. On an object with a Post Volume, 0 clears the scene's fog inside the box.")),
  field(start, other::attr::serializable("Start"), other::attr::clamp<float>(0.0f, 100000.0f),
        other::attr::tooltip("How far from the camera the fog begins.")),
  field(height, other::attr::serializable("Height"), other::attr::clamp<float>(-100000.0f, 100000.0f),
        other::attr::tooltip("The height the fog thins from, where Height Falloff is over 0. Below it the fog is whole.")),
  field(height_falloff, other::attr::serializable("Height Falloff"), other::attr::clamp<float>(0.0f, 10.0f),
        other::attr::tooltip("How fast the fog thins above Height. At 0 it is the same at every height.")),
  field(max_cover, other::attr::serializable("Max Cover"), other::attr::clamp<float>(0.0f, 1.0f),
        other::attr::tooltip("The most the fog hides of a thing, however far it is.")),
  field(sky, other::attr::serializable("Sky"), other::attr::clamp<float>(0.0f, 1.0f),
        other::attr::tooltip("How much of the fog lies over the sky. 0 leaves the sky clear.")))

#endif  // OTHER_SCENE_OBJECT_FOG_COMPONENT_HPP
