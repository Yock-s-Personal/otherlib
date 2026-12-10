/**
 * \file tests/renderer/detail_level_tests.cpp
 *
 * the coarser levels the importer gives a model's parts, and the level a view draws each
 * instance at: the coarsest whose error the view allows, and nothing under the size a
 * thing is drawn down to
 **/
#include <array>
#include <cmath>
#include <vector>

#include <glm/glm.hpp>
#include <gtest/gtest.h>

#include "math/bounding_box.hpp"
#include "math/frustum.hpp"

#include "model/model_importer.hpp"
#include "renderer/draw_command.hpp"
#include "renderer/view_culling.hpp"

#include "other_test.hpp"

namespace other {

  class detail_level_tests : public other_test {
   protected:
    /// a ball of rings by segments quads, two triangles each
    static model_data ball(const uint32_t rings, const uint32_t segments) {
      std::vector<vertex> vertices;
      std::vector<index> indices;
      for (uint32_t r = 0; r <= rings; ++r) {
        const float polar = 3.14159265f * static_cast<float>(r) / static_cast<float>(rings);
        for (uint32_t s = 0; s <= segments; ++s) {
          const float around = 6.2831853f * static_cast<float>(s) / static_cast<float>(segments);
          vertex& v = vertices.emplace_back();
          v.position = { std::sin(polar) * std::cos(around), std::cos(polar), std::sin(polar) * std::sin(around) };
          v.normal = v.position;
        }
      }
      for (uint32_t r = 0; r < rings; ++r) {
        for (uint32_t s = 0; s < segments; ++s) {
          const uint32_t a = r * (segments + 1) + s;
          const uint32_t b = a + segments + 1;
          indices.push_back({ a, b, a + 1 });
          indices.push_back({ a + 1, b, b + 1 });
        }
      }
      return build("ball", vertices, indices);
    }

    /// a draw of a part whose three levels are this far from its shape
    static draw_call draw_with_levels(const uint32_t instances) {
      draw_call call;
      call.instance_count = instances;
      call.index_count = 3000;
      call.levels[0] = { .base_idx = 3000, .idx_cnt = 1500, .error = 0.01f };
      call.levels[1] = { .base_idx = 4500, .idx_cnt = 750, .error = 0.02f };
      call.levels[2] = { .base_idx = 5250, .idx_cnt = 375, .error = 0.04f };
      call.level_count = 3;
      return call;
    }

    /// a box one unit across, this far in front of a camera at the origin
    static instance_bound ahead(const float distance) {
      return instance_bound{ .center = { 0.f, 0.f, -distance }, .half_size = glm::vec3(0.5f) };
    }

    static inline const detail_view kView{ .eye = { 0.f, 0.f, 0.f }, .lens = 1.f, .error = 0.002f };

    static frustum everything() {
      frustum volume;
      volume.set_from_box(bounding_box{ glm::vec3(-1000.f), glm::vec3(1000.f) });
      return volume;
    }
  };

