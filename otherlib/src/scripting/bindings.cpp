/**
 * \file scripting/bindings.cpp
 **/
#include "scripting/bindings.hpp"

#include "core/logger.hpp"

#include "script/scripting_environment.hpp"

#include "object/animation_component.hpp"
#include "object/audio_listener_component.hpp"
#include "object/audio_source_component.hpp"
#include "object/character_controller_component.hpp"
#include "object/fog_component.hpp"
#include "object/grid_component.hpp"
#include "object/light_component.hpp"
#include "object/network_component.hpp"
#include "object/network_settings_component.hpp"
#include "object/physics_component.hpp"
#include "object/physics_joint_component.hpp"
#include "object/post_effects_component.hpp"
#include "object/post_volume_component.hpp"
#include "object/probe_grid_component.hpp"
#include "object/reflection_probe_component.hpp"
#include "object/script_component.hpp"
#include "object/sky_component.hpp"
#include "object/transform.hpp"
#include "object/ui_button_component.hpp"
#include "object/ui_canvas_component.hpp"
#include "object/ui_image_component.hpp"
#include "object/ui_rect_component.hpp"
#include "object/ui_text_component.hpp"

#include "driver/driver.hpp"
#include "scripting/binding_descriptor.hpp"
#include "scripting/dotnet_bindings/asset_database_bindings.hpp"
#include "scripting/dotnet_bindings/asset_hold_bindings.hpp"
#include "scripting/dotnet_bindings/audio_bindings.hpp"
#include "scripting/dotnet_bindings/behavior_bindings.hpp"
#include "scripting/dotnet_bindings/component_bindings.hpp"
#include "scripting/dotnet_bindings/core_bindings.hpp"
#include "scripting/dotnet_bindings/draw_bindings.hpp"
#include "scripting/dotnet_bindings/driver_bindings.hpp"
#include "scripting/dotnet_bindings/environment_api_bindings.hpp"
#include "scripting/dotnet_bindings/event_bindings.hpp"
#include "scripting/dotnet_bindings/game_view_bindings.hpp"
#include "scripting/dotnet_bindings/input_bindings.hpp"
#include "scripting/dotnet_bindings/inspector_bindings.hpp"
#include "scripting/dotnet_bindings/material_bindings.hpp"
#include "scripting/dotnet_bindings/physics_bindings.hpp"
#include "scripting/dotnet_bindings/project_bindings.hpp"
#include "scripting/dotnet_bindings/scene_bindings.hpp"
#include "scripting/dotnet_bindings/scene_object_bindings.hpp"
#include "scripting/dotnet_bindings/storage_bindings.hpp"
#include "scripting/dotnet_bindings/texture_bindings.hpp"
#include "scripting/dotnet_bindings/ui_bindings.hpp"
#include "scripting/dotnet_bindings/ui_draw_list_bindings.hpp"
#include "scripting/dotnet_bindings/ui_node_canvas_bindings.hpp"
#include "scripting/dotnet_bindings/window_bindings.hpp"
#include "scripting/lua_bindings/bind_math_types_lua.hpp"
#include "scripting/lua_bindings/bind_rendering_types_lua.hpp"
#include "scripting/main_thread_only.hpp"
#include "scripting/other_abi.hpp"
#include "scripting/scene_interface.hpp"
#include "theme/colors.hpp"
#include "tools/environment_console.hpp"

namespace other {
  namespace detail {

    void bind_native_types_lua(sol::state& lua_state);
    void bind_scene_interface(driver* drv);
    void bind_abi_functions(dotnet_host& dn_host);

  }  // namespace detail

  namespace bindings {

    namespace {

      /// the engine's own functions the managed side would not take, and the first of them
      uint32_t refused_binds = 0;
      std::string first_refused_bind;

    }  // namespace

    void validate_binding_points(dotnet_host& dn_host) {
      PROFILE_SECTION("other::bindings::validate-binding-points");
      CORE_LOG_DEBUG("Validating native function binding points...");

      /// these are the engine's two halves of one declaration. a script would call through a
      ///  pointer that is null or that takes other arguments than it passes
      if (refused_binds > 0) {
        OTHER_CRITICAL_FAILURE("{} native function(s) could not be bound to C#, the first being '{}'. The error above each says how its native and C# declarations differ.", refused_binds, first_refused_bind);
      }

      nbool32 res = dn_host.interop().validate_binding_points();
      if (!res) {
        CORE_LOG_ERROR("One or more native functions failed to bind to managed counterparts.");
      }
    }

    struct binding_context {
      dotnet_host& host;

      binding_context(dotnet_host& h)
          : host(h) {}

      /// what C# gets is not Fn but the call that checks its thread first. name is a literal:
      ///  it is kept for the error
      template <auto Fn>
      binding_context& bind(const std::string_view name) {
        PROFILE_SECTION("other::bindings::binding_context::bind");
        if (bind_to_script<Fn>(host, name) != binding_result::BOUND) {
          if (refused_binds++ == 0) {
            first_refused_bind = name;
          }
        }
        return *this;
      }
    };

  }  // namespace bindings

