/**
 * \file object/ui_rect_component.hpp
 **/
#ifndef OTHER_SCENE_OBJECT_UI_RECT_COMPONENT_HPP
#define OTHER_SCENE_OBJECT_UI_RECT_COMPONENT_HPP

#include <glm/glm.hpp>

#include "core/defines.hpp"
#include "serialization/reflection.hpp"

namespace other {

  /// a rectangle inside its parent's, which is the canvas's for a child of the canvas.
  ///  each anchor is a point of the parent's rectangle, (0, 0) its bottom left and (1, 1)
  ///  its top right; each offset is how far the rectangle's own corner is from its anchor,
  ///  in the canvas's units. both anchors at one point give a rectangle of a fixed size
  ///  that keeps its place; anchors apart make it stretch with its parent. as it stands
  ///  it fills its parent. a picture, a text or a button on an object with none uses the
  ///  nearest above it: it is drawn and pressed there as if the object with the
  ///  rectangle had it. with none above it either, it is not drawn
  struct ui_rect_component {
    glm::vec2 anchor_min{ 0.f, 0.f };
    glm::vec2 anchor_max{ 1.f, 1.f };
    glm::vec2 offset_min{ 0.f, 0.f };
    glm::vec2 offset_max{ 0.f, 0.f };
  };

}  // namespace other

OTHER_REFLECT(
  other::ui_rect_component,
  field(anchor_min, other::attr::serializable("Anchor Min"), other::attr::clamp<float>(0.f, 1.f),
        other::attr::tooltip("The point of its parent's rectangle its bottom left corner is measured from. 0, 0 is the parent's bottom left and 1, 1 its top right.")),
  field(anchor_max, other::attr::serializable("Anchor Max"), other::attr::clamp<float>(0.f, 1.f),
        other::attr::tooltip("The point of its parent's rectangle its top right corner is measured from. The same as Anchor Min: a fixed size. Apart: it stretches with its parent.")),
  field(offset_min, other::attr::serializable("Offset Min"), other::attr::tooltip("How far its bottom left corner is from Anchor Min, in the canvas's units.")),
  field(offset_max, other::attr::serializable("Offset Max"), other::attr::tooltip("How far its top right corner is from Anchor Max, in the canvas's units.")))

#endif  // OTHER_SCENE_OBJECT_UI_RECT_COMPONENT_HPP
