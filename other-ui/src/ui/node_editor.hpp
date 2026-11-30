/**
 * \file ui/node_editor.hpp
 **/
#ifndef OTHER_UI_UI_NODE_EDITOR_HPP
#define OTHER_UI_UI_NODE_EDITOR_HPP

#include <functional>
#include <span>

#include <glm/glm.hpp>

#include "core/fnv.hpp"

#include "theme/node_editor_style.hpp"
#include "ui/node_editor_math.hpp"
#include "ui/node_layout.hpp"

namespace other {

  enum class pin_type {
    INPUT,
    OUTPUT
  };

  struct link_creation_data {
    natural_t from_pin_id;
    natural_t to_pin_id;
  };

  struct pin_drop_data {
    natural_t from_pin_id;
    glm::vec2 drop_position;
  };

  struct node_move {
    natural_t node_id;
    glm::vec2 old_position;
    glm::vec2 new_position;
  };

  constexpr inline natural_t kNoCanvasItem = static_cast<natural_t>(-1);

  /// what a person did on the canvas in one frame, for the caller to answer. the canvas
  ///  draws what it is told there is each frame and changes none of it: a link that is
  ///  asked for is there the next frame only if the caller says so
  struct canvas_events {
    /// a link drawn from an output pin to an input pin that will take it
    ostd::vector<link_creation_data> links_asked;
    /// links to take off: one dragged off its pin, or those selected when Delete was pressed
    ostd::vector<link_creation_data> links_unwanted;
    /// the nodes selected when Delete was pressed
    ostd::vector<natural_t> nodes_unwanted;
    /// nodes that were dragged, once the drag has ended
    ostd::vector<node_move> nodes_moved;
    /// a link drawn from a pin and let go of over empty canvas, in the canvas's own space
    opt<pin_drop_data> pin_dropped;
    /// a node that was double-clicked
    natural_t node_opened = kNoCanvasItem;

    /// a right click that was not a drag: on a node, on a link, or on neither
    bool context_asked = false;
    natural_t context_node = kNoCanvasItem;
    opt<link_creation_data> context_link;
    glm::vec2 context_position = { 0.f, 0.f };

    /// the canvas gave the nodes places of its own: they had none, or it was asked to. not
    ///  a thing to answer, and not counted by any(): for a caller that keeps the places
    bool arranged = false;

    bool any() const {
      return !links_asked.empty() || !links_unwanted.empty() || !nodes_unwanted.empty() || !nodes_moved.empty() || pin_dropped.has_value() || node_opened != kNoCanvasItem || context_asked;
    }
  };

  struct node_canvas_config {
    int32_t link_mouse_button = 0;  //< ImGuiMouseButton_Left
    int32_t pan_mouse_button = 2;   //< ImGuiMouseButton_Middle

    float min_zoom = 0.25f;
    float max_zoom = 2.5f;
    float grid_step = 16.f;

    bool one_link_per_input = true;
    bool allow_self_links = false;
    bool detach_links_from_inputs = true;
    bool snap_to_grid = false;
    bool draw_minimap = false;
    /// a graph none of whose nodes has been given a place is laid out by the canvas, in
    ///  columns along its links, and brought into view; a node that turns up later among
    ///  nodes that have places is put under them
    bool arrange_unplaced = true;
    arrange_options arrangement = {};

    /// asked last, of a link every other rule lets through, output pin first
    std::function<bool(natural_t from_pin, natural_t to_pin)> can_link = nullptr;
  };

  /// why two pins cannot be joined
  enum class link_refusal : uint8_t {
    NONE,
    SAME_PIN,
    /// two inputs, or two outputs
    SAME_DIRECTION,
    SAME_NODE,
    /// the input has a link and takes one
    INPUT_TAKEN,
    REFUSED_BY_CALLER,
  };

  /// one end of a link that is being drawn
  struct link_end {
    natural_t pin = kNoCanvasItem;
    natural_t node = kNoCanvasItem;
    pin_type direction = pin_type::INPUT;
    bool linked = false;
  };

  struct link_check {
    link_refusal refusal = link_refusal::NONE;
    /// the link as it runs, from the output pin to the input pin, whichever was picked up first
    link_creation_data link = { kNoCanvasItem, kNoCanvasItem };
  };

  /// whether a link may join two pins, by the canvas's settings. freed_input is an input
  ///  whose link is the one being moved, so it does not count as taken
  link_check check_link(const link_end& a, const link_end& b, const node_canvas_config& config, natural_t freed_input = kNoCanvasItem);