  void bind_otherlib_dotnet_functions(dotnet_host& dn_host) {
    PROFILE_SECTION("other::bind-otherlib-dotnet-functions");
    bindings::refused_binds = 0;
    bindings::first_refused_bind.clear();
    dn_host.rediscover_binding_points();

    describe_native_components();
    detail::bind_abi_functions(dn_host);

    bindings::binding_context{ dn_host }
      /// Filesystem.
      .bind<bindings::native_get_program_files_folder>("GetProgramFilesFolder")
      .bind<bindings::native_get_app_data_folder>("GetAppDataFolder")
      .bind<bindings::native_get_install_folder>("GetInstallFolder");

    bindings::binding_context{ dn_host }
      /// UI.
      .bind<bindings::native_begin_window>("BeginWindow")
      .bind<bindings::native_end_window>("EndWindow")
      .bind<bindings::native_begin_child>("BeginChild")
      .bind<bindings::native_end_child>("EndChild");

    bindings::binding_context{ dn_host }
      /// UI - Widgets.
      .bind<bindings::native_ui_text>("UIText")
      .bind<bindings::native_ui_text_colored>("UITextColored")
      .bind<bindings::native_ui_text_wrapped>("UITextWrapped")
      .bind<bindings::native_ui_label_text>("UILabelText")
      .bind<bindings::native_ui_button>("UIButton")
      .bind<bindings::native_ui_small_button>("UISmallButton")
      .bind<bindings::native_ui_invisible_button>("UIInvisibleButton")
      .bind<bindings::native_ui_checkbox>("UICheckbox")
      .bind<bindings::native_ui_radio_button>("UIRadioButton")
      .bind<bindings::native_ui_progress_bar>("UIProgressBar")
      .bind<bindings::native_ui_separator>("UISeparator")
      .bind<bindings::native_ui_same_line>("UISameLine")
      .bind<bindings::native_ui_spacing>("UISpacing")
      .bind<bindings::native_ui_indent>("UIIndent")
      .bind<bindings::native_ui_unindent>("UIUnindent")
      .bind<bindings::native_ui_new_line>("UINewLine")
      .bind<bindings::native_ui_dummy>("UIDummy");

    bindings::binding_context{ dn_host }
      /// UI - Input Widgets.
      .bind<bindings::native_ui_input_text>("UIInputText")
      .bind<bindings::native_ui_input_text_with_hint>("UIInputTextWithHint")
      .bind<bindings::native_ui_input_text_multiline>("UIInputTextMultiline")
      .bind<bindings::native_ui_input_float>("UIInputFloat")
      .bind<bindings::native_ui_input_float2>("UIInputFloat2")
      .bind<bindings::native_ui_input_float3>("UIInputFloat3")
      .bind<bindings::native_ui_input_float4>("UIInputFloat4")
      .bind<bindings::native_ui_input_int>("UIInputInt")
      .bind<bindings::native_ui_drag_float>("UIDragFloat")
      .bind<bindings::native_ui_drag_float3>("UIDragFloat3")
      .bind<bindings::native_ui_slider_float>("UISliderFloat")
      .bind<bindings::native_ui_slider_int>("UISliderInt")
      .bind<bindings::native_ui_color_edit3>("UIColorEdit3")
      .bind<bindings::native_ui_color_edit4>("UIColorEdit4");

    bindings::binding_context{ dn_host }
      /// UI - Tree / Collapsing.
      .bind<bindings::native_ui_tree_node>("UITreeNode")
      .bind<bindings::native_ui_tree_node_ex>("UITreeNodeEx")
      .bind<bindings::native_ui_tree_pop>("UITreePop")
      .bind<bindings::native_ui_collapsing_header>("UICollapsingHeader");

    bindings::binding_context{ dn_host }
      /// UI - Selectables / Lists.
      .bind<bindings::native_ui_selectable>("UISelectable")
      .bind<bindings::native_ui_selectable_sized>("UISelectableSized")
      .bind<bindings::native_ui_begin_combo>("UIBeginCombo")
      .bind<bindings::native_ui_end_combo>("UIEndCombo")
      .bind<bindings::native_ui_begin_listbox>("UIBeginListBox")
      .bind<bindings::native_ui_end_listbox>("UIEndListBox");

    bindings::binding_context{ dn_host }
      /// UI - Tabs.
      .bind<bindings::native_ui_begin_tab_bar>("UIBeginTabBar")
      .bind<bindings::native_ui_end_tab_bar>("UIEndTabBar")
      .bind<bindings::native_ui_begin_tab_item>("UIBeginTabItem")
      .bind<bindings::native_ui_end_tab_item>("UIEndTabItem");

    bindings::binding_context{ dn_host }
      /// UI - Menus.
      .bind<bindings::native_ui_begin_menu_bar>("UIBeginMenuBar")
      .bind<bindings::native_ui_end_menu_bar>("UIEndMenuBar")
      .bind<bindings::native_ui_begin_main_menu_bar>("UIBeginMainMenuBar")
      .bind<bindings::native_ui_end_main_menu_bar>("UIEndMainMenuBar")
      .bind<bindings::native_ui_begin_menu>("UIBeginMenu")
      .bind<bindings::native_ui_end_menu>("UIEndMenu")
      .bind<bindings::native_ui_menu_item>("UIMenuItem");

    bindings::binding_context{ dn_host }
      /// UI - Popups / Modals.
      .bind<bindings::native_ui_open_popup>("UIOpenPopup")
      .bind<bindings::native_ui_begin_popup>("UIBeginPopup")
      .bind<bindings::native_ui_begin_popup_context_item>("UIBeginPopupContextItem")
      .bind<bindings::native_ui_begin_popup_context_window>("UIBeginPopupContextWindow")
      .bind<bindings::native_ui_begin_popup_modal>("UIBeginPopupModal")
      .bind<bindings::native_ui_end_popup>("UIEndPopup")
      .bind<bindings::native_ui_close_current_popup>("UICloseCurrentPopup");

    bindings::binding_context{ dn_host }
      /// UI - Tables.
      .bind<bindings::native_ui_begin_table>("UIBeginTable")
      .bind<bindings::native_ui_end_table>("UIEndTable")
      .bind<bindings::native_ui_table_next_row>("UITableNextRow")
      .bind<bindings::native_ui_table_next_column>("UITableNextColumn")
      .bind<bindings::native_ui_table_setup_scroll_freeze>("UITableSetupScrollFreeze")
      .bind<bindings::native_ui_table_set_column_index>("UITableSetColumnIndex")
      .bind<bindings::native_ui_table_setup_column>("UITableSetupColumn")
      .bind<bindings::native_ui_table_headers_row>("UITableHeadersRow");

    bindings::binding_context{ dn_host }
      /// UI - Layout Queries.
      .bind<bindings::native_ui_get_content_region_avail>("UIGetContentRegionAvail")
      .bind<bindings::native_ui_get_window_size>("UIGetWindowSize")
      .bind<bindings::native_ui_get_window_pos>("UIGetWindowPos")
      .bind<bindings::native_ui_set_next_window_size>("UISetNextWindowSize")
      .bind<bindings::native_ui_set_next_window_pos>("UISetNextWindowPos")
      .bind<bindings::native_ui_is_item_hovered>("UIIsItemHovered")
      .bind<bindings::native_ui_is_item_clicked>("UIIsItemClicked")
      .bind<bindings::native_ui_is_item_active>("UIIsItemActive")
      .bind<bindings::native_ui_is_item_toggled_open>("UIIsItemToggledOpen")
      .bind<bindings::native_ui_want_text_input>("UIWantTextInput")
      .bind<bindings::native_ui_is_window_focused>("UIIsWindowFocused")
      .bind<bindings::native_ui_is_window_hovered>("UIIsWindowHovered");

    bindings::binding_context{ dn_host }
      /// UI - Style.
      .bind<bindings::native_ui_push_style_color>("UIPushStyleColor")
      .bind<bindings::native_ui_pop_style_color>("UIPopStyleColor")
      .bind<bindings::native_ui_push_style_var_float>("UIPushStyleVarFloat")
      .bind<bindings::native_ui_push_style_var_vec2>("UIPushStyleVarVec2")
      .bind<bindings::native_ui_pop_style_var>("UIPopStyleVar")
      .bind<bindings::native_ui_push_item_width>("UIPushItemWidth")
      .bind<bindings::native_ui_pop_item_width>("UIPopItemWidth");

    bindings::binding_context{ dn_host }
      /// UI - ID Stack.
      .bind<bindings::native_ui_push_id_str>("UIPushIDStr")
      .bind<bindings::native_ui_push_id_int>("UIPushIDInt")
      .bind<bindings::native_ui_pop_id>("UIPopID");

    bindings::binding_context{ dn_host }
      /// UI - Tooltips.
      .bind<bindings::native_ui_set_tooltip>("UISetTooltip")
      .bind<bindings::native_ui_begin_tooltip>("UIBeginTooltip")
      .bind<bindings::native_ui_end_tooltip>("UIEndTooltip");

    bindings::binding_context{ dn_host }
      /// UI - Drag and Drop.
      .bind<bindings::native_ui_begin_drag_drop_source>("UIBeginDragDropSource")
      .bind<bindings::native_ui_set_drag_drop_payload>("UISetDragDropPayload")
      .bind<bindings::native_ui_end_drag_drop_source>("UIEndDragDropSource")
      .bind<bindings::native_ui_begin_drag_drop_target>("UIBeginDragDropTarget")
      .bind<bindings::native_ui_end_drag_drop_target>("UIEndDragDropTarget");

    bindings::binding_context{ dn_host }
      /// UI - Text, state and the clipboard.
      .bind<bindings::native_ui_separator_text>("UISeparatorText")
      .bind<bindings::native_ui_text_disabled>("UITextDisabled")
      .bind<bindings::native_ui_bullet>("UIBullet")
      .bind<bindings::native_ui_begin_disabled>("UIBeginDisabled")
      .bind<bindings::native_ui_end_disabled>("UIEndDisabled")
      .bind<bindings::native_ui_set_clipboard_text>("UISetClipboardText")
      .bind<bindings::native_ui_get_clipboard_text>("UIGetClipboardText")
      /// UI - the inspector's rows.
      .bind<bindings::native_ui_begin_property_row>("UIBeginPropertyRow")
      .bind<bindings::native_ui_end_property_row>("UIEndPropertyRow")
      .bind<bindings::native_ui_property_display>("UIPropertyDisplay");

    bindings::binding_context{ dn_host }
      /// UI - Theme.
      .bind<bindings::native_ui_theme_color>("UIThemeColor")
      .bind<bindings::native_ui_push_font>("UIPushFont")
      .bind<bindings::native_ui_pop_font>("UIPopFont")
      /// UI - Layout.
      .bind<bindings::native_ui_begin_group>("UIBeginGroup")
      .bind<bindings::native_ui_end_group>("UIEndGroup")
      .bind<bindings::native_ui_set_next_item_width>("UISetNextItemWidth")
      .bind<bindings::native_ui_align_text_to_frame_padding>("UIAlignTextToFramePadding")
      .bind<bindings::native_ui_get_cursor_pos>("UIGetCursorPos")
      .bind<bindings::native_ui_set_cursor_pos>("UISetCursorPos")
      .bind<bindings::native_ui_get_cursor_screen_pos>("UIGetCursorScreenPos")
      .bind<bindings::native_ui_set_cursor_screen_pos>("UISetCursorScreenPos")
      .bind<bindings::native_ui_get_scroll_x>("UIGetScrollX")
      .bind<bindings::native_ui_get_scroll_y>("UIGetScrollY")
      .bind<bindings::native_ui_set_scroll_x>("UISetScrollX")
      .bind<bindings::native_ui_set_scroll_y>("UISetScrollY")
      .bind<bindings::native_ui_get_scroll_max_x>("UIGetScrollMaxX")
      .bind<bindings::native_ui_get_scroll_max_y>("UIGetScrollMaxY")
      .bind<bindings::native_ui_set_scroll_here_y>("UISetScrollHereY")
      /// UI - State.
      .bind<bindings::native_ui_set_next_item_open>("UISetNextItemOpen")
      .bind<bindings::native_ui_set_keyboard_focus_here>("UISetKeyboardFocusHere")
      .bind<bindings::native_ui_is_item_deactivated_after_edit>("UIIsItemDeactivatedAfterEdit")
      .bind<bindings::native_ui_is_window_appearing>("UIIsWindowAppearing")
      /// UI - Mouse and keyboard.
      .bind<bindings::native_ui_get_mouse_pos>("UIGetMousePos")
      .bind<bindings::native_ui_is_mouse_down>("UIIsMouseDown")
      .bind<bindings::native_ui_is_mouse_clicked>("UIIsMouseClicked")
      .bind<bindings::native_ui_is_mouse_double_clicked>("UIIsMouseDoubleClicked")
      .bind<bindings::native_ui_is_mouse_released>("UIIsMouseReleased")
      .bind<bindings::native_ui_get_mouse_drag_delta>("UIGetMouseDragDelta")
      .bind<bindings::native_ui_get_mouse_wheel>("UIGetMouseWheel")
      .bind<bindings::native_ui_is_mouse_hovering_rect>("UIIsMouseHoveringRect")
      .bind<bindings::native_ui_is_key_down>("UIIsKeyDown")
      .bind<bindings::native_ui_is_key_pressed>("UIIsKeyPressed")
      .bind<bindings::native_ui_shortcut>("UIShortcut")
      .bind<bindings::native_ui_get_key_mods>("UIGetKeyMods")
      /// UI - The last item.
      .bind<bindings::native_ui_get_item_rect_min>("UIGetItemRectMin")
      .bind<bindings::native_ui_note_items>("UINoteItems")
      .bind<bindings::native_ui_noted_item>("UINotedItem")
      .bind<bindings::native_ui_get_item_rect_max>("UIGetItemRectMax")
      .bind<bindings::native_ui_get_item_rect_size>("UIGetItemRectSize")
      .bind<bindings::native_ui_calc_text_size>("UICalcTextSize")
      /// UI - Numbers.
      .bind<bindings::native_ui_drag_int>("UIDragInt")
      .bind<bindings::native_ui_drag_float2>("UIDragFloat2")
      .bind<bindings::native_ui_drag_float4>("UIDragFloat4")
      .bind<bindings::native_ui_slider_float2>("UISliderFloat2")
      .bind<bindings::native_ui_slider_float3>("UISliderFloat3")
      .bind<bindings::native_ui_slider_float4>("UISliderFloat4")
      .bind<bindings::native_ui_accept_drag_drop_payload>("UIAcceptDragDropPayload");

    bindings::binding_context{ dn_host }
      /// UI - Shapes on the window's draw list.
      .bind<bindings::native_ui_draw_line>("UIDrawLine")
      .bind<bindings::native_ui_draw_rect>("UIDrawRect")
      .bind<bindings::native_ui_draw_rect_filled>("UIDrawRectFilled")
      .bind<bindings::native_ui_draw_circle>("UIDrawCircle")
      .bind<bindings::native_ui_draw_circle_filled>("UIDrawCircleFilled")
      .bind<bindings::native_ui_draw_triangle>("UIDrawTriangle")
      .bind<bindings::native_ui_draw_triangle_filled>("UIDrawTriangleFilled")
      .bind<bindings::native_ui_draw_bezier_cubic>("UIDrawBezierCubic")
      .bind<bindings::native_ui_draw_text>("UIDrawText")
      .bind<bindings::native_ui_draw_image>("UIDrawImage")
      .bind<bindings::native_ui_push_clip_rect>("UIPushClipRect")
      .bind<bindings::native_ui_pop_clip_rect>("UIPopClipRect")
      /// UI - The node canvas.
      .bind<bindings::native_ui_canvas_pin_id>("UICanvasPinId")
      .bind<bindings::native_ui_canvas_begin>("UICanvasBegin")
      .bind<bindings::native_ui_canvas_end>("UICanvasEnd")
      .bind<bindings::native_ui_canvas_begin_node>("UICanvasBeginNode")
      .bind<bindings::native_ui_canvas_end_node>("UICanvasEndNode")
      .bind<bindings::native_ui_canvas_begin_pin>("UICanvasBeginPin")
      .bind<bindings::native_ui_canvas_end_pin>("UICanvasEndPin")
      .bind<bindings::native_ui_canvas_link>("UICanvasLink")
      .bind<bindings::native_ui_canvas_order_hint>("UICanvasOrderHint")
      .bind<bindings::native_ui_canvas_event_count>("UICanvasEventCount")
      .bind<bindings::native_ui_canvas_event_link>("UICanvasEventLink")
      .bind<bindings::native_ui_canvas_unwanted_node>("UICanvasUnwantedNode")
      .bind<bindings::native_ui_canvas_moved_node>("UICanvasMovedNode")
      .bind<bindings::native_ui_canvas_pin_dropped>("UICanvasPinDropped")
      .bind<bindings::native_ui_canvas_node_opened>("UICanvasNodeOpened")
      .bind<bindings::native_ui_canvas_context>("UICanvasContext")
      .bind<bindings::native_ui_canvas_arranged>("UICanvasArranged")
      .bind<bindings::native_ui_canvas_selected_node_count>("UICanvasSelectedNodeCount")
      .bind<bindings::native_ui_canvas_selected_node>("UICanvasSelectedNode")
      .bind<bindings::native_ui_canvas_selected_link_count>("UICanvasSelectedLinkCount")
      .bind<bindings::native_ui_canvas_selected_link>("UICanvasSelectedLink")
      .bind<bindings::native_ui_canvas_select_node>("UICanvasSelectNode")
      .bind<bindings::native_ui_canvas_select_link>("UICanvasSelectLink")
      .bind<bindings::native_ui_canvas_clear_selection>("UICanvasClearSelection")
      .bind<bindings::native_ui_canvas_node_position>("UICanvasNodePosition")
      .bind<bindings::native_ui_canvas_node_size>("UICanvasNodeSize")
      .bind<bindings::native_ui_canvas_set_node_position>("UICanvasSetNodePosition")
      .bind<bindings::native_ui_canvas_node_rect>("UICanvasNodeRect")
      .bind<bindings::native_ui_canvas_pin_position>("UICanvasPinPosition")
      .bind<bindings::native_ui_canvas_get_view>("UICanvasGetView")
      .bind<bindings::native_ui_canvas_set_view>("UICanvasSetView")
      .bind<bindings::native_ui_canvas_show_everything>("UICanvasShowEverything")
      .bind<bindings::native_ui_canvas_arrange>("UICanvasArrange")
      .bind<bindings::native_assets_available>("AssetsAvailable")
      .bind<bindings::native_assets_revision>("AssetsRevision")
      .bind<bindings::native_assets_root_count>("AssetsRootCount")
      .bind<bindings::native_assets_root_at>("AssetsRootAt")
      .bind<bindings::native_assets_root_folder>("AssetsRootFolder")
      .bind<bindings::native_assets_list>("AssetsList")
      .bind<bindings::native_asset_hold_load>("AssetHoldLoad")
      .bind<bindings::native_asset_hold_release>("AssetHoldRelease")
      .bind<bindings::native_asset_hold_state>("AssetHoldState")
      .bind<bindings::native_asset_hold_path>("AssetHoldPath")
      .bind<bindings::native_asset_hold_reload>("AssetHoldReload")
      .bind<bindings::native_assets_read_file>("AssetsReadFile")
      .bind<bindings::native_assets_take_file>("AssetsTakeFile")
      .bind<bindings::native_assets_write_file>("AssetsWriteFile")
      .bind<bindings::native_mesh_release>("MeshRelease")
      .bind<bindings::native_mesh_path>("MeshPath")
      .bind<bindings::native_mesh_apply>("MeshApply")
      .bind<bindings::native_material_find>("MaterialFind")
      .bind<bindings::native_material_of_object>("MaterialOfObject")
      .bind<bindings::native_material_of_asset>("MaterialOfAsset")
      .bind<bindings::native_material_name>("MaterialName")
      .bind<bindings::native_material_get>("MaterialGet")
      .bind<bindings::native_material_set>("MaterialSet")
      .bind<bindings::native_material_layout_param_count>("MaterialLayoutParamCount")
      .bind<bindings::native_material_layout_param_at>("MaterialLayoutParamAt")
      .bind<bindings::native_material_layout_slot_count>("MaterialLayoutSlotCount")
      .bind<bindings::native_material_layout_slot_at>("MaterialLayoutSlotAt")
      .bind<bindings::native_material_make>("MaterialMake")
      .bind<bindings::native_material_copy>("MaterialCopy")
      .bind<bindings::native_material_path>("MaterialPath")
      .bind<bindings::native_material_set_texture>("MaterialSetTexture")
      .bind<bindings::native_material_get_texture>("MaterialGetTexture")
      .bind<bindings::native_material_set_surface>("MaterialSetSurface")
      .bind<bindings::native_material_get_surface>("MaterialGetSurface")
      .bind<bindings::native_material_surface_param_count>("MaterialSurfaceParamCount")
      .bind<bindings::native_material_surface_param_at>("MaterialSurfaceParamAt")
      .bind<bindings::native_material_release>("MaterialRelease")
      .bind<bindings::native_material_save>("MaterialSave")
      .bind<bindings::native_texture_path>("TexturePath")
      .bind<bindings::native_texture_apply>("TextureApply")
      .bind<bindings::native_texture_apply_rect>("TextureApplyRect")
      .bind<bindings::native_texture_read_file>("TextureReadFile")
      .bind<bindings::native_texture_take_read>("TextureTakeRead")
      .bind<bindings::native_texture_release>("TextureRelease")
      .bind<bindings::native_texture_read_back>("TextureReadBack")
      .bind<bindings::native_texture_take_read_back>("TextureTakeReadBack")
      .bind<bindings::native_screen_capture>("ScreenCapture")
      .bind<bindings::native_screen_capturing>("ScreenCapturing")
      .bind<bindings::native_assets_referrers>("AssetsReferrers")
      .bind<bindings::native_assets_referrers_when_read>("AssetsReferrersWhenRead")
      .bind<bindings::native_assets_listed>("AssetsListed")
      .bind<bindings::native_assets_find>("AssetsFind")
      .bind<bindings::native_assets_get>("AssetsGet")
      .bind<bindings::native_assets_path>("AssetsPath")
      .bind<bindings::native_assets_written>("AssetsWritten")
      .bind<bindings::native_assets_file>("AssetsFile")
      .bind<bindings::native_assets_load_state>("AssetsLoadState")
      .bind<bindings::native_assets_make_folder>("AssetsMakeFolder")
      .bind<bindings::native_assets_rename>("AssetsRename")
      .bind<bindings::native_assets_move>("AssetsMove")
      .bind<bindings::native_assets_remove>("AssetsRemove")
      .bind<bindings::native_assets_refresh>("AssetsRefresh")
      .bind<bindings::native_assets_kind_name>("AssetsKindName")
      .bind<bindings::native_ui_canvas_set_option>("UICanvasSetOption")
      /// UI - Images.
      .bind<bindings::native_ui_get_pipeline_texture>("UIGetPipelineTexture")
      .bind<bindings::native_ui_get_asset_texture>("UIGetAssetTexture")
      .bind<bindings::native_ui_get_asset_texture_by_path>("UIGetAssetTextureByPath")
      .bind<bindings::native_ui_image>("UIImage");

    bindings::binding_context{ dn_host }
      /// UI - Windows.
      .bind<bindings::native_ui_register_window>("UIRegisterWindow")
      .bind<bindings::native_ui_unregister_window>("UIUnregisterWindow")
      .bind<bindings::native_ui_set_window_draw_function>("UISetWindowDrawFunction")
      .bind<bindings::native_ui_open_window>("UIOpenWindow")
      .bind<bindings::native_ui_close_window>("UICloseWindow")
      .bind<bindings::native_ui_is_window_open>("UIIsWindowOpen")
      .bind<bindings::native_ui_window_draw_count>("UIWindowDrawCount")
      .bind<bindings::native_ui_window_draw_microseconds>("UIWindowDrawMicroseconds")
      .bind<bindings::native_ui_add_menu_item>("UIAddMenuItem")
      .bind<bindings::native_ui_remove_menu_item>("UIRemoveMenuItem")
      .bind<bindings::native_ui_set_menu_item_shortcut>("UISetMenuItemShortcut")
      .bind<bindings::native_ui_set_menu_item_enabled>("UISetMenuItemEnabled")
      .bind<bindings::native_ui_set_menu_item_click_function>("UISetMenuItemClickFunction")
      .bind<bindings::native_ui_object_header>("UIObjectHeader")
      .bind<bindings::native_ui_begin_component_section>("UIBeginComponentSection")
      .bind<bindings::native_ui_end_component_section>("UIEndComponentSection")
      .bind<bindings::native_component_describe>("ComponentDescribe")
      .bind<bindings::native_component_capture>("ComponentCapture")
      .bind<bindings::native_component_apply>("ComponentApply")
      .bind<bindings::native_ui_add_component_button>("UIAddComponentButton")
      .bind<bindings::native_ui_property_bool>("UIPropertyBool")
      .bind<bindings::native_ui_property_label_color>("UIPropertyLabelColor")
      .bind<bindings::native_ui_property_float>("UIPropertyFloat")
      .bind<bindings::native_ui_property_int32>("UIPropertyInt32")
      .bind<bindings::native_ui_property_uint32>("UIPropertyUInt32")
      .bind<bindings::native_ui_property_int64>("UIPropertyInt64")
      .bind<bindings::native_ui_property_uint64>("UIPropertyUInt64")
      .bind<bindings::native_ui_property_vec2>("UIPropertyVec2")
      .bind<bindings::native_ui_property_vec3>("UIPropertyVec3")
      .bind<bindings::native_ui_property_vec4>("UIPropertyVec4")
      .bind<bindings::native_ui_property_text>("UIPropertyText")
      .bind<bindings::native_ui_property_asset>("UIPropertyAsset")
      .bind<bindings::native_ui_asset_drop_target>("UIAssetDropTarget")
      .bind<bindings::native_ui_asset_drop_target_of>("UIAssetDropTargetOf")
      .bind<bindings::native_ui_asset_drag_source>("UIAssetDragSource");

    bindings::binding_context{ dn_host }
      /// Scene
      .bind<bindings::native_scene_create_object>("SceneCreateObject")
      .bind<bindings::native_scene_destroy_object>("SceneDestroyObject")
      .bind<bindings::native_scene_instantiate_prefab>("SceneInstantiatePrefab")
      .bind<bindings::native_scene_duplicate_object>("SceneDuplicateObject")
      .bind<bindings::native_scene_object_prefab>("SceneObjectPrefab")
      .bind<bindings::native_scene_has_object>("SceneHasObject")
      .bind<bindings::native_scene_change>("SceneChange")
      .bind<bindings::native_scene_load>("SceneLoad")
      .bind<bindings::native_scene_state_of>("SceneStateOf")
      .bind<bindings::native_scene_get_object_name>("SceneGetObjectName")
      .bind<bindings::native_scene_set_object_name>("SceneSetObjectName")
      .bind<bindings::native_scene_get_object_ids>("SceneGetObjectIds")
      .bind<bindings::native_scene_get_object_count>("SceneGetObjectCount")
      .bind<bindings::native_scene_find_object_by_name>("SceneFindObjectByName")
      /// Object Hierarchy.
      .bind<bindings::native_scene_object_instance>("SceneObjectInstance")
      .bind<bindings::native_scene_set_parent>("SceneSetParent")
      .bind<bindings::native_scene_move_among_siblings>("SceneMoveAmongSiblings")
      .bind<bindings::native_scene_find_object_with_tag>("SceneFindObjectWithTag")
      .bind<bindings::native_scene_find_objects_with_tag>("SceneFindObjectsWithTag")
      .bind<bindings::native_scene_get_parent_id>("SceneGetParentId")
      .bind<bindings::native_scene_get_children_ids>("SceneGetChildrenIds")
      /// Object Tags.
      .bind<bindings::native_scene_object_has_tag>("SceneObjectHasTag")
      .bind<bindings::native_scene_add_object_tag>("SceneAddObjectTag")
      .bind<bindings::native_scene_object_tags>("SceneObjectTags")
      .bind<bindings::native_scene_can_tag_object>("SceneCanTagObject")
      .bind<bindings::native_scene_known_tags>("SceneKnownTags")
      .bind<bindings::native_scene_remove_object_tag>("SceneRemoveObjectTag")
      /// Object Visibility.
      .bind<bindings::native_scene_revision>("SceneRevision")
      .bind<bindings::native_scene_get_name>("SceneGetName")
      .bind<bindings::native_scene_get_clear_color>("SceneGetClearColor")
      .bind<bindings::native_scene_set_clear_color>("SceneSetClearColor")
      .bind<bindings::native_scene_is_playing>("SceneIsPlaying")
      .bind<bindings::native_scene_get_top_ids>("SceneGetTopIds")
      .bind<bindings::native_scene_get_object_visible>("SceneGetObjectVisible")
      .bind<bindings::native_scene_set_object_visible>("SceneSetObjectVisible")
      .bind<bindings::native_scene_get_object_active>("SceneGetObjectActive")
      .bind<bindings::native_scene_set_object_active>("SceneSetObjectActive")
      .bind<bindings::native_scene_send_message>("SceneSendMessage")
      .bind<bindings::native_scene_instantiate_prefab_at>("SceneInstantiatePrefabAt");

    bindings::binding_context{ dn_host }
      /// Events.
      .bind<bindings::native_event_register>("EventRegister")
      .bind<bindings::native_event_trigger>("EventTrigger")
      .bind<bindings::native_event_trigger_with_string>("EventTriggerWithString")
      .bind<bindings::native_event_trigger_with_value>("EventTriggerWithValue")
      .bind<bindings::native_event_subscribe>("EventSubscribe")
      .bind<bindings::native_event_unsubscribe>("EventUnsubscribe");

    bindings::binding_context{ dn_host }
      /// Input.
      .bind<bindings::native_input_is_key_down>("InputIsKeyDown")
      .bind<bindings::native_input_is_key_pressed>("InputIsKeyPressed")
      .bind<bindings::native_input_is_key_released>("InputIsKeyReleased")
      .bind<bindings::native_input_get_modifiers>("InputGetModifiers")
      .bind<bindings::native_input_get_text>("InputGetText")
      .bind<bindings::native_input_is_mouse_button_down>("InputIsMouseButtonDown")
      .bind<bindings::native_input_is_mouse_button_clicked>("InputIsMouseButtonClicked")
      .bind<bindings::native_input_is_mouse_button_released>("InputIsMouseButtonReleased")
      .bind<bindings::native_input_get_mouse_position>("InputGetMousePosition")
      .bind<bindings::native_input_get_mouse_delta>("InputGetMouseDelta")
      .bind<bindings::native_input_get_mouse_wheel>("InputGetMouseWheel")
      .bind<bindings::native_input_get_mouse_scroll>("InputGetMouseScroll")
      .bind<bindings::native_input_gamepad_count>("InputGamepadCount")
      .bind<bindings::native_input_gamepad_connected>("InputGamepadConnected")
      .bind<bindings::native_input_gamepad_name>("InputGamepadName")
      .bind<bindings::native_input_gamepad_button>("InputGamepadButton")
      .bind<bindings::native_input_gamepad_axis>("InputGamepadAxis")
      .bind<bindings::native_input_gamepad_stick>("InputGamepadStick")
      .bind<bindings::native_input_get_dead_zone>("InputGetDeadZone")
      .bind<bindings::native_input_set_dead_zone>("InputSetDeadZone")
      .bind<bindings::native_input_has_action>("InputHasAction")
      .bind<bindings::native_input_action>("InputAction")
      .bind<bindings::native_input_action_value>("InputActionValue")
      .bind<bindings::native_input_define_action>("InputDefineAction")
      .bind<bindings::native_input_bind>("InputBind")
      .bind<bindings::native_input_change_context>("InputChangeContext")
      .bind<bindings::native_input_get_context>("InputGetContext")
      .bind<bindings::native_input_get_pointer>("InputGetPointer")
      .bind<bindings::native_input_set_pointer>("InputSetPointer")
      .bind<bindings::native_ui_pointer_over_ui>("GameUIPointerOverUI")
      .bind<bindings::native_ui_hovered_button>("GameUIHoveredButton")
      .bind<bindings::native_ui_pressed_button>("GameUIPressedButton")
      .bind<bindings::native_ui_focused_button>("GameUIFocusedButton")
      .bind<bindings::native_ui_focus_button>("GameUIFocusButton")
      .bind<bindings::native_ui_button_function_count>("GameUIButtonFunctionCount")
      .bind<bindings::native_ui_button_function_at>("GameUIButtonFunctionAt")
      .bind<bindings::native_ui_button_add_function>("GameUIButtonAddFunction")
      .bind<bindings::native_ui_button_remove_function>("GameUIButtonRemoveFunction")
      .bind<bindings::native_ui_set_next_component_section_open>("UISetNextComponentSectionOpen")
      .bind<bindings::native_ui_image_get_texture>("GameUIGetImageTexture")
      .bind<bindings::native_ui_image_set_texture>("GameUISetImageTexture")
      .bind<bindings::native_ui_text_get_font>("GameUIGetTextFont")
      .bind<bindings::native_ui_text_set_font>("GameUISetTextFont");

    bindings::binding_context{ dn_host }
      /// Dynamic drawing (in-scene overlay or debug view).
      .bind<bindings::native_draw_line>("DrawLine")
      .bind<bindings::native_draw_triangle>("DrawTriangle")
      .bind<bindings::native_draw_point>("DrawPoint")
      .bind<bindings::native_draw_ray>("DrawRay")
      .bind<bindings::native_draw_arrow>("DrawArrow")
      .bind<bindings::native_draw_aabb>("DrawAABB")
      .bind<bindings::native_draw_obb>("DrawOBB")
      .bind<bindings::native_draw_sphere>("DrawSphere")
      .bind<bindings::native_draw_frustum>("DrawFrustum")
      .bind<bindings::native_draw_camera_frustum>("DrawCameraFrustum")
      .bind<bindings::native_draw_transform>("DrawTransform")
      .bind<bindings::native_draw_mesh>("DrawMesh")
      .bind<bindings::native_draw_grid>("DrawGrid");

    bindings::binding_context{ dn_host }
      /// Time.
      .bind<bindings::native_time_get_delta_time>("TimeGetDeltaTime")
      .bind<bindings::native_time_get_unscaled_delta_time>("TimeGetUnscaledDeltaTime")
      .bind<bindings::native_time_get_fixed_step>("TimeGetFixedStep")
      .bind<bindings::native_time_get_scene_time>("TimeGetSceneTime")
      .bind<bindings::native_time_get_scale>("TimeGetScale")
      .bind<bindings::native_time_set_scale>("TimeSetScale")
      .bind<bindings::native_time_get_paused>("TimeGetPaused")
      .bind<bindings::native_time_set_paused>("TimeSetPaused")
      .bind<bindings::native_time_get_elapsed_time>("TimeGetElapsedTime")
      .bind<bindings::native_time_get_frame_count>("TimeGetFrameCount")
      .bind<bindings::native_frame_stats_value>("FrameStatsValue")
      .bind<bindings::native_frame_stats_history>("FrameStatsHistory")
      .bind<bindings::native_engine_stats_count>("EngineStatsCount")
      .bind<bindings::native_engine_stats_name>("EngineStatsName")
      .bind<bindings::native_engine_stats_kind>("EngineStatsKind")
      .bind<bindings::native_engine_stats_value>("EngineStatsValue")
      .bind<bindings::native_engine_stats_find>("EngineStatsFind")
      .bind<bindings::native_engine_stats_revision>("EngineStatsRevision")
      .bind<bindings::native_physics_write_profile_chart>("PhysicsWriteProfileChart");

    bindings::binding_context{ dn_host }
      /// Driver / Application State.
      .bind<bindings::native_driver_get_state>("DriverGetState")
      .bind<bindings::native_driver_request_shutdown>("DriverRequestShutdown")
      .bind<bindings::native_driver_get_project_name>("DriverGetProjectName");

    bindings::binding_context{ dn_host }
      /// Project.
      .bind<bindings::native_project_change_stamp>("ProjectChangeStamp")
      .bind<bindings::native_project_get_state>("ProjectGetState")
      .bind<bindings::native_project_get_name>("ProjectGetName")
      .bind<bindings::native_project_get_version>("ProjectGetVersion")
      .bind<bindings::native_project_get_author>("ProjectGetAuthor")
      .bind<bindings::native_project_get_description>("ProjectGetDescription")
      .bind<bindings::native_project_get_file>("ProjectGetFile")
      .bind<bindings::native_project_get_scene_count>("ProjectGetSceneCount")
      .bind<bindings::native_project_get_starting_scene>("ProjectGetStartingScene")
      .bind<bindings::native_project_get_load_error_count>("ProjectGetLoadErrorCount")
      .bind<bindings::native_project_get_load_error_subject>("ProjectGetLoadErrorSubject")
      .bind<bindings::native_project_get_load_error_message>("ProjectGetLoadErrorMessage");

    bindings::binding_context{ dn_host }
      /// Configuration.
      .bind<bindings::native_config_get_string>("ConfigGetString")
      .bind<bindings::native_config_get_int>("ConfigGetInt")
      .bind<bindings::native_config_get_float>("ConfigGetFloat")
      .bind<bindings::native_config_get_bool>("ConfigGetBool");

    bindings::binding_context{ dn_host }
      /// OtherObject
      .bind<bindings::native_get_object_id>("GetObjectID");

    bindings::binding_context{ dn_host }
      /// Scene Object
      .bind<bindings::native_transform_get_world_matrix>("GetWorldMatrix")
      .bind<bindings::native_transform_get_world_position>("TransformGetWorldPosition")
      .bind<bindings::native_transform_set_world_position>("TransformSetWorldPosition")
      .bind<bindings::native_transform_get_world_rotation>("TransformGetWorldRotation")
      .bind<bindings::native_transform_set_world_rotation>("TransformSetWorldRotation")
      .bind<bindings::native_transform_get_world_scale>("TransformGetWorldScale")
      .bind<bindings::native_transform_get_axis>("TransformGetAxis")
      .bind<bindings::native_transform_carry>("TransformCarry")
      .bind<bindings::native_transform_look_at>("TransformLookAt")
      .bind<bindings::native_transform_move>("TransformMove")
      .bind<bindings::native_transform_turn>("TransformTurn");

    bindings::binding_context{ dn_host }
      /// Component Helpers
      .bind<bindings::native_render_component_get_num_vertices>("GetNumVertices")
      .bind<bindings::native_render_component_get_num_indices>("GetNumIndices")
      .bind<bindings::native_render_component_get_mesh_name>("GetMeshName")
      .bind<bindings::native_render_component_fetch_mesh>("FetchMesh")
      .bind<bindings::native_render_component_get_material_path>("GetMaterialPath")
      .bind<bindings::native_render_component_set_material_path>("SetMaterialPath")
      .bind<bindings::native_animation_component_get_clip_path>("GetAnimationClipPath")
      .bind<bindings::native_animation_component_set_clip_path>("SetAnimationClipPath")
      .bind<bindings::native_audio_source_get_clip_path>("GetAudioClipPath")
      .bind<bindings::native_audio_source_set_clip_path>("SetAudioClipPath")
      .bind<bindings::native_physics_component_get_body_type>("GetPhysicsBodyType")
      .bind<bindings::native_physics_component_set_body_type>("SetPhysicsBodyType")
      .bind<bindings::native_physics_component_get_mass>("GetPhysicsMass")
      .bind<bindings::native_physics_component_set_mass>("SetPhysicsMass")
      .bind<bindings::native_physics_component_get_is_trigger>("GetPhysicsIsTrigger")
      .bind<bindings::native_physics_component_set_is_trigger>("SetPhysicsIsTrigger")
      .bind<bindings::native_physics_component_get_linear_velocity>("GetPhysicsLinearVelocity")
      .bind<bindings::native_physics_component_set_linear_velocity>("SetPhysicsLinearVelocity")
      .bind<bindings::native_physics_component_get_angular_velocity>("GetPhysicsAngularVelocity")
      .bind<bindings::native_physics_component_set_angular_velocity>("SetPhysicsAngularVelocity")
      .bind<bindings::native_physics_component_add_force>("PhysicsAddForce")
      .bind<bindings::native_physics_component_add_impulse>("PhysicsAddImpulse")
      .bind<bindings::native_physics_component_add_torque>("PhysicsAddTorque")
      .bind<bindings::native_character_move>("CharacterMove")
      .bind<bindings::native_character_launch>("CharacterLaunch")
      .bind<bindings::native_character_state>("CharacterState")
      .bind<bindings::native_physics_raycast>("PhysicsRaycast")
      .bind<bindings::native_physics_cast>("PhysicsCast")
      .bind<bindings::native_physics_cast_all>("PhysicsCastAll")
      .bind<bindings::native_physics_overlap>("PhysicsOverlap")
      .bind<bindings::native_physics_mask>("PhysicsMask")
      .bind<bindings::native_physics_layer_names>("PhysicsLayerNames")
      .bind<bindings::native_physics_get_gravity>("PhysicsGetGravity")
      .bind<bindings::native_physics_set_gravity>("PhysicsSetGravity")
      .bind<bindings::native_physics_teleport>("PhysicsTeleport")
      .bind<bindings::native_physics_move_kinematic>("PhysicsMoveKinematic")
      .bind<bindings::native_physics_joint_force>("PhysicsJointForce")
      .bind<bindings::native_physics_joint_broken>("PhysicsJointBroken")
      .bind<bindings::native_camera_component_get_position>("CameraGetPosition")
      .bind<bindings::native_camera_component_look_from>("CameraLookFrom")
      .bind<bindings::native_camera_component_get_direction>("CameraGetDirection")
      .bind<bindings::native_camera_component_look_at>("CameraLookAt")
      .bind<bindings::native_camera_component_look>("CameraLook")
      .bind<bindings::native_camera_component_get_fov>("CameraGetFov")
      .bind<bindings::native_camera_component_set_fov>("CameraSetFov")
      .bind<bindings::native_camera_component_get_projection>("CameraGetProjection")
      .bind<bindings::native_camera_component_set_projection>("CameraSetProjection")
      .bind<bindings::native_camera_component_get_clip_planes>("CameraGetClipPlanes")
      .bind<bindings::native_camera_component_set_clip_planes>("CameraSetClipPlanes")
      .bind<bindings::native_camera_component_get_focus>("CameraGetFocus")
      .bind<bindings::native_camera_component_set_focus>("CameraSetFocus")
      .bind<bindings::native_point_light_get_position>("PointLightGetPosition")
      .bind<bindings::native_point_light_set_position>("PointLightSetPosition")
      .bind<bindings::native_point_light_get_color>("PointLightGetColor")
      .bind<bindings::native_point_light_set_color>("PointLightSetColor")
      .bind<bindings::native_direction_light_get_direction>("DirectionLightGetDirection")
      .bind<bindings::native_direction_light_set_direction>("DirectionLightSetDirection")
      .bind<bindings::native_direction_light_get_color>("DirectionLightGetColor")
      .bind<bindings::native_direction_light_set_color>("DirectionLightSetColor");

    bindings::binding_context{ dn_host }
      /// Audio
      .bind<bindings::native_audio_play_one_shot>("AudioPlayOneShot")
      .bind<bindings::native_audio_set_bus_volume>("AudioSetBusVolume")
      .bind<bindings::native_audio_get_bus_volume>("AudioGetBusVolume")
      .bind<bindings::native_audio_source_time>("AudioSourceGetTime")
      .bind<bindings::native_audio_source_set_time>("AudioSourceSetTime")
      .bind<bindings::native_audio_source_length>("AudioSourceLength")
      .bind<bindings::native_audio_stop_all>("AudioStopAll")
      .bind<bindings::native_audio_play_one_shot_asset>("AudioPlayOneShotAsset")
      .bind<bindings::native_audio_bus_ignores_time_scale>("AudioBusIgnoresTimeScale")
      .bind<bindings::native_audio_set_bus_ignores_time_scale>("AudioSetBusIgnoresTimeScale")
      .bind<bindings::native_audio_clip_path>("AudioClipPath")
      .bind<bindings::native_audio_clip_apply>("AudioClipApply")
      .bind<bindings::native_audio_clip_read_file>("AudioClipReadFile")
      .bind<bindings::native_audio_clip_take_read>("AudioClipTakeRead")
      .bind<bindings::native_audio_clip_release>("AudioClipRelease")
      .bind<bindings::native_audio_clip_length>("AudioClipLength")
      .bind<bindings::native_animation_length>("AnimationLength")
      .bind<bindings::native_animation_bone_count>("AnimationBoneCount")
      .bind<bindings::native_animation_find_bone>("AnimationFindBone")
      .bind<bindings::native_animation_bone_name>("AnimationBoneName")
      .bind<bindings::native_animation_bone_parent>("AnimationBoneParent")
      .bind<bindings::native_animation_bone_get>("AnimationBoneGet")
      .bind<bindings::native_animation_bone_hold>("AnimationBoneHold")
      .bind<bindings::native_animation_bone_release>("AnimationBoneRelease")
      .bind<bindings::native_animation_clip_path>("AnimationClipPath")
      .bind<bindings::native_animation_clip_apply>("AnimationClipApply")
      .bind<bindings::native_animation_clip_release>("AnimationClipRelease")
      .bind<bindings::native_animation_clip_save>("AnimationClipSave")
      .bind<bindings::native_animation_graph_set>("AnimationGraphSet")
      .bind<bindings::native_animation_graph_value>("AnimationGraphValue")
      .bind<bindings::native_animation_graph_go_to>("AnimationGraphGoTo")
      .bind<bindings::native_animation_graph_state>("AnimationGraphState")
      .bind<bindings::native_animation_graph_progress>("AnimationGraphProgress")
      .bind<bindings::native_animation_graph_in_transition>("AnimationGraphInTransition")
      .bind<bindings::native_animation_graph_get_path>("GetAnimationGraphPath")
      .bind<bindings::native_animation_graph_set_path>("SetAnimationGraphPath");

    bindings::binding_context{ dn_host }
      /// The camera, the window and the game's end
      .bind<bindings::native_camera_main>("CameraMain")
      .bind<bindings::native_camera_set_main>("CameraSetMain")
      .bind<bindings::native_camera_view_size>("CameraViewSize")
      .bind<bindings::native_camera_screen_ray>("CameraScreenRay")
      .bind<bindings::native_camera_world_to_screen>("CameraWorldToScreen")
      .bind<bindings::native_camera_set_target>("CameraSetTarget")
      .bind<bindings::native_camera_target>("CameraTarget")
      .bind<bindings::native_renderer_pipeline_count>("RendererPipelineCount")
      .bind<bindings::native_renderer_pipeline_name>("RendererPipelineName")
      .bind<bindings::native_renderer_pass_count>("RendererPassCount")
      .bind<bindings::native_renderer_pass_name>("RendererPassName")
      .bind<bindings::native_renderer_set_value>("RendererSetValue")
      .bind<bindings::native_renderer_set_whole>("RendererSetWhole")
      .bind<bindings::native_renderer_get_value>("RendererGetValue")
      .bind<bindings::native_renderer_clear_value>("RendererClearValue")
      .bind<bindings::native_renderer_clear_values>("RendererClearValues")
      .bind<bindings::native_window_size>("WindowGetSize")
      .bind<bindings::native_window_set_size>("WindowSetSize")
      .bind<bindings::native_window_fullscreen>("WindowGetFullscreen")
      .bind<bindings::native_window_set_fullscreen>("WindowSetFullscreen")
      .bind<bindings::native_window_title>("WindowGetTitle")
      .bind<bindings::native_window_set_title>("WindowSetTitle")
      .bind<bindings::native_window_has_keyboard>("WindowHasKeyboard")
      .bind<bindings::native_window_in_editor>("WindowInEditor")
      .bind<bindings::native_window_vsync>("WindowGetVSync")
      .bind<bindings::native_window_set_vsync>("WindowSetVSync")
      .bind<bindings::native_window_frame_limit>("WindowGetFrameLimit")
      .bind<bindings::native_window_set_frame_limit>("WindowSetFrameLimit")
      .bind<bindings::native_window_render_scale>("WindowGetRenderScale")
      .bind<bindings::native_window_set_render_scale>("WindowSetRenderScale")
      .bind<bindings::native_window_display_count>("WindowDisplayCount")
      .bind<bindings::native_window_display>("WindowGetDisplay")
      .bind<bindings::native_window_set_display>("WindowSetDisplay")
      .bind<bindings::native_window_display_name>("WindowDisplayName")
      .bind<bindings::native_window_display_mode_count>("WindowDisplayModeCount")
      .bind<bindings::native_window_display_mode>("WindowDisplayMode")
      .bind<bindings::native_window_set_fullscreen_mode>("WindowSetFullscreenMode")
      .bind<bindings::native_application_quit>("ApplicationQuit");

    bindings::binding_context{ dn_host }
      /// What is kept
      .bind<bindings::native_storage_has>("StorageHas")
      .bind<bindings::native_storage_get_int>("StorageGetInt")
      .bind<bindings::native_storage_set_int>("StorageSetInt")
      .bind<bindings::native_storage_get_float>("StorageGetFloat")
      .bind<bindings::native_storage_set_float>("StorageSetFloat")
      .bind<bindings::native_storage_get_bool>("StorageGetBool")
      .bind<bindings::native_storage_set_bool>("StorageSetBool")
      .bind<bindings::native_storage_get_text>("StorageGetText")
      .bind<bindings::native_storage_set_text>("StorageSetText")
      .bind<bindings::native_storage_get_vector>("StorageGetVector")
      .bind<bindings::native_storage_set_vector>("StorageSetVector")
      .bind<bindings::native_storage_remove>("StorageRemove")
      .bind<bindings::native_storage_clear>("StorageClear")
      .bind<bindings::native_storage_save>("StorageSave")
      .bind<bindings::native_storage_save_all>("StorageSaveAll")
      .bind<bindings::native_storage_read_file>("StorageReadFile")
      .bind<bindings::native_storage_write_file>("StorageWriteFile")
      .bind<bindings::native_storage_has_file>("StorageHasFile")
      .bind<bindings::native_storage_delete_file>("StorageDeleteFile")
      .bind<bindings::native_storage_folder>("StorageFolder");

    bindings::binding_context{ dn_host }
      /// Behaviors.
      .bind<bindings::native_behavior_set_runtime>("BehaviorSetRuntime")
      .bind<bindings::native_behavior_add>("BehaviorAdd")
      .bind<bindings::native_behavior_remove>("BehaviorRemove")
      .bind<bindings::native_behavior_set_enabled>("BehaviorSetEnabled")
      .bind<bindings::native_behavior_count>("BehaviorCount")
      .bind<bindings::native_behavior_at>("BehaviorAt")
      .bind<bindings::native_behavior_set_enabled_on>("BehaviorSetEnabledOn")
      .bind<bindings::native_behavior_describe>("BehaviorDescribe")
      .bind<bindings::native_behavior_capture>("BehaviorCapture")
      .bind<bindings::native_behavior_apply>("BehaviorApply")
      .bind<bindings::native_behavior_add_named>("BehaviorAddNamed")
      .bind<bindings::native_behavior_remove_named>("BehaviorRemoveNamed")
      .bind<bindings::native_behavior_language_at>("BehaviorLanguageAt")
      .bind<bindings::native_behavior_notes>("BehaviorNotes")
      .bind<bindings::native_behavior_stamp>("BehaviorStamp")
      .bind<bindings::native_lua_behavior_count>("LuaBehaviorCount")
      .bind<bindings::native_lua_behavior_at>("LuaBehaviorAt")
      .bind<bindings::native_behavior_plain_uses>("BehaviorPlainUses")
      .bind<bindings::native_behavior_write_language>("BehaviorWriteLanguage");

    bindings::validate_binding_points(dn_host);
    /// behaviors can be made from here on
    bindings::attach_behavior_runtime();
  }

