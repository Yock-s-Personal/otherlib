/**
 * \file tests/ui/node_editor_tests.cpp
 *
 * the node canvas, driven as a person drives it: a pointer that moves, presses and lets go
 * over nodes, pins and links that are told to it each frame, and what it says happened
 **/
#include <imgui/imgui.h>

#include "ui/node_editor.hpp"

#include "headless_imgui.hpp"
#include "other_test.hpp"

namespace other {
  namespace {

    constexpr natural_t kA = node_editor::node_id("A");
    constexpr natural_t kB = node_editor::node_id("B");
    constexpr natural_t kC = node_editor::node_id("C");
    constexpr natural_t kAOut = node_editor::pin_id(kA, "out", pin_type::OUTPUT);
    constexpr natural_t kAIn = node_editor::pin_id(kA, "in", pin_type::INPUT);
    constexpr natural_t kBIn = node_editor::pin_id(kB, "in", pin_type::INPUT);
    constexpr natural_t kBOut = node_editor::pin_id(kB, "out", pin_type::OUTPUT);
    constexpr natural_t kCIn = node_editor::pin_id(kC, "in", pin_type::INPUT);

  }  // namespace

  class node_editor_tests : public other_test {
   protected:
    /// three nodes, each with a pin in and a pin out, and the links the test has said there are
    void draw() {
      ImGui::SetNextWindowPos(ImVec2{ 0.f, 0.f });
      ImGui::SetNextWindowSize(ImVec2{ 1200.f, 700.f });
      ImGui::Begin("host", nullptr, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize);
      canvas.begin("canvas");
      for (const std::string_view title : { "A", "B", "C" }) {
        canvas.begin_node(title);
        canvas.begin_input_pin("in");
        canvas.end_pin();
        canvas.begin_output_pin("out");
        canvas.end_pin();
        canvas.end_node();
      }
      for (const link_creation_data& made : links) {
        canvas.link(made.from_pin_id, made.to_pin_id);
      }
      link_style from_last_frame = canvas.style.default_link_style;
      from_last_frame.feedback = true;
      for (const link_creation_data& made : feedback_links) {
        canvas.link(made.from_pin_id, made.to_pin_id, from_last_frame);
      }
      for (const auto& [earlier, later] : hints) {
        canvas.order_hint(earlier, later);
      }
      canvas.end();
      ImGui::End();
    }

    void frame() {
      imgui.frame([this]() { draw(); });
    }

    /// one thing a frame, as a hand does them
    void move_to(const glm::vec2& at) {
      ImGui::GetIO().AddMousePosEvent(at.x, at.y);
      frame();
    }
    void button(int32_t which, bool down) {
      ImGui::GetIO().AddMouseButtonEvent(which, down);
      frame();
    }
    void drag(const glm::vec2& from, const glm::vec2& to, int32_t which = 0) {
      move_to(from);
      button(which, true);
      move_to(0.5f * (from + to));
      move_to(to);
    }
    void click(const glm::vec2& at, int32_t which = 0) {
      move_to(at);
      button(which, true);
      button(which, false);
    }
    void key(ImGuiKey which) {
      ImGui::GetIO().AddKeyEvent(which, true);
      frame();
      ImGui::GetIO().AddKeyEvent(which, false);
    }

    /// the nodes in a row, clear of each other, and frames enough for the canvas to have drawn them
    void lay_out() {
      canvas.set_node_position(kA, { 60.f, 80.f });
      canvas.set_node_position(kB, { 420.f, 80.f });
      canvas.set_node_position(kC, { 420.f, 360.f });
      for (int32_t i = 0; i < 4; ++i) {
        frame();
      }
    }

    glm::vec2 pin(natural_t id) const { return canvas.pin_position_on_screen(id).value_or(glm::vec2{ -1.f, -1.f }); }
    /// a point of the node's header, clear of its pins and of the grip in its corner
    glm::vec2 header(natural_t id) const {
      const canvas_rect rect = canvas.node_rect_on_screen(id).value_or(canvas_rect{});
      return { 0.5f * (rect.min.x + rect.max.x), rect.min.y + 6.f };
    }
    /// a point of the canvas no node is on
    constexpr static glm::vec2 kEmpty = { 250.f, 560.f };

