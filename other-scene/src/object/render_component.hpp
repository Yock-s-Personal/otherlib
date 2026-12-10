/**
 * \file object/render_component.hpp
 **/
#ifndef OTHER_SCENE_OBJECT_RENDER_COMPONENT_HPP
#define OTHER_SCENE_OBJECT_RENDER_COMPONENT_HPP

#include "core/defines.hpp"
#include "serialization/reflection.hpp"

#include "model/model.hpp"

#include "asset/asset.hpp"

namespace other {

  struct material;

  struct render_component {
    bool visible = true;

    model obj_model;
    natural_t last_model_asset_id = 0;
    natural_t model_asset_id = 0;

    /// material asset override; 0 = the model's own imported materials (per submesh); a material
    ///  the active pipeline doesn't fully know still renders (unknown params skipped, missing use layout defaults)
    natural_t last_material_asset_id = 0;
    natural_t material_asset_id = 0;

    /// multiplies the material's base colour for this object alone, in the shader - the
    ///  per-object-color use case without a material asset
    glm::vec4 tint = glm::vec4(1.f);

    /// the share of a view's height the whole thing covers under which that view does not
    ///  draw it, nor its shadow there. 0: drawn however small
    float hidden_below = 0.f;

    /// off, it is in no shadow map: neither the sun nor a lamp is shaded by it
    bool casts_shadows = true;
    /// off, it is lit as if nothing stood between it and any light
    bool receives_shadows = true;
    /// the layers it is drawn in, a bit for each as the project names them: a camera
    ///  draws it when it draws one of them. the first as it stands
    uint32_t layers = 1;

    /// what the ids above came to when the picture's data last asked, and the two counts
    ///  it asked under (asset_handler::tables_changed_count, the renderer's
    ///  resources_changed_count): while neither has moved it does not ask again
    struct resolved_draw {
      uint64_t asset_changes = 0;
      uint64_t resource_changes = 0;
      natural_t model_asset_id = 0;
      natural_t material_asset_id = 0;
      natural_t material_key = 0;
      const material* override_material = nullptr;
      /// for a mesh a script made in parts: each submesh's own material, null where it
      ///  has none or it is not there yet. empty for every other model
      ostd::vector<const material*> part_materials;
    };
    resolved_draw resolved;

    /// where it was drawn the frame before and, posed, its bone matrices then: how the
    ///  picture's data knows how far it moved. frame: which of the scene's frames that
    ///  was. kept only while a Post Effects of the scene asks for what moved
    struct drawn_before {
      uint64_t frame = 0;
      glm::mat4 world{ 1.f };
      ostd::vector<glm::mat4> pose;
    };
    drawn_before before;
  };

  struct render_component_lua_proxy {
    render_component* native_pointer = nullptr;
  };

}  // namespace other

OTHER_REFLECT(
  other::render_component,
  field(visible, other::attr::serializable("Visible")),
  /// runtime-derived (produce_model regenerates it from the source), never persisted
  field(obj_model, other::attr::serializable("Model"), other::attr::native_only()),
  field(tint, other::attr::serializable("Tint"), other::attr::color(), other::attr::tooltip("Multiplies the material's base colour, for this object alone.")),
  /// holds the model SOURCE asset id; per-instance variation is the material system's job
  field(model_asset_id, other::attr::serializable("Model"),
        other::attr::asset_identifier_field(other::asset::MODEL_SOURCE)),
  field(material_asset_id, other::attr::serializable("Material"),
        other::attr::asset_identifier_field(other::asset::MATERIAL),
        other::attr::tooltip("Drawn with this material in place of the model's own. With none, the model's own are used.")),
  field(hidden_below, other::attr::serializable("Hidden Below"), other::attr::clamp<float>(0.f, 1.f),
        other::attr::tooltip("The share of a view's height the whole thing covers under which that view does not draw it. 0 draws it however small.")),
  field(casts_shadows, other::attr::serializable("Casts Shadows"), other::attr::tooltip("Off, it shades nothing from the sun or from a lamp.")),
  field(receives_shadows, other::attr::serializable("Receives Shadows"), other::attr::tooltip("Off, no shadow falls on it: it is lit as if nothing stood between it and any light.")),
  field(layers, other::attr::serializable("Layers"), other::attr::layer_mask(),
        other::attr::tooltip("The layers it is drawn in, as the project file names them. A camera draws it when it draws one of them; in none, nothing draws it.")))

#endif  // OTHER_SCENE_OBJECT_RENDER_COMPONENT_HPP