  void bind_otherlib_lua_functions(lua_host& lua_host, bool console_host) {
    PROFILE_SECTION("bind_otherlib_lua_functions");
    filepath lua_defs_path = lua_host.retrieve_script_path("global_definitions.lua");
    filepath lua_bridge_path = lua_host.retrieve_script_path("other_bridge.lua");
    if (!std::filesystem::exists(lua_defs_path)) {
      CORE_LOG_ERROR("Lua global definitions script '{}' does not exist.", lua_defs_path.string());
      return;
    }

    if (!std::filesystem::exists(lua_bridge_path)) {
      CORE_LOG_ERROR("Lua bridge script '{}' does not exist.", lua_bridge_path.string());
      return;
    }

    sol::state& lua_state = lua_host.get_lua_state();
    detail::bind_native_types_lua(lua_state);

    lua_state.create_named_table(
      "__other_native",
      "__log", lua_state.create_table_with(),
      "__driver", lua_state.create_table_with(),
      "__environment_console", lua_state.create_table_with(),
      "__events", lua_state.create_table_with(),
      "__native_scene", lua_state.create_table_with(),
      "__scene_interface", lua_state.create_table_with(),
      /// filled when a driver binds: the shims look in it as they are called
      "__components", lua_state.create_table_with(),
      "__component_names", lua_state.create_table_with(),
      "__dotnet_types", lua_state.create_table_with());

    lua_state.create_named_table(
      "__lua_bridge_metadata",
      "__paths", lua_state.create_table_with());

    lua_state["__lua_bridge_metadata"]["__console_host"] = console_host;
    sol::table paths_table = lua_state["__lua_bridge_metadata"]["__paths"];
    paths_table["script_directory"] = lua_host.get_environment_script_directory().string();
    paths_table["global_definitions"] = lua_defs_path.string();
    paths_table["other_bridge"] = lua_bridge_path.string();

    {
      PROFILE_SECTION("bind_otherlib_lua_functions--run-global-definitions");
      CORE_LOG_DEBUG("Loading lua global definitions script '{}'.", lua_defs_path.string());
      lua_state.script_file(lua_defs_path.string());
    }

    sol::table log_table = lua_state["__other_native"]["__log"];
    log_table.set_function("send_log_message", [](spdlog::level::level_enum level, const std::string& message, const std::string& source, int line) {
      other::logger::send_log_guarded(level, 0, std::format(" [Lua] {} @ ({}:{})", message, source, line));
    });

    {
      PROFILE_SECTION("bind_otherlib_lua_functions--run-bridge-script");
      CORE_LOG_DEBUG("Loading lua bridge script '{}'.", lua_bridge_path.string());
      lua_state.script_file(lua_bridge_path.string());
    }
  }