    headless_imgui imgui;
    node_editor canvas;
    ostd::vector<link_creation_data> links;
    ostd::vector<link_creation_data> feedback_links;
    ostd::vector<std::pair<natural_t, natural_t>> hints;
  };

  TEST_F(node_editor_tests, two_pins_are_joined_from_an_output_to_an_input_or_not_at_all) {
    const node_canvas_config config = {};
    const link_end a_out = { .pin = 1, .node = 10, .direction = pin_type::OUTPUT };
    const link_end b_in = { .pin = 2, .node = 20, .direction = pin_type::INPUT };
    const link_end b_out = { .pin = 3, .node = 20, .direction = pin_type::OUTPUT };
    const link_end a_in = { .pin = 4, .node = 10, .direction = pin_type::INPUT };

    /// whichever end was picked up first, the link runs from the output
    const link_check forward = check_link(a_out, b_in, config);
    EXPECT_EQ(forward.refusal, link_refusal::NONE);
    EXPECT_EQ(forward.link.from_pin_id, 1u);
    EXPECT_EQ(forward.link.to_pin_id, 2u);
    const link_check backward = check_link(b_in, a_out, config);
    EXPECT_EQ(backward.refusal, link_refusal::NONE);
    EXPECT_EQ(backward.link.from_pin_id, 1u);
    EXPECT_EQ(backward.link.to_pin_id, 2u);

    EXPECT_EQ(check_link(a_out, a_out, config).refusal, link_refusal::SAME_PIN);
    EXPECT_EQ(check_link(a_out, b_out, config).refusal, link_refusal::SAME_DIRECTION);
    EXPECT_EQ(check_link(a_in, b_in, config).refusal, link_refusal::SAME_DIRECTION);
    EXPECT_EQ(check_link(a_out, a_in, config).refusal, link_refusal::SAME_NODE);
  }

  TEST_F(node_editor_tests, the_canvass_settings_decide_what_a_pin_takes) {
    const link_end a_out = { .pin = 1, .node = 10, .direction = pin_type::OUTPUT };
    const link_end a_in = { .pin = 4, .node = 10, .direction = pin_type::INPUT };
    const link_end taken = { .pin = 2, .node = 20, .direction = pin_type::INPUT, .linked = true };

    node_canvas_config config = {};
    EXPECT_EQ(check_link(a_out, taken, config).refusal, link_refusal::INPUT_TAKEN);
    /// the input a link is being moved off is not taken by the link that is leaving it
    EXPECT_EQ(check_link(a_out, taken, config, taken.pin).refusal, link_refusal::NONE);
    config.one_link_per_input = false;
    EXPECT_EQ(check_link(a_out, taken, config).refusal, link_refusal::NONE);

    config.allow_self_links = true;
    EXPECT_EQ(check_link(a_out, a_in, config).refusal, link_refusal::NONE);

    /// the caller is asked last, with the output first
    natural_t asked_from = 0;
    natural_t asked_to = 0;
    config.can_link = [&](natural_t from, natural_t to) -> bool {
      asked_from = from;
      asked_to = to;
      return false;
    };
    EXPECT_EQ(check_link(taken, a_out, config).refusal, link_refusal::REFUSED_BY_CALLER);
    EXPECT_EQ(asked_from, 1u);
    EXPECT_EQ(asked_to, 2u);
  }

  TEST_F(node_editor_tests, a_link_drawn_from_a_pin_to_a_pin_is_asked_for_once_and_made_by_the_caller) {
    lay_out();
    ASSERT_GT(pin(kAOut).x, 0.f);

    drag(pin(kAOut), pin(kBIn));
    EXPECT_FALSE(canvas.events().any()) << "nothing has happened while the button is held";
    button(0, false);
    ASSERT_EQ(canvas.events().links_asked.size(), 1u);
    EXPECT_EQ(canvas.events().links_asked[0].from_pin_id, kAOut);
    EXPECT_EQ(canvas.events().links_asked[0].to_pin_id, kBIn);

    /// the canvas made nothing: the next frame says nothing more, and the link is the caller's to add
    frame();
    EXPECT_FALSE(canvas.events().any());
    links.push_back({ kAOut, kBIn });
    frame();

    /// drawn the other way about, from the input to the output, it is the same link
    drag(pin(kCIn), pin(kBOut));
    button(0, false);
    ASSERT_EQ(canvas.events().links_asked.size(), 1u);
    EXPECT_EQ(canvas.events().links_asked[0].from_pin_id, kBOut);
    EXPECT_EQ(canvas.events().links_asked[0].to_pin_id, kCIn);
  }

