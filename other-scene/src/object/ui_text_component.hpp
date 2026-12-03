/**
 * \file object/ui_text_component.hpp
 **/
#ifndef OTHER_SCENE_OBJECT_UI_TEXT_COMPONENT_HPP
#define OTHER_SCENE_OBJECT_UI_TEXT_COMPONENT_HPP

#include <string>

#include <glm/glm.hpp>

#include "core/defines.hpp"
#include "serialization/reflection.hpp"

#include "asset/asset.hpp"
#include "text/text_layout.hpp"

namespace other {

  /// a string drawn in its object's rectangle, or in the one above it, left to right in lines.
  ///  with no font it is in the engine's own; with a font that is not ready yet it is not
  ///  drawn until it is. what does not fit runs out of the rectangle and is not cut off
  struct ui_text_component {
    std::string text = "Text";
    natural_t font_asset_id = 0;  /// FONT asset; portable path in .oscn via the codec
    /// the height of an em, in the canvas's units
    float size = 32.f;
    glm::vec4 color{ 1.f, 1.f, 1.f, 1.f };
    text_align align = text_align::LEFT;
    text_vertical_align vertical = text_vertical_align::TOP;
    /// a line too long for the rectangle is broken at its last space
    bool wrap = true;
    bool visible = true;
  };

}  // namespace other

OTHER_REFLECT(
  other::ui_text_component,
  field(text, other::attr::serializable("Text")),
  field(font_asset_id, other::attr::serializable("Font"),
        other::attr::asset_identifier_field(other::asset::FONT),
        other::attr::tooltip("With none, the engine's own font.")),
  field(size, other::attr::serializable("Size"), other::attr::clamp<float>(0.f, 4096.f), other::attr::tooltip("The height of a line's letters, in the canvas's units.")),
  field(color, other::attr::serializable("Color"), other::attr::color(), other::attr::clamp<float>(0.f, 1.f)),
  field(align, other::attr::serializable("Align")),
  field(vertical, other::attr::serializable("Vertical Align")),
  field(wrap, other::attr::serializable("Wrap"), other::attr::tooltip("On: a line too long for the rectangle is broken at its last space.")),
  field(visible, other::attr::serializable("Visible")))

#endif  // OTHER_SCENE_OBJECT_UI_TEXT_COMPONENT_HPP
