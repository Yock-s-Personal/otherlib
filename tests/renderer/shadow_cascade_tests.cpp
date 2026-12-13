/**
 * \file tests/renderer/shadow_cascade_tests.cpp
 *
 * the sun's shadow map as cascades: where each is in the texture, how far each reaches,
 * that each holds its slice of the view and what stands towards the sun of it, and that
 * its texels stay where they are in the world as the camera moves and turns
 **/
#include <array>
#include <cmath>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <gtest/gtest.h>

#include "renderer/shadow_cascades.hpp"

#include "other_test.hpp"

namespace other {

  class shadow_cascade_tests : public other_test {
   protected:
    constexpr static float kNearPlane = 0.1f;
    constexpr static float kFarPlane = 100.f;

    /// a camera at a place, looking a way, as wide as a window twice as wide as it is high
    static cascade_view seen_from(const glm::vec3& eye, const glm::vec3& along) {
      return cascade_view{
        .view = glm::lookAt(eye, eye + along, glm::vec3(0.f, 1.f, 0.f)),
        .projection = glm::perspective(glm::radians(60.f), 2.f, kNearPlane, kFarPlane),
        .to_sun = glm::normalize(glm::vec3(0.4f, 0.8f, 0.3f)),
        .distance = kFarPlane,
        .caster_reach = 100.f,
        .map_size = { 4096, 4096 },
      };
    }

    /// a place the camera sees: across and up as shares of the view's half width and
    ///  height, and how far along its forward
    static glm::vec3 place_in_view(const cascade_view& seen, const float across, const float up, const float away) {
      const glm::mat4 camera_world = glm::inverse(seen.view);
      const glm::vec3 in_view{ across * away / seen.projection[0][0], up * away / seen.projection[1][1], -away };
      return glm::vec3(camera_world * glm::vec4(in_view, 1.f));
    }

    static bool in_cell(const glm::vec3& at, const glm::vec4& cell) {
      constexpr float kSlack = 1e-4f;
      return at.x >= cell.x - kSlack && at.x <= cell.x + cell.z + kSlack && at.y >= cell.y - kSlack && at.y <= cell.y + cell.w + kSlack && at.z >= -kSlack && at.z <= 1.f + kSlack;
    }
  };

  TEST_F(shadow_cascade_tests, one_cascade_has_the_whole_map_and_more_a_quarter_each) {
    EXPECT_EQ(cascade_cell(0, 1), glm::vec4(0.f, 0.f, 1.f, 1.f));
    for (uint32_t count = 2; count <= kMostCascades; ++count) {
      for (uint32_t i = 0; i < count; ++i) {
        const glm::vec4 cell = cascade_cell(i, count);
        EXPECT_EQ(glm::vec2(cell.z, cell.w), glm::vec2(0.5f));
        EXPECT_TRUE(cell.x == 0.f || cell.x == 0.5f);
        EXPECT_TRUE(cell.y == 0.f || cell.y == 0.5f);
        for (uint32_t other_one = 0; other_one < i; ++other_one) {
          EXPECT_NE(glm::vec2(cascade_cell(other_one, count)), glm::vec2(cell)) << i << " and " << other_one << " of " << count;
        }
      }
    }
  }

  TEST_F(shadow_cascade_tests, each_cascade_reaches_farther_and_the_last_to_the_distance) {
    for (uint32_t count = 1; count <= kMostCascades; ++count) {
      float before = 0.f;
      for (uint32_t i = 0; i < count; ++i) {
        const float reach = cascade_reach(i, count, 80.f);
        EXPECT_GT(reach, before) << i << " of " << count;
        before = reach;
      }
      EXPECT_FLOAT_EQ(before, 80.f);
    }

    /// as many as are asked for, between one and the most there can be
    EXPECT_EQ(fit_shadow_cascades(seen_from({ 0.f, 2.f, 0.f }, { 0.f, 0.f, -1.f }), 0).count, 1u);
    EXPECT_EQ(fit_shadow_cascades(seen_from({ 0.f, 2.f, 0.f }, { 0.f, 0.f, -1.f }), 3).count, 3u);
    EXPECT_EQ(fit_shadow_cascades(seen_from({ 0.f, 2.f, 0.f }, { 0.f, 0.f, -1.f }), 9).count, kMostCascades);
  }