  class node_editor {
   public:
    struct pin_offset {
      natural_t pin_id = kInvalidId;
      pin_type direction = pin_type::INPUT;
      float row_center_offset_y = 0.f;
    };
    struct node_layout {
      std::string title;
      glm::vec2 position = { 0.f, 0.f };
      glm::vec2 size = { 0.f, 0.f };
      glm::vec2 min_size = { 0.f, 0.f };
      natural_t last_submit_frame = 0;
      float header_height = 0.f;
      /// as the caller gave it this frame
      glm::vec4 header_color = ui::colors::kNodeHeaderColor;
      ostd::vector<pin_offset> pin_offsets;
      /// it was put where it is: by the caller, by a hand, or by the canvas arranging
      bool placed = false;
    };
    node_editor() = default;
    ~node_editor() = default;

    constexpr static natural_t kInvalidId = kNoCanvasItem;

    static constexpr natural_t node_id(const std::string_view title) { return FNV(title); }
    static constexpr natural_t pin_id(natural_t node_id, const std::string_view pin_name, pin_type direction) {
      constexpr natural_t kFnvPrime = 0x100000001B3;
      const natural_t base = (node_id ^ FNV(pin_name)) * kFnvPrime;
      return (base & ~natural_t{ 1 }) | static_cast<natural_t>(direction);  //< direction in bit 0
    }
    static constexpr natural_t link_id(natural_t from_pin, natural_t to_pin) {
      constexpr natural_t kFnvPrime = 0x100000001B3;
      return (from_pin ^ (to_pin * kFnvPrime)) | natural_t{ 1 } << 63;  //< avoid collision of small host ids
    }

    inline glm::vec2 spawn_position() const {
      const natural_t n = layouts.size();
      return view_transform.pan + glm::vec2{
        100.f + 60.f * static_cast<float>(n % 5),
        100.f + 60.f * static_cast<float>(n % 7),
      };
    }

    void begin(const std::string_view title, const glm::vec2& size = glm::vec2(0.f, 0.f));
    void end();

    natural_t begin_node(const std::string_view title, const glm::vec4& header_color = ui::colors::kNodeHeaderColor);
    /// a node known by an id of the caller's, so its title can change and it keeps its place
    natural_t begin_node(natural_t id, const std::string_view title, const glm::vec4& header_color = ui::colors::kNodeHeaderColor);
    void end_node();

    natural_t begin_input_pin(const std::string_view name, const glm::vec4& color = ui::colors::kInputPinColor);
    natural_t begin_output_pin(const std::string_view name, const glm::vec4& color = ui::colors::kOutputPinColor);
    natural_t open_pin(const std::string_view name, pin_type direction, const glm::vec4& color = ui::colors::kInputPinColor);
    void end_pin();

    void link(natural_t from_pin_id, natural_t to_pin_id, const glm::vec4& color = ui::colors::kBasicNodeLinkColor);
    void link(natural_t from_pin_id, natural_t to_pin_id, const link_style& look);
    /// one node comes before another though no link joins them: nothing is drawn, and the
    ///  canvas keeps to it when it arranges the graph. said each frame, as links are
    void order_hint(natural_t earlier_node_id, natural_t later_node_id);

    /// what happened in the frame end() has just closed. it stays until the next begin()
    const canvas_events& events() const { return frame_events; }

    std::span<const natural_t> selected_node_ids() const { return selected_nodes; }
    /// the selected links, each as the two pins it joins
    ostd::vector<link_creation_data> selected_link_pins() const;
    void select_node(natural_t id, bool add = false);
    void select_link(natural_t from_pin_id, natural_t to_pin_id, bool add = false);
    void clear_selection();

    /// where a node is, in the canvas's own space. none for a node the canvas has not been shown
    opt<glm::vec2> node_position(natural_t id) const;
    opt<glm::vec2> node_size(natural_t id) const;
    /// a node that has not been shown yet is put there when it is
    void set_node_position(natural_t id, const glm::vec2& position);
    /// on the screen, as the last frame drew them: for whoever points at one
    opt<canvas_rect> node_rect_on_screen(natural_t id) const;
    opt<glm::vec2> pin_position_on_screen(natural_t pin_id) const;

    const canvas_transform& view() const { return view_transform; }
    void set_view(const glm::vec2& pan, float zoom);
    /// pans and zooms so that every node of the last frame is in view
    void show_everything();
    /// lays the whole graph out afresh when the frame that is open, or the next, ends:
    ///  in columns along its links, a link from the frame before taking no part
    void arrange() { arrange_asked = true; }

    inline canvas_rect node_screen_rect(const node_layout& layout) const {
      return {
        .min = view_transform.to_screen(layout.position),
        .max = view_transform.to_screen(layout.position + layout.size),
      };
    }
    inline canvas_rect canvas_screen_rect() const {
      return {
        .min = view_transform.to_screen(glm::vec2{ 0.f, 0.f }),
        .max = view_transform.to_screen(glm::vec2{ config.grid_step, config.grid_step }) * 100.f,
      };
    }

