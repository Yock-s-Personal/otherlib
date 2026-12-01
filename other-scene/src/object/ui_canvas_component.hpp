/**
 * \file object/ui_canvas_component.hpp
 **/
#ifndef OTHER_SCENE_OBJECT_UI_CANVAS_COMPONENT_HPP
#define OTHER_SCENE_OBJECT_UI_CANVAS_COMPONENT_HPP

#include <glm/glm.hpp>

#include "core/defines.hpp"
#include "serialization/reflection.hpp"

namespace other {

  /// where a canvas is. everything inside one works in the canvas's own flat units and
  ///  knows nothing of this: it decides only the matrix the canvas is drawn with and how
  ///  the pointer is turned into a point of it
  enum class canvas_space : uint32_t {
    /// over the game's picture
    SCREEN = 0,

    NUM_CANVAS_SPACES,
  };

  /// the root of a piece of game UI: every object under it with a ui_rect_component is
  ///  laid out inside it, a child inside its parent
  struct ui_canvas_component {
    canvas_space space = canvas_space::SCREEN;

    /// on the screen, as fractions of the view so that they hold in a window of any size
    ///  and shape: how much of it the canvas takes, and where its bottom left corner is,
    ///  from the view's bottom left
    glm::vec2 size{ 1.f, 1.f };
    glm::vec2 position{ 0.f, 0.f };

    /// what one unit is inside the canvas: the view's height divided by this, so the same
    ///  on every canvas and in every window. 0 is pixels
    float reference_height = 1080.f;

    /// canvases are drawn in the order of this number, a higher one over a lower, and
    ///  those with the same number in the order the scene has them
    int32_t order = 0;

    bool visible = true;
  };

}  // namespace other

OTHER_REFLECT(
  other::ui_canvas_component,
  field(space, other::attr::serializable("Space")),
  field(size, other::attr::serializable("Size"), other::attr::clamp<float>(0.f, 1.f)),
  field(position, other::attr::serializable("Position")),
  field(reference_height, other::attr::serializable("Reference Height"), other::attr::clamp<float>(0.f, 16384.f)),
  field(order, other::attr::serializable("Order")),
  field(visible, other::attr::serializable("Visible")))

#endif  // OTHER_SCENE_OBJECT_UI_CANVAS_COMPONENT_HPP
