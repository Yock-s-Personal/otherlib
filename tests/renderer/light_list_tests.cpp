/**
 * \file tests/renderer/light_list_tests.cpp
 *
 * the lists of lights a view's cells have: that a light is in the cell of every place it
 * reaches, found as the shader finds it, that it is not in the cells it is not seen in,
 * and when a view has no lists at all
 **/
#include <algorithm>
#include <cmath>
#include <span>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <gtest/gtest.h>

#include "data-structures/std_container.hpp"

#include "renderer/gpu_structs.hpp"
#include "renderer/light_lists.hpp"

#include "other_test.hpp"

namespace other {

  class light_list_tests : public other_test {
   protected:
    /// the same numbers each run
    struct dice {
      uint32_t state = 20261207u;

      float between(const float low, const float high) {
        state = state * 1664525u + 1013904223u;
        return low + (high - low) * static_cast<float>(state >> 8) / 16777216.f;
      }
    };

    static gpu::light point_at(const glm::vec3& place, const float range) {
      return gpu::light{
        .position = glm::vec4(place, 1.f),
        .color = glm::vec4(1.f),
        .range = range,
        .light_type = gpu::light::kPoint,
      };
    }

    /// from a place ten back and five up, looking along -z
    static light_list_view looking_ahead(const glm::vec3& eye = { 0.f, 5.f, 10.f }) {
      return light_list_view{
        .view = glm::lookAt(eye, eye + glm::vec3{ 0.f, 0.f, -1.f }, glm::vec3{ 0.f, 1.f, 0.f }),
        .projection = glm::perspective(glm::radians(60.f), 16.f / 9.f, 0.1f, 200.f),
        .near_plane = 0.1f,
        .far_plane = 200.f,
      };
    }

    /// whether the view draws a place at all
    static bool drawn(const light_lists& lists, const light_list_view& view, const glm::vec3& place) {
      const glm::vec4 clip = lists.to_view * glm::vec4(place, 1.f);
      return clip.w > view.near_plane && clip.w < view.far_plane && std::abs(clip.x) < clip.w && std::abs(clip.y) < clip.w;
    }

    /// a place's cell, line for line as calculate_lighting in scene-lighting.glsl finds it
    static uint32_t cell_of(const light_lists& lists, const glm::vec3& place) {
      const glm::ivec3 cells{ lists.grid };
      const glm::vec4 clip = lists.to_view * glm::vec4(place, 1.f);
      const float depth = std::max(clip.w, 1e-6f);
      const glm::ivec2 across = glm::clamp(glm::ivec2((glm::vec2(clip) / depth * 0.5f + 0.5f) * glm::vec2(cells)), glm::ivec2(0), glm::ivec2(cells) - 1);
      const int32_t deep = std::clamp(static_cast<int32_t>(std::floor(std::log(depth) * lists.depth_scale + lists.depth_bias)), 0, cells.z - 1);
      return static_cast<uint32_t>((deep * cells.y + across.y) * cells.x + across.x);
    }

    static std::span<const uint32_t> lights_of(const light_lists& lists, const uint32_t cell) {
      return std::span<const uint32_t>{ lists.packed.data() + lists.packed[cell * 2], lists.packed[cell * 2 + 1] };
    }

    static bool listed(const light_lists& lists, const glm::vec3& place, const uint32_t light) {
      const std::span<const uint32_t> in = lights_of(lists, cell_of(lists, place));
      return std::ranges::find(in, light) != in.end();
    }
  };