    node_canvas_config config = {};
    node_canvas_style style = {};

   private:
    struct pin_record {
      natural_t id;
      natural_t node_id;

      float row_center_y = 0.f;
      glm::vec2 dot_screen_position;

      pin_type direction;
      pin_style style;

      bool linked = false;
    };
    struct link_record {
      natural_t id;
      natural_t from_pin, to_pin;
      link_style style;
    };

    enum class canvas_action : uint8_t {
      NONE,
      PANNING,
      DRAGGING_NODES,
      RESIZING_NODE,
      LINKING,
      RELINKING,
      BOX_SELECTING,
    };

    natural_t frame_index = 0;
    bool frame_open = false;
    bool current_node_culled = false;

    natural_t current_node = kInvalidId;
    natural_t current_pin = kInvalidId;

    natural_t hovered_node_id = kInvalidId;
    natural_t active_node_id = kInvalidId;

    natural_t resize_node = kInvalidId;
    glm::vec2 resize_grab_offset = { 0.f, 0.f };
    glm::vec2 resize_old_size = { 0.f, 0.f };

    natural_t hovered_pin_id = kInvalidId;
    natural_t hovered_link_id = kInvalidId;

    /// LINKING and RELINKING: the pin the link is drawn from, and for a link that is being
    ///  moved, the link as it was
    natural_t action_pin = kInvalidId;
    link_creation_data moved_link = { kInvalidId, kInvalidId };
    /// a link that was asked for, drawn for the frames it takes the caller to say it is there
    link_creation_data awaited_link = { kInvalidId, kInvalidId };
    uint8_t awaited_frames = 0;

    /// BOX_SELECTING: where the box began, in the canvas's own space
    glm::vec2 box_origin = { 0.f, 0.f };
    /// how far the pointer has gone since the press that began the action, on the screen
    float press_travel = 0.f;
    bool press_added_to_selection = false;
    bool press_on_selected_node = false;

    glm::vec2 canvas_size = { 0.f, 0.f };
    canvas_events frame_events = {};
    bool arrange_asked = false;
    ostd::vector<arranged_edge> order_hints;
    /// places given to nodes that have not been shown yet
    ostd::unordered_map<natural_t, glm::vec2> places_given;

    float node_required_width = 0.f;
    float node_content_bottom = 0.f;

    canvas_transform view_transform = {};
    canvas_action action = canvas_action::NONE;

    ostd::vector<natural_t> node_submission_order;
    ostd::vector<natural_t> node_draw_order;
    ostd::vector<natural_t> selected_nodes;
    ostd::vector<natural_t> selected_links;

    ostd::vector<node_move> pending_moves;
    ostd::vector<node_move> moves_completed;

    ostd::vector<pin_record> pins;
    ostd::vector<link_record> links;
    ostd::unordered_map<natural_t, natural_t> pin_lookup;

    ostd::unordered_map<natural_t, node_layout> layouts;
    ostd::unordered_map<natural_t, natural_t> submitted_nodes;

    ImDrawList* draw_list = nullptr;
    // 0 = grid + links, 1 = nodes
    ImDrawListSplitter* splitter = nullptr;

    inline bool contains_id(const std::span<const natural_t> ids, natural_t id) {
      return std::ranges::find(ids, id) != ids.end();
    }

    void sort_nodes_for_drawing();

    void refresh_pin_dot_positions(natural_t node_id);

    float distance_to_link(const link_record& rec, const glm::vec2& point, float max_distance) const;

    void draw_grid();

    void draw_nodes();
    void draw_pins();
    void draw_links();

    /// the two points a link's curve is pulled towards between its ends
    std::pair<glm::vec2, glm::vec2> link_controls(const glm::vec2& from, const glm::vec2& to, const link_style& look) const;
    void draw_link_curve(const glm::vec2& from, const glm::vec2& to, const link_style& look, const glm::vec4& color, float thickness) const;
    /// gives places to nodes that have none, or to all of them when it was asked to
    void arrange_nodes_now();
    void draw_pending_link(const glm::vec2& mouse_pos);
    void draw_selection_box(const glm::vec2& mouse_pos);

    const link_record* find_link(natural_t id) const;
    link_end end_of(natural_t pin_id) const;
    /// ends a link that was being drawn, with the pointer where it is
    void finish_link(const glm::vec2& mouse_pos);

    void update_hover(const glm::vec2& mouse_pos, bool canvas_hovered);
    void process_interactions();
  };

}  // namespace other

#endif  // OTHER_UI_UI_NODE_EDITOR_HPP