/**
 * \file object/probe_grid_component.hpp
 * a box cut into cells with a probe in the middle of each: the scene is drawn six ways
 * from every probe, and a place inside the box takes its light from all round from the
 * probes about it, in the sky's stead. one object lights a whole scene by where a place
 * is; it gives no mirror image (a reflection probe does). one grid a scene
 **/
#ifndef OTHER_SCENE_OBJECT_PROBE_GRID_COMPONENT_HPP
#define OTHER_SCENE_OBJECT_PROBE_GRID_COMPONENT_HPP

#include <glm/glm.hpp>

#include "core/defines.hpp"
#include "serialization/reflection.hpp"

namespace other {

  struct probe_grid_component {
    /// how far across the box is each way, in the world's units. it stands about the
    ///  object's place, square to the world: the object's turn and scale do nothing to it
    glm::vec3 size = { 20.f, 5.f, 20.f };
    /// cells each way. the renderer keeps 64 probes: more than that are cut down, the
    ///  largest count first
    uint32_t count_x = 4;
    uint32_t count_y = 2;
    uint32_t count_z = 4;
    /// how far inside the box's side its light gives way to the sky's
    float fade = 1.f;
    float intensity = 1.f;
    /// counted up to have every probe drawn again
    uint32_t captures = 0;
  };

}  // namespace other

OTHER_REFLECT(
  other::probe_grid_component,
  field(size, other::attr::serializable("Size"), other::attr::clamp<float>(0.01f, 100000.0f),
        other::attr::tooltip("How far across the box is each way. A place inside it takes its light from all round from the probes about it, not from the sky. The box stands square to the world about the object's place.")),
  field(count_x, other::attr::serializable("Count X"), other::attr::tooltip("Cells along X, a probe in the middle of each. 64 probes at most in all: more are cut down, the largest count first.")),
  field(count_y, other::attr::serializable("Count Y"), other::attr::tooltip("Cells along Y (up).")),
  field(count_z, other::attr::serializable("Count Z"), other::attr::tooltip("Cells along Z.")),
  field(fade, other::attr::serializable("Fade"), other::attr::clamp<float>(0.0f, 100000.0f),
        other::attr::tooltip("How far inside the box's side the grid's light gives way to the sky's.")),
  field(intensity, other::attr::serializable("Intensity"), other::attr::clamp<float>(0.0f, 100.0f),
        other::attr::tooltip("How strong the grid's light is.")),
  field(captures, other::attr::serializable("Captures"),
        other::attr::tooltip("Counted up to have every probe drawn again, by hand here or by a script's Capture(). The grid is drawn by itself when it is moved or its size or counts are another, and not when other things move or a light changes. A probe that stands inside a thing sees its inside: move the grid or change a count.")))

#endif  // OTHER_SCENE_OBJECT_PROBE_GRID_COMPONENT_HPP
