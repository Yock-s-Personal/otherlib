/**
 * \file tests/renderer/light_shadow_tests.cpp
 *
 * the lamps' shadow maps: how the one texture is cut up, which lamps a view gives a map,
 * that a spot light's map holds what is in its cone, and that a point light's six hold
 * every way from it where the shader looks for it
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
    static inline const glm::ivec2 kMapSize{ 2048, 2048 };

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

    static gpu::light point_at(const glm::vec3& place, const float range = 10.f) {
      return gpu::light{
        .position = glm::vec4(place, 1.f),
        .color = glm::vec4(1.f),
        .range = range,
        .light_type = gpu::light::kPoint,
      };
    }

    /// a part of the texture in texels as shares of it
    static glm::vec4 as_shares(const glm::ivec4& cell) {
      return glm::vec4(cell) / glm::vec4(kMapSize, kMapSize);
    }

    static bool in_cell(const glm::vec4& placed, const glm::vec4& cell) {
      constexpr float kSlack = 1e-4f;
      const glm::vec3 at = glm::vec3(placed) / placed.w;
      return placed.w > 0.f && at.x >= cell.x - kSlack && at.x <= cell.x + cell.z + kSlack && at.y >= cell.y - kSlack && at.y <= cell.y + cell.w + kSlack && at.z >= -kSlack && at.z <= 1.f + kSlack;
    }

    static bool overlap(const glm::ivec4& a, const glm::ivec4& b) {
      return a.x < b.x + b.z && b.x < a.x + a.z && a.y < b.y + b.w && b.y < a.y + a.w;
    }

    /// which of a point light's maps a place is in, where across it (-1 to 1) and how
    ///  deep (0 to 1): oe_point_light_shadow's sum in scene-lighting.glsl, line for line
    struct found_in_map {
      uint32_t face = 0;
      glm::vec3 at{ 0.f };
    };
    static found_in_map shader_finds(const glm::vec3& from, const float range) {
      const glm::vec3 wide = glm::abs(from);
      uint32_t face = 0;
      glm::vec3 seen{ 0.f };
      if (wide.x >= wide.y && wide.x >= wide.z) {
        face = from.x > 0.f ? 0 : 1;
        seen = glm::vec3(from.x > 0.f ? from.z : -from.z, from.y, wide.x);
      } else if (wide.y >= wide.z) {
        face = from.y > 0.f ? 2 : 3;
        seen = glm::vec3(from.y > 0.f ? from.x : -from.x, from.z, wide.y);
      } else {
        face = from.z > 0.f ? 4 : 5;
        seen = glm::vec3(from.z > 0.f ? -from.x : from.x, from.y, wide.z);
      }
      const float begins = kLightShadowNear;
      const float ends = std::max(range, begins * 2.f);
      const float depth = 0.5f + 0.5f * ((ends + begins) / (ends - begins) - 2.f * ends * begins / ((ends - begins) * seen.z));
      return { face, { seen.x / (seen.z * kPointShadowWiden), seen.y / (seen.z * kPointShadowWiden), depth } };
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

    EXPECT_EQ(light_shadow_cell(0, 1, kMapSize), glm::ivec4(0, 0, 2048, 2048));
    EXPECT_EQ(light_shadow_cell(3, 2, kMapSize), glm::ivec4(1024, 1024, 1024, 1024));
    /// a number of lamps that does not go into the texture's size: whole texels all the same
    EXPECT_EQ(light_shadow_cell(4, 3, kMapSize), glm::ivec4(682, 682, 682, 682));
    /// no two lamps have the same part, and every part is inside the texture
    for (uint32_t grid = 1; grid <= 4; ++grid) {
      for (uint32_t i = 0; i < grid * grid; ++i) {
        const glm::ivec4 cell = light_shadow_cell(i, grid, kMapSize);
        EXPECT_EQ(cell.z, 2048 / static_cast<int32_t>(grid));
        EXPECT_GE(cell.x, 0);
        EXPECT_GE(cell.y, 0);
        EXPECT_LE(cell.x + cell.z, kMapSize.x);
        EXPECT_LE(cell.y + cell.w, kMapSize.y);
        for (uint32_t before = 0; before < i; ++before) {
          EXPECT_FALSE(overlap(light_shadow_cell(before, grid, kMapSize), cell)) << before << " and " << i << " of " << grid;
        }
      }
    }
  }

  TEST_F(light_shadow_tests, a_point_lights_part_is_cut_into_six) {
    const glm::ivec4 lamp = light_shadow_cell(3, 2, kMapSize);
    EXPECT_EQ(point_shadow_cell(lamp, 0), glm::ivec4(1024, 1024, 341, 512));
    EXPECT_EQ(point_shadow_cell(lamp, 5), glm::ivec4(1024 + 682, 1024 + 512, 341, 512));
    for (uint32_t grid = 1; grid <= 4; ++grid) {
      const glm::ivec4 part = light_shadow_cell(grid * grid - 1, grid, kMapSize);
      for (uint32_t face = 0; face < kPointShadowFaces; ++face) {
        const glm::ivec4 cell = point_shadow_cell(part, face);
        EXPECT_GT(cell.z, 0);
        EXPECT_GT(cell.w, 0);
        EXPECT_GE(cell.x, part.x);
        EXPECT_GE(cell.y, part.y);
        EXPECT_LE(cell.x + cell.z, part.x + part.z);
        EXPECT_LE(cell.y + cell.w, part.y + part.w);
        for (uint32_t before = 0; before < face; ++before) {
          EXPECT_FALSE(overlap(point_shadow_cell(part, before), cell)) << before << " and " << face << " of " << grid;
        }
      }
    }
  }

  TEST_F(light_shadow_tests, the_nearest_lamps_that_cast_have_a_map) {
    /// six lights along x: a point light, a spot light that does not cast, and four that do
    std::array<gpu::light, 6> lights = { point_at({ 1.f, 5.f, 0.f }), spot_at(2.f), spot_at(30.f), spot_at(4.f), spot_at(-3.f), spot_at(8.f) };
    const std::array<uint8_t, 6> casts = { 1, 0, 1, 1, 1, 1 };

    light_shadow_view view{ .eye = { 0.f, 1.f, 0.f }, .most = 3 };
    const light_shadows chosen = choose_light_shadows(lights, casts, view);
    EXPECT_EQ(chosen.grid, 2u);
    ASSERT_EQ(chosen.count, 3u);
    /// the nearest to the eye first, of either kind: the point light at 1, then the spot
    ///  lights at -3 and at 4. the ones at 8 and at 30 have none
    EXPECT_EQ(chosen.lights[0].light, 0u);
    EXPECT_EQ(chosen.lights[1].light, 4u);
    EXPECT_EQ(chosen.lights[2].light, 3u);
    /// a point light has six maps and a spot light one, one after another
    EXPECT_EQ(chosen.map_count, 8u);
    EXPECT_EQ(chosen.lights[0].first_map, 0u);
    EXPECT_EQ(chosen.lights[0].map_count, 6u);
    EXPECT_EQ(chosen.lights[1].first_map, 6u);
    EXPECT_EQ(chosen.lights[1].map_count, 1u);
    EXPECT_EQ(chosen.lights[2].first_map, 7u);
    /// each in its own lamp's part of the texture
    for (uint32_t face = 0; face < kPointShadowFaces; ++face) {
      EXPECT_EQ(chosen.maps[face].cell, point_shadow_cell(light_shadow_cell(0, 2, kMapSize), face));
    }
    EXPECT_EQ(chosen.maps[6].cell, light_shadow_cell(1, 2, kMapSize));
    EXPECT_EQ(chosen.maps[7].cell, light_shadow_cell(2, 2, kMapSize));

    /// with room for all that cast, all five have one, and no more than may
    view.most = 16;
    EXPECT_EQ(choose_light_shadows(lights, casts, view).count, 5u);
    EXPECT_EQ(choose_light_shadows(lights, casts, view).map_count, 10u);
    view.most = 0;
    EXPECT_EQ(choose_light_shadows(lights, casts, view).count, 0u);
    EXPECT_EQ(choose_light_shadows(lights, casts, view).map_count, 0u);
    view.most = 400;
    EXPECT_EQ(choose_light_shadows(lights, casts, view).count, 5u);

    /// a list of who casts that is shorter than the lights: the last do not
    view.most = 16;
    EXPECT_EQ(choose_light_shadows(lights, std::span<const uint8_t>{ casts.data(), 4 }, view).count, 3u);
    EXPECT_EQ(choose_light_shadows(lights, {}, view).count, 0u);

    /// sixteen point lights: every map there can be, and each in a part of its own
    std::array<gpu::light, 20> many;
    std::array<uint8_t, 20> all;
    for (size_t i = 0; i < many.size(); ++i) {
      many[i] = point_at({ static_cast<float>(i), 0.f, 0.f });
      all[i] = 1;
    }
    view.most = 16;
    const light_shadows full = choose_light_shadows(many, all, view);
    EXPECT_EQ(full.count, kMostShadowedLights);
    ASSERT_EQ(full.map_count, kMostLightShadowMaps);
    for (uint32_t i = 0; i < full.map_count; ++i) {
      for (uint32_t before = 0; before < i; ++before) {
        ASSERT_FALSE(overlap(full.maps[before].cell, full.maps[i].cell)) << before << " and " << i;
      }
    }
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

  TEST_F(light_shadow_tests, a_point_light_has_maps_only_the_ways_the_view_sees) {
    /// what is seen is a box 5 each way round the origin. of the light at 14 along x only
    ///  what is towards -x reaches into it; the one at 100 is not seen at all; the one in
    ///  the middle is seen all round
    const std::array<gpu::light, 3> lights = { point_at({ 14.f, 0.f, 0.f }), point_at({ 100.f, 0.f, 0.f }), point_at({ 0.f, 0.f, 0.f }) };
    const std::array<uint8_t, 3> casts = { 1, 1, 1 };
    frustum seen;
    seen.set_from_box(bounding_box{ glm::vec3(-5.f), glm::vec3(5.f) });
    const light_shadow_view view{ .seen = &seen, .eye = { 20.f, 0.f, 0.f }, .most = 4 };
    const light_shadows chosen = choose_light_shadows(lights, casts, view);
    ASSERT_EQ(chosen.count, 2u);
    EXPECT_EQ(chosen.lights[0].light, 0u);
    ASSERT_EQ(chosen.lights[0].map_count, 1u);
    /// the one map is where the shader looks for -x, whichever of the six are drawn
    EXPECT_EQ(chosen.maps[0].cell, point_shadow_cell(light_shadow_cell(0, 2, kMapSize), 1));
    EXPECT_EQ(chosen.maps[0].light_space, point_light_space(lights[0], 1));
    EXPECT_EQ(chosen.lights[1].light, 2u);
    EXPECT_EQ(chosen.lights[1].first_map, 1u);
    EXPECT_EQ(chosen.lights[1].map_count, 6u);
    EXPECT_EQ(chosen.map_count, 7u);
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
    ASSERT_EQ(chosen.map_count, 4u);

    for (uint32_t i = 0; i < chosen.count; ++i) {
      const gpu::light& light = lights[chosen.lights[i].light];
      ASSERT_EQ(chosen.lights[i].first_map, i);
      const light_shadow_map& map = chosen.maps[i];
      EXPECT_EQ(map.cell, light_shadow_cell(i, chosen.grid, kMapSize));
      const glm::vec4 cell = as_shares(map.cell);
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
          const glm::vec4 clip = map.light_space * glm::vec4(place, 1.f);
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

  TEST_F(light_shadow_tests, a_point_lights_maps_hold_every_way_from_it_where_the_shader_looks) {
    const gpu::light light = point_at({ 2.f, 3.f, -4.f }, 10.f);
    std::array<uint32_t, kPointShadowFaces> found{};
    const std::array<float, 7> steps = { -1.f, -0.62f, -0.2f, 0.f, 0.31f, 0.7f, 1.f };
    for (const float x : steps) {
      for (const float y : steps) {
        for (const float z : steps) {
          const glm::vec3 way{ x, y, z };
          if (glm::length(way) < 0.1f) {
            continue;
          }
          float nearer = -1.f;
          for (const float away : { 0.3f, 2.f, 5.6f }) {
            const glm::vec3 from = way * away;
            const found_in_map where = shader_finds(from, light.range);
            ASSERT_LT(where.face, kPointShadowFaces);
            ++found[where.face];
            /// the map the engine draws that way has the place where the shader has it
            const glm::vec4 clip = point_light_space(light, where.face) * glm::vec4(glm::vec3(light.position) + from, 1.f);
            ASSERT_GT(clip.w, 0.f) << x << ", " << y << ", " << z;
            const glm::vec3 drawn = glm::vec3(clip) / clip.w;
            EXPECT_NEAR(drawn.x, where.at.x, 1e-4f) << x << ", " << y << ", " << z << " in map " << where.face;
            EXPECT_NEAR(drawn.y, where.at.y, 1e-4f) << x << ", " << y << ", " << z << " in map " << where.face;
            EXPECT_NEAR(drawn.z * 0.5f + 0.5f, where.at.z, 1e-4f) << x << ", " << y << ", " << z << " in map " << where.face;
            /// inside the map, with room at its edge for the texels read round a place
            EXPECT_LE(std::max(std::abs(where.at.x), std::abs(where.at.y)), 1.f / kPointShadowWiden + 1e-4f);
            EXPECT_GT(where.at.z, nearer);
            EXPECT_LE(where.at.z, 1.f);
            nearer = where.at.z;
          }
        }
      }
    }
    /// every one of the six is looked in
    for (uint32_t face = 0; face < kPointShadowFaces; ++face) {
      EXPECT_GT(found[face], 0u) << face;
    }
    /// past its range a place is deeper than the map holds
    EXPECT_GT(shader_finds(glm::vec3(0.f, -10.5f, 1.f), light.range).at.z, 1.f);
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