  TEST_F(shadow_cascade_tests, a_cascade_holds_its_slice_of_the_view_and_what_stands_towards_the_sun) {
    const std::array<glm::vec3, 3> ways = { glm::vec3(0.f, 0.f, -1.f), glm::normalize(glm::vec3(1.f, -0.5f, 0.3f)), glm::normalize(glm::vec3(-0.2f, 0.9f, 0.4f)) };
    for (const glm::vec3& way : ways) {
      const cascade_view seen = seen_from({ 12.f, 3.f, -7.f }, way);
      for (uint32_t count = 1; count <= kMostCascades; ++count) {
        const shadow_cascades fitted = fit_shadow_cascades(seen, count);
        ASSERT_EQ(fitted.count, count);
        for (uint32_t i = 0; i < count; ++i) {
          const shadow_cascade& cascade = fitted.cascades[i];
          const glm::vec4 cell = cascade_cell(i, count);
          /// from where the one before begins to go over into it, to its own reach
          const float from = i == 0 ? kNearPlane : fitted.cascades[i - 1].reach * (1.f - kCascadeBlend);
          for (const float away : { from, (from + cascade.reach) * 0.5f, cascade.reach }) {
            for (const float across : { -1.f, 0.f, 1.f }) {
              for (const float up : { -1.f, 0.f, 1.f }) {
                const glm::vec3 place = place_in_view(seen, across, up, away);
                const glm::vec3 at = glm::vec3(cascade.to_map * glm::vec4(place, 1.f));
                EXPECT_TRUE(in_cell(at, cell)) << "cascade " << i << " of " << count << ", " << away << " away: " << at.x << " " << at.y << " " << at.z;
                /// and what it is drawn with has the same place inside -1 to 1
                const glm::vec4 clip = cascade.light_space * glm::vec4(place, 1.f);
                EXPECT_LE(std::max(std::abs(clip.x), std::abs(clip.y)), 1.f + 1e-4f);

                /// a thing between the place and the sun is in the map, nearer the sun
                const glm::vec3 caster = glm::vec3(cascade.to_map * glm::vec4(place + seen.to_sun * 90.f, 1.f));
                EXPECT_TRUE(in_cell(caster, cell)) << "cascade " << i << " of " << count << ", a caster: " << caster.z;
                EXPECT_LT(caster.z, at.z);
              }
            }
          }
        }
      }
    }
  }

  TEST_F(shadow_cascade_tests, a_view_that_does_not_narrow_has_its_whole_width_in_each_cascade) {
    cascade_view seen = seen_from({ 12.f, 3.f, -7.f }, glm::normalize(glm::vec3(1.f, -0.5f, 0.3f)));
    seen.projection = glm::ortho(-8.f, 8.f, -4.f, 4.f, kNearPlane, kFarPlane);
    const glm::mat4 camera_world = glm::inverse(seen.view);
    for (uint32_t count = 1; count <= kMostCascades; ++count) {
      const shadow_cascades fitted = fit_shadow_cascades(seen, count);
      ASSERT_EQ(fitted.count, count);
      for (uint32_t i = 0; i < count; ++i) {
        const shadow_cascade& cascade = fitted.cascades[i];
        const glm::vec4 cell = cascade_cell(i, count);
        const float from = i == 0 ? kNearPlane : fitted.cascades[i - 1].reach * (1.f - kCascadeBlend);
        /// as wide at the slice's near end as at its far one
        for (const float away : { from, (from + cascade.reach) * 0.5f, cascade.reach }) {
          for (const float across : { -8.f, 0.f, 8.f }) {
            for (const float up : { -4.f, 0.f, 4.f }) {
              const glm::vec3 place = glm::vec3(camera_world * glm::vec4(across, up, -away, 1.f));
              const glm::vec3 at = glm::vec3(cascade.to_map * glm::vec4(place, 1.f));
              EXPECT_TRUE(in_cell(at, cell)) << "cascade " << i << " of " << count << ", " << away << " away: " << at.x << " " << at.y << " " << at.z;
            }
          }
        }
      }
    }
  }

  TEST_F(shadow_cascade_tests, a_cascades_texels_stay_where_they_are_as_the_camera_moves_and_turns) {
    const shadow_cascades first = fit_shadow_cascades(seen_from({ 0.f, 2.f, 0.f }, { 0.f, 0.f, -1.f }), kMostCascades);
    const shadow_cascades moved = fit_shadow_cascades(seen_from({ 3.137f, 2.5f, -11.71f }, glm::normalize(glm::vec3(0.7f, -0.2f, 0.4f))), kMostCascades);
    const glm::vec3 places[] = { { 0.f, 0.f, 0.f }, { 1.3f, 0.2f, -4.4f }, { -20.f, 5.f, 31.f } };
    for (uint32_t i = 0; i < kMostCascades; ++i) {
      for (const glm::vec3& place : places) {
        /// in texels of the cascade's part of the map: a camera elsewhere and turned puts a
        ///  place a whole number of texels from where the first did
        const glm::vec2 a = glm::vec2(first.cascades[i].to_map * glm::vec4(place, 1.f)) * 4096.f;
        const glm::vec2 b = glm::vec2(moved.cascades[i].to_map * glm::vec4(place, 1.f)) * 4096.f;
        const glm::vec2 apart = a - b;
        EXPECT_NEAR(apart.x, std::round(apart.x), 0.02f) << "cascade " << i;
        EXPECT_NEAR(apart.y, std::round(apart.y), 0.02f) << "cascade " << i;
      }
      /// and it is the same size: a texel covers as much of the world
      EXPECT_NEAR(glm::length(glm::vec3(first.cascades[i].to_map[0][0], first.cascades[i].to_map[1][0], first.cascades[i].to_map[2][0])),
                  glm::length(glm::vec3(moved.cascades[i].to_map[0][0], moved.cascades[i].to_map[1][0], moved.cascades[i].to_map[2][0])), 1e-7f);
    }
  }

}  // namespace other
