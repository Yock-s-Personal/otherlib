/**
 * \file tests/renderer/probe_grid_tests.cpp
 *
 * how many cells a grid of probes is drawn with, where each probe stands, when the grid
 * is drawn again, and what the shading is told of one whose light is made
 **/
#include <glm/glm.hpp>
#include <gtest/gtest.h>

#include "renderer/probe_grid.hpp"

#include "other_test.hpp"

namespace other {

  class probe_grid_tests : public other_test {
   protected:
    static grid_source two_by_one_by_two() {
      return grid_source{ .object = 7, .place = { 0.f, 1.f, 0.f }, .half_size = { 4.f, 1.f, 2.f }, .counts = { 2, 1, 2 }, .fade = 0.5f, .intensity = 2.f };
    }

    /// frames with nothing new loaded, until the grid is drawn: no face before
    static void settle(probe_grid& grid, const grid_source& source) {
      for (uint32_t i = 0; i < kProbeStillFrames; ++i) {
        grid.update(source, 1);
        EXPECT_FALSE(grid.next_face().active) << "frame " << i;
      }
      grid.update(source, 1);
    }

    /// every face of every probe, once over. says how many faces that was
    static uint32_t draw_once(probe_grid& grid, const grid_source& source, const uint32_t probes) {
      uint32_t faces = 0;
      for (uint32_t slot = 0; slot < probes; ++slot) {
        for (uint32_t face = 0; face < kProbeFaces; ++face) {
          grid.update(source, 1);
          const probe_face drawn = grid.next_face();
          EXPECT_TRUE(drawn.active) << "probe " << slot << " face " << face;
          EXPECT_TRUE(drawn.grid);
          EXPECT_EQ(drawn.slot, slot);
          EXPECT_EQ(drawn.face, face);
          EXPECT_EQ(drawn.last, face + 1 == kProbeFaces);
          EXPECT_EQ(drawn.place, grid_probe_place(source, slot));
          grid.face_drawn();
          ++faces;
        }
      }
      grid.update(source, 1);
      return faces;
    }

    /// the two times over a grid is drawn when it is first made
    static void make(probe_grid& grid, const grid_source& source, const uint32_t probes) {
      settle(grid, source);
      draw_once(grid, source, probes);
      draw_once(grid, source, probes);
      EXPECT_FALSE(grid.next_face().active);
    }
  };

  TEST_F(probe_grid_tests, a_grid_has_a_cell_at_least_each_way_and_no_more_probes_than_there_are_cubes) {
    EXPECT_EQ(grid_counts({ 4, 2, 4 }), glm::uvec3(4, 2, 4));
    EXPECT_EQ(grid_counts({ 0, 0, 0 }), glm::uvec3(1, 1, 1));
    EXPECT_EQ(grid_counts({ 4, 4, 4 }), glm::uvec3(4, 4, 4));
    /// the largest count is cut down first
    EXPECT_EQ(grid_counts({ 100, 1, 1 }), glm::uvec3(64, 1, 1));
    EXPECT_EQ(grid_counts({ 8, 2, 8 }), glm::uvec3(5, 2, 6));
    const glm::uvec3 cut = grid_counts({ 9, 9, 9 });
    EXPECT_LE(cut.x * cut.y * cut.z, kMostGridProbes);
    EXPECT_EQ(cut, glm::uvec3(4, 4, 4));
  }

  TEST_F(probe_grid_tests, a_probe_stands_in_the_middle_of_its_cell) {
    const grid_source grid = two_by_one_by_two();
    EXPECT_EQ(grid_probe_slot({ 2, 1, 2 }, { 0, 0, 0 }), 0u);
    EXPECT_EQ(grid_probe_slot({ 2, 1, 2 }, { 1, 0, 0 }), 1u);
    EXPECT_EQ(grid_probe_slot({ 2, 1, 2 }, { 0, 0, 1 }), 2u);
    EXPECT_EQ(grid_probe_slot({ 4, 2, 4 }, { 3, 1, 3 }), 31u);
    EXPECT_EQ(grid_probe_place(grid, 0), glm::vec3(-2.f, 1.f, -1.f));
    EXPECT_EQ(grid_probe_place(grid, 1), glm::vec3(2.f, 1.f, -1.f));
    EXPECT_EQ(grid_probe_place(grid, 2), glm::vec3(-2.f, 1.f, 1.f));
    EXPECT_EQ(grid_probe_place(grid, 3), glm::vec3(2.f, 1.f, 1.f));
  }

