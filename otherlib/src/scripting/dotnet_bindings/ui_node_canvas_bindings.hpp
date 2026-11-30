/**
 * \file scripting/dotnet_bindings/ui_node_canvas_bindings.hpp
 * the node canvas for a window written in C#. a canvas is known by a number of the
 * caller's and is kept by the driver's UI, so its view and its nodes' places outlive the
 * scripts being built again. a colour is ImGui's packed one, 0 for the canvas's own
 **/
#ifndef OTHERLIB_SCRIPTING_DOTNET_BINDINGS_UI_NODE_CANVAS_BINDINGS_HPP
#define OTHERLIB_SCRIPTING_DOTNET_BINDINGS_UI_NODE_CANVAS_BINDINGS_HPP

#include "core/defines.hpp"

#include "dotnet/types.hpp"

namespace other {
  namespace bindings {

    /// how a link is drawn, as bits: C#'s LinkLook
    constexpr inline int32_t kCanvasLinkDashed = 1 << 0;
    constexpr inline int32_t kCanvasLinkArrow = 1 << 1;
    /// it carries what its node made the frame before, and takes no part in the arrangement
    constexpr inline int32_t kCanvasLinkFromLastFrame = 1 << 2;

    /// the lists of what happened in a frame, by number: C#'s reading of them in End
    constexpr inline int32_t kCanvasLinksAsked = 0;
    constexpr inline int32_t kCanvasLinksUnwanted = 1;
    constexpr inline int32_t kCanvasNodesUnwanted = 2;
    constexpr inline int32_t kCanvasNodesMoved = 3;

    /// a canvas's settings, by number: C#'s CanvasOption
    constexpr inline int32_t kCanvasOneLinkPerInput = 0;
    constexpr inline int32_t kCanvasAllowSelfLinks = 1;
    constexpr inline int32_t kCanvasDetachLinksFromInputs = 2;
    constexpr inline int32_t kCanvasSnapToGrid = 3;
    constexpr inline int32_t kCanvasArrangeUnplaced = 4;

    /// the id a pin of that name has on that node: 0 is an input, 1 an output
    natural_t native_ui_canvas_pin_id(natural_t node, const char* name, int32_t direction);

    void native_ui_canvas_begin(natural_t canvas, const char* title, float width, float height);
    void native_ui_canvas_end(natural_t canvas);
    void native_ui_canvas_begin_node(natural_t canvas, natural_t node, const char* title, uint32_t header_color);
    void native_ui_canvas_end_node(natural_t canvas);
    natural_t native_ui_canvas_begin_pin(natural_t canvas, const char* name, int32_t direction, uint32_t color);
    void native_ui_canvas_end_pin(natural_t canvas);
    void native_ui_canvas_link(natural_t canvas, natural_t from_pin, natural_t to_pin, uint32_t color, int32_t look);
    void native_ui_canvas_order_hint(natural_t canvas, natural_t earlier_node, natural_t later_node);

    /// what happened in the frame that was just ended
    int32_t native_ui_canvas_event_count(natural_t canvas, int32_t list);
    /// one of the links asked for, or of the links not wanted
    void native_ui_canvas_event_link(natural_t canvas, int32_t list, int32_t index, natural_t* out_from_pin, natural_t* out_to_pin);
    natural_t native_ui_canvas_unwanted_node(natural_t canvas, int32_t index);
    /// out_places: where it was and where it is, four numbers
    natural_t native_ui_canvas_moved_node(natural_t canvas, int32_t index, float* out_places);
    nbool32 native_ui_canvas_pin_dropped(natural_t canvas, natural_t* out_pin, float* out_x, float* out_y);
    /// false when no node was double-clicked
    nbool32 native_ui_canvas_node_opened(natural_t canvas, natural_t* out_node);
    /// a right click that was not a drag. out_on: 0 on nothing, 1 on a node, 2 on a link
    nbool32 native_ui_canvas_context(natural_t canvas, int32_t* out_on, natural_t* out_node, natural_t* out_from_pin, natural_t* out_to_pin, float* out_x, float* out_y);
    nbool32 native_ui_canvas_arranged(natural_t canvas);

    int32_t native_ui_canvas_selected_node_count(natural_t canvas);
    natural_t native_ui_canvas_selected_node(natural_t canvas, int32_t index);
    int32_t native_ui_canvas_selected_link_count(natural_t canvas);
    void native_ui_canvas_selected_link(natural_t canvas, int32_t index, natural_t* out_from_pin, natural_t* out_to_pin);
    void native_ui_canvas_select_node(natural_t canvas, natural_t node, nbool32 add);
    void native_ui_canvas_select_link(natural_t canvas, natural_t from_pin, natural_t to_pin, nbool32 add);
    void native_ui_canvas_clear_selection(natural_t canvas);

    /// false for a node the canvas has not been shown and has been given no place
    nbool32 native_ui_canvas_node_position(natural_t canvas, natural_t node, float* out_x, float* out_y);
    nbool32 native_ui_canvas_node_size(natural_t canvas, natural_t node, float* out_width, float* out_height);
    void native_ui_canvas_set_node_position(natural_t canvas, natural_t node, float x, float y);
    /// out_rect: its corners on the screen as the last frame drew it, four numbers
    nbool32 native_ui_canvas_node_rect(natural_t canvas, natural_t node, float* out_rect);
    nbool32 native_ui_canvas_pin_position(natural_t canvas, natural_t pin, float* out_x, float* out_y);

    void native_ui_canvas_get_view(natural_t canvas, float* out_pan_x, float* out_pan_y, float* out_zoom);
    void native_ui_canvas_set_view(natural_t canvas, float pan_x, float pan_y, float zoom);
    void native_ui_canvas_show_everything(natural_t canvas);
    void native_ui_canvas_arrange(natural_t canvas);
    void native_ui_canvas_set_option(natural_t canvas, int32_t option, nbool32 on);

  }  // namespace bindings
}  // namespace other

#endif  // OTHERLIB_SCRIPTING_DOTNET_BINDINGS_UI_NODE_CANVAS_BINDINGS_HPP
