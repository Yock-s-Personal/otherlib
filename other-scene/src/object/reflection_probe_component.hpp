/**
 * \file object/reflection_probe_component.hpp
 * a place the scene is drawn six ways from, and the box in which what was drawn stands in
 * for the sky: its mirror image in what is shiny and its light from all round on what is
 * not. drawn when it is first seen, when it is moved or its box is another, when what
 * was loading is in, and when captures is counted up; not as other things move
 **/
#ifndef OTHER_SCENE_OBJECT_REFLECTION_PROBE_COMPONENT_HPP
#define OTHER_SCENE_OBJECT_REFLECTION_PROBE_COMPONENT_HPP

#include <glm/glm.hpp>

#include "core/defines.hpp"
#include "serialization/reflection.hpp"

namespace other {

  struct reflection_probe_component {
    /// how far across the box is each way, in the world's units. it stands about the
    ///  object's place, square to the world: the object's turn and scale do nothing to it
    glm::vec3 box_size = { 10.f, 10.f, 10.f };
    /// how far inside the box's side its light gives way to the sky's
    float fade = 1.f;
    float intensity = 1.f;
    /// counted up to have it drawn again
    uint32_t captures = 0;
  };

}  // namespace other

OTHER_REFLECT(
  other::reflection_probe_component,
  field(box_size, other::attr::serializable("Box Size"), other::attr::clamp<float>(0.01f, 100000.0f),
        other::attr::tooltip("How far across the box is each way. Inside it, what the probe saw stands in for the sky: in what is shiny and as the light on what is not. The box stands square to the world about the object's place.")),
  field(fade, other::attr::serializable("Fade"), other::attr::clamp<float>(0.0f, 100000.0f),
        other::attr::tooltip("How far inside the box's side the probe's light gives way to the sky's. A wall or a floor that stands on the box's side takes none of it: make the box this much larger than the room.")),
  field(intensity, other::attr::serializable("Intensity"), other::attr::clamp<float>(0.0f, 100.0f),
        other::attr::tooltip("How strong the probe's light is.")),
  field(captures, other::attr::serializable("Captures"),
        other::attr::tooltip("Counted up to have the probe drawn again, by hand here or by a script's Capture(). It is drawn by itself when it is moved or its box is another, and not when other things move or a light changes.")))

#endif  // OTHER_SCENE_OBJECT_REFLECTION_PROBE_COMPONENT_HPP
