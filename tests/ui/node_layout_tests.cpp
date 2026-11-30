/**
 * \file tests/ui/node_layout_tests.cpp
 *
 * places for the nodes of a graph that has none: columns along its edges, an edge that
 * runs back left out of the order, and no node on top of another
 **/
#include "ui/node_layout.hpp"

#include "other_test.hpp"

namespace other {
  namespace {

    constexpr glm::vec2 kSize = { 120.f, 60.f };

    ostd::vector<arranged_node> nodes_of(std::initializer_list<natural_t> ids) {
      ostd::vector<arranged_node> nodes;
      for (const natural_t id : ids) {
        nodes.push_back({ .id = id, .size = kSize });
      }
      return nodes;
    }

    glm::vec2 place_of(const ostd::vector<std::pair<natural_t, glm::vec2>>& places, natural_t id) {
      const auto found = std::ranges::find(places, id, &std::pair<natural_t, glm::vec2>::first);
      return found != places.end() ? found->second : glm::vec2{ -1.f, -1.f };
    }

    /// no two nodes share any of the canvas
    bool none_overlap(const ostd::vector<arranged_node>& nodes, const ostd::vector<std::pair<natural_t, glm::vec2>>& places) {
      for (size_t a = 0; a < nodes.size(); ++a) {
        for (size_t b = a + 1; b < nodes.size(); ++b) {
          const glm::vec2 pa = place_of(places, nodes[a].id);
          const glm::vec2 pb = place_of(places, nodes[b].id);
          const bool apart = pa.x + nodes[a].size.x <= pb.x || pb.x + nodes[b].size.x <= pa.x || pa.y + nodes[a].size.y <= pb.y || pb.y + nodes[b].size.y <= pa.y;
          if (!apart) {
            return false;
          }
        }
      }
      return true;
    }

  }  // namespace

  class node_layout_tests : public other_test {};

  TEST_F(node_layout_tests, a_node_is_one_column_after_the_last_of_what_leads_to_it) {
    const ostd::vector<arranged_node> nodes = nodes_of({ 1, 2, 3, 4 });
    /// 1 -> 2 -> 4, and 1 -> 3 -> 4: a diamond
    const ostd::vector<arranged_edge> edges = { { 1, 2 }, { 1, 3 }, { 2, 4 }, { 3, 4 } };
    EXPECT_EQ(arrange_columns(nodes, edges), (ostd::vector<uint32_t>{ 0, 1, 1, 2 }));

    /// a short way and a long way to the same node: it is after the long one
    const ostd::vector<arranged_edge> uneven = { { 1, 2 }, { 2, 3 }, { 3, 4 }, { 1, 4 } };
    EXPECT_EQ(arrange_columns(nodes, uneven), (ostd::vector<uint32_t>{ 0, 1, 2, 3 }));

    const auto places = arrange_nodes(nodes, edges);
    ASSERT_EQ(places.size(), 4u);
    EXPECT_LT(place_of(places, 1).x, place_of(places, 2).x);
    EXPECT_FLOAT_EQ(place_of(places, 2).x, place_of(places, 3).x);
    EXPECT_NE(place_of(places, 2).y, place_of(places, 3).y);
    EXPECT_LT(place_of(places, 3).x, place_of(places, 4).x);
    EXPECT_TRUE(none_overlap(nodes, places));
  }

  TEST_F(node_layout_tests, an_edge_that_runs_back_takes_no_part_in_the_order) {
    const ostd::vector<arranged_node> nodes = nodes_of({ 1, 2, 3 });
    /// 3 hands what it made to 1, the frame after
    const ostd::vector<arranged_edge> marked = { { 1, 2 }, { 2, 3 }, { .from = 3, .to = 1, .feedback = true } };
    EXPECT_EQ(arrange_columns(nodes, marked), (ostd::vector<uint32_t>{ 0, 1, 2 }));

    /// a ring nobody marked is arranged all the same: the edge that closes it is the one left out
    const ostd::vector<arranged_edge> ring = { { 1, 2 }, { 2, 3 }, { 3, 1 } };
    EXPECT_EQ(arrange_columns(nodes, ring), (ostd::vector<uint32_t>{ 0, 1, 2 }));
    EXPECT_TRUE(none_overlap(nodes, arrange_nodes(nodes, ring)));

    /// two nodes that feed each other, and one to itself
    const ostd::vector<arranged_edge> both_ways = { { 1, 2 }, { 2, 1 }, { 3, 3 } };
    EXPECT_EQ(arrange_columns(nodes, both_ways), (ostd::vector<uint32_t>{ 0, 1, 0 }));
  }

