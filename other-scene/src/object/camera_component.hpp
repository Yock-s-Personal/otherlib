/**
 * \file object/camera_component.hpp
 **/
#ifndef OTHER_SCENE_OBJECT_CAMERA_COMPONENT_HPP
#define OTHER_SCENE_OBJECT_CAMERA_COMPONENT_HPP

#include "serialization/reflection.hpp"

#include "renderer/camera.hpp"

namespace other {

  /// what a camera's picture has where the camera draws nothing
  enum class camera_clear : uint8_t {
    SKY,
    COLOR,
  };

  struct camera_component {
    camera camera;
    /// a texture a script made, which the scene is drawn into from this camera each frame.
    ///  0 for none. it is the play's own: not saved, and gone when the play stops
    natural_t target_asset_id = 0;

    /// on: it draws to the screen beside the main camera, which always does. one with a
    ///  target draws to that alone
    bool on_screen = false;
    /// where on the screen: x and y from its top left, width, height, as shares of it
    glm::vec4 rectangle{ 0.f, 0.f, 1.f, 1.f };
    /// among the cameras of the screen the lower is drawn first, a higher one over it
    int32_t order = 0;
    /// a camera_clear, as the number the reflection keeps, and the colour of COLOR
    uint32_t clear = static_cast<uint32_t>(camera_clear::SKY);
    glm::vec4 clear_color{ 0.f, 0.f, 0.f, 1.f };
    /// the layers it draws, a bit for each as the project names them
    uint32_t draws_layers = ~0u;
  };

  /// a camera's clear as the shading is told it: the colour and 1, or 0 for the sky
  inline glm::vec4 clear_of(const camera_component& held) {
    const bool color = held.clear == static_cast<uint32_t>(camera_clear::COLOR);
    return color ? glm::vec4{ held.clear_color.r, held.clear_color.g, held.clear_color.b, 1.f } : glm::vec4{ 0.f };
  }

  struct camera_component_lua_proxy {
    camera_component* native_pointer = nullptr;
  };

}  // namespace other

OTHER_REFLECT(
  other::camera_component,
  field(camera, other::attr::serializable("Camera")),
  field(on_screen, other::attr::serializable("On Screen"),
        other::attr::tooltip("On, it draws to the screen beside the main camera, into its rectangle. The main camera always does. A camera that draws into a texture does not.")),
  field(rectangle, other::attr::serializable("Rectangle"),
        other::attr::tooltip("Where on the screen it draws: x and y from the top left, then width and height, each as a share of the screen from 0 to 1.")),
  field(order, other::attr::serializable("Order"), other::attr::tooltip("Among the cameras of the screen the lower is drawn first, and a higher one over it.")),
  field(clear, other::attr::serializable("Clear"), other::attr::enum_of<other::camera_clear>(),
        other::attr::tooltip("What its picture has where it draws nothing: the sky, or a colour.")),
  field(clear_color, other::attr::serializable("Clear Color"), other::attr::color(),
        other::attr::tooltip("The colour of Clear: Color. It is light, as the sky is: the exposure and the tone curve change it as they change the sky.")),
  field(draws_layers, other::attr::serializable("Draws Layers"), other::attr::layer_mask(),
        other::attr::tooltip("The layers it draws, as the project file names them. A thing in none of them is not in its picture, nor is its shadow.")))

#endif  // OTHER_SCENE_OBJECT_CAMERA_COMPONENT_HPP