/**
 * \file object/ui_button_component.hpp
 **/
#ifndef OTHER_SCENE_OBJECT_UI_BUTTON_COMPONENT_HPP
#define OTHER_SCENE_OBJECT_UI_BUTTON_COMPONENT_HPP

#include <string>

#include <glm/glm.hpp>

#include "core/defines.hpp"
#include "data-structures/std_container.hpp"
#include "serialization/reflection.hpp"

namespace other {

  /// the language a function a click runs is written in. the order is that of a scene
  ///  change's functions, which whoever runs a click relies on
  enum class ui_function_language : uint32_t {
    /// a static method of the project's assembly, by its callback binding or its name
    DOTNET = 0,
    /// a function of the project's Lua files
    LUA,
    /// a function of the project's command-language sources
    OCMD,

    NUM_UI_FUNCTION_LANGUAGES,
  };

  /// a function a click runs, named as a function of a scene change is
  struct ui_function {
    ui_function_language written_in = ui_function_language::DOTNET;
    std::string name = "";

    bool operator==(const ui_function&) const = default;
  };

  /// makes its object's rectangle, or the one above it, something the pointer presses
  ///  while the scene plays. a press and its release on the same button are a click,
  ///  which runs each function it names, in order, with the object that was clicked. the
  ///  tint for what the pointer is doing is put on the picture of the same object, times
  ///  the picture's own; with no picture of its own, on the one drawn last in the
  ///  rectangle it uses
  struct ui_button_component {
    /// false and it takes no press, lets the pointer through, and has its disabled tint
    bool interactable = true;
    glm::vec4 normal{ 1.f, 1.f, 1.f, 1.f };
    glm::vec4 hovered{ 0.88f, 0.88f, 0.88f, 1.f };
    glm::vec4 pressed{ 0.7f, 0.7f, 0.7f, 1.f };
    /// it has the focus, which the keys and a gamepad move, and the pointer is not on it
    glm::vec4 focused{ 0.78f, 0.88f, 1.f, 1.f };
    glm::vec4 disabled{ 0.5f, 0.5f, 0.5f, 0.5f };
    ostd::vector<ui_function> on_click = {};
  };

}  // namespace other

OTHER_REFLECT(
  other::ui_function,
  field(written_in, other::attr::serializable("Language")),
  field(name, other::attr::serializable("Function"), other::attr::tooltip("C#: a static method's callback binding, or its name. Lua and OCMD: a function's name.")))

OTHER_REFLECT(
  other::ui_button_component,
  field(interactable, other::attr::serializable("Interactable"), other::attr::tooltip("Off: it takes no press, lets the pointer through to what is under it, and has its Disabled colour.")),
  field(normal, other::attr::serializable("Normal"), other::attr::color(), other::attr::clamp<float>(0.f, 1.f), other::attr::tooltip("Multiplies its picture's colour when nothing is being done to it.")),
  field(hovered, other::attr::serializable("Hovered"), other::attr::color(), other::attr::clamp<float>(0.f, 1.f), other::attr::tooltip("When the pointer is over it.")),
  field(pressed, other::attr::serializable("Pressed"), other::attr::color(), other::attr::clamp<float>(0.f, 1.f), other::attr::tooltip("While it is held down.")),
  field(focused, other::attr::serializable("Focused"), other::attr::color(), other::attr::clamp<float>(0.f, 1.f), other::attr::tooltip("When the keys or a gamepad have it and the pointer is not on it.")),
  field(disabled, other::attr::serializable("Disabled"), other::attr::color(), other::attr::clamp<float>(0.f, 1.f), other::attr::tooltip("When Interactable is off.")),
  field(on_click, other::attr::serializable("On Click"), other::attr::tooltip("The functions a click runs, in this order.")))

#endif  // OTHER_SCENE_OBJECT_UI_BUTTON_COMPONENT_HPP
