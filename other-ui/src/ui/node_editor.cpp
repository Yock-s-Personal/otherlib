/**
 * \file ui/node_editor.cpp
 **/
#include "ui/node_editor.hpp"

#include <set>

#include <imgui/imgui.h>

#include "core/enum_formatter.hpp"
#include "core/logger.hpp"
#include "core/profiler.hpp"

#include "theme/colors.hpp"
#include "ui/node_editor_math.hpp"

namespace other {

  void node_editor::begin(const std::string_view title, const glm::vec2& size) {
    OTHER_ASSERT(!frame_open, "node_editor::begin('{}') called twice without end", title);
    PROFILE_SECTION("node_editor::begin");

    frame_open = true;
    ++frame_index;

    submitted_nodes.clear();
    node_submission_order.clear();
    pins.clear();
    pin_lookup.clear();
    links.clear();
    moves_completed.clear();
    order_hints.clear();
    frame_events = {};

    ImGui::PushStyleColor(ImGuiCol_ChildBg, ui::colors::rgba_to_imvec4(style.background));
    ImGui::BeginChild(std::format("##node_editor_{}", title).c_str(), { size.x, size.y },
                      ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

    const ImVec2 origin = ImGui::GetCursorScreenPos();
    view_transform.window_origin = { origin.x, origin.y };
    const ImVec2 room = ImGui::GetContentRegionAvail();
    canvas_size = { room.x, room.y };

    const float z = view_transform.zoom;
    ImGui::SetWindowFontScale(z);

    const ImGuiStyle& s = ImGui::GetStyle();
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, { s.FramePadding.x * z, s.FramePadding.y * z });
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, { s.ItemSpacing.x * z, s.ItemSpacing.y * z });
    ImGui::PushStyleVar(ImGuiStyleVar_ItemInnerSpacing, { s.ItemInnerSpacing.x * z, s.ItemInnerSpacing.y * z });
    ImGui::PushStyleVar(ImGuiStyleVar_IndentSpacing, s.IndentSpacing * z);

    draw_list = ImGui::GetWindowDrawList();
    splitter = &draw_list->_Splitter;
    splitter->Split(draw_list, 2);
    splitter->SetCurrentChannel(draw_list, 0);

