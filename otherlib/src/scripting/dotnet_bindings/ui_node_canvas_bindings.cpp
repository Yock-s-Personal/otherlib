/**
 * \file scripting/dotnet_bindings/ui_node_canvas_bindings.cpp
 **/
#include "scripting/dotnet_bindings/ui_node_canvas_bindings.hpp"

#include <string_view>

#include "driver/driver.hpp"
#include "scripting/dotnet_bindings/driver_bindings.hpp"
#include "theme/colors.hpp"
#include "ui/driver_ui.hpp"
#include "ui/node_editor.hpp"

namespace other {
  namespace bindings {
    namespace {

      /// null where there is no UI to keep a canvas: every call then does nothing
      node_editor* canvas_of(natural_t id) {
        driver* native_driver = detail::get_dotnet_native_driver_unchecked();
        driver_ui* ui = native_driver != nullptr ? native_driver->find_ui() : nullptr;
        return ui != nullptr ? &ui->node_canvas(id) : nullptr;
      }

      std::string_view text_of(const char* text) {
        return text != nullptr ? std::string_view{ text } : std::string_view{};
      }

      std::span<const link_creation_data> links_of(const canvas_events& events, int32_t list) {
        return list == kCanvasLinksAsked ? std::span<const link_creation_data>{ events.links_asked } : std::span<const link_creation_data>{ events.links_unwanted };
      }

    }  // namespace

    natural_t native_ui_canvas_pin_id(natural_t node, const char* name, int32_t direction) {
      return node_editor::pin_id(node, text_of(name), direction == 0 ? pin_type::INPUT : pin_type::OUTPUT);
    }

    void native_ui_canvas_begin(natural_t canvas, const char* title, float width, float height) {
      if (node_editor* editor = canvas_of(canvas); editor != nullptr) {
        editor->begin(text_of(title), { width, height });
      }
    }

    void native_ui_canvas_end(natural_t canvas) {
      if (node_editor* editor = canvas_of(canvas); editor != nullptr) {
        editor->end();
      }
    }

    void native_ui_canvas_begin_node(natural_t canvas, natural_t node, const char* title, uint32_t header_color) {
      if (node_editor* editor = canvas_of(canvas); editor != nullptr) {
        editor->begin_node(node, text_of(title), header_color != 0 ? ui::colors::hex_col_to_rgba(header_color) : editor->style.node_header);
      }
    }

    void native_ui_canvas_end_node(natural_t canvas) {
      if (node_editor* editor = canvas_of(canvas); editor != nullptr) {
        editor->end_node();
      }
    }

    natural_t native_ui_canvas_begin_pin(natural_t canvas, const char* name, int32_t direction, uint32_t color) {
      node_editor* editor = canvas_of(canvas);
      if (editor == nullptr) {
        return kNoCanvasItem;
      }
      const pin_type type = direction == 0 ? pin_type::INPUT : pin_type::OUTPUT;
      const glm::vec4 own = type == pin_type::INPUT ? ui::colors::kInputPinColor : ui::colors::kOutputPinColor;
      return editor->open_pin(text_of(name), type, color != 0 ? ui::colors::hex_col_to_rgba(color) : own);
    }

    void native_ui_canvas_end_pin(natural_t canvas) {
      if (node_editor* editor = canvas_of(canvas); editor != nullptr) {
        editor->end_pin();
      }
    }

    void native_ui_canvas_link(natural_t canvas, natural_t from_pin, natural_t to_pin, uint32_t color, int32_t look) {
      node_editor* editor = canvas_of(canvas);
      if (editor == nullptr) {
        return;
      }
      link_style style = editor->style.default_link_style;
      if (color != 0) {
        style.color = ui::colors::hex_col_to_rgba(color);
      }
      style.dashed = (look & kCanvasLinkDashed) != 0;
      style.arrow_head = (look & kCanvasLinkArrow) != 0;
      style.feedback = (look & kCanvasLinkFromLastFrame) != 0;
      editor->link(from_pin, to_pin, style);
    }

    void native_ui_canvas_order_hint(natural_t canvas, natural_t earlier_node, natural_t later_node) {
      if (node_editor* editor = canvas_of(canvas); editor != nullptr) {
        editor->order_hint(earlier_node, later_node);
      }
    }

    int32_t native_ui_canvas_event_count(natural_t canvas, int32_t list) {
      const node_editor* editor = canvas_of(canvas);
      if (editor == nullptr) {
        return 0;
      }
      const canvas_events& events = editor->events();
      switch (list) {
        case kCanvasLinksAsked: return static_cast<int32_t>(events.links_asked.size());
        case kCanvasLinksUnwanted: return static_cast<int32_t>(events.links_unwanted.size());
        case kCanvasNodesUnwanted: return static_cast<int32_t>(events.nodes_unwanted.size());
        case kCanvasNodesMoved: return static_cast<int32_t>(events.nodes_moved.size());
        default: return 0;
      }
    }

