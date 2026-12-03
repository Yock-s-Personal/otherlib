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
    /// in the world, where its object is
    WORLD,

    NUM_CANVAS_SPACES,
  };

  /// what a canvas in the world is to the world. one on the screen is always the game's UI
  enum class canvas_layer : uint32_t {
    /// the game's UI at a place in the world, a marker or a name over a head: drawn over
    ///  the finished picture in its own colours, with nothing of the world in front of it
    GAME_UI = 0,
    /// a thing of the world, a sign or an effect: hidden by what is in front of it, tinted
    ///  by glass, and its colours are light the camera sees as it sees the rest
    IN_WORLD,

    NUM_CANVAS_LAYERS,
  };

  /// the root of a piece of game UI: every object under it with a ui_rect_component is
  ///  laid out inside it, a child inside its parent
  struct ui_canvas_component {
    canvas_space space = canvas_space::SCREEN;

    /// on the screen, as fractions of the view so that they hold in a window of any size
    ///  and shape: how much of it the canvas takes, and where its bottom left corner is,
    ///  from the view's bottom left. in the world the size is its width and height in the
    ///  world's units, its middle is where its object is, and the position is not read
    glm::vec2 size{ 1.f, 1.f };
    glm::vec2 position{ 0.f, 0.f };

    /// what one unit is inside the canvas: the view's height divided by this, so the same
    ///  on every canvas and in every window. 0 is pixels. in the world it is the canvas's
    ///  height divided by this, and 0 is the world's units
    float reference_height = 1080.f;

    canvas_layer layer = canvas_layer::GAME_UI;

    /// in the world, on top of its object's transform: moved, turned by these degrees and
    ///  sized. it faces along its own z, and is read from the side that points to
    glm::vec3 local_position{ 0.f, 0.f, 0.f };
    glm::vec3 local_rotation{ 0.f, 0.f, 0.f };
    glm::vec3 local_scale{ 1.f, 1.f, 1.f };

    /// canvases are drawn in the order of this number, a higher one over a lower, and
    ///  those with the same number in the order the scene has them
    int32_t order = 0;

    bool visible = true;
  };

}  // namespace other

OTHER_REFLECT(
  other::ui_canvas_component,
  field(space, other::attr::serializable("Space"), other::attr::tooltip("Screen: over the game's picture. World: in the world, where its object is.")),
  field(size, other::attr::serializable("Size"), other::attr::clamp<float>(0.f, 16384.f),
        other::attr::tooltip("On the screen: how much of the picture it takes, 1 being all of it. In the world: its width and height in the world's units.")),
  field(position, other::attr::serializable("Position"), other::attr::tooltip("On the screen: where its bottom left corner is, as a share of the picture. Not read in the world.")),
  field(reference_height, other::attr::serializable("Reference Height"), other::attr::clamp<float>(0.f, 16384.f),
        other::attr::tooltip("How many of the canvas's units its height is. What is laid out in it is in those units. 0: a unit is a pixel, or in the world a unit of the world.")),
  field(layer, other::attr::serializable("Layer"),
        other::attr::tooltip("For a canvas in the world. Game UI: drawn over everything in its own colours. In World: a thing of the world, hidden by what is in front of it and tinted by glass.")),
  field(local_position, other::attr::serializable("Local Position"), other::attr::tooltip("In the world: moved by this from where its object is.")),
  field(local_rotation, other::attr::serializable("Local Rotation"), other::attr::tooltip("In the world: turned by these degrees from how its object is turned.")),
  field(local_scale, other::attr::serializable("Local Scale"), other::attr::tooltip("In the world: this many times its size.")),
  field(order, other::attr::serializable("Order"), other::attr::tooltip("A canvas with a higher number is drawn over one with a lower.")),
  field(visible, other::attr::serializable("Visible")))

#endif  // OTHER_SCENE_OBJECT_UI_CANVAS_COMPONENT_HPP
