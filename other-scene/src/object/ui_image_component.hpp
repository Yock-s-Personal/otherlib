/**
 * \file object/ui_image_component.hpp
 **/
#ifndef OTHER_SCENE_OBJECT_UI_IMAGE_COMPONENT_HPP
#define OTHER_SCENE_OBJECT_UI_IMAGE_COMPONENT_HPP

#include <glm/glm.hpp>

#include "core/defines.hpp"
#include "serialization/reflection.hpp"

#include "asset/asset.hpp"

namespace other {

  /// a picture over the whole of its object's rectangle, or of the one above it: its texture
  ///  times its tint. with no texture it is the tint as a flat colour; with a texture that
  ///  is not loaded yet it is not drawn until it is
  struct ui_image_component {
    natural_t texture_asset_id = 0;  /// TEXTURE asset; portable path in .oscn via the codec
    glm::vec4 tint{ 1.f, 1.f, 1.f, 1.f };
    bool visible = true;
  };

}  // namespace other

OTHER_REFLECT(
  other::ui_image_component,
  field(texture_asset_id, other::attr::serializable("Texture"),
        other::attr::asset_identifier_field(other::asset::TEXTURE),
        other::attr::tooltip("The picture drawn over the rectangle. With none, the rectangle is filled with Tint.")),
  field(tint, other::attr::serializable("Tint"), other::attr::color(), other::attr::clamp<float>(0.f, 1.f), other::attr::tooltip("Multiplies the picture's colours. With no picture, it is the colour.")),
  field(visible, other::attr::serializable("Visible")))

#endif  // OTHER_SCENE_OBJECT_UI_IMAGE_COMPONENT_HPP
