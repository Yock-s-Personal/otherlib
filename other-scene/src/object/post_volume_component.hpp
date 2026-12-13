/**
 * \file object/post_volume_component.hpp
 * a box in which a camera has other values than the scene's: a Post Effects or a Fog on
 * the same object is for a camera in the box, mixed in by how far inside the camera is.
 * it holds no values itself. each view goes by its own camera
 **/
#ifndef OTHER_SCENE_OBJECT_POST_VOLUME_COMPONENT_HPP
#define OTHER_SCENE_OBJECT_POST_VOLUME_COMPONENT_HPP

#include <glm/glm.hpp>

#include "core/defines.hpp"
#include "serialization/reflection.hpp"

namespace other {

  struct post_volume_component {
    /// how far across the box is each way, in the world's units. it stands about the
    ///  object's place, square to the world: the object's turn and scale do nothing to it
    glm::vec3 box_size = { 10.f, 10.f, 10.f };
    /// how far inside the box's side the object's values are whole
    float fade = 1.f;
    float weight = 1.f;
    int32_t priority = 0;
  };

}  // namespace other

OTHER_REFLECT(
  other::post_volume_component,
  field(box_size, other::attr::serializable("Box Size"), other::attr::clamp<float>(0.01f, 100000.0f),
        other::attr::tooltip("How far across the box is each way. A camera inside it is drawn with this object's Post Effects and Fog in place of the scene's. The box stands square to the world about the object's place.")),
  field(fade, other::attr::serializable("Fade"), other::attr::clamp<float>(0.0f, 100000.0f),
        other::attr::tooltip("How far inside the box's side this object's values are whole. At the side they are the scene's, and between the two a mix.")),
  field(weight, other::attr::serializable("Weight"), other::attr::clamp<float>(0.0f, 1.0f),
        other::attr::tooltip("How much of this object's values a camera well inside the box has. Under 1 the scene's stay in the mix.")),
  field(priority, other::attr::serializable("Priority"),
        other::attr::tooltip("Where a camera is in more than one box, the one of the higher number wins.")))

#endif  // OTHER_SCENE_OBJECT_POST_VOLUME_COMPONENT_HPP
