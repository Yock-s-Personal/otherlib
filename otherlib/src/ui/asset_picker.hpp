/**
 * \file ui/asset_picker.hpp
 **/
#ifndef OTHERLIB_UI_ASSET_PICKER_HPP
#define OTHERLIB_UI_ASSET_PICKER_HPP

#include <string>
#include <string_view>

#include "core/defines.hpp"

#include "asset/asset.hpp"

namespace other {

  class asset_handler;
  class driver;

  namespace ui {
    namespace inspector {

      /// what a dragged asset carries, whoever it is dragged from and dropped on: lives
      ///  here (not the editor) so any window's widgets can be either end
      inline constexpr std::string_view kAssetDragDropPayloadName = "OTHER_ASSET_DRAG";
      constexpr const char* kAssetDragDropPayloadType = kAssetDragDropPayloadName.data();
      /// ImGui keeps 32 characters of a payload's type and its end: a longer one is never
      ///  taken by anything
      static_assert(kAssetDragDropPayloadName.size() <= 32, "a drag payload's type is at most 32 characters");

      struct asset_drag_drop_payload {
        natural_t handler_asset_id = 0;
        asset::type asset_type = asset::EMPTY;
        /// untracked files carry their load path so the drop site can begin the load itself
        char path[512] = {};
      };

      /// after an item: the item is something that file is dragged from, as an asset of
      ///  that kind. true while it is being dragged. a path too long to carry is not dragged
      bool asset_drag_source(const std::string_view file, asset::type type);

      /// after an item: the asset dropped on it this frame, when its kind is one of kinds
      ///  (asset_query::kind_bit of each; 0 for any). an asset of another kind is not
      ///  taken and the item is not lit for it
      bool asset_drop_target(uint32_t kinds, driver* drvr, std::string& out_file, asset::type& out_type);

      /// asset-id property row: shows the resolved asset name, click opens a searchable
      ///  picker over the assets mount, accepts asset-browser drops, 'x' clears to 0
      bool property_asset_field(const std::string_view label, natural_t& asset_id, asset::type type, asset_handler* handler, driver* drvr);

      /// the same row for an asset that is held as the path a scene saves it by, which is
      ///  what a script's field and a stream of fields hold. a path that leads to no file
      ///  is shown as missing. true when another asset, or none, was chosen: path is then
      ///  its path, or empty
      bool property_asset_path(const std::string_view label, std::string& path, asset::type type, driver* drvr);

    }  // namespace inspector
  }  // namespace ui
}  // namespace other

#endif  // OTHERLIB_UI_ASSET_PICKER_HPP