  TEST_F(detail_level_tests, each_level_has_fewer_triangles_over_the_parts_own_vertices) {
    model_data data = ball(32, 48);
    ASSERT_EQ(data.submeshes.size(), 1u);
    /// a mesh a script built is given none until they are asked for
    EXPECT_EQ(data.submeshes[0].level_count, 0u);
    EXPECT_TRUE(data.detail_indices.empty());

    const std::vector<index> own(data.indices.begin(), data.indices.end());
    make_detail_levels(data);

    const submesh& part = data.submeshes[0];
    ASSERT_GE(part.level_count, 2u);
    ASSERT_LE(part.level_count, kMostDetailLevels);
    uint32_t before = part.idx_cnt;
    float nearer = 0.f;
    size_t kept = 0;
    for (uint32_t level = 0; level < part.level_count; ++level) {
      const detail_level& one = part.levels[level];
      EXPECT_LT(one.idx_cnt, before) << level;
      EXPECT_EQ(one.idx_cnt % 3, 0u) << level;
      EXPECT_GT(one.error, 0.f) << level;
      EXPECT_GE(one.error, nearer) << level;
      /// after the model's own triangles, one level after another
      EXPECT_EQ(one.base_idx, data.indices.size() * 3 + kept) << level;
      ASSERT_LE(kept + one.idx_cnt, data.detail_indices.size()) << level;
      for (uint32_t i = 0; i < one.idx_cnt; ++i) {
        ASSERT_LT(data.detail_indices[kept + i], part.vert_cnt) << level;
      }
      before = one.idx_cnt;
      nearer = one.error;
      kept += one.idx_cnt;
    }
    EXPECT_EQ(kept, data.detail_indices.size());
    /// the first has about half of the part's triangles
    EXPECT_LE(part.levels[0].idx_cnt, part.idx_cnt * 3 / 4);

    /// and the model's own shape is as it was, for whoever picks or collides with it
    ASSERT_EQ(data.indices.size(), own.size());
    for (size_t i = 0; i < own.size(); ++i) {
      ASSERT_EQ(data.indices[i].v0, own[i].v0);
      ASSERT_EQ(data.indices[i].v1, own[i].v1);
      ASSERT_EQ(data.indices[i].v2, own[i].v2);
    }

    /// asked again, they are made again and not added to
    const size_t once = data.detail_indices.size();
    make_detail_levels(data);
    EXPECT_EQ(data.detail_indices.size(), once);
  }

  TEST_F(detail_level_tests, a_part_too_small_or_with_a_bad_corner_has_none) {
    /// 4 by 6 quads: 48 triangles
    model_data few = ball(4, 6);
    ASSERT_LT(few.submeshes[0].idx_cnt, kLeastDetailTriangles * 3);
    make_detail_levels(few);
    EXPECT_EQ(few.submeshes[0].level_count, 0u);
    EXPECT_TRUE(few.detail_indices.empty());

    model_data bad = ball(32, 48);
    bad.indices[7].v1 = static_cast<uint32_t>(bad.vertices.size()) + 5;
    make_detail_levels(bad);
    EXPECT_EQ(bad.submeshes[0].level_count, 0u);
    EXPECT_TRUE(bad.detail_indices.empty());
  }

  TEST_F(detail_level_tests, an_imported_model_has_them_unless_it_is_asked_for_none) {
    const filepath file{ "tests/resources/models/suzanne3.fbx" };
    const model_import_result with = import(file);
    ASSERT_TRUE(with.data.has_value()) << with.error;
    size_t kept = 0;
    bool some = false;
    for (const submesh& part : with.data->submeshes) {
      if (part.idx_cnt < kLeastDetailTriangles * 3) {
        EXPECT_EQ(part.level_count, 0u) << part.name;
      }
      some = some || part.level_count > 0;
      for (uint32_t level = 0; level < part.level_count; ++level) {
        kept += part.levels[level].idx_cnt;
      }
    }
    EXPECT_TRUE(some);
    EXPECT_EQ(kept, with.data->detail_indices.size());

    const model_import_result without = import(file, { .detail_levels = false });
    ASSERT_TRUE(without.data.has_value()) << without.error;
    EXPECT_TRUE(without.data->detail_indices.empty());
    for (const submesh& part : without.data->submeshes) {
      EXPECT_EQ(part.level_count, 0u) << part.name;
    }
    EXPECT_EQ(without.data->indices.size(), with.data->indices.size());
  }