    void native_ui_canvas_event_link(natural_t canvas, int32_t list, int32_t index, natural_t* out_from_pin, natural_t* out_to_pin) {
      const node_editor* editor = canvas_of(canvas);
      if (editor == nullptr || out_from_pin == nullptr || out_to_pin == nullptr) {
        return;
      }
      const std::span<const link_creation_data> links = links_of(editor->events(), list);
      if (index < 0 || static_cast<size_t>(index) >= links.size()) {
        return;
      }
      *out_from_pin = links[index].from_pin_id;
      *out_to_pin = links[index].to_pin_id;
    }

    natural_t native_ui_canvas_unwanted_node(natural_t canvas, int32_t index) {
      const node_editor* editor = canvas_of(canvas);
      if (editor == nullptr || index < 0 || static_cast<size_t>(index) >= editor->events().nodes_unwanted.size()) {
        return kNoCanvasItem;
      }
      return editor->events().nodes_unwanted[index];
    }

    natural_t native_ui_canvas_moved_node(natural_t canvas, int32_t index, float* out_places) {
      const node_editor* editor = canvas_of(canvas);
      if (editor == nullptr || out_places == nullptr || index < 0 || static_cast<size_t>(index) >= editor->events().nodes_moved.size()) {
        return kNoCanvasItem;
      }
      const node_move& moved = editor->events().nodes_moved[index];
      out_places[0] = moved.old_position.x;
      out_places[1] = moved.old_position.y;
      out_places[2] = moved.new_position.x;
      out_places[3] = moved.new_position.y;
      return moved.node_id;
    }

    nbool32 native_ui_canvas_pin_dropped(natural_t canvas, natural_t* out_pin, float* out_x, float* out_y) {
      const node_editor* editor = canvas_of(canvas);
      if (editor == nullptr || out_pin == nullptr || out_x == nullptr || out_y == nullptr || !editor->events().pin_dropped.has_value()) {
        return false;
      }
      *out_pin = editor->events().pin_dropped->from_pin_id;
      *out_x = editor->events().pin_dropped->drop_position.x;
      *out_y = editor->events().pin_dropped->drop_position.y;
      return true;
    }

    nbool32 native_ui_canvas_node_opened(natural_t canvas, natural_t* out_node) {
      const node_editor* editor = canvas_of(canvas);
      if (editor == nullptr || out_node == nullptr || editor->events().node_opened == kNoCanvasItem) {
        return false;
      }
      *out_node = editor->events().node_opened;
      return true;
    }

    nbool32 native_ui_canvas_context(natural_t canvas, int32_t* out_on, natural_t* out_node, natural_t* out_from_pin, natural_t* out_to_pin, float* out_x, float* out_y) {
      const node_editor* editor = canvas_of(canvas);
      const bool can_answer = out_on != nullptr && out_node != nullptr && out_from_pin != nullptr && out_to_pin != nullptr && out_x != nullptr && out_y != nullptr;
      if (editor == nullptr || !can_answer || !editor->events().context_asked) {
        return false;
      }
      const canvas_events& events = editor->events();
      *out_on = events.context_node != kNoCanvasItem ? 1 : (events.context_link.has_value() ? 2 : 0);
      *out_node = events.context_node;
      *out_from_pin = events.context_link.has_value() ? events.context_link->from_pin_id : kNoCanvasItem;
      *out_to_pin = events.context_link.has_value() ? events.context_link->to_pin_id : kNoCanvasItem;
      *out_x = events.context_position.x;
      *out_y = events.context_position.y;
      return true;
    }

    nbool32 native_ui_canvas_arranged(natural_t canvas) {
      const node_editor* editor = canvas_of(canvas);
      return editor != nullptr && editor->events().arranged;
    }

    int32_t native_ui_canvas_selected_node_count(natural_t canvas) {
      const node_editor* editor = canvas_of(canvas);
      return editor != nullptr ? static_cast<int32_t>(editor->selected_node_ids().size()) : 0;
    }

    natural_t native_ui_canvas_selected_node(natural_t canvas, int32_t index) {
      const node_editor* editor = canvas_of(canvas);
      if (editor == nullptr || index < 0 || static_cast<size_t>(index) >= editor->selected_node_ids().size()) {
        return kNoCanvasItem;
      }
      return editor->selected_node_ids()[index];
    }

    int32_t native_ui_canvas_selected_link_count(natural_t canvas) {
      const node_editor* editor = canvas_of(canvas);
      return editor != nullptr ? static_cast<int32_t>(editor->selected_link_pins().size()) : 0;
    }

    void native_ui_canvas_selected_link(natural_t canvas, int32_t index, natural_t* out_from_pin, natural_t* out_to_pin) {
      const node_editor* editor = canvas_of(canvas);
      if (editor == nullptr || out_from_pin == nullptr || out_to_pin == nullptr) {
        return;
      }
      const ostd::vector<link_creation_data> selected = editor->selected_link_pins();
      if (index < 0 || static_cast<size_t>(index) >= selected.size()) {
        return;
      }
      *out_from_pin = selected[index].from_pin_id;
      *out_to_pin = selected[index].to_pin_id;
    }