  void do_script_interface_bindings(driver* drv) {
    OTHER_ASSERT(drv != nullptr, "Driver pointer is null in do_script_interface_bindings.");

    detail::set_dotnet_native_driver(drv);
    /// a driver that stopped took them with it, and one may start with no .NET at all
    describe_native_components();
    abi::oe_init_abi(drv);
  }

  void do_script_interface_unbinding() {
    /// the event system outlives the scripts that listen on it
    bindings::release_script_subscriptions();
    abi::oe_cleanup_abi();
  }

  namespace detail {
    template <typename T>
      requires reflected_type<T>
    std::string get_native_type_name() {
      std::string full_name = std::string{ refl::reflect<T>().name };
      size_t last_scope = full_name.rfind("::");
      if (last_scope != std::string::npos) {
        return full_name.substr(last_scope + 2);
      }
      return full_name;
    }

    /// \todo this @p lua_name feels fragile although changing it in the lua code on accident would be immediately obvious so maybe it's fine?
    template <typename T>
      requires reflected_type<T>
    void bind_lua_component(sol::state& lua_state, const std::string_view lua_name) {
      CORE_LOG_DEBUG(" - binding to Lua: '{}'", get_native_type_name<T>());
      sol::usertype<T> lua_usertype = lua_state.new_usertype<T>(lua_name);
      refl::util::for_each(refl::reflect<T>().members, [&](auto member) {
        if constexpr (!refl::descriptor::is_function(member) && refl::descriptor::has_attribute<attr::serializable>(member)) {
          using field_t = std::remove_cvref_t<decltype(member(std::declval<T&>()))>;
          field_t T::* field_ptr = member.pointer;
          std::string name = std::string{ member.name };
          lua_usertype.set(name, field_ptr);
          CORE_LOG_TRACE("   - Bound field '{}' of type [{}]", name, typeid(field_t).name());
        }
      });

      /// ensures bound types are registered in the type database
      reflection_data& _ = type_data_handler<T>::get_reflection_data(T{});
    }