    draw_grid();
    splitter->SetCurrentChannel(draw_list, 1);
  }

  void node_editor::end() {
    OTHER_ASSERT(current_node == kInvalidId, "node_editor::end() called while inside node {}", current_node);
    OTHER_ASSERT(frame_open, "node_editor::end() called without begin");
    OTHER_ASSERT(draw_list != nullptr, "node_editor::end() ImGui::GetWindowDrawList() returned null");
    OTHER_ASSERT(splitter != nullptr, "node_editor::end() splitter is null");
    PROFILE_SECTION("node_editor::end");

    splitter->SetCurrentChannel(draw_list, 0);
    process_interactions();
    draw_nodes();
    draw_pins();
    draw_links();

    const ImGuiIO& io = ImGui::GetIO();
    if (action == canvas_action::LINKING || action == canvas_action::RELINKING) {
      draw_pending_link({ io.MousePos.x, io.MousePos.y });
    } else if (action == canvas_action::BOX_SELECTING) {
      splitter->SetCurrentChannel(draw_list, 1);
      draw_selection_box({ io.MousePos.x, io.MousePos.y });
    }
    splitter->Merge(draw_list);

    std::erase_if(selected_nodes, [this](natural_t id) { return !submitted_nodes.contains(id); });
    std::erase_if(selected_links, [this](natural_t id) { return find_link(id) == nullptr; });
    if (awaited_frames > 0) {
      --awaited_frames;
    }
    arrange_nodes_now();

    ImGui::PopStyleVar(4);
    ImGui::SetWindowFontScale(1.f);
    ImGui::EndChild();
    ImGui::PopStyleColor();
    frame_open = false;

    draw_list = nullptr;
    splitter = nullptr;
  }

  natural_t node_editor::begin_node(const std::string_view title, const glm::vec4& header_color) {
    return begin_node(node_id(title), title, header_color);
  }

  natural_t node_editor::begin_node(natural_t nid, const std::string_view title, const glm::vec4& header_color) {
    OTHER_ASSERT(frame_open, "begin_node('{}') called outside node_editor::begin/end", title);
    OTHER_ASSERT(current_node == kInvalidId, "begin_node('{}') called inside node {}", title, current_node);
    OTHER_ASSERT(draw_list != nullptr, "begin_node called outside of begin/end");
    OTHER_ASSERT(splitter != nullptr, "begin_node called outside of begin/end");
    OTHER_ASSERT(!submitted_nodes.contains(nid), "node '{}' submitted twice this frame - a node's id (its title, when it is given none) must be unique per canvas", title);

    current_node = nid;
    submitted_nodes.emplace(nid, node_submission_order.size());
    node_submission_order.push_back(nid);

    const float title_w = ImGui::CalcTextSize(title.data(), title.data() + title.size()).x;
    const float node_w = title_w + 2.f * (0.75f * style.node_padding);

    auto [itr, inserted] = layouts.try_emplace(nid);
    if (inserted) {
      const auto given = places_given.find(nid);
      itr->second.position = given != places_given.end() ? given->second : spawn_position();
      itr->second.size = { node_w, node_w * 0.6f };
      itr->second.placed = given != places_given.end();
      if (given != places_given.end()) {
        places_given.erase(given);
      }
    }
    /// each frame: a node with an id of its own may be renamed
    itr->second.title = std::string{ title };
    itr->second.header_color = header_color;

    const float zoom = view_transform.zoom;
    const float pad = style.node_padding * zoom;
    const float header_h = ImGui::GetFrameHeight();

    node_layout& layout = itr->second;
    layout.last_submit_frame = frame_index;
    layout.pin_offsets.clear();
    layout.min_size = { node_w, header_h + 2.f * pad };
    layout.header_height = header_h;

    const glm::vec2 rect_min = view_transform.to_screen(layout.position);

    ImGui::PushID(title.data(), title.data() + title.size());

    node_required_width = title_w / zoom + 2.f * style.node_padding;
    node_content_bottom = rect_min.y + header_h + pad;

    ImGui::SetCursorScreenPos(ImVec2{ rect_min.x + pad, rect_min.y + header_h + pad });
    ImGui::BeginGroup();
    return nid;
  }

  void node_editor::end_node() {
    OTHER_ASSERT(current_node != kInvalidId, "end_node without begin_node");
    OTHER_ASSERT(draw_list != nullptr, "end_node called outside of begin/end");
    OTHER_ASSERT(splitter != nullptr, "end_node called outside of begin/end");
    ImGui::EndGroup();

    const float zoom = view_transform.zoom;

    node_layout& layout = layouts.at(current_node);
    const glm::vec2 rect_min = view_transform.to_screen(layout.position);

    node_content_bottom = glm::max(node_content_bottom, ImGui::GetItemRectMax().y);
    layout.min_size = { node_required_width, (node_content_bottom - rect_min.y) / zoom + style.node_padding };
    layout.size = glm::max(layout.size, layout.min_size);

    refresh_pin_dot_positions(current_node);

    ImGui::PopID();
    current_node = kInvalidId;
  }

  natural_t node_editor::begin_input_pin(const std::string_view name, const glm::vec4& color) {
    return open_pin(name, pin_type::INPUT, color);
  }

  natural_t node_editor::begin_output_pin(const std::string_view name, const glm::vec4& color) {
    return open_pin(name, pin_type::OUTPUT, color);
  }

  natural_t node_editor::open_pin(const std::string_view name, pin_type direction, const glm::vec4& color) {
    OTHER_ASSERT(current_node != kInvalidId, "pin '{}' declared outside a node", name);
    OTHER_ASSERT(current_pin == kInvalidId, "pin '{}' declared inside pin {}", name, current_pin);

    const natural_t pid = pin_id(current_node, name, direction);
    OTHER_ASSERT(!pin_lookup.contains(pid), "pin '{}' submitted twice on node {}. pin names must be unique per node", name, current_node);

    current_pin = pid;
    pin_record& rec = pins.emplace_back();
    rec.id = pid;
    rec.node_id = current_node;
    rec.direction = direction;
    rec.style.color = color;
    pin_lookup.emplace(pid, pins.size() - 1);

    const float zoom = view_transform.zoom;
    const node_layout& layout = layouts.at(current_node);
    const glm::vec2 node_min = view_transform.to_screen(layout.position);

    const float inset = (style.pin_radius + style.pin_label_gap) * zoom;
    const float row_top = ImGui::GetCursorScreenPos().y;

    float label_x = node_min.x + inset;
    if (direction == pin_type::OUTPUT) {
      const glm::vec2 label_size = { ImGui::CalcTextSize(name.data(), name.data() + name.size()).x, 0.f };
      label_x = node_min.x + layout.size.x * zoom - inset - label_size.x;
    }

    ImGui::SetCursorScreenPos(ImVec2{ label_x, row_top });
    ImGui::BeginGroup();
    ImGui::TextUnformatted(name.data(), name.data() + name.size());
    return pid;
  }

  void node_editor::end_pin() {
    OTHER_ASSERT(current_pin != kInvalidId, "end_pin without begin pin");
    ImGui::EndGroup();
    const float zoom = view_transform.zoom;
    pin_record& rec = pins[pin_lookup.at(current_pin)];
    node_layout& layout = layouts.at(rec.node_id);
    const glm::vec2 node_min = view_transform.to_screen(layout.position);

    const ImVec2 group_min = ImGui::GetItemRectMin();
    const ImVec2 group_max = ImGui::GetItemRectMax();

    const float row_h = glm::max(group_max.y - group_min.y, style.pin_spacing * zoom);

    rec.row_center_y = (group_min.y + 0.5f * row_h - node_min.y) / zoom;
    layout.pin_offsets.push_back(pin_offset{
      .pin_id = rec.id,
      .direction = rec.direction,
      .row_center_offset_y = rec.row_center_y,
    });

    const float row_w = (group_max.x - group_min.x) / zoom + style.pin_radius + style.pin_label_gap + style.node_padding;
    node_required_width = glm::max(node_required_width, row_w);
    node_content_bottom = glm::max(node_content_bottom, group_min.y + row_h);

    ImGui::SetCursorScreenPos(ImVec2{ node_min.x + style.node_padding * zoom, group_min.y + row_h + ImGui::GetStyle().ItemSpacing.y });
    current_pin = kInvalidId;
  }

  void node_editor::link(natural_t from_pin_id, natural_t to_pin_id, const glm::vec4& color) {
    link_style look = style.default_link_style;
    look.color = color;
    link(from_pin_id, to_pin_id, look);
  }

  void node_editor::link(natural_t from_pin_id, natural_t to_pin_id, const link_style& look) {
    natural_t lid = link_id(from_pin_id, to_pin_id);

    OTHER_ASSERT(frame_open && current_node == kInvalidId, "link({}) must be declared outside node scopes", lid);
    const auto from_itr = pin_lookup.find(from_pin_id);
    const auto to_itr = pin_lookup.find(to_pin_id);
    OTHER_ASSERT(from_itr != pin_lookup.end() && to_itr != pin_lookup.end(), "link({}) references a pin not declared this frame", lid);
    OTHER_ASSERT(pins[from_itr->second].direction == pin_type::OUTPUT && pins[to_itr->second].direction == pin_type::INPUT, "link({}) must run OUTPUT -> INPUT", lid);

    pins[from_itr->second].linked = true;
    pins[to_itr->second].linked = true;
    links.push_back(link_record{ lid, from_pin_id, to_pin_id, look });
  }

  void node_editor::order_hint(natural_t earlier_node_id, natural_t later_node_id) {
    OTHER_ASSERT(frame_open, "order_hint called outside node_editor::begin/end");
    order_hints.push_back({ .from = earlier_node_id, .to = later_node_id });
  }

  void node_editor::sort_nodes_for_drawing() {
    // ostd::map<natural_t, uint32_t> in_degree;
    // for (const auto& [id, layout] : layouts) {
    //   in_degree[id] = 0;
    // }
    // for (const link_record& rec : links) {
    //   const natural_t from_node = pin_lookup.at(rec.from_pin);
    //   const natural_t to_node = pin_lookup.at(rec.to_pin);
    //   if (submitted_nodes.contains(from_node) && submitted_nodes.contains(to_node)) {
    //     in_degree[to_node]++;
    //   }
    // }

    // ostd::set<natural_t> ready_nodes;
    // for (const auto& [nid, degree] : in_degree) {
    //   if (degree == 0) {
    //     ready_nodes.insert(nid);
    //   }
    // }

    // node_draw_order.clear();
    // while (!ready_nodes.empty()) {
    //   const natural_t nid = *ready_nodes.begin();
    //   ready_nodes.erase(ready_nodes.begin());
    //   node_draw_order.push_back(nid);

    //   for (const link_record& rec : links) {
    //     const natural_t from_node = pin_lookup.at(rec.from_pin);
    //     const natural_t to_node = pin_lookup.at(rec.to_pin);
    //     if (from_node == nid && submitted_nodes.contains(to_node)) {
    //       in_degree[to_node]--;
    //       if (in_degree[to_node] == 0) {
    //         ready_nodes.insert(to_node);
    //       }
    //     }
    //   }
    // }

    // if (node_draw_order.size() != submitted_nodes.size()) {
    //   node_draw_order = node_submission_order;
    // }
    node_draw_order = node_submission_order;
  }

  void node_editor::refresh_pin_dot_positions(natural_t node_id) {
    const node_layout& layout = layouts.at(node_id);
    for (pin_record& rec : pins) {
      if (rec.node_id != node_id) {
        continue;
      }
      const float local_x = (rec.direction == pin_type::INPUT) ? 0.f : layout.size.x;
      rec.dot_screen_position = view_transform.to_screen(layout.position + glm::vec2{ local_x, rec.row_center_y });
    }
  }

  float node_editor::distance_to_link(const link_record& rec, const glm::vec2& point, float max_distance) const {
    const glm::vec2 p0 = pins[pin_lookup.at(rec.from_pin)].dot_screen_position;
    const glm::vec2 p3 = pins[pin_lookup.at(rec.to_pin)].dot_screen_position;
    const auto [c0, c1] = link_controls(p0, p3, rec.style);
    return distance_to_cubic(point, p0, c0, c1, p3, max_distance);
  }

  std::pair<glm::vec2, glm::vec2> node_editor::link_controls(const glm::vec2& from, const glm::vec2& to, const link_style& look) const {
    /// a link whose end is to the left of its start runs back too, whatever it carries:
    ///  drawn straight it would cross its own two nodes, and lie on the link the other way
    if (!look.feedback && to.x >= from.x) {
      const float tangent = glm::min(look.tangent, 0.5f * glm::distance(from, to)) * view_transform.zoom;
      return { glm::vec2{ from.x + tangent, from.y }, glm::vec2{ to.x - tangent, to.y } };
    }
    /// it leaves to the right and arrives from the left like any link, and since it runs
    ///  back it goes round under both its ends to do so
    const float reach = glm::max(2.f * look.tangent * view_transform.zoom, 0.25f * glm::abs(from.x - to.x));
    const float drop = glm::max(90.f * view_transform.zoom, 0.5f * glm::abs(from.y - to.y) + 60.f * view_transform.zoom);
    const float under = glm::max(from.y, to.y) + drop;
    return { glm::vec2{ from.x + reach, under }, glm::vec2{ to.x - reach, under } };
  }

  void node_editor::draw_grid() {
    OTHER_ASSERT(draw_list != nullptr, "draw_grid called outside of begin/end");
    PROFILE_SECTION("node_editor::draw_grid");

    float zoom_step = config.grid_step * view_transform.zoom;

    for (float x = std::fmod(view_transform.pan.x, zoom_step); x < ImGui::GetWindowContentRegionMax().x; x += zoom_step) {
      ImVec2 start = { view_transform.window_origin.x + x, view_transform.window_origin.y };
      ImVec2 end = { view_transform.window_origin.x + x, view_transform.window_origin.y + ImGui::GetWindowContentRegionMax().y };
      draw_list->AddLine(start, end, ui::colors::rgba_to_hex(style.grid));
    }
    for (float y = std::fmod(view_transform.pan.y, zoom_step); y < ImGui::GetWindowContentRegionMax().y; y += zoom_step) {
      ImVec2 start = { view_transform.window_origin.x, view_transform.window_origin.y + y };
      ImVec2 end = { view_transform.window_origin.x + ImGui::GetWindowContentRegionMax().x, view_transform.window_origin.y + y };
      draw_list->AddLine(start, end, ui::colors::rgba_to_hex(style.grid));
    }
  }

  void node_editor::draw_nodes() {
    PROFILE_SECTION("node_editor::draw_nodes");
    sort_nodes_for_drawing();

    // now adjust layout positions according to topo sort and linkage
    // ostd::map<natural_t, glm::vec2> new_canvas_pos;
    // for (natural_t nid : topo_sorted) {
    //   const node_layout& layout = layouts.at(nid);
    //   glm::vec2 pos = layout.position;

    //   // if we have links from already-placed nodes, place ourselves below them
    //   float max_link_y = 0.f;
    //   for (const link_record& rec : links) {
    //     if (submitted_nodes.contains(rec.from_pin) && submitted_nodes.contains(rec.to_pin)) {
    //       const natural_t from_node = pin_lookup.at(rec.from_pin);
    //       const natural_t to_node = pin_lookup.at(rec.to_pin);
    //       if (to_node == nid && new_canvas_pos.contains(from_node)) {
    //         const node_layout& from_layout = layouts.at(from_node);
    //         const float link_y = new_canvas_pos[from_node].y + from_layout.size.y;
    //         if (link_y > max_link_y) {
    //           max_link_y = link_y;
    //         }
    //       }
    //     }
    //   }
    //   if (max_link_y > pos.y) {
    //     pos.y = max_link_y + 15.f;
    //   }

    //   new_canvas_pos[nid] = pos;
    // }

    for (natural_t nid : node_draw_order) {
      node_layout& layout = layouts.at(nid);
      // layout.position = new_canvas_pos[nid];
      const glm::vec2 rect_min = view_transform.to_screen(layout.position);
      const glm::vec2 rect_max = rect_min + layout.size * view_transform.zoom;

      const float zoom = view_transform.zoom;
      const float pad = style.node_padding * zoom;

      /// a node given no colour of its own has the canvas's, and one that was, its own a
      ///  little lighter while the pointer is over it
      const bool own_color = layout.header_color != ui::colors::kNodeHeaderColor && layout.header_color != style.node_header;
      glm::vec4 header_color = (hovered_node_id == nid) ? style.node_header_hovered : style.node_header;
      if (own_color) {
        header_color = (hovered_node_id == nid) ? glm::mix(layout.header_color, glm::vec4{ 1.f, 1.f, 1.f, layout.header_color.a }, 0.12f) : layout.header_color;
      }

      if (layout.size != glm::vec2{ 0.f, 0.f }) {
        const float rounding = style.node_rounding * zoom;
        draw_list->AddRectFilled(ImVec2{ rect_min.x, rect_min.y }, ImVec2{ rect_max.x, rect_max.y }, ui::colors::rgba_to_hex(style.node_body), rounding);
        draw_list->AddRectFilled(ImVec2{ rect_min.x, rect_min.y }, ImVec2{ rect_max.x, rect_min.y + layout.header_height }, ui::colors::rgba_to_hex(header_color), rounding, ImDrawFlags_RoundCornersTop);
        draw_list->AddText(ImVec2{ rect_min.x + pad, rect_min.y + 0.5f * (layout.header_height - ImGui::GetTextLineHeight()) }, ui::colors::rgba_to_hex(style.node_title_text), layout.title.c_str(), layout.title.c_str() + layout.title.size());
      }

      const bool selected = contains_id(selected_nodes, nid) || resize_node == nid;
      const bool hovered = hovered_node_id == nid;
      glm::vec4 outline = {};
      if (selected) {
        outline = style.node_outline_selected;
      } else if (hovered) {
        outline = style.node_outline_hovered;
      } else {
        outline = style.node_outline;
      }
      draw_list->AddRect(ImVec2{ rect_min.x, rect_min.y }, ImVec2{ rect_max.x, rect_max.y }, ui::colors::rgba_to_hex(outline),
                         style.node_rounding * zoom, 0, (selected ? 2.f : 1.f) * zoom);
    }
  }

  void node_editor::draw_pins() {
    PROFILE_SECTION("node_editor::draw_pins");
    for (pin_record& rec : pins) {
      ImVec2 p = { rec.dot_screen_position.x, rec.dot_screen_position.y };
      draw_list->AddCircleFilled(p, style.pin_radius * view_transform.zoom, ui::colors::rgba_to_hex(rec.style.color));
    }
  }

  void node_editor::draw_links() {
    PROFILE_SECTION("node_editor::draw_links");
    const natural_t moved = action == canvas_action::RELINKING ? link_id(moved_link.from_pin_id, moved_link.to_pin_id) : kInvalidId;
    for (const link_record& rec : links) {
      /// the one being moved is drawn from its pin to the pointer instead
      if (rec.id == moved) {
        continue;
      }
      const glm::vec2 p0 = pins[pin_lookup.at(rec.from_pin)].dot_screen_position;
      const glm::vec2 p3 = pins[pin_lookup.at(rec.to_pin)].dot_screen_position;

      const bool selected = contains_id(selected_links, rec.id);
      const bool hovered = hovered_link_id == rec.id;

      const glm::vec4 own = rec.style.feedback ? style.link_feedback : rec.style.color;
      const glm::vec4 color = selected ? style.node_outline_selected : own;
      const float thickness = rec.style.thickness * view_transform.zoom * (selected || hovered ? 1.5f : 1.f);
      draw_link_curve(p0, p3, rec.style, color, thickness);
    }

    /// a link that was asked for a frame ago is drawn until the caller shows it, so it
    ///  does not go out and come back
    if (awaited_frames > 0 && find_link(link_id(awaited_link.from_pin_id, awaited_link.to_pin_id)) == nullptr) {
      const auto from = pin_lookup.find(awaited_link.from_pin_id);
      const auto to = pin_lookup.find(awaited_link.to_pin_id);
      if (from != pin_lookup.end() && to != pin_lookup.end()) {
        const link_style& look = style.default_link_style;
        draw_link_curve(pins[from->second].dot_screen_position, pins[to->second].dot_screen_position, look, look.color, look.thickness * view_transform.zoom);
      }
    }
  }

  void node_editor::draw_link_curve(const glm::vec2& from, const glm::vec2& to, const link_style& look, const glm::vec4& color, float thickness) const {
    const auto [c0, c1] = link_controls(from, to, look);
    const ImU32 packed = ui::colors::rgba_to_hex(color);

    if (!look.dashed && !look.feedback) {
      draw_list->AddBezierCubic(ImVec2{ from.x, from.y }, ImVec2{ c0.x, c0.y }, ImVec2{ c1.x, c1.y }, ImVec2{ to.x, to.y }, packed, thickness);
    } else {
      /// every other piece of the curve, the pieces about as long on a long link as on a short one
      constexpr float kDashLength = 7.f;
      const float span = glm::distance(from, c0) + glm::distance(c0, c1) + glm::distance(c1, to);
      const int32_t kPieces = 2 * glm::clamp(static_cast<int32_t>(span / (2.f * kDashLength * glm::max(view_transform.zoom, 0.5f))), 8, 160);
      const auto at = [&](int32_t piece) -> ImVec2 {
        const float t = static_cast<float>(piece) / static_cast<float>(kPieces);
        const float u = 1.f - t;
        const glm::vec2 p = u * u * u * from + 3.f * u * u * t * c0 + 3.f * u * t * t * c1 + t * t * t * to;
        return ImVec2{ p.x, p.y };
      };
      for (int32_t piece = 0; piece < kPieces; piece += 2) {
        draw_list->AddLine(at(piece), at(piece + 1), packed, thickness);
      }
    }

    if (look.arrow_head || look.feedback) {
      /// a link comes into its pin from the left
      const float length = glm::max(3.5f * thickness, 8.f * view_transform.zoom);
      const glm::vec2 tip = { to.x - style.pin_radius * view_transform.zoom, to.y };
      draw_list->AddTriangleFilled(ImVec2{ tip.x, tip.y }, ImVec2{ tip.x - length, tip.y - 0.5f * length }, ImVec2{ tip.x - length, tip.y + 0.5f * length }, packed);
    }
  }

  void node_editor::draw_pending_link(const glm::vec2& mouse) {
    const auto found = pin_lookup.find(action_pin);
    if (found == pin_lookup.end()) {
      return;
    }
    const pin_record& held = pins[found->second];

    /// in the colour of a link that cannot be, while it is over a pin that will not take it
    bool refused = false;
    if (hovered_pin_id != kInvalidId && hovered_pin_id != action_pin) {
      const natural_t freed = action == canvas_action::RELINKING ? moved_link.to_pin_id : kInvalidId;
      refused = hovered_pin_id != freed && check_link(end_of(action_pin), end_of(hovered_pin_id), config, freed).refusal != link_refusal::NONE;
    }
    const link_style& look = style.default_link_style;
    const glm::vec4 color = refused ? style.link_invalid : look.color;
    const float thickness = look.thickness * view_transform.zoom;
    if (held.direction == pin_type::OUTPUT) {
      draw_link_curve(held.dot_screen_position, mouse, look, color, thickness);
    } else {
      draw_link_curve(mouse, held.dot_screen_position, look, color, thickness);
    }
  }

  void node_editor::draw_selection_box(const glm::vec2& mouse) {
    const glm::vec2 origin = view_transform.to_screen(box_origin);
    const ImVec2 box_min = { glm::min(origin.x, mouse.x), glm::min(origin.y, mouse.y) };
    const ImVec2 box_max = { glm::max(origin.x, mouse.x), glm::max(origin.y, mouse.y) };
    glm::vec4 fill = style.node_outline_selected;
    fill.a *= 0.15f;
    draw_list->AddRectFilled(box_min, box_max, ui::colors::rgba_to_hex(fill));
    draw_list->AddRect(box_min, box_max, ui::colors::rgba_to_hex(style.node_outline_selected));
  }

  link_check check_link(const link_end& a, const link_end& b, const node_canvas_config& config, natural_t freed_input) {
    if (a.pin == b.pin) {
      return { .refusal = link_refusal::SAME_PIN };
    }
    if (a.direction == b.direction) {
      return { .refusal = link_refusal::SAME_DIRECTION };
    }
    if (a.node == b.node && !config.allow_self_links) {
      return { .refusal = link_refusal::SAME_NODE };
    }
    const link_end& out = a.direction == pin_type::OUTPUT ? a : b;
    const link_end& in = a.direction == pin_type::OUTPUT ? b : a;
    if (config.one_link_per_input && in.linked && in.pin != freed_input) {
      return { .refusal = link_refusal::INPUT_TAKEN };
    }
    if (config.can_link != nullptr && !config.can_link(out.pin, in.pin)) {
      return { .refusal = link_refusal::REFUSED_BY_CALLER };
    }
    return { .refusal = link_refusal::NONE, .link = { out.pin, in.pin } };
  }

  const node_editor::link_record* node_editor::find_link(natural_t id) const {
    const auto found = std::ranges::find(links, id, &link_record::id);
    return found != links.end() ? &*found : nullptr;
  }

  link_end node_editor::end_of(natural_t pin) const {
    const pin_record& rec = pins[pin_lookup.at(pin)];
    return { .pin = rec.id, .node = rec.node_id, .direction = rec.direction, .linked = rec.linked };
  }

  void node_editor::finish_link(const glm::vec2& mouse) {
    const bool moving = action == canvas_action::RELINKING;
    const natural_t freed = moving ? moved_link.to_pin_id : kInvalidId;

    if (hovered_pin_id != kInvalidId && pin_lookup.contains(action_pin)) {
      /// let go of on the pin it came off: it is put back, and nothing happened
      if (hovered_pin_id != freed) {
        const link_check check = check_link(end_of(action_pin), end_of(hovered_pin_id), config, freed);
        const bool there = check.refusal == link_refusal::NONE && find_link(link_id(check.link.from_pin_id, check.link.to_pin_id)) != nullptr;
        if (check.refusal == link_refusal::NONE && !there) {
          frame_events.links_asked.push_back(check.link);
          awaited_link = check.link;
          awaited_frames = 2;
          if (moving) {
            frame_events.links_unwanted.push_back(moved_link);
          }
        }
      }
    } else if (hovered_node_id == kInvalidId) {
      /// over nothing: a link that was being moved is taken off, a new one is a pin dropped
      if (moving) {
        frame_events.links_unwanted.push_back(moved_link);
      } else {
        frame_events.pin_dropped = pin_drop_data{ action_pin, view_transform.to_canvas(mouse) };
      }
    }

    action_pin = kInvalidId;
    moved_link = { kInvalidId, kInvalidId };
    action = canvas_action::NONE;
  }

  ostd::vector<link_creation_data> node_editor::selected_link_pins() const {
    ostd::vector<link_creation_data> selected;
    for (const natural_t id : selected_links) {
      if (const link_record* found = find_link(id); found != nullptr) {
        selected.push_back({ found->from_pin, found->to_pin });
      }
    }
    return selected;
  }

  void node_editor::select_node(natural_t id, bool add) {
    if (!add) {
      clear_selection();
    }
    if (!contains_id(selected_nodes, id)) {
      selected_nodes.push_back(id);
    }
  }

  void node_editor::select_link(natural_t from_pin_id, natural_t to_pin_id, bool add) {
    if (!add) {
      clear_selection();
    }
    if (const natural_t id = link_id(from_pin_id, to_pin_id); !contains_id(selected_links, id)) {
      selected_links.push_back(id);
    }
  }

  void node_editor::clear_selection() {
    selected_nodes.clear();
    selected_links.clear();
  }

  opt<glm::vec2> node_editor::node_position(natural_t id) const {
    const auto found = layouts.find(id);
    if (found != layouts.end()) {
      return found->second.position;
    }
    const auto given = places_given.find(id);
    return given != places_given.end() ? opt<glm::vec2>{ given->second } : std::nullopt;
  }

  opt<glm::vec2> node_editor::node_size(natural_t id) const {
    const auto found = layouts.find(id);
    return found != layouts.end() ? opt<glm::vec2>{ found->second.size } : std::nullopt;
  }

  void node_editor::set_node_position(natural_t id, const glm::vec2& position) {
    const auto found = layouts.find(id);
    if (found != layouts.end()) {
      found->second.position = position;
      found->second.placed = true;
    } else {
      places_given[id] = position;
    }
  }

  void node_editor::arrange_nodes_now() {
    if (node_submission_order.empty()) {
      return;
    }
    const auto unplaced = [this](natural_t id) -> bool {
      return !layouts.at(id).placed;
    };
    const bool none_placed = std::ranges::all_of(node_submission_order, unplaced);
    const bool whole_graph = arrange_asked || (config.arrange_unplaced && none_placed);
    arrange_asked = false;

    if (whole_graph) {
      PROFILE_SECTION("node_editor::arrange_nodes_now");
      ostd::vector<arranged_node> nodes;
      for (const natural_t id : node_submission_order) {
        nodes.push_back({ .id = id, .size = layouts.at(id).size });
      }
      ostd::vector<arranged_edge> edges;
      for (const link_record& rec : links) {
        edges.push_back({ .from = pins[pin_lookup.at(rec.from_pin)].node_id, .to = pins[pin_lookup.at(rec.to_pin)].node_id, .feedback = rec.style.feedback });
      }
      edges.append_range(order_hints);
      for (const auto& [id, place] : arrange_nodes(nodes, edges, config.arrangement)) {
        node_layout& layout = layouts.at(id);
        layout.position = place;
        layout.placed = true;
      }
      frame_events.arranged = true;
      /// a graph that had no places is seen whole the first time; one that was arranged
      ///  because it was asked is left in the view its user chose
      if (none_placed) {
        show_everything();
      }
      return;
    }

    /// some have places and some do not: the new ones go in a row under what is there
    if (!config.arrange_unplaced || std::ranges::none_of(node_submission_order, unplaced)) {
      return;
    }
    float left = std::numeric_limits<float>::max();
    float bottom = std::numeric_limits<float>::lowest();
    for (const natural_t id : node_submission_order) {
      const node_layout& layout = layouts.at(id);
      if (layout.placed) {
        left = glm::min(left, layout.position.x);
        bottom = glm::max(bottom, layout.position.y + layout.size.y);
      }
    }
    float x = left;
    for (const natural_t id : node_submission_order) {
      node_layout& layout = layouts.at(id);
      if (!layout.placed) {
        layout.position = { x, bottom + 2.f * config.arrangement.row_gap };
        layout.placed = true;
        x += layout.size.x + 0.5f * config.arrangement.column_gap;
      }
    }
    frame_events.arranged = true;
  }

  opt<canvas_rect> node_editor::node_rect_on_screen(natural_t id) const {
    const auto found = layouts.find(id);
    return found != layouts.end() ? opt<canvas_rect>{ node_screen_rect(found->second) } : std::nullopt;
  }

  opt<glm::vec2> node_editor::pin_position_on_screen(natural_t pin) const {
    const auto found = pin_lookup.find(pin);
    return found != pin_lookup.end() ? opt<glm::vec2>{ pins[found->second].dot_screen_position } : std::nullopt;
  }

  void node_editor::set_view(const glm::vec2& pan, float zoom) {
    view_transform.pan = pan;
    view_transform.zoom = glm::clamp(zoom, style.min_zoom, style.max_zoom);
  }

  void node_editor::show_everything() {
    if (node_submission_order.empty() || canvas_size.x <= 0.f || canvas_size.y <= 0.f) {
      return;
    }
    glm::vec2 low = glm::vec2{ std::numeric_limits<float>::max() };
    glm::vec2 high = glm::vec2{ std::numeric_limits<float>::lowest() };
    for (const natural_t id : node_submission_order) {
      const node_layout& layout = layouts.at(id);
      low = glm::min(low, layout.position);
      high = glm::max(high, layout.position + layout.size);
    }

    /// never closer than life size: a few nodes are not blown up to fill the canvas
    constexpr float kMargin = 40.f;
    const glm::vec2 extent = glm::max(high - low + glm::vec2{ 2.f * kMargin }, glm::vec2{ 1.f });
    const float fits = glm::min(canvas_size.x / extent.x, canvas_size.y / extent.y);
    view_transform.zoom = glm::clamp(fits, style.min_zoom, glm::min(1.f, style.max_zoom));
    view_transform.pan = canvas_size / (2.f * view_transform.zoom) - 0.5f * (low + high);
  }

  void node_editor::update_hover(const glm::vec2& mouse, bool canvas_hovered) {
    PROFILE_SECTION("node_editor::update_hover");
    hovered_node_id = hovered_pin_id = hovered_link_id = kInvalidId;
    if (!canvas_hovered) {
      return;
    }

    for (const pin_record& rec : pins) {
      const float r = glm::max(style.pin_radius * view_transform.zoom * 1.75f, 6.f);
      if (glm::distance(mouse, rec.dot_screen_position) <= r) {
        hovered_pin_id = rec.id;
        hovered_node_id = rec.node_id;
        return;
      }
    }

    for (auto itr = node_submission_order.rbegin(); itr != node_submission_order.rend(); ++itr) {
      const node_layout& layout = layouts.at(*itr);
      const glm::vec2 rect_min = view_transform.to_screen(layout.position);
      const glm::vec2 rect_max = rect_min + layout.size * view_transform.zoom;
      if (mouse.x >= rect_min.x && mouse.y >= rect_min.y && mouse.x <= rect_max.x && mouse.y <= rect_max.y) {
        hovered_node_id = *itr;
        break;
      }
    }

    if (hovered_node_id != kInvalidId) {
      return;
    }

    float best = std::numeric_limits<float>::max();
    for (const link_record& rec : links) {
      const float tolerance = glm::max(6.f, rec.style.thickness * view_transform.zoom * 2.f);
      const float d = distance_to_link(rec, mouse, tolerance);
      if (d < tolerance && d < best) {
        best = d;
        hovered_link_id = rec.id;
      }
    }
  }

  void node_editor::process_interactions() {
    PROFILE_SECTION("node_editor::process_interactions");
    const ImGuiIO& io = ImGui::GetIO();
    const glm::vec2 mouse = { io.MousePos.x, io.MousePos.y };
    /// while a button is held the canvas is what is being used, and what the pointer is
    ///  over is still wanted: the pin a link is let go of on
    const bool canvas_hovered = ImGui::IsWindowHovered(action == canvas_action::NONE ? ImGuiHoveredFlags_None : ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
    update_hover(mouse, canvas_hovered);

    if (canvas_hovered && io.MouseWheel != 0.f) {
      const float target = glm::clamp(view_transform.zoom * (io.MouseWheel > 0.f ? 1.1f : 1.f / 1.1f), style.min_zoom, style.max_zoom);
      view_transform.zoom_around(mouse, target);
    }

    /// a key is for the canvas that has the keyboard, wherever the pointer has gone since
    const bool has_selection = !selected_nodes.empty() || !selected_links.empty();
    if (action == canvas_action::NONE && has_selection && ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) && ImGui::IsKeyPressed(ImGuiKey_Delete)) {
      frame_events.nodes_unwanted = selected_nodes;
      frame_events.links_unwanted.append_range(selected_link_pins());
    }

    switch (action) {
      case canvas_action::NONE: {
        if (!canvas_hovered) {
          break;
        }

        bool on_grip = false;
        constexpr float kResizeGripSize = 5.f;

        if (hovered_node_id != kInvalidId && hovered_pin_id == kInvalidId) {
          const node_layout& layout = layouts.at(hovered_node_id);
          const glm::vec2 rect_max = view_transform.to_screen(layout.position) + layout.size * view_transform.zoom;
          on_grip = mouse.x >= rect_max.x - kResizeGripSize && mouse.y >= rect_max.y - kResizeGripSize;
          if (on_grip) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNWSE);
          }
        }

        const bool is_click = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
        const bool adding = io.KeyCtrl;
        if (is_click || ImGui::IsMouseClicked(ImGuiMouseButton_Middle) || ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
          press_travel = 0.f;
        }

        if (on_grip && is_click) {  //< hell ya
          const node_layout& layout = layouts.at(hovered_node_id);
          resize_node = hovered_node_id;
          resize_old_size = layout.size;
          resize_grab_offset = (layout.position + layout.size) - view_transform.to_canvas(mouse);
          action = canvas_action::RESIZING_NODE;
        } else if (hovered_pin_id != kInvalidId && is_click) {
          /// an input that has a link gives it up to be moved; any other pin begins a new one
          const pin_record& pressed = pins[pin_lookup.at(hovered_pin_id)];
          const link_record* held = nullptr;
          if (pressed.direction == pin_type::INPUT && config.detach_links_from_inputs) {
            for (const link_record& rec : links) {
              if (rec.to_pin == pressed.id) {
                held = &rec;
              }
            }
          }
          if (held != nullptr) {
            moved_link = { held->from_pin, held->to_pin };
            action_pin = held->from_pin;
            action = canvas_action::RELINKING;
          } else {
            action_pin = hovered_pin_id;
            action = canvas_action::LINKING;
          }
        } else if (hovered_node_id != kInvalidId && is_click) {
          if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
            frame_events.node_opened = hovered_node_id;
          }
          active_node_id = hovered_node_id;
          press_on_selected_node = contains_id(selected_nodes, hovered_node_id);
          press_added_to_selection = adding;

          if (adding && press_on_selected_node) {
            /// Ctrl on a node that is selected takes it out, and drags nothing
            std::erase(selected_nodes, hovered_node_id);
          } else {
            if (!adding && !press_on_selected_node) {
              clear_selection();
            }
            if (!press_on_selected_node) {
              selected_nodes.push_back(hovered_node_id);
            }
            for (natural_t id : selected_nodes) {
              pending_moves.push_back(node_move{ id, layouts.at(id).position, {} });
            }
            action = canvas_action::DRAGGING_NODES;
          }
        } else if (hovered_link_id != kInvalidId && is_click) {
          if (!adding) {
            clear_selection();
          }
          if (contains_id(selected_links, hovered_link_id)) {
            std::erase(selected_links, hovered_link_id);
          } else {
            selected_links.push_back(hovered_link_id);
          }
        } else if (is_click) {
          /// on nothing: a box, which selects what it comes to hold
          if (!adding) {
            clear_selection();
          }
          box_origin = view_transform.to_canvas(mouse);
          action = canvas_action::BOX_SELECTING;
        } else if (ImGui::IsMouseClicked(ImGuiMouseButton_Middle) || ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
          action = canvas_action::PANNING;
        }

      } break;

      case canvas_action::PANNING: {
        view_transform.pan += glm::vec2{ io.MouseDelta.x, io.MouseDelta.y } / view_transform.zoom;
        press_travel += glm::length(glm::vec2{ io.MouseDelta.x, io.MouseDelta.y });
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Middle) && !ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
          /// the right button let go of where it was pressed is a click, not a pan
          constexpr float kClickTravel = 4.f;
          if (ImGui::IsMouseReleased(ImGuiMouseButton_Right) && press_travel < kClickTravel) {
            frame_events.context_asked = true;
            frame_events.context_node = hovered_node_id;
            if (const link_record* over = find_link(hovered_link_id); over != nullptr) {
              frame_events.context_link = link_creation_data{ over->from_pin, over->to_pin };
            }
            frame_events.context_position = view_transform.to_canvas(mouse);
          }
          action = canvas_action::NONE;
        }
      } break;

      case canvas_action::DRAGGING_NODES: {
        const glm::vec2 delta = glm::vec2{ io.MouseDelta.x, io.MouseDelta.y } / view_transform.zoom;
        press_travel += glm::length(glm::vec2{ io.MouseDelta.x, io.MouseDelta.y });
        for (natural_t id : selected_nodes) {
          layouts.at(id).position += delta;
          refresh_pin_dot_positions(id);
        }

        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
          for (node_move& mv : pending_moves) {
            glm::vec2& position = layouts.at(mv.node_id).position;
            if (config.snap_to_grid && config.grid_step > 0.f && glm::distance(mv.old_position, position) > 0.5f) {
              position = glm::round(position / config.grid_step) * config.grid_step;
              refresh_pin_dot_positions(mv.node_id);
            }
            mv.new_position = position;
            layouts.at(mv.node_id).placed = true;
            if (glm::distance(mv.old_position, mv.new_position) > 0.5f) {
              moves_completed.push_back(mv);
            }
          }
          pending_moves.clear();
          frame_events.nodes_moved = moves_completed;

          /// a click on one of several selected nodes, with no drag, leaves that one selected
          constexpr float kClickTravel = 3.f;
          if (press_travel < kClickTravel && press_on_selected_node && !press_added_to_selection && selected_nodes.size() > 1) {
            selected_nodes.assign(1, active_node_id);
            selected_links.clear();
          }
          action = canvas_action::NONE;
        }
      } break;

      case canvas_action::RESIZING_NODE: {
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNWSE);
        node_layout& layout = layouts.at(resize_node);
        layout.size = view_transform.to_canvas(mouse) + resize_grab_offset - layout.position;
        refresh_pin_dot_positions(resize_node);

        if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
          if (glm::distance(resize_old_size, layout.size) > 0.5f) {
          } else {
            layout.size = resize_old_size;
          }
          resize_node = kInvalidId;
          action = canvas_action::NONE;
        }
      } break;

      case canvas_action::LINKING:
      case canvas_action::RELINKING:
        if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
          /// given up: a link that was being moved stays where it was
          action_pin = kInvalidId;
          moved_link = { kInvalidId, kInvalidId };
          action = canvas_action::NONE;
        } else if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
          finish_link(mouse);
        }
        break;

      case canvas_action::BOX_SELECTING:
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
          const glm::vec2 corner = view_transform.to_canvas(mouse);
          const canvas_rect box = { .min = glm::min(box_origin, corner), .max = glm::max(box_origin, corner) };
          for (const natural_t id : node_submission_order) {
            const node_layout& layout = layouts.at(id);
            const canvas_rect node = { .min = layout.position, .max = layout.position + layout.size };
            if (box.overlaps(node) && !contains_id(selected_nodes, id)) {
              selected_nodes.push_back(id);
            }
          }
          action = canvas_action::NONE;
        }
        break;

      default:
        OTHER_ASSERT(false, "unhandled node_editor canvas_action {}", action);
    }
  }

}  // namespace other