  TEST_F(node_editor_tests, a_link_no_rule_lets_through_is_not_asked_for) {
    lay_out();
    /// to a pin of its own node
    drag(pin(kAOut), pin(kAIn));
    button(0, false);
    EXPECT_FALSE(canvas.events().any());
    /// from an output to an output
    drag(pin(kAOut), pin(kBOut));
    button(0, false);
    EXPECT_FALSE(canvas.events().any());

    /// one that is there already
    links.push_back({ kAOut, kCIn });
    frame();
    drag(pin(kAOut), pin(kCIn));
    button(0, false);
    EXPECT_FALSE(canvas.events().any());

    /// and one the caller will not have
    canvas.config.can_link = [](natural_t, natural_t) -> bool {
      return false;
    };
    drag(pin(kAOut), pin(kBIn));
    button(0, false);
    EXPECT_FALSE(canvas.events().any());
  }

  TEST_F(node_editor_tests, a_link_let_go_of_over_nothing_is_a_pin_dropped_there) {
    lay_out();
    drag(pin(kAOut), kEmpty);
    button(0, false);
    ASSERT_TRUE(canvas.events().pin_dropped.has_value());
    EXPECT_EQ(canvas.events().pin_dropped->from_pin_id, kAOut);
    EXPECT_TRUE(canvas.events().links_asked.empty());
    /// where, in the canvas's own space: the view is not moved, so it is the point less the canvas's corner
    const glm::vec2 corner = canvas.view().window_origin;
    EXPECT_NEAR(canvas.events().pin_dropped->drop_position.x, kEmpty.x - corner.x, 1.f);
    EXPECT_NEAR(canvas.events().pin_dropped->drop_position.y, kEmpty.y - corner.y, 1.f);

    /// given up with Escape, nothing is said at all
    drag(pin(kAOut), kEmpty);
    key(ImGuiKey_Escape);
    button(0, false);
    EXPECT_FALSE(canvas.events().any());
  }

  TEST_F(node_editor_tests, a_link_pulled_off_its_input_is_moved_or_taken_off) {
    links.push_back({ kAOut, kBIn });
    lay_out();

    /// onto another input: the old one is not wanted and the new one is asked for
    drag(pin(kBIn), pin(kCIn));
    button(0, false);
    ASSERT_EQ(canvas.events().links_asked.size(), 1u);
    EXPECT_EQ(canvas.events().links_asked[0].from_pin_id, kAOut);
    EXPECT_EQ(canvas.events().links_asked[0].to_pin_id, kCIn);
    ASSERT_EQ(canvas.events().links_unwanted.size(), 1u);
    EXPECT_EQ(canvas.events().links_unwanted[0].to_pin_id, kBIn);

    /// the caller did not answer, so the link is where it was. pulled off and dropped on
    ///  nothing, it is not wanted
    frame();
    drag(pin(kBIn), kEmpty);
    button(0, false);
    EXPECT_TRUE(canvas.events().links_asked.empty());
    ASSERT_EQ(canvas.events().links_unwanted.size(), 1u);
    EXPECT_EQ(canvas.events().links_unwanted[0].from_pin_id, kAOut);
    EXPECT_FALSE(canvas.events().pin_dropped.has_value());

    /// put back on the pin it came off, nothing happened
    frame();
    drag(pin(kBIn), kEmpty);
    move_to(pin(kBIn));
    button(0, false);
    EXPECT_FALSE(canvas.events().any());

    /// a canvas whose links stay where they are begins a new link from that input instead
    canvas.config.detach_links_from_inputs = false;
    canvas.config.one_link_per_input = false;
    drag(pin(kBIn), pin(kAOut));
    button(0, false);
    EXPECT_FALSE(canvas.events().any()) << "the link from A to B is there already";
  }