  /// a level's error as a view sees it: its share of the part's size, times the size, over
  ///  the distance to the nearest the part can be, through the lens. with errors of 0.01,
  ///  0.02 and 0.04, a box one across and 0.002 allowed, the levels begin 3.37, 5.87 and
  ///  10.87 away
  TEST_F(detail_level_tests, the_level_drawn_is_the_coarsest_whose_error_the_view_allows) {
    const draw_call call = draw_with_levels(1);
    EXPECT_EQ(detail_level_of(call, ahead(2.f), kView), 0u);
    EXPECT_EQ(detail_level_of(call, ahead(3.2f), kView), 0u);
    EXPECT_EQ(detail_level_of(call, ahead(3.5f), kView), 1u);
    EXPECT_EQ(detail_level_of(call, ahead(5.7f), kView), 1u);
    EXPECT_EQ(detail_level_of(call, ahead(6.f), kView), 2u);
    EXPECT_EQ(detail_level_of(call, ahead(10.7f), kView), 2u);
    EXPECT_EQ(detail_level_of(call, ahead(11.f), kView), 3u);
    EXPECT_EQ(detail_level_of(call, ahead(500.f), kView), 3u);

    /// inside it, or nearly: its own triangles
    EXPECT_EQ(detail_level_of(call, ahead(0.2f), kView), 0u);

    /// a longer lens makes it larger in the view: four times the lens, four times as far
    detail_view long_lens = kView;
    long_lens.lens = 4.f;
    EXPECT_EQ(detail_level_of(call, ahead(7.f), long_lens), 0u);
    EXPECT_EQ(detail_level_of(call, ahead(12.f), long_lens), 1u);

    /// more error allowed, coarser sooner
    detail_view loose = kView;
    loose.error = 0.02f;
    EXPECT_EQ(detail_level_of(call, ahead(2.f), loose), 3u);

    /// from somewhere else it is the distance from there
    detail_view elsewhere = kView;
    elsewhere.eye = { 0.f, 0.f, -18.f };
    EXPECT_EQ(detail_level_of(call, ahead(20.f), elsewhere), 0u);

    /// a view that allows none, one with no camera, and a thing with no bound
    detail_view exact = kView;
    exact.error = 0.f;
    EXPECT_EQ(detail_level_of(call, ahead(500.f), exact), 0u);
    EXPECT_EQ(detail_level_of(call, ahead(500.f), detail_view{}), 0u);
    EXPECT_EQ(detail_level_of(call, instance_bound{}, kView), 0u);

    /// and a part with no levels
    draw_call plain;
    plain.instance_count = 1;
    EXPECT_EQ(detail_level_of(plain, ahead(500.f), kView), 0u);
  }

  /// hides_past is the whole thing's radius over the share of the view it is drawn down
  ///  to: how far away it is that small through a lens of 1. here 10
  TEST_F(detail_level_tests, a_thing_under_the_size_it_is_drawn_down_to_is_hidden) {
    const draw_call call = draw_with_levels(1);
    instance_bound near_enough = ahead(9.f);
    near_enough.hides_past = 10.f;
    instance_bound too_far = ahead(11.f);
    too_far.hides_past = 10.f;
    EXPECT_NE(detail_level_of(call, near_enough, kView), kDetailHidden);
    EXPECT_EQ(detail_level_of(call, too_far, kView), kDetailHidden);

    /// twice the lens, twice as far
    detail_view long_lens = kView;
    long_lens.lens = 2.f;
    EXPECT_NE(detail_level_of(call, too_far, long_lens), kDetailHidden);

    /// hidden all the same in a view that draws everything at its full detail, and by a
    ///  part with no levels
    detail_view exact = kView;
    exact.error = 0.f;
    EXPECT_EQ(detail_level_of(call, too_far, exact), kDetailHidden);
    draw_call plain;
    plain.instance_count = 1;
    EXPECT_EQ(detail_level_of(plain, too_far, kView), kDetailHidden);

    /// and never with no size set
    EXPECT_EQ(detail_level_of(call, ahead(5000.f), kView), 3u);
  }

  TEST_F(detail_level_tests, a_view_that_does_not_narrow_goes_by_size_and_not_by_how_far) {
    const draw_call call = draw_with_levels(1);
    detail_view flat = kView;
    flat.flat = true;
    /// as large in it near as far: hidden or drawn by its size alone
    for (const float away : { 2.f, 5000.f }) {
      instance_bound slight = ahead(away);
      slight.hides_past = 0.5f;
      instance_bound wide = ahead(away);
      wide.hides_past = 2.f;
      EXPECT_EQ(detail_level_of(call, slight, flat), kDetailHidden) << away;
      EXPECT_NE(detail_level_of(call, wide, flat), kDetailHidden) << away;
      EXPECT_EQ(detail_level_of(call, wide, flat), detail_level_of(call, ahead(2.f), flat)) << away;
    }
  }