  TEST_F(light_list_tests, every_light_that_reaches_a_place_is_in_its_cell) {
    /// lights all round the camera: before it, beside it, behind it, some with it inside
    dice rolls;
    ostd::vector<gpu::light> lights;
    for (uint32_t i = 0; i < 300; ++i) {
      gpu::light lit = point_at({ rolls.between(-40.f, 40.f), rolls.between(-2.f, 12.f), rolls.between(-90.f, 20.f) }, rolls.between(0.5f, 14.f));
      if (i % 3 == 0) {
        lit.light_type = gpu::light::kSpot;
        lit.direction = { 0.f, -1.f, 0.f, 0.f };
      }
      lights.push_back(lit);
    }
    const light_list_view view = looking_ahead();
    light_lists lists;
    make_light_lists(lights, view, lists);
    ASSERT_EQ(lists.grid, glm::uvec3(kLightGridAcross, kLightGridDown, kLightGridDeep));
    ASSERT_EQ(lists.packed.size(), static_cast<size_t>(kLightGridCells) * 2 + lists.listed);

    uint32_t places = 0;
    uint32_t reached = 0;
    for (uint32_t i = 0; i < 20000; ++i) {
      const glm::vec3 place{ rolls.between(-50.f, 50.f), rolls.between(-10.f, 20.f), rolls.between(-150.f, 10.f) };
      if (!drawn(lists, view, place)) {
        continue;
      }
      ++places;
      for (uint32_t l = 0; l < lights.size(); ++l) {
        if (glm::distance(place, glm::vec3(lights[l].position)) >= lights[l].range) {
          continue;
        }
        ++reached;
        ASSERT_TRUE(listed(lists, place, l)) << "light " << l << " reaches (" << place.x << ", " << place.y << ", " << place.z << ") and is not in its cell";
      }
    }
    /// the test tested something, and the lists are a part of every light in every cell
    EXPECT_GT(places, 3000u);
    EXPECT_GT(reached, 3000u);
    EXPECT_LT(lists.listed, lights.size() * kLightGridCells / 5);
  }

  TEST_F(light_list_tests, a_light_is_in_no_cell_its_reach_is_not_seen_in) {
    const ostd::vector<gpu::light> lights{ point_at({ -8.f, 5.f, 0.f }, 1.f) };
    light_lists lists;
    make_light_lists(lights, looking_ahead(), lists);
    ASSERT_NE(lists.grid.x, 0u);

    EXPECT_TRUE(listed(lists, { -8.f, 5.f, 0.f }, 0));
    /// across the view from it
    EXPECT_FALSE(listed(lists, { 8.f, 5.f, 0.f }, 0));
    /// above it
    EXPECT_FALSE(listed(lists, { -8.f, 10.f, 0.f }, 0));
    /// the same way from the eye and five times as far
    EXPECT_FALSE(listed(lists, { -40.f, 5.f, -40.f }, 0));
    /// and nearer
    EXPECT_FALSE(listed(lists, { -1.6f, 5.f, 8.f }, 0));
    EXPECT_LE(lists.listed, 4u * 4u * 3u);
    /// the nearest depth is one cell, and the rest are cut by ratio out to the far plane
    EXPECT_EQ(cell_of(lists, { 0.f, 5.f, 9.5f }) / (kLightGridAcross * kLightGridDown), 0u);
    EXPECT_EQ(cell_of(lists, { 0.f, 5.f, 9.2f }) / (kLightGridAcross * kLightGridDown), 0u);
    EXPECT_EQ(cell_of(lists, { 0.f, 5.f, 8.8f }) / (kLightGridAcross * kLightGridDown), 1u);
    EXPECT_EQ(cell_of(lists, { 0.f, 5.f, -189.f }) / (kLightGridAcross * kLightGridDown), kLightGridDeep - 1);
  }

  TEST_F(light_list_tests, a_light_behind_the_camera_is_in_no_cell) {
    const ostd::vector<gpu::light> lights{ point_at({ 0.f, 5.f, 30.f }, 5.f) };
    light_lists lists;
    make_light_lists(lights, looking_ahead(), lists);
    /// there are lists, and they are empty: the shading goes through no light and not
    ///  through all of them
    EXPECT_NE(lists.grid.x, 0u);
    EXPECT_EQ(lists.listed, 0u);
    EXPECT_TRUE(lights_of(lists, cell_of(lists, { 0.f, 5.f, 0.f })).empty());
  }