  TEST_F(probe_grid_tests, a_grid_is_read_once_every_probe_is_drawn_and_is_drawn_twice_over_the_first_time) {
    probe_grid grid;
    const grid_source source = two_by_one_by_two();
    settle(grid, source);
    EXPECT_EQ(grid.shaded().counts_made.w, 0.f);

    /// a face that was not drawn is asked for again
    EXPECT_EQ(grid.next_face().face, 0u);
    EXPECT_EQ(grid.next_face().face, 0u);
    EXPECT_FALSE(grid.part_drawn());
    grid.face_drawn();
    EXPECT_TRUE(grid.part_drawn());
    for (uint32_t face = 1; face < kProbeFaces; ++face) {
      grid.face_drawn();
    }
    EXPECT_FALSE(grid.part_drawn());
    grid.update(source, 1);
    EXPECT_EQ(grid.next_face().slot, 1u);
    /// not read while any probe of it has not been drawn
    EXPECT_EQ(grid.shaded().counts_made.w, 0.f);
    for (uint32_t face = 0; face < kProbeFaces * 3; ++face) {
      grid.face_drawn();
    }
    grid.update(source, 1);

    const shaded_grid& lit = grid.shaded();
    EXPECT_EQ(lit.counts_made, glm::vec4(2.f, 1.f, 2.f, 1.f));
    EXPECT_EQ(lit.corner_fade, glm::vec4(-4.f, 0.f, -2.f, 0.5f));
    EXPECT_EQ(lit.size_intensity, glm::vec4(8.f, 2.f, 4.f, 2.f));
    /// what the probes saw the first time was lit by the open sky: once more
    EXPECT_EQ(draw_once(grid, source, 4), 4 * kProbeFaces);
    EXPECT_FALSE(grid.next_face().active);
    EXPECT_EQ(grid.shaded().counts_made.w, 1.f);
  }

  TEST_F(probe_grid_tests, a_grid_is_drawn_again_when_asked_and_when_something_was_loaded) {
    probe_grid grid;
    grid_source source = two_by_one_by_two();
    make(grid, source, 4);

    /// asked: once over, and what was made is read meanwhile
    ++source.asked;
    grid.update(source, 1);
    EXPECT_TRUE(grid.next_face().active);
    EXPECT_EQ(grid.shaded().counts_made.w, 1.f);
    EXPECT_EQ(draw_once(grid, source, 4), 4 * kProbeFaces);
    EXPECT_FALSE(grid.next_face().active);

    /// its fade and strength are the shading's alone
    source.fade = 2.f;
    source.intensity = 0.25f;
    grid.update(source, 1);
    EXPECT_FALSE(grid.next_face().active);
    EXPECT_EQ(grid.shaded().corner_fade.w, 2.f);
    EXPECT_EQ(grid.shaded().size_intensity.w, 0.25f);

    /// something was loaded: nothing is drawn until that has ended, then all of it
    grid.update(source, 2);
    EXPECT_FALSE(grid.next_face().active);
    for (uint32_t i = 0; i < kProbeStillFrames; ++i) {
      EXPECT_FALSE(grid.next_face().active) << "frame " << i;
      grid.update(source, 2);
    }
    EXPECT_TRUE(grid.next_face().active);
    EXPECT_EQ(grid.shaded().counts_made.w, 1.f);
  }

  TEST_F(probe_grid_tests, a_grid_that_is_moved_or_cut_another_way_is_not_read_until_it_is_drawn) {
    probe_grid grid;
    grid_source source = two_by_one_by_two();
    make(grid, source, 4);

    source.place.x = 3.f;
    grid.update(source, 1);
    EXPECT_EQ(grid.shaded().counts_made.w, 0.f);
    EXPECT_EQ(grid.next_face().place, glm::vec3(1.f, 1.f, -1.f));
    draw_once(grid, source, 4);
    EXPECT_EQ(grid.shaded().counts_made.w, 1.f);
    draw_once(grid, source, 4);
    EXPECT_FALSE(grid.next_face().active);

    source.counts = { 3, 1, 2 };
    grid.update(source, 1);
    EXPECT_EQ(grid.shaded().counts_made.w, 0.f);
    EXPECT_FALSE(grid.cut_down());
    draw_once(grid, source, 6);
    EXPECT_EQ(grid.shaded().counts_made, glm::vec4(3.f, 1.f, 2.f, 1.f));

    /// more cells than there are cubes: fewer are drawn, and it is said
    source.counts = { 9, 9, 9 };
    grid.update(source, 1);
    EXPECT_TRUE(grid.cut_down());
    draw_once(grid, source, 64);
    EXPECT_EQ(grid.shaded().counts_made, glm::vec4(4.f, 4.f, 4.f, 1.f));
  }

  TEST_F(probe_grid_tests, no_grid_and_a_forgotten_one_give_the_shading_nothing) {
    probe_grid grid;
    const grid_source source = two_by_one_by_two();
    grid.update(std::nullopt, 1);
    EXPECT_FALSE(grid.next_face().active);
    EXPECT_EQ(grid.shaded().counts_made.w, 0.f);

    make(grid, source, 4);
    EXPECT_EQ(grid.shaded().counts_made.w, 1.f);
    /// the cubes are other textures: all of it again
    grid.forget();
    EXPECT_EQ(grid.shaded().counts_made.w, 0.f);
    grid.update(source, 1);
    EXPECT_EQ(grid.shaded().counts_made.w, 0.f);
    EXPECT_TRUE(grid.next_face().active);
    draw_once(grid, source, 4);
    EXPECT_EQ(grid.shaded().counts_made.w, 1.f);

    /// the scene has none now
    grid.update(std::nullopt, 1);
    EXPECT_FALSE(grid.next_face().active);
    EXPECT_EQ(grid.shaded().counts_made.w, 0.f);
    EXPECT_FALSE(grid.part_drawn());
  }

}  // namespace other
