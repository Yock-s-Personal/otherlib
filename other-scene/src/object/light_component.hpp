/**
 * \file object/light_component.hpp
 **/
#ifndef OTHER_SCENE_OBJECT_LIGHT_COMPONENT_HPP
#define OTHER_SCENE_OBJECT_LIGHT_COMPONENT_HPP

#include "serialization/reflection.hpp"

#include "renderer/gpu_structs.hpp"

namespace other {

  /// a light's colour is its first three numbers: how strong it is, is intensity
  struct point_light {
    glm::vec3 position = { 0.f, 0.f, 0.f };
    glm::vec4 color = { 1.f, 1.f, 1.f, 1.f };
    float intensity = 1.f;
    /// 10 is what a scene's file from before a lamp had a range is read as
    float range = 10.f;
    /// only the few lamps nearest a camera have a shadow map
    bool casts_shadows = true;
  };

  /// begins as the environment's own sun (gpu::simulation_environment_buffer), so that one
  ///  added and tagged the sun changes nothing until it is changed
  struct direction_light {
    /// towards the light, as the environment's sun direction is
    glm::vec3 direction = { 0.36f, 0.82f, 0.45f };
    glm::vec4 color = { 1.f, 0.95f, 0.86f, 1.f };
    float intensity = 1.6f;
    /// read of the light tagged the sun, the one directional light with a shadow
    bool casts_shadows = true;
  };

  struct point_light_component {
    point_light light;
  };

  struct direction_light_component {
    direction_light light;
  };

  /// shines from its object's place, the way its object faces (+z turned by the object)
  struct spot_light_component {
    glm::vec4 color = { 1.f, 1.f, 1.f, 1.f };
    float intensity = 1.f;
    float range = 10.f;
    /// both are the whole width of a cone, in degrees
    float angle = 45.f;
    float inner_angle = 30.f;
    /// where a view gives it a shadow map: the nearest few lamps to its camera have one
    bool casts_shadows = true;
  };

}  // namespace other

OTHER_REFLECT(
  other::point_light,
  field(position, other::attr::serializable("Position"), other::attr::tooltip("Where it shines from, from its object's own place.")),
  field(color, other::attr::serializable("Color"), other::attr::color(), other::attr::clamp<float>(0.0f, 1.0f),
        other::attr::tooltip("Its alpha is not read: Intensity says how strong it is.")),
  field(intensity, other::attr::serializable("Intensity"), other::attr::clamp<float>(0.0f, 100.0f),
        other::attr::tooltip("How strong it is: its colour is multiplied by this. It is what a white surface facing the light shows one unit away.")),
  field(range, other::attr::serializable("Range"), other::attr::clamp<float>(0.01f, 10000.0f),
        other::attr::tooltip("How far it reaches. It falls off by the square of the distance and has come to nothing here.")),
  field(casts_shadows, other::attr::serializable("Casts Shadows"),
        other::attr::tooltip("What stands in its light shades what is behind it, all round. Only the few lamps nearest a camera have a shadow there ([rendering] shadowed-lights, 4), and a point light's is drawn six times: the rest shine through.")))

OTHER_REFLECT(
  other::direction_light,
  field(direction, other::attr::serializable("Direction To Light"),
        other::attr::tooltip("Towards the light, from anywhere in the scene: (0, 1, 0) is straight overhead. Its length does not matter, and (0, 0, 0) is read as the default sun's.")),
  field(color, other::attr::serializable("Color"), other::attr::color(), other::attr::clamp<float>(0.0f, 1.0f),
        other::attr::tooltip("Its alpha is not read: Intensity says how strong it is.")),
  field(intensity, other::attr::serializable("Intensity"), other::attr::clamp<float>(0.0f, 100.0f),
        other::attr::tooltip("How strong it is: its colour is multiplied by this. Tagged 'sun', it is the scene's sun, with the shadows and the sky's picture of it.")),
  field(casts_shadows, other::attr::serializable("Casts Shadows"),
        other::attr::tooltip("Off on the light tagged 'sun', the sun casts no shadow. Only the sun has one: on any other directional light this does nothing.")))

OTHER_REFLECT(
  other::point_light_component,
  field(light, other::attr::serializable("Light")))

OTHER_REFLECT(
  other::direction_light_component,
  field(light, other::attr::serializable("Light")))

OTHER_REFLECT(
  other::spot_light_component,
  field(color, other::attr::serializable("Color"), other::attr::color(), other::attr::clamp<float>(0.0f, 1.0f),
        other::attr::tooltip("Its alpha is not read: Intensity says how strong it is.")),
  field(intensity, other::attr::serializable("Intensity"), other::attr::clamp<float>(0.0f, 100.0f),
        other::attr::tooltip("How strong it is: its colour is multiplied by this. It is what a white surface facing the light shows one unit away.")),
  field(range, other::attr::serializable("Range"), other::attr::clamp<float>(0.01f, 10000.0f),
        other::attr::tooltip("How far it reaches. It falls off by the square of the distance and has come to nothing here.")),
  field(angle, other::attr::serializable("Angle"), other::attr::clamp<float>(1.0f, 179.0f),
        other::attr::tooltip("The whole width of its cone, in degrees. It shines the way its object faces: turn the object to aim it.")),
  field(inner_angle, other::attr::serializable("Inner Angle"), other::attr::clamp<float>(0.0f, 179.0f),
        other::attr::tooltip("The width of the part of the cone that is at full strength, in degrees. From there to Angle it fades. Larger than Angle, it is read as Angle.")),
  field(casts_shadows, other::attr::serializable("Casts Shadows"),
        other::attr::tooltip("What stands in its light shades what is behind it. Only the few lamps nearest a camera have a shadow there ([rendering] shadowed-lights, 4): the rest shine through.")))

#endif  // OTHER_SCENE_OBJECT_LIGHT_COMPONENT_HPP