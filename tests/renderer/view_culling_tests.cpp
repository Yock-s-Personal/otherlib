/**
 * \file tests/renderer/view_culling_tests.cpp
 *
 * what a view draws of the frame: each instance's box in the world, and each draw's
 * instances that may be in the view put side by side in the list the shader reads through
 **/
#include <array>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <gtest/gtest.h>

#include "math/bounding_box.hpp"
#include "math/frustum.hpp"

#include "renderer/draw_command.hpp"
#include "renderer/view_culling.hpp"

#include "other_test.hpp"

namespace other {

  class view_culling_tests : public other_test {
   protected:
    /// a small box at a place along x
    static instance_bound at(const float x) {
      return instance_bound{ .center = { x, 0.f, 0.f }, .half_size = glm::vec3(0.25f) };
    }

    /// what is within 1 of the origin
    static frustum near_the_origin() {
      frustum volume;
      volume.set_from_box(bounding_box{ glm::vec3(-1.f), glm::vec3(1.f) });
      return volume;
    }
  };

  TEST_F(view_culling_tests, a_bound_holds_its_box_however_it_is_turned) {
    const bounding_box box{ { -1.f, -2.f, -0.5f }, { 3.f, 1.f, 2.f } };
    const std::array<glm::mat4, 4> placed = {
      glm::mat4(1.f),
      glm::translate(glm::mat4(1.f), glm::vec3(40.f, -3.f, 7.f)),
      glm::translate(glm::mat4(1.f), glm::vec3(-5.f, 12.f, 3.f)) * glm::rotate(glm::mat4(1.f), glm::radians(37.f), glm::normalize(glm::vec3(1.f, 2.f, 3.f))),
      /// scaled unevenly and mirrored as well
      glm::rotate(glm::mat4(1.f), glm::radians(-110.f), glm::normalize(glm::vec3(0.3f, -1.f, 0.2f))) * glm::scale(glm::mat4(1.f), glm::vec3(2.f, -0.5f, 1.5f)),
    };
    for (size_t m = 0; m < placed.size(); ++m) {
      const instance_bound bound = bound_in_world(box, placed[m]);
      ASSERT_TRUE(bound.bounded()) << m;
      for (int32_t corner = 0; corner < 8; ++corner) {
        const glm::vec3 local{ (corner & 1) != 0 ? box.max.x : box.min.x, (corner & 2) != 0 ? box.max.y : box.min.y, (corner & 4) != 0 ? box.max.z : box.min.z };
        const glm::vec3 moved = glm::vec3(placed[m] * glm::vec4(local, 1.f));
        for (int32_t axis = 0; axis < 3; ++axis) {
          EXPECT_LE(std::abs(moved[axis] - bound.center[axis]), bound.half_size[axis] + 1e-4f) << "matrix " << m << " corner " << corner << " axis " << axis;
        }
      }
    }

    /// and no larger than the box when it is only moved
    const instance_bound moved = bound_in_world(box, placed[1]);
    EXPECT_FLOAT_EQ(moved.center.x, 41.f);
    EXPECT_FLOAT_EQ(moved.center.y, -3.5f);
    EXPECT_FLOAT_EQ(moved.center.z, 7.75f);
    EXPECT_FLOAT_EQ(moved.half_size.x, 2.f);
    EXPECT_FLOAT_EQ(moved.half_size.y, 1.5f);
    EXPECT_FLOAT_EQ(moved.half_size.z, 1.25f);
  }

  TEST_F(view_culling_tests, a_box_that_holds_nothing_has_no_bound) {
    EXPECT_FALSE(bound_in_world(bounding_box::empty, glm::mat4(1.f)).bounded());
    EXPECT_FALSE(bound_in_world(bounding_box{}, glm::mat4(1.f)).bounded());
    EXPECT_FALSE(bound_in_world(bounding_box::infinite, glm::mat4(1.f)).bounded());
    EXPECT_FALSE(instance_bound{}.bounded());
    /// a flat one holds something
    EXPECT_TRUE(bound_in_world(bounding_box{ { -1.f, 0.f, -1.f }, { 1.f, 0.f, 1.f } }, glm::mat4(1.f)).bounded());
  }