    template <typename T>
      requires reflected_type<T>
    void describe_component(const std::string_view display_name, const glm::vec4& color, bool removable = true) {
      if (abi::oe_get_registry().find_component(FNV(get_native_type_name<T>())) != nullptr) {
        return;
      }

      auto desc = make_component_descriptor<T>(get_native_type_name<T>());
      desc.display_name = display_name;
      desc.removable = removable;
      desc.color = &color;
      /// what it says it needs, by the ids those are registered under
      [&]<typename... Ns>(needs<Ns...>) -> void {
        (desc.needs.push_back(FNV(get_native_type_name<Ns>())), ...);
      }(typename component_needs<T>::needed{});
      if constexpr (requires(scene& in, natural_t object) { component_needs<T>::set_up(in, object); }) {
        desc.set_up_fn = +[](void* in, uint64_t object) -> void {
          component_needs<T>::set_up(*static_cast<scene*>(in), object);
        };
      }
      set_ecs_lifecycle<T>(desc);
      abi::oe_get_registry().register_component(std::move(desc));
    }

    void bind_native_types_lua(sol::state& lua_state) {
      PROFILE_SECTION("bind_native_types_lua");
      lua_state.new_enum(
        "log_level",
        "TRACE", spdlog::level::trace,
        "DEBUG", spdlog::level::debug,
        "INFO", spdlog::level::info,
        "WARN", spdlog::level::warn,
        "ERROR", spdlog::level::err,
        "CRITICAL", spdlog::level::critical);
      lua_state.new_enum(
        "console_message",
        "CONSOLE_NONE", CONSOLE_MESSAGE_NONE,
        "CONSOLE_MESSAGE", CONSOLE_MESSAGE_MESSAGE,
        "CONSOLE_TRACE", CONSOLE_MESSAGE_TRACE,
        "CONSOLE_DEBUG", CONSOLE_MESSAGE_DEBUG,
        "CONSOLE_INFO", CONSOLE_MESSAGE_INFO,
        "CONSOLE_WARN", CONSOLE_MESSAGE_WARN,
        "CONSOLE_ERROR", CONSOLE_MESSAGE_ERROR,
        "CONSOLE_COMMAND", CONSOLE_MESSAGE_COMMAND);
      lua_state.new_enum(
        "driver_state",
        "STOPPED", driver_state::DRIVER_STATE_STOPPED,
        "INITIALIZING", driver_state::DRIVER_STATE_INITIALIZING,
        "RUNNING", driver_state::DRIVER_STATE_RUNNING,
        "PAUSED", driver_state::DRIVER_STATE_PAUSED,
        "SHUTTING_DOWN", driver_state::DRIVER_STATE_SHUTTING_DOWN,
        "NUM_DRIVER_STATES", driver_state::NUM_STATES);
      lua_state.new_enum(
        "driver_event",
        "START", driver_event::DRIVER_EVENT_START,
        "READY", driver_event::DRIVER_EVENT_READY,
        "PAUSE", driver_event::DRIVER_EVENT_PAUSE,
        "RESUME", driver_event::DRIVER_EVENT_RESUME,
        "STOP", driver_event::DRIVER_EVENT_STOP,
        "NUM_DRIVER_EVENTS", driver_event::NUM_EVENTS);

      bind_linear_algebra_types(lua_state);
      bind_rendering_types(lua_state);

      /// bind scene components (and other native types)
      CORE_LOG_DEBUG("Binding native scene components to Lua");
      bind_lua_component<scene_object>(lua_state, "__native_scene_object");
      bind_lua_component<transform>(lua_state, "__native_transform_component");
      bind_lua_component<script_component>(lua_state, "__native_script_component");
      bind_lua_component<render_component>(lua_state, "__native_render_component");
      bind_lua_component<camera_component>(lua_state, "__native_camera_component");
      bind_lua_component<grid_component>(lua_state, "__native_grid_component");
      bind_lua_component<point_light_component>(lua_state, "__native_point_light_component");
      bind_lua_component<direction_light_component>(lua_state, "__native_direction_light_component");
      bind_lua_component<spot_light_component>(lua_state, "__native_spot_light_component");
      bind_lua_component<sky_component>(lua_state, "__native_sky_component");
      bind_lua_component<reflection_probe_component>(lua_state, "__native_reflection_probe_component");
      bind_lua_component<probe_grid_component>(lua_state, "__native_probe_grid_component");
      bind_lua_component<post_effects_component>(lua_state, "__native_post_effects_component");
      bind_lua_component<post_volume_component>(lua_state, "__native_post_volume_component");
      bind_lua_component<fog_component>(lua_state, "__native_fog_component");
      bind_lua_component<animation_component>(lua_state, "__native_animation_component");
      bind_lua_component<audio_source_component>(lua_state, "__native_audio_source_component");
      bind_lua_component<audio_listener_component>(lua_state, "__native_audio_listener_component");
      bind_lua_component<ui_canvas_component>(lua_state, "__native_ui_canvas_component");
      bind_lua_component<ui_rect_component>(lua_state, "__native_ui_rect_component");
      bind_lua_component<ui_image_component>(lua_state, "__native_ui_image_component");
      bind_lua_component<ui_text_component>(lua_state, "__native_ui_text_component");
      bind_lua_component<ui_button_component>(lua_state, "__native_ui_button_component");
    }