  TEST_F(detail_level_tests, a_views_stretch_of_a_draw_is_in_the_order_of_its_levels) {
    /// one draw of a part with levels, its instances near and far by turns, one of them
    ///  past the size it is drawn down to; then a draw of a part with none
    std::array<draw_call, 2> draws = { draw_with_levels(7), draw_call{} };
    draws[1].base_instance = 7;
    draws[1].instance_count = 2;
    const std::array<float, 9> distances = { 20.f, 2.f, 7.f, 4.f, 2.5f, 30.f, 6.5f, 3.f, 40.f };
    std::array<instance_bound, 9> bounds{};
    for (size_t i = 0; i < bounds.size(); ++i) {
      bounds[i] = ahead(distances[i]);
    }
    bounds[5].hides_past = 25.f;

    ostd::vector<uint32_t> visible;
    culled_draws seen;
    cull_draws(draws, bounds, everything(), visible, seen, kView);
    ASSERT_TRUE(seen.made);
    ASSERT_EQ(seen.ranges.size(), 2u);
    ASSERT_EQ(seen.levels.size(), 2u);

    /// 2 and 2.5 at the part's own triangles, 4 at the first level, 7 and 6.5 at the
    ///  second, 20 at the third, and the one 30 away not at all
    EXPECT_EQ(seen.ranges[0].first, 0u);
    ASSERT_EQ(seen.ranges[0].count, 6u);
    EXPECT_EQ(seen.levels[0], (std::array<uint32_t, kMostDetailLevels + 1>{ 2u, 1u, 2u, 1u, 0u }));
    const std::array<uint32_t, 6> expected = { 1u, 4u, 3u, 2u, 6u, 0u };
    for (size_t i = 0; i < expected.size(); ++i) {
      EXPECT_EQ(visible[i], expected[i]) << i;
    }
    /// each is where the one-instance answer puts it
    uint32_t place = 0;
    for (uint32_t level = 0; level <= kMostDetailLevels; ++level) {
      for (uint32_t n = 0; n < seen.levels[0][level]; ++n, ++place) {
        EXPECT_EQ(detail_level_of(draws[0], bounds[visible[place]], kView), level) << place;
      }
    }
    EXPECT_EQ(seen.hidden, 1u);
    EXPECT_EQ(seen.coarser, 4u);

    /// the part with no levels is all at its own triangles, however far
    EXPECT_EQ(seen.ranges[1].first, 6u);
    EXPECT_EQ(seen.ranges[1].count, 2u);
    EXPECT_EQ(seen.levels[1][0], 2u);
    EXPECT_EQ(seen.passed, 8u);

    /// another view, from among the far ones, takes other levels of the same things
    detail_view from_behind = kView;
    from_behind.eye = { 0.f, 0.f, -21.f };
    visible.clear();
    cull_draws(draws, bounds, everything(), visible, seen, from_behind);
    ASSERT_EQ(seen.ranges[0].count, 7u);
    EXPECT_EQ(detail_level_of(draws[0], bounds[0], from_behind), 0u);
    EXPECT_EQ(detail_level_of(draws[0], bounds[1], from_behind), 3u);
    EXPECT_EQ(seen.levels[0][0], 1u);
    EXPECT_EQ(visible[0], 0u);
    EXPECT_EQ(seen.hidden, 0u);

    /// and a view that chooses nothing draws them all as they were gathered
    visible.clear();
    cull_draws(draws, bounds, everything(), visible, seen);
    ASSERT_EQ(seen.ranges[0].count, 7u);
    EXPECT_EQ(seen.levels[0][0], 7u);
    EXPECT_EQ(seen.coarser, 0u);
    EXPECT_EQ(seen.hidden, 0u);
    for (uint32_t i = 0; i < 7; ++i) {
      EXPECT_EQ(visible[i], i);
    }
  }

}  // namespace other