  TEST_F(node_editor_tests, a_link_is_selected_by_a_click_on_it_and_delete_asks_for_it_to_go) {
    links.push_back({ kAOut, kBIn });
    lay_out();
    /// a link leaves and arrives level, so the point halfway between its pins is on it
    click(0.5f * (pin(kAOut) + pin(kBIn)));
    ASSERT_EQ(canvas.selected_link_pins().size(), 1u);
    EXPECT_EQ(canvas.selected_link_pins()[0].from_pin_id, kAOut);
    EXPECT_TRUE(canvas.selected_node_ids().empty());

    key(ImGuiKey_Delete);
    ASSERT_EQ(canvas.events().links_unwanted.size(), 1u);
    EXPECT_EQ(canvas.events().links_unwanted[0].to_pin_id, kBIn);
    EXPECT_TRUE(canvas.events().nodes_unwanted.empty());

    /// the key is the canvas's while the canvas has the keyboard, wherever the pointer has gone
    move_to({ 1500.f, 900.f });
    key(ImGuiKey_Delete);
    EXPECT_EQ(canvas.events().links_unwanted.size(), 1u);

    /// the caller takes it away, and it is no longer selected
    links.clear();
    frame();
    EXPECT_TRUE(canvas.selected_link_pins().empty());
    /// a click on nothing selects nothing, and Delete then asks for nothing
    click(kEmpty);
    key(ImGuiKey_Delete);
    EXPECT_FALSE(canvas.events().any());
  }

  TEST_F(node_editor_tests, a_node_is_dragged_by_its_header_and_the_move_is_said_when_it_ends) {
    lay_out();
    const glm::vec2 before = *canvas.node_position(kA);
    const glm::vec2 grab = header(kA);
    drag(grab, grab + glm::vec2{ 120.f, 60.f });
    EXPECT_TRUE(canvas.events().nodes_moved.empty());
    button(0, false);
    ASSERT_EQ(canvas.events().nodes_moved.size(), 1u);
    EXPECT_EQ(canvas.events().nodes_moved[0].node_id, kA);
    EXPECT_NEAR(canvas.events().nodes_moved[0].new_position.x - before.x, 120.f, 1.f);
    EXPECT_NEAR(canvas.events().nodes_moved[0].new_position.y - before.y, 60.f, 1.f);
    EXPECT_NEAR(canvas.node_position(kA)->x, before.x + 120.f, 1.f);
    ASSERT_EQ(canvas.selected_node_ids().size(), 1u);
    EXPECT_EQ(canvas.selected_node_ids()[0], kA);

    /// a click that does not move it says nothing, and the selection holds while the pointer is elsewhere
    click(header(kA));
    EXPECT_TRUE(canvas.events().nodes_moved.empty());
    move_to(kEmpty);
    frame();
    EXPECT_EQ(canvas.selected_node_ids().size(), 1u);

    /// on a canvas that keeps to its grid, a node ends on a line of it
    canvas.config.snap_to_grid = true;
    const glm::vec2 again = header(kA);
    drag(again, again + glm::vec2{ 13.f, 7.f });
    button(0, false);
    const glm::vec2 snapped = *canvas.node_position(kA);
    EXPECT_NEAR(std::fmod(snapped.x, canvas.config.grid_step), 0.f, 0.01f);
    EXPECT_NEAR(std::fmod(snapped.y, canvas.config.grid_step), 0.f, 0.01f);
  }