    void bind_scene_interface(driver* drv) {
      OTHER_ASSERT(drv != nullptr, "Driver pointer is null in bind_scene_interface.");
    }

    void bind_abi_functions(dotnet_host& dn_host) {
      PROFILE_SECTION("other::bind-abi-functions");

      bindings::binding_context{ dn_host }
        /// Core.
        .bind<bindings::native_oe_fnv_hash>("OeFnvHash");

      bindings::binding_context{ dn_host }
        /// Validation.
        .bind<abi::oe_validate_handle>("OeValidateHandle")
        /// Component management.
        .bind<abi::oe_component_type_count>("OeComponentTypeCount")
        .bind<abi::oe_component_type_at>("OeComponentTypeAt")
        .bind<abi::oe_component_type_color>("OeComponentTypeColor")
        .bind<abi::oe_component_type_native_name>("OeComponentTypeNativeName")
        .bind<abi::oe_has_component>("OeHasComponent")
        .bind<abi::oe_add_component>("OeAddComponent")
        .bind<abi::oe_remove_component>("OeRemoveComponent");

      bindings::binding_context{ dn_host }
        /// Field accessors - Primitives.
        .bind<abi::oe_get_field_bool>("OeGetFieldBool")
        .bind<abi::oe_set_field_bool>("OeSetFieldBool")
        .bind<abi::oe_get_field_i32>("OeGetFieldI32")
        .bind<abi::oe_set_field_i32>("OeSetFieldI32")
        .bind<abi::oe_get_field_u32>("OeGetFieldU32")
        .bind<abi::oe_set_field_u32>("OeSetFieldU32")
        .bind<abi::oe_get_field_i64>("OeGetFieldI64")
        .bind<abi::oe_set_field_i64>("OeSetFieldI64")
        .bind<abi::oe_get_field_u64>("OeGetFieldU64")
        .bind<abi::oe_set_field_u64>("OeSetFieldU64")
        .bind<abi::oe_get_field_f32>("OeGetFieldF32")
        .bind<abi::oe_set_field_f32>("OeSetFieldF32")
        .bind<abi::oe_get_field_f64>("OeGetFieldF64")
        .bind<abi::oe_set_field_f64>("OeSetFieldF64");

      bindings::binding_context{ dn_host }
        /// Field accessors - Math types.
        .bind<abi::oe_get_field_vec2>("OeGetFieldVec2")
        .bind<abi::oe_set_field_vec2>("OeSetFieldVec2")
        .bind<abi::oe_get_field_vec3>("OeGetFieldVec3")
        .bind<abi::oe_set_field_vec3>("OeSetFieldVec3")
        .bind<abi::oe_get_field_vec4>("OeGetFieldVec4")
        .bind<abi::oe_set_field_vec4>("OeSetFieldVec4")
        .bind<abi::oe_get_field_quat>("OeGetFieldQuat")
        .bind<abi::oe_set_field_quat>("OeSetFieldQuat")
        .bind<abi::oe_get_field_mat4>("OeGetFieldMat4")
        .bind<abi::oe_set_field_mat4>("OeSetFieldMat4");

      bindings::binding_context{ dn_host }
        /// Field accessors - String.
        .bind<abi::oe_get_field_string>("OeGetFieldString")
        .bind<abi::oe_set_field_string>("OeSetFieldString");
    }

  }  // namespace detail