  TEST_F(view_culling_tests, a_draws_instances_in_view_are_side_by_side_in_the_list) {
    /// three draws of 3, 2 and 4 instances, as the frame's list has them
    const std::array<draw_call, 3> draws = {
      draw_call{ .base_instance = 0, .instance_count = 3 },
      draw_call{ .base_instance = 3, .instance_count = 2 },
      draw_call{ .base_instance = 5, .instance_count = 4 },
    };
    const std::array<instance_bound, 9> bounds = {
      at(0.f),
      at(5.f),
      at(0.5f),  /// the first draw: in, out, in
      at(9.f),
      at(-9.f),  /// the second: neither
      at(1.2f),
      at(1.3f),
      at(-0.9f),
      instance_bound{},  /// the third: across the side, out, in, and one with no bound
    };

    /// another volume's draws are in the list already: these go after them
    ostd::vector<uint32_t> visible = { 77u, 78u };
    culled_draws seen;
    cull_draws(draws, bounds, near_the_origin(), visible, seen);

    EXPECT_TRUE(seen.made);
    EXPECT_EQ(seen.passed, 5u);
    ASSERT_EQ(seen.ranges.size(), 3u);
    EXPECT_EQ(seen.ranges[0].first, 2u);
    EXPECT_EQ(seen.ranges[0].count, 2u);
    EXPECT_EQ(seen.ranges[1].count, 0u);
    EXPECT_EQ(seen.ranges[2].first, 4u);
    EXPECT_EQ(seen.ranges[2].count, 3u);
    EXPECT_EQ(visible, (ostd::vector<uint32_t>{ 77u, 78u, 0u, 2u, 5u, 7u, 8u }));

    /// made again for the next view, nothing of the last is left in it
    visible.clear();
    frustum far_away;
    far_away.set_from_box(bounding_box{ glm::vec3(100.f), glm::vec3(101.f) });
    cull_draws(draws, bounds, far_away, visible, seen);
    EXPECT_EQ(seen.passed, 1u);
    EXPECT_EQ(seen.ranges[0].count, 0u);
    EXPECT_EQ(seen.ranges[2].count, 1u);
    EXPECT_EQ(visible, (ostd::vector<uint32_t>{ 8u }));
  }

  /// the draws' test is written out for its speed: it says what frustum::intersects says
  TEST_F(view_culling_tests, the_draws_are_tested_as_a_box_against_the_view_is) {
    frustum seen;
    seen.extract_from_matrix(glm::perspective(glm::radians(60.f), 1.5f, 0.1f, 100.f) * glm::lookAt(glm::vec3(2.f, 3.f, 9.f), glm::vec3(0.f), glm::vec3(0.f, 1.f, 0.f)));

    uint32_t state = 99u;
    const auto next = [&state]() -> float {
      state = state * 1664525u + 1013904223u;
      return static_cast<float>(state >> 8) / static_cast<float>(1u << 24);
    };
    constexpr uint32_t kInstances = 3000;
    ostd::vector<instance_bound> bounds(kInstances);
    for (instance_bound& bound : bounds) {
      bound.center = glm::vec3{ next() * 120.f - 60.f, next() * 40.f - 20.f, next() * 120.f - 60.f };
      bound.half_size = glm::vec3{ next() * 3.f, next() * 3.f, next() * 3.f };
    }
    const std::array<draw_call, 2> draws = {
      draw_call{ .base_instance = 0, .instance_count = 1000 },
      draw_call{ .base_instance = 1000, .instance_count = 2000 },
    };

    ostd::vector<uint32_t> visible;
    culled_draws tested;
    cull_draws(draws, bounds, seen, visible, tested);

    ostd::vector<uint32_t> expected;
    for (uint32_t i = 0; i < kInstances; ++i) {
      if (seen.intersects(bounds[i].center, bounds[i].half_size)) {
        expected.push_back(i);
      }
    }
    EXPECT_EQ(visible, expected);
    EXPECT_EQ(tested.passed, expected.size());
    EXPECT_EQ(tested.ranges[0].first, 0u);
    EXPECT_EQ(tested.ranges[1].first, tested.ranges[0].count);
    EXPECT_EQ(tested.ranges[0].count + tested.ranges[1].count, tested.passed);
    /// some were in and most were not
    EXPECT_GT(expected.size(), 100u);
    EXPECT_LT(expected.size(), 2000u);
  }

