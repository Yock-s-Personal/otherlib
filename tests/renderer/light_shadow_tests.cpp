/**
 * \file tests/renderer/light_shadow_tests.cpp
 *
 * the lamps' shadow maps: how the one texture is cut up, which lamps a view gives a map,
 * and that a lamp's map holds what is in its cone
 **/
#include <array>
#include <cmath>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <gtest/gtest.h>

#include "math/bounding_box.hpp"
#include "math/frustum.hpp"

#include "renderer/gpu_structs.hpp"
#include "renderer/light_shadows.hpp"

#include "other_test.hpp"

namespace other {

  class light_shadow_tests : public other_test {
   protected:
    /// a spot light at a place along x, shining down, its cone 60 degrees wide
    static gpu::light spot_at(const float x, const float range = 10.f) {
      return gpu::light{
        .position = { x, 5.f, 0.f, 1.f },
        .direction = { 0.f, -1.f, 0.f, 0.f },
        .color = glm::vec4(1.f),
        .range = range,
        .cone_edge = std::cos(glm::radians(30.f)),
        .cone_scale = 1.f,
        .light_type = gpu::light::kSpot,
      };
    }

    static bool in_cell(const glm::vec4& placed, const glm::vec4& cell) {
      constexpr float kSlack = 1e-4f;
      const glm::vec3 at = glm::vec3(placed) / placed.w;
      return placed.w > 0.f && at.x >= cell.x - kSlack && at.x <= cell.x + cell.z + kSlack && at.y >= cell.y - kSlack && at.y <= cell.y + cell.w + kSlack && at.z >= -kSlack && at.z <= 1.f + kSlack;
    }
  };

  TEST_F(light_shadow_tests, the_texture_is_cut_by_how_many_lamps_may_have_a_map) {
    EXPECT_EQ(light_shadow_grid(0), 1u);
    EXPECT_EQ(light_shadow_grid(1), 1u);
    EXPECT_EQ(light_shadow_grid(2), 2u);
    EXPECT_EQ(light_shadow_grid(4), 2u);
    EXPECT_EQ(light_shadow_grid(5), 3u);
    EXPECT_EQ(light_shadow_grid(9), 3u);
    EXPECT_EQ(light_shadow_grid(16), 4u);
    EXPECT_EQ(light_shadow_grid(400), 4u);

    EXPECT_EQ(light_shadow_cell(0, 1), glm::vec4(0.f, 0.f, 1.f, 1.f));
    /// no two maps have the same part, and every part is inside the texture
    for (uint32_t grid = 1; grid <= 4; ++grid) {
      for (uint32_t i = 0; i < grid * grid; ++i) {
        const glm::vec4 cell = light_shadow_cell(i, grid);
        EXPECT_FLOAT_EQ(cell.z, 1.f / static_cast<float>(grid));
        EXPECT_GE(cell.x, 0.f);
        EXPECT_LE(cell.x + cell.z, 1.f + 1e-6f);
        EXPECT_LE(cell.y + cell.w, 1.f + 1e-6f);
        for (uint32_t before = 0; before < i; ++before) {
          EXPECT_NE(glm::vec2(light_shadow_cell(before, grid)), glm::vec2(cell)) << before << " and " << i << " of " << grid;
        }
      }
    }
  }

  TEST_F(light_shadow_tests, the_nearest_lamps_that_cast_have_a_map) {
    /// six lights along x: a point light, a spot light that does not cast, and four that do
    std::array<gpu::light, 6> lights = { spot_at(1.f), spot_at(2.f), spot_at(30.f), spot_at(4.f), spot_at(-3.f), spot_at(8.f) };
    lights[0].light_type = gpu::light::kPoint;
    const std::array<uint8_t, 6> casts = { 1, 0, 1, 1, 1, 1 };

    light_shadow_view view{ .eye = { 0.f, 1.f, 0.f }, .most = 3 };
    const light_shadows chosen = choose_light_shadows(lights, casts, view);
    EXPECT_EQ(chosen.grid, 2u);
    ASSERT_EQ(chosen.count, 3u);
    /// the nearest to the eye first: at -3, at 4, at 8. the one at 30 has none
    EXPECT_EQ(chosen.lights[0].light, 4u);
    EXPECT_EQ(chosen.lights[1].light, 3u);
    EXPECT_EQ(chosen.lights[2].light, 5u);

    /// with room for all that cast, all four have one, and no more than may
    view.most = 16;
    EXPECT_EQ(choose_light_shadows(lights, casts, view).count, 4u);
    view.most = 0;
    EXPECT_EQ(choose_light_shadows(lights, casts, view).count, 0u);
    view.most = 400;
    EXPECT_EQ(choose_light_shadows(lights, casts, view).count, 4u);

    /// a list of who casts that is shorter than the lights: the last do not
    view.most = 16;
    EXPECT_EQ(choose_light_shadows(lights, std::span<const uint8_t>{ casts.data(), 4 }, view).count, 2u);
    EXPECT_EQ(choose_light_shadows(lights, {}, view).count, 0u);
  }