  void describe_native_components() {
    PROFILE_SECTION("describe_native_components");
    /// in the order a list of them shows, under the names an inspector uses. every object
    ///  has a transform and its scripts, and keeps them
    namespace tint = ui::colors::scene_object;
    detail::describe_component<transform>("Transform", tint::kComponentTransform, false);
    detail::describe_component<script_component>("Scripts", tint::kComponentScript, false);
    detail::describe_component<render_component>("Graphics Object", tint::kComponentRenderer);
    detail::describe_component<physics_component>("Physics Object", tint::kComponentPhysics);
    detail::describe_component<physics_joint_component>("Physics Joint", tint::kComponentPhysics);
    detail::describe_component<character_controller_component>("Character Controller", tint::kComponentPhysics);
    detail::describe_component<camera_component>("Camera", tint::kComponentCamera);
    detail::describe_component<grid_component>("Grid", tint::kComponentGrid);
    detail::describe_component<point_light_component>("Point Light", tint::kComponentPointLight);
    detail::describe_component<direction_light_component>("Directional Light", tint::kComponentDirectionLight);
    detail::describe_component<spot_light_component>("Spot Light", tint::kComponentPointLight);
    detail::describe_component<sky_component>("Sky", tint::kComponentDirectionLight);
    detail::describe_component<reflection_probe_component>("Reflection Probe", tint::kComponentDirectionLight);
    detail::describe_component<probe_grid_component>("Probe Grid", tint::kComponentDirectionLight);
    detail::describe_component<post_effects_component>("Post Effects", tint::kComponentCamera);
    detail::describe_component<post_volume_component>("Post Volume", tint::kComponentCamera);
    detail::describe_component<fog_component>("Fog", tint::kComponentCamera);
    detail::describe_component<animation_component>("Animation", tint::kComponentAnimation);
    detail::describe_component<audio_source_component>("Audio Source", tint::kComponentAudio);
    detail::describe_component<audio_listener_component>("Audio Listener", tint::kComponentAudio);
    detail::describe_component<network_component>("Network", tint::kComponentCustom);
    detail::describe_component<network_settings_component>("Network Settings", tint::kComponentCustom);
    detail::describe_component<ui_canvas_component>("UI Canvas", tint::kComponentCustom);
    detail::describe_component<ui_rect_component>("UI Rectangle", tint::kComponentCustom);
    detail::describe_component<ui_image_component>("UI Image", tint::kComponentCustom);
    detail::describe_component<ui_text_component>("UI Text", tint::kComponentCustom);
    detail::describe_component<ui_button_component>("UI Button", tint::kComponentCustom);
  }

}  // namespace other