  TEST_F(light_list_tests, a_light_the_camera_is_inside_is_in_the_cells_near_it) {
    const glm::vec3 eye{ 0.f, 5.f, 10.f };
    const ostd::vector<gpu::light> lights{ point_at(eye + glm::vec3{ 0.5f, -0.5f, 1.f }, 6.f) };
    light_lists lists;
    make_light_lists(lights, looking_ahead(eye), lists);
    ASSERT_NE(lists.grid.x, 0u);

    EXPECT_TRUE(listed(lists, eye + glm::vec3{ 0.f, 0.f, -0.2f }, 0));
    EXPECT_TRUE(listed(lists, eye + glm::vec3{ 2.f, 1.f, -2.5f }, 0));
    EXPECT_TRUE(listed(lists, eye + glm::vec3{ -3.f, -1.5f, -3.4f }, 0));
    EXPECT_FALSE(listed(lists, eye + glm::vec3{ 0.f, 0.f, -40.f }, 0));
  }

  TEST_F(light_list_tests, a_directional_light_is_in_every_cell) {
    gpu::light sunlike{};
    sunlike.direction = { 0.f, 1.f, 0.f, 0.f };
    sunlike.color = glm::vec4(1.f);
    sunlike.light_type = gpu::light::kDirection;
    /// among lamps: by itself it is every light in every cell, which has no lists
    ostd::vector<gpu::light> lights;
    for (uint32_t i = 0; i < 6; ++i) {
      lights.push_back(point_at({ static_cast<float>(i) * 3.f - 8.f, 5.f, 0.f }, 2.f));
    }
    lights.insert(lights.begin() + 1, sunlike);
    light_lists lists;
    make_light_lists(lights, looking_ahead(), lists);
    ASSERT_NE(lists.grid.x, 0u);
    for (uint32_t cell = 0; cell < kLightGridCells; ++cell) {
      const std::span<const uint32_t> in = lights_of(lists, cell);
      ASSERT_TRUE(std::ranges::find(in, 1u) != in.end()) << "cell " << cell;
    }
  }

  TEST_F(light_list_tests, a_cells_lights_are_in_the_lights_own_order) {
    dice rolls;
    ostd::vector<gpu::light> lights;
    for (uint32_t i = 0; i < 40; ++i) {
      lights.push_back(point_at({ rolls.between(-3.f, 3.f), 5.f, rolls.between(-3.f, 3.f) }, 6.f));
    }
    light_lists lists;
    make_light_lists(lights, looking_ahead(), lists);
    ASSERT_NE(lists.grid.x, 0u);
    const std::span<const uint32_t> in = lights_of(lists, cell_of(lists, { 0.f, 5.f, 0.f }));
    ASSERT_EQ(in.size(), lights.size());
    EXPECT_TRUE(std::ranges::is_sorted(in));
  }

  TEST_F(light_list_tests, lights_that_all_reach_everything_have_no_lists) {
    ostd::vector<gpu::light> lights;
    for (uint32_t i = 0; i < 256; ++i) {
      lights.push_back(point_at({ static_cast<float>(i) * 0.1f, 5.f, 0.f }, 1000.f));
    }
    light_lists lists;
    make_light_lists(lights, looking_ahead(), lists);
    EXPECT_EQ(lists.grid.x, 0u);
    EXPECT_TRUE(lists.packed.empty());

    /// a few of them among many that reach little are listed: each is in every cell
    for (uint32_t i = 8; i < 256; ++i) {
      lights[i].range = 1.f;
    }
    make_light_lists(lights, looking_ahead(), lists);
    ASSERT_NE(lists.grid.x, 0u);
    EXPECT_GE(lists.listed, static_cast<size_t>(8) * kLightGridCells);
    EXPECT_LT(lists.listed, static_cast<size_t>(9) * kLightGridCells);
  }

  TEST_F(light_list_tests, a_view_with_no_vanishing_point_or_no_lights_has_no_lists) {
    const ostd::vector<gpu::light> lights{ point_at({ 0.f, 5.f, 0.f }, 2.f) };
    light_list_view flat = looking_ahead();
    flat.projection = glm::ortho(-10.f, 10.f, -10.f, 10.f, 0.1f, 200.f);
    light_lists lists;
    make_light_lists(lights, flat, lists);
    EXPECT_EQ(lists.grid.x, 0u);

    make_light_lists({}, looking_ahead(), lists);
    EXPECT_EQ(lists.grid.x, 0u);
  }

}  // namespace other