  TEST_F(light_shadow_tests, a_lamp_whose_reach_the_view_does_not_see_has_no_map) {
    const std::array<gpu::light, 3> lights = { spot_at(0.f), spot_at(100.f), spot_at(14.f) };
    const std::array<uint8_t, 3> casts = { 1, 1, 1 };

    /// what is seen is a box 5 each way round the origin: the lamp at 14 reaches into it
    ///  (its range is 10), the one at 100 does not
    frustum seen;
    seen.set_from_box(bounding_box{ glm::vec3(-5.f), glm::vec3(5.f) });
    const light_shadow_view view{ .seen = &seen, .eye = { 0.f, 0.f, 0.f }, .most = 4 };
    const light_shadows chosen = choose_light_shadows(lights, casts, view);
    ASSERT_EQ(chosen.count, 2u);
    EXPECT_EQ(chosen.lights[0].light, 0u);
    EXPECT_EQ(chosen.lights[1].light, 2u);
  }

  TEST_F(light_shadow_tests, a_lamps_map_holds_its_cone_and_is_in_its_own_part) {
    std::array<gpu::light, 4> lights = { spot_at(0.f), spot_at(3.f), spot_at(6.f), spot_at(9.f) };
    /// one shining level and one along a slant, as well as straight down
    lights[1].direction = { 1.f, 0.f, 0.f, 0.f };
    lights[2].direction = glm::vec4(glm::normalize(glm::vec3(0.3f, -0.6f, 0.7f)), 0.f);
    const std::array<uint8_t, 4> casts = { 1, 1, 1, 1 };
    const light_shadow_view view{ .eye = { 0.f, 1.f, 0.f }, .most = 4 };
    const light_shadows chosen = choose_light_shadows(lights, casts, view);
    ASSERT_EQ(chosen.count, 4u);

    for (uint32_t i = 0; i < chosen.count; ++i) {
      const gpu::light& light = lights[chosen.lights[i].light];
      const glm::vec4 cell = light_shadow_cell(i, chosen.grid);
      const glm::vec3 from = glm::vec3(light.position);
      const glm::vec3 along = glm::normalize(glm::vec3(light.direction));
      /// two ways across the cone
      const glm::vec3 side = glm::normalize(glm::cross(along, std::abs(along.y) > 0.9f ? glm::vec3(1.f, 0.f, 0.f) : glm::vec3(0.f, 1.f, 0.f)));
      const glm::vec3 other_side = glm::cross(along, side);
      const float edge = std::tan(glm::radians(30.f));

      float nearer = -1.f;
      for (const float away : { 0.2f, 1.f, 5.f, 9.9f }) {
        for (const glm::vec2 across : { glm::vec2(0.f), glm::vec2(1.f, 0.f), glm::vec2(-1.f, 0.f), glm::vec2(0.f, 1.f), glm::vec2(0.f, -1.f) }) {
          const glm::vec3 place = from + along * away + (side * across.x + other_side * across.y) * (edge * away);
          const glm::vec4 placed = chosen.lights[i].to_map * glm::vec4(place, 1.f);
          EXPECT_TRUE(in_cell(placed, cell)) << "lamp " << i << ", " << away << " away";
          /// and what its map is drawn with has the same place inside -1 to 1
          const glm::vec4 clip = chosen.lights[i].light_space * glm::vec4(place, 1.f);
          EXPECT_LE(std::max(std::abs(clip.x), std::abs(clip.y)), clip.w * (1.f + 1e-4f));
        }
        /// a place farther from the lamp is deeper in its map
        const glm::vec4 middle = chosen.lights[i].to_map * glm::vec4(from + along * away, 1.f);
        EXPECT_GT(middle.z / middle.w, nearer);
        nearer = middle.z / middle.w;
      }

      /// behind the lamp, and past its range, there is nothing of it
      const glm::vec4 behind = chosen.lights[i].to_map * glm::vec4(from - along, 1.f);
      EXPECT_LE(behind.w, 0.f);
      const glm::vec4 past = chosen.lights[i].to_map * glm::vec4(from + along * 12.f, 1.f);
      EXPECT_GT(past.z / past.w, 1.f);
    }
  }

  TEST_F(light_shadow_tests, a_very_wide_cone_has_a_map_of_its_middle) {
    /// the map is a little wider than the cone, and never wider than it can be drawn
    EXPECT_NEAR(spot_shadow_half_width(std::cos(glm::radians(30.f))), glm::radians(30.f) * kLightShadowMargin, 1e-5f);
    EXPECT_NEAR(spot_shadow_half_width(std::cos(glm::radians(89.f))), glm::radians(kWidestLightShadow * 0.5f), 1e-5f);
    EXPECT_NEAR(spot_shadow_half_width(-1.f), glm::radians(kWidestLightShadow * 0.5f), 1e-5f);

    /// a lamp shining straight up or down still has a map: no number of it is not a number
    for (const float way : { -1.f, 1.f }) {
      gpu::light light = spot_at(0.f);
      light.direction = { 0.f, way, 0.f, 0.f };
      const glm::mat4 space = spot_light_space(light);
      for (glm::length_t column = 0; column < 4; ++column) {
        for (glm::length_t row = 0; row < 4; ++row) {
          EXPECT_TRUE(std::isfinite(space[column][row])) << column << ", " << row;
        }
      }
    }
  }

}  // namespace other