    void native_ui_canvas_select_node(natural_t canvas, natural_t node, nbool32 add) {
      if (node_editor* editor = canvas_of(canvas); editor != nullptr) {
        editor->select_node(node, add);
      }
    }

    void native_ui_canvas_select_link(natural_t canvas, natural_t from_pin, natural_t to_pin, nbool32 add) {
      if (node_editor* editor = canvas_of(canvas); editor != nullptr) {
        editor->select_link(from_pin, to_pin, add);
      }
    }

    void native_ui_canvas_clear_selection(natural_t canvas) {
      if (node_editor* editor = canvas_of(canvas); editor != nullptr) {
        editor->clear_selection();
      }
    }

    nbool32 native_ui_canvas_node_position(natural_t canvas, natural_t node, float* out_x, float* out_y) {
      const node_editor* editor = canvas_of(canvas);
      const opt<glm::vec2> place = editor != nullptr ? editor->node_position(node) : std::nullopt;
      if (!place.has_value() || out_x == nullptr || out_y == nullptr) {
        return false;
      }
      *out_x = place->x;
      *out_y = place->y;
      return true;
    }

    nbool32 native_ui_canvas_node_size(natural_t canvas, natural_t node, float* out_width, float* out_height) {
      const node_editor* editor = canvas_of(canvas);
      const opt<glm::vec2> size = editor != nullptr ? editor->node_size(node) : std::nullopt;
      if (!size.has_value() || out_width == nullptr || out_height == nullptr) {
        return false;
      }
      *out_width = size->x;
      *out_height = size->y;
      return true;
    }

    void native_ui_canvas_set_node_position(natural_t canvas, natural_t node, float x, float y) {
      if (node_editor* editor = canvas_of(canvas); editor != nullptr) {
        editor->set_node_position(node, { x, y });
      }
    }

    nbool32 native_ui_canvas_node_rect(natural_t canvas, natural_t node, float* out_rect) {
      const node_editor* editor = canvas_of(canvas);
      const opt<canvas_rect> rect = editor != nullptr ? editor->node_rect_on_screen(node) : std::nullopt;
      if (!rect.has_value() || out_rect == nullptr) {
        return false;
      }
      out_rect[0] = rect->min.x;
      out_rect[1] = rect->min.y;
      out_rect[2] = rect->max.x;
      out_rect[3] = rect->max.y;
      return true;
    }

    nbool32 native_ui_canvas_pin_position(natural_t canvas, natural_t pin, float* out_x, float* out_y) {
      const node_editor* editor = canvas_of(canvas);
      const opt<glm::vec2> at = editor != nullptr ? editor->pin_position_on_screen(pin) : std::nullopt;
      if (!at.has_value() || out_x == nullptr || out_y == nullptr) {
        return false;
      }
      *out_x = at->x;
      *out_y = at->y;
      return true;
    }

    void native_ui_canvas_get_view(natural_t canvas, float* out_pan_x, float* out_pan_y, float* out_zoom) {
      const node_editor* editor = canvas_of(canvas);
      if (editor == nullptr || out_pan_x == nullptr || out_pan_y == nullptr || out_zoom == nullptr) {
        return;
      }
      *out_pan_x = editor->view().pan.x;
      *out_pan_y = editor->view().pan.y;
      *out_zoom = editor->view().zoom;
    }

    void native_ui_canvas_set_view(natural_t canvas, float pan_x, float pan_y, float zoom) {
      if (node_editor* editor = canvas_of(canvas); editor != nullptr) {
        editor->set_view({ pan_x, pan_y }, zoom);
      }
    }

    void native_ui_canvas_show_everything(natural_t canvas) {
      if (node_editor* editor = canvas_of(canvas); editor != nullptr) {
        editor->show_everything();
      }
    }

    void native_ui_canvas_arrange(natural_t canvas) {
      if (node_editor* editor = canvas_of(canvas); editor != nullptr) {
        editor->arrange();
      }
    }

    void native_ui_canvas_set_option(natural_t canvas, int32_t option, nbool32 on) {
      node_editor* editor = canvas_of(canvas);
      if (editor == nullptr) {
        return;
      }
      switch (option) {
        case kCanvasOneLinkPerInput: editor->config.one_link_per_input = on; break;
        case kCanvasAllowSelfLinks: editor->config.allow_self_links = on; break;
        case kCanvasDetachLinksFromInputs: editor->config.detach_links_from_inputs = on; break;
        case kCanvasSnapToGrid: editor->config.snap_to_grid = on; break;
        case kCanvasArrangeUnplaced: editor->config.arrange_unplaced = on; break;
        default: break;
      }
    }

  }  // namespace bindings
}  // namespace other