  TEST_F(node_editor_tests, a_box_selects_the_nodes_it_holds_and_ctrl_adds_and_takes_away) {
    lay_out();
    /// from below and left of A to right of B, above C
    const canvas_rect a = *canvas.node_rect_on_screen(kA);
    const canvas_rect b = *canvas.node_rect_on_screen(kB);
    drag({ a.min.x - 20.f, a.max.y + 20.f }, { b.max.x + 20.f, b.min.y - 20.f });
    button(0, false);
    EXPECT_EQ(canvas.selected_node_ids().size(), 2u);
    EXPECT_FALSE(canvas.events().any()) << "selecting is not a thing the caller answers";

    key(ImGuiKey_Delete);
    EXPECT_EQ(canvas.events().nodes_unwanted.size(), 2u);

    /// a click on one of them, with no drag, leaves that one
    click(header(kB));
    ASSERT_EQ(canvas.selected_node_ids().size(), 1u);
    EXPECT_EQ(canvas.selected_node_ids()[0], kB);

    /// with Ctrl another is added, and taken out again
    ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, true);
    click(header(kC));
    EXPECT_EQ(canvas.selected_node_ids().size(), 2u);
    click(header(kC));
    EXPECT_EQ(canvas.selected_node_ids().size(), 1u);
    ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, false);
    frame();

    /// and the caller can say what is selected
    canvas.select_node(kA);
    canvas.select_node(kC, true);
    EXPECT_EQ(canvas.selected_node_ids().size(), 2u);
    canvas.clear_selection();
    EXPECT_TRUE(canvas.selected_node_ids().empty());
  }

  TEST_F(node_editor_tests, the_right_button_pans_when_it_is_dragged_and_asks_for_a_menu_when_it_is_not) {
    links.push_back({ kAOut, kBIn });
    lay_out();
    click(header(kA), 1);
    EXPECT_TRUE(canvas.events().context_asked);
    EXPECT_EQ(canvas.events().context_node, kA);
    EXPECT_FALSE(canvas.events().context_link.has_value());

    click(0.5f * (pin(kAOut) + pin(kBIn)), 1);
    EXPECT_TRUE(canvas.events().context_asked);
    EXPECT_EQ(canvas.events().context_node, kNoCanvasItem);
    ASSERT_TRUE(canvas.events().context_link.has_value());
    EXPECT_EQ(canvas.events().context_link->from_pin_id, kAOut);

    click(kEmpty, 1);
    EXPECT_TRUE(canvas.events().context_asked);
    EXPECT_EQ(canvas.events().context_node, kNoCanvasItem);
    EXPECT_FALSE(canvas.events().context_link.has_value());

    const glm::vec2 pan = canvas.view().pan;
    drag(kEmpty, kEmpty + glm::vec2{ 90.f, 40.f }, 1);
    button(1, false);
    EXPECT_FALSE(canvas.events().context_asked);
    EXPECT_NEAR(canvas.view().pan.x - pan.x, 90.f, 1.f);
    EXPECT_NEAR(canvas.view().pan.y - pan.y, 40.f, 1.f);
  }

  TEST_F(node_editor_tests, a_double_click_on_a_node_opens_it) {
    lay_out();
    const glm::vec2 at = header(kB);
    click(at);
    EXPECT_EQ(canvas.events().node_opened, kNoCanvasItem);
    button(0, true);
    EXPECT_EQ(canvas.events().node_opened, kB);
    button(0, false);
    EXPECT_EQ(canvas.events().node_opened, kNoCanvasItem);
  }

  TEST_F(node_editor_tests, a_node_is_where_it_was_put_and_the_view_can_show_everything) {
    /// a place given before the node has been shown is where it first appears
    canvas.set_node_position(kA, { -900.f, -400.f });
    EXPECT_EQ(canvas.node_position(kA), (opt<glm::vec2>{ glm::vec2{ -900.f, -400.f } }));
    EXPECT_FALSE(canvas.node_position(kB).has_value());
    lay_out();
    EXPECT_EQ(canvas.node_position(kA), (opt<glm::vec2>{ glm::vec2{ 60.f, 80.f } })) << "the place given last is the place";
    ASSERT_TRUE(canvas.node_size(kA).has_value());
    EXPECT_GT(canvas.node_size(kA)->x, 0.f);

    /// far apart, they do not fit: showing everything brings each into the canvas
    canvas.set_node_position(kA, { -3000.f, -1500.f });
    canvas.set_node_position(kC, { 4000.f, 2500.f });
    frame();
    canvas.show_everything();
    frame();
    EXPECT_LT(canvas.view().zoom, 1.f);
    const glm::vec2 corner = canvas.view().window_origin;
    for (const natural_t id : { kA, kB, kC }) {
      const canvas_rect rect = *canvas.node_rect_on_screen(id);
      EXPECT_GE(rect.min.x, corner.x) << id;
      EXPECT_GE(rect.min.y, corner.y) << id;
      EXPECT_LE(rect.max.x, 1200.f) << id;
      EXPECT_LE(rect.max.y, 700.f) << id;
    }

    /// a few nodes close together are shown at their own size, not blown up
    canvas.set_node_position(kA, { 0.f, 0.f });
    canvas.set_node_position(kB, { 200.f, 0.f });
    canvas.set_node_position(kC, { 0.f, 150.f });
    frame();
    canvas.show_everything();
    EXPECT_FLOAT_EQ(canvas.view().zoom, 1.f);
  }

  TEST_F(node_editor_tests, a_node_with_an_id_of_its_own_keeps_its_place_when_its_title_changes) {
    constexpr natural_t kId = 77;
    const auto draw_named = [this](const std::string_view title) {
      imgui.frame([&]() {
        ImGui::SetNextWindowPos(ImVec2{ 0.f, 0.f });
        ImGui::SetNextWindowSize(ImVec2{ 1200.f, 700.f });
        ImGui::Begin("host");
        canvas.begin("canvas");
        canvas.begin_node(kId, title);
        canvas.end_node();
        canvas.end();
        ImGui::End();
      });
    };
    canvas.set_node_position(kId, { 300.f, 200.f });
    draw_named("Menu");
    draw_named("Main Menu");
    EXPECT_EQ(canvas.node_position(kId), (opt<glm::vec2>{ glm::vec2{ 300.f, 200.f } }));
  }

  TEST_F(node_editor_tests, the_grip_in_a_nodes_corner_resizes_it_and_does_not_move_it) {
    lay_out();
    const glm::vec2 place = *canvas.node_position(kA);
    const glm::vec2 size = *canvas.node_size(kA);
    const canvas_rect rect = *canvas.node_rect_on_screen(kA);
    const glm::vec2 grip = rect.max - glm::vec2{ 2.f, 2.f };
    drag(grip, grip + glm::vec2{ 70.f, 50.f });
    button(0, false);
    EXPECT_NEAR(canvas.node_size(kA)->x - size.x, 70.f, 1.f);
    EXPECT_NEAR(canvas.node_size(kA)->y - size.y, 50.f, 1.f);
    EXPECT_EQ(canvas.node_position(kA), (opt<glm::vec2>{ place }));
    EXPECT_TRUE(canvas.events().nodes_moved.empty());
  }

  TEST_F(node_editor_tests, a_graph_with_no_places_is_laid_out_along_its_links_and_brought_into_view) {
    /// given in the order A, B, C, and linked C -> A -> B
    links.push_back({ node_editor::pin_id(kC, "out", pin_type::OUTPUT), kAIn });
    links.push_back({ kAOut, kBIn });
    frame();
    EXPECT_TRUE(canvas.events().arranged);
    EXPECT_FALSE(canvas.events().any()) << "arranging is not a thing the caller answers";
    frame();
    EXPECT_FALSE(canvas.events().arranged) << "once: they have places now";

    const glm::vec2 a = *canvas.node_position(kA);
    const glm::vec2 b = *canvas.node_position(kB);
    const glm::vec2 c = *canvas.node_position(kC);
    EXPECT_LT(c.x + canvas.node_size(kC)->x, a.x);
    EXPECT_LT(a.x + canvas.node_size(kA)->x, b.x);
    /// each is on the canvas
    const glm::vec2 corner = canvas.view().window_origin;
    for (const natural_t id : { kA, kB, kC }) {
      const canvas_rect rect = *canvas.node_rect_on_screen(id);
      EXPECT_GE(rect.min.x, corner.x) << id;
      EXPECT_GE(rect.min.y, corner.y) << id;
      EXPECT_LE(rect.max.x, 1200.f) << id;
      EXPECT_LE(rect.max.y, 700.f) << id;
    }

    /// a node a hand has moved stays where it was put, whatever links come and go
    const glm::vec2 grab = header(kB);
    drag(grab, grab + glm::vec2{ 0.f, 150.f });
    button(0, false);
    const glm::vec2 moved = *canvas.node_position(kB);
    links.clear();
    frame();
    frame();
    EXPECT_EQ(*canvas.node_position(kB), moved);
    EXPECT_EQ(*canvas.node_position(kA), a);
  }

  TEST_F(node_editor_tests, a_link_that_runs_back_goes_round_under_its_ends_and_not_over_the_link_the_other_way) {
    /// A and B lead to each other: B's link back ends to the left of where it starts
    links.push_back({ kAOut, kBIn });
    links.push_back({ kBOut, kAIn });
    for (int32_t i = 0; i < 4; ++i) {
      frame();
    }
    ASSERT_LT(canvas.node_position(kA)->x, canvas.node_position(kB)->x);

    /// between the two nodes there is one link, the one that runs forward
    click(0.5f * (pin(kAOut) + pin(kBIn)));
    ASSERT_EQ(canvas.selected_link_pins().size(), 1u);
    EXPECT_EQ(canvas.selected_link_pins()[0].to_pin_id, kBIn);
    canvas.clear_selection();

    /// and the one that runs back is under them
    const glm::vec2 from = pin(kBOut);
    const glm::vec2 to = pin(kAIn);
    bool found = false;
    for (float drop = 40.f; drop <= 400.f && !found; drop += 6.f) {
      click(0.5f * (from + to) + glm::vec2{ 0.f, drop });
      found = canvas.selected_link_pins().size() == 1 && canvas.selected_link_pins()[0].to_pin_id == kAIn;
      if (!found) {
        canvas.clear_selection();
      }
    }
    EXPECT_TRUE(found) << "the link that runs back was not found under its two ends";
  }

  TEST_F(node_editor_tests, a_link_from_the_frame_before_does_not_decide_the_order_and_can_be_selected) {
    /// A -> B -> C, and C hands what it made back to A
    links.push_back({ kAOut, kBIn });
    links.push_back({ kBOut, kCIn });
    feedback_links.push_back({ node_editor::pin_id(kC, "out", pin_type::OUTPUT), kAIn });
    for (int32_t i = 0; i < 4; ++i) {
      frame();
    }
    const float a = canvas.node_position(kA)->x;
    const float b = canvas.node_position(kB)->x;
    const float c = canvas.node_position(kC)->x;
    EXPECT_LT(a, b);
    EXPECT_LT(b, c);

    /// it goes round under its two ends: straight between them is not on it, and a point
    ///  under them is
    const glm::vec2 from = pin(node_editor::pin_id(kC, "out", pin_type::OUTPUT));
    const glm::vec2 to = pin(kAIn);
    click(0.5f * (from + to) + glm::vec2{ 0.f, 200.f });
    const bool under = canvas.selected_link_pins().size() == 1;
    canvas.clear_selection();
    /// the lowest point of the curve is somewhere under the middle: look down from the line between them
    bool found = under;
    for (float drop = 40.f; drop <= 400.f && !found; drop += 6.f) {
      click(0.5f * (from + to) + glm::vec2{ 0.f, drop });
      found = canvas.selected_link_pins().size() == 1 && canvas.selected_link_pins()[0].to_pin_id == kAIn;
      if (!found) {
        canvas.clear_selection();
      }
    }
    EXPECT_TRUE(found) << "the link was not found under its two ends";
  }

  TEST_F(node_editor_tests, an_order_no_link_shows_is_kept_when_the_graph_is_arranged) {
    hints.emplace_back(kB, kC);
    hints.emplace_back(kC, kA);
    frame();
    frame();
    EXPECT_LT(canvas.node_position(kB)->x, canvas.node_position(kC)->x);
    EXPECT_LT(canvas.node_position(kC)->x, canvas.node_position(kA)->x);
  }

  TEST_F(node_editor_tests, a_node_that_turns_up_among_placed_ones_goes_under_them_and_arrange_can_be_asked_for) {
    canvas.set_node_position(kA, { 100.f, 100.f });
    canvas.set_node_position(kB, { 500.f, 100.f });
    frame();
    EXPECT_TRUE(canvas.events().arranged) << "C had no place";
    EXPECT_EQ(*canvas.node_position(kA), (glm::vec2{ 100.f, 100.f }));
    EXPECT_EQ(*canvas.node_position(kB), (glm::vec2{ 500.f, 100.f }));
    const float bottom = 100.f + std::max(canvas.node_size(kA)->y, canvas.node_size(kB)->y);
    EXPECT_GE(canvas.node_position(kC)->y, bottom);

    /// asked for, the whole graph is laid out afresh, the placed nodes too
    links.push_back({ kBOut, kAIn });
    canvas.arrange();
    frame();
    EXPECT_TRUE(canvas.events().arranged);
    EXPECT_LT(canvas.node_position(kB)->x, canvas.node_position(kA)->x);

    /// a canvas told not to arrange leaves nodes where they first appear
    node_editor plain;
    plain.config.arrange_unplaced = false;
    imgui.frame([&]() {
      ImGui::Begin("host");
      plain.begin("plain");
      plain.begin_node("only");
      plain.end_node();
      plain.end();
      ImGui::End();
    });
    EXPECT_FALSE(plain.events().arranged);
  }

}  // namespace other