  TEST_F(view_culling_tests, an_instance_with_no_bound_is_in_every_view) {
    /// the list of bounds is shorter than the instances: the last two were added with none
    const std::array<draw_call, 1> draws = { draw_call{ .base_instance = 0, .instance_count = 3 } };
    const std::array<instance_bound, 1> bounds = { at(50.f) };

    ostd::vector<uint32_t> visible;
    culled_draws seen;
    cull_draws(draws, bounds, near_the_origin(), visible, seen);
    EXPECT_EQ(seen.passed, 2u);
    EXPECT_EQ(visible, (ostd::vector<uint32_t>{ 1u, 2u }));

    /// and with no bounds at all every instance is
    visible.clear();
    cull_draws(draws, {}, near_the_origin(), visible, seen);
    EXPECT_EQ(visible, (ostd::vector<uint32_t>{ 0u, 1u, 2u }));
  }

  TEST_F(view_culling_tests, a_shadow_map_leaves_out_what_does_not_cast) {
    const std::array<draw_call, 2> draws = {
      draw_call{ .base_instance = 0, .instance_count = 3 },
      draw_call{ .base_instance = 3, .instance_count = 2 },
    };
    std::array<instance_bound, 5> bounds = { at(0.f), at(0.5f), at(-0.5f), at(0.2f), instance_bound{} };
    bounds[1].casts = false;
    /// one with no bound that does not cast is left out as well
    bounds[4].casts = false;

    ostd::vector<uint32_t> visible;
    culled_draws lit;
    cull_draws(draws, bounds, near_the_origin(), visible, lit, {}, true);
    EXPECT_EQ(lit.passed, 3u);
    EXPECT_EQ(visible, (ostd::vector<uint32_t>{ 0u, 2u, 3u }));
    ASSERT_EQ(lit.ranges.size(), 2u);
    EXPECT_EQ(lit.ranges[0].count, 2u);
    EXPECT_EQ(lit.ranges[1].first, 2u);
    EXPECT_EQ(lit.ranges[1].count, 1u);

    /// a view that is no shadow map draws them all
    visible.clear();
    cull_draws(draws, bounds, near_the_origin(), visible, lit);
    EXPECT_EQ(visible, (ostd::vector<uint32_t>{ 0u, 1u, 2u, 3u, 4u }));
  }

  TEST_F(view_culling_tests, a_view_leaves_out_what_is_in_none_of_the_layers_it_draws) {
    const std::array<draw_call, 1> draws = { draw_call{ .base_instance = 0, .instance_count = 5 } };
    /// the fourth has a layer and no box; the fifth has no bound at all, and is in every view
    std::array<instance_bound, 4> bounds = { at(0.f), at(0.5f), at(-0.5f), instance_bound{} };
    bounds[0].layers = 1;
    bounds[1].layers = 2;
    bounds[2].layers = 1 | 4;
    bounds[3].layers = 2;

    ostd::vector<uint32_t> visible;
    culled_draws seen;
    cull_draws(draws, bounds, near_the_origin(), visible, seen, detail_view{ .layers = 1 });
    EXPECT_EQ(visible, (ostd::vector<uint32_t>{ 0u, 2u, 4u }));
    visible.clear();
    cull_draws(draws, bounds, near_the_origin(), visible, seen, detail_view{ .layers = 2 });
    EXPECT_EQ(visible, (ostd::vector<uint32_t>{ 1u, 3u, 4u }));
    visible.clear();
    cull_draws(draws, bounds, near_the_origin(), visible, seen, detail_view{ .layers = 8 });
    EXPECT_EQ(visible, (ostd::vector<uint32_t>{ 4u }));

    /// the view's shadow maps leave them out as well: no shadow of a thing it does not draw
    visible.clear();
    cull_draws(draws, bounds, near_the_origin(), visible, seen, detail_view{ .layers = 4 }, true);
    EXPECT_EQ(visible, (ostd::vector<uint32_t>{ 2u, 4u }));

    /// and a view that says nothing draws every layer
    visible.clear();
    cull_draws(draws, bounds, near_the_origin(), visible, seen);
    EXPECT_EQ(visible, (ostd::vector<uint32_t>{ 0u, 1u, 2u, 3u, 4u }));
  }

}  // namespace other