  TEST_F(node_layout_tests, a_column_is_ordered_by_what_its_nodes_are_joined_to) {
    /// given as 1, 2 and then 3, 4, with 1 -> 4 and 2 -> 3: left alone the two edges cross
    const ostd::vector<arranged_node> nodes = nodes_of({ 1, 2, 3, 4 });
    const ostd::vector<arranged_edge> edges = { { 1, 4 }, { 2, 3 } };
    const auto places = arrange_nodes(nodes, edges);
    EXPECT_LT(place_of(places, 1).y, place_of(places, 2).y);
    EXPECT_LT(place_of(places, 4).y, place_of(places, 3).y) << "4 is beside 1, which leads to it";
    EXPECT_TRUE(none_overlap(nodes, places));
  }

  TEST_F(node_layout_tests, a_node_no_edge_touches_goes_in_a_row_under_the_rest) {
    const ostd::vector<arranged_node> nodes = nodes_of({ 1, 2, 3, 4, 5 });
    const ostd::vector<arranged_edge> edges = { { 1, 2 }, { .from = 2, .to = 1, .feedback = true } };
    const auto places = arrange_nodes(nodes, edges);
    const float under = std::max(place_of(places, 1).y, place_of(places, 2).y) + kSize.y;
    for (const natural_t alone : { 3, 4, 5 }) {
      EXPECT_GE(place_of(places, alone).y, under) << alone;
    }
    EXPECT_FLOAT_EQ(place_of(places, 3).y, place_of(places, 4).y);
    EXPECT_LT(place_of(places, 3).x, place_of(places, 4).x);
    EXPECT_TRUE(none_overlap(nodes, places));

    /// with no edges at all, every node is in that row, and none is on another
    const auto loose = arrange_nodes(nodes, {});
    EXPECT_TRUE(none_overlap(nodes, loose));
    /// many of them wrap onto a second line
    ostd::vector<arranged_node> many;
    for (natural_t id = 1; id <= 20; ++id) {
      many.push_back({ .id = id, .size = kSize });
    }
    const auto wrapped = arrange_nodes(many, {});
    EXPECT_TRUE(none_overlap(many, wrapped));
    EXPECT_GT(place_of(wrapped, 20).y, place_of(wrapped, 1).y);
  }

  TEST_F(node_layout_tests, columns_are_as_wide_as_their_widest_node_and_begin_where_asked) {
    ostd::vector<arranged_node> nodes = nodes_of({ 1, 2, 3 });
    nodes[0].size = { 300.f, 60.f };
    const ostd::vector<arranged_edge> edges = { { 1, 3 }, { 2, 3 } };
    const arrange_options options = { .origin = { 10.f, 20.f }, .column_gap = 50.f, .row_gap = 8.f };
    const auto places = arrange_nodes(nodes, edges, options);
    EXPECT_FLOAT_EQ(place_of(places, 1).x, 10.f);
    EXPECT_FLOAT_EQ(place_of(places, 2).x, 10.f);
    EXPECT_FLOAT_EQ(place_of(places, 3).x, 10.f + 300.f + 50.f);
    /// the taller column begins at the top; the shorter is centred on it
    EXPECT_FLOAT_EQ(place_of(places, 1).y, 20.f);
    EXPECT_FLOAT_EQ(place_of(places, 2).y, 20.f + 60.f + 8.f);
    EXPECT_FLOAT_EQ(place_of(places, 3).y, 20.f + 0.5f * (128.f - 60.f));

    EXPECT_TRUE(arrange_nodes({}, {}).empty());
    /// an edge that names a node that is not there is no edge
    const ostd::vector<arranged_edge> stray = { { 1, 99 }, { 1, 2 } };
    EXPECT_EQ(arrange_columns(nodes, stray), (ostd::vector<uint32_t>{ 0, 1, 0 }));
  }

}  // namespace other
