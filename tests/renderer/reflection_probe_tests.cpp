/**
 * \file tests/renderer/reflection_probe_tests.cpp
 *
 * which of a pipeline's cubes each reflection probe of a scene has, when one is drawn
 * again, and what the shading is told of the ones whose light is made
 **/
#include <array>
#include <span>

#include <glm/glm.hpp>
#include <gtest/gtest.h>

#include "renderer/reflection_probes.hpp"

#include "other_test.hpp"

namespace other {

  class reflection_probe_tests : public other_test {
   protected:
    static probe_source at(const natural_t object, const float x) {
      return probe_source{ .object = object, .place = { x, 1.f, 0.f }, .half_size = { 2.f, 3.f, 4.f }, .fade = 0.5f, .intensity = 2.f };
    }

    /// frames with nothing new loaded, until probes are drawn: none before
    static void settle(probe_slots& slots, const std::span<const probe_source> probes) {
      for (uint32_t i = 0; i < kProbeStillFrames; ++i) {
        EXPECT_FALSE(slots.next_face(probes, 1).active) << "frame " << i;
      }
    }

    /// the six frames one probe is drawn in. says which cube it was
    static uint32_t draw_one(probe_slots& slots, const std::span<const probe_source> probes) {
      uint32_t slot = kMostProbes;
      for (uint32_t face = 0; face < kProbeFaces; ++face) {
        const probe_face drawn = slots.next_face(probes, 1);
        EXPECT_TRUE(drawn.active) << "face " << face;
        EXPECT_EQ(drawn.face, face);
        EXPECT_EQ(drawn.last, face + 1 == kProbeFaces);
        slot = drawn.slot;
        slots.face_drawn();
      }
      return slot;
    }
  };

  TEST_F(reflection_probe_tests, the_six_faces_look_each_way_along_the_three_axes) {
    glm::vec3 sum{ 0.f };
    for (uint32_t face = 0; face < kProbeFaces; ++face) {
      const glm::vec3 way = probe_face_direction(face);
      EXPECT_FLOAT_EQ(glm::length(way), 1.f);
      sum += way;
    }
    EXPECT_EQ(sum, glm::vec3(0.f));
    /// in the order the graphics API has a cube's faces
    EXPECT_EQ(probe_face_direction(0), glm::vec3(1.f, 0.f, 0.f));
    EXPECT_EQ(probe_face_direction(3), glm::vec3(0.f, -1.f, 0.f));
    EXPECT_EQ(probe_face_direction(5), glm::vec3(0.f, 0.f, -1.f));
  }

  TEST_F(reflection_probe_tests, a_probe_is_drawn_a_face_a_frame_once_nothing_more_is_loading) {
    probe_slots slots;
    const std::array probes = { at(7, 0.f) };
    settle(slots, probes);
    EXPECT_TRUE(slots.shaded().empty());

    const probe_face first = slots.next_face(probes, 1);
    ASSERT_TRUE(first.active);
    EXPECT_EQ(first.face, 0u);
    EXPECT_EQ(first.place, glm::vec3(0.f, 1.f, 0.f));
    /// a face that was not drawn is asked for again
    EXPECT_EQ(slots.next_face(probes, 1).face, 0u);
    slots.face_drawn();
    for (uint32_t face = 1; face < kProbeFaces; ++face) {
      /// its light is not read until the sixth face is in
      EXPECT_TRUE(slots.shaded().empty());
      const probe_face drawn = slots.next_face(probes, 1);
      ASSERT_TRUE(drawn.active);
      EXPECT_EQ(drawn.face, face);
      EXPECT_EQ(drawn.slot, first.slot);
      slots.face_drawn();
    }

    /// made: it is not drawn again as frames go by
    EXPECT_FALSE(slots.next_face(probes, 1).active);
    ASSERT_EQ(slots.shaded().size(), 1u);
    const shaded_probe& lit = slots.shaded().front();
    EXPECT_EQ(lit.place_fade, glm::vec4(0.f, 1.f, 0.f, 0.5f));
    EXPECT_EQ(lit.half_size_slot, glm::vec4(2.f, 3.f, 4.f, static_cast<float>(first.slot)));
    EXPECT_EQ(lit.from_intensity, glm::vec4(0.f, 1.f, 0.f, 2.f));
  }

  TEST_F(reflection_probe_tests, a_probe_is_drawn_again_when_moved_resized_or_asked) {
    probe_slots slots;
    std::array probes = { at(7, 0.f) };
    settle(slots, probes);
    const uint32_t slot = draw_one(slots, probes);
    EXPECT_FALSE(slots.next_face(probes, 1).active);

    /// its fade and strength are read where it is shaded: nothing is drawn for them
    probes[0].fade = 2.f;
    probes[0].intensity = 0.25f;
    EXPECT_FALSE(slots.next_face(probes, 1).active);
    EXPECT_EQ(slots.shaded().front().place_fade.w, 2.f);
    EXPECT_EQ(slots.shaded().front().from_intensity.w, 0.25f);

    probes[0].place.x = 3.f;
    /// until it is drawn where it is now, its light is what was drawn from where it was
    const probe_face moved = slots.next_face(probes, 1);
    ASSERT_TRUE(moved.active);
    EXPECT_EQ(moved.slot, slot);
    EXPECT_EQ(moved.face, 0u);
    EXPECT_EQ(moved.place.x, 3.f);
    ASSERT_EQ(slots.shaded().size(), 1u);
    EXPECT_EQ(slots.shaded().front().place_fade.x, 3.f);
    EXPECT_EQ(slots.shaded().front().from_intensity.x, 0.f);
    slots.face_drawn();
    /// moved again part of the way through: begun again from the first face
    probes[0].place.x = 4.f;
    EXPECT_EQ(slots.next_face(probes, 1).face, 0u);
    EXPECT_EQ(draw_one(slots, probes), slot);
    EXPECT_FALSE(slots.next_face(probes, 1).active);
    EXPECT_EQ(slots.shaded().front().from_intensity.x, 4.f);

    probes[0].half_size.y = 9.f;
    EXPECT_EQ(draw_one(slots, probes), slot);
    probes[0].asked = 1;
    EXPECT_EQ(draw_one(slots, probes), slot);
    EXPECT_FALSE(slots.next_face(probes, 1).active);
  }

  TEST_F(reflection_probe_tests, every_probe_is_drawn_again_after_something_is_loaded) {
    probe_slots slots;
    const std::array probes = { at(7, 0.f), at(9, 20.f) };
    settle(slots, probes);
    const uint32_t first = draw_one(slots, probes);
    const uint32_t second = draw_one(slots, probes);
    EXPECT_NE(first, second);
    EXPECT_FALSE(slots.next_face(probes, 1).active);
    EXPECT_EQ(slots.shaded().size(), 2u);

    /// a model came in: nothing is drawn while more may follow, and then both are
    EXPECT_FALSE(slots.next_face(probes, 2).active);
    for (uint32_t i = 1; i < kProbeStillFrames; ++i) {
      EXPECT_FALSE(slots.next_face(probes, 2).active) << "frame " << i;
    }
    /// what they had stays their light meanwhile
    EXPECT_EQ(slots.shaded().size(), 2u);
    uint32_t faces = 0;
    while (slots.next_face(probes, 2).active && faces < 100) {
      slots.face_drawn();
      ++faces;
    }
    EXPECT_EQ(faces, 2 * kProbeFaces);
  }

  TEST_F(reflection_probe_tests, a_probe_that_is_gone_gives_its_cube_to_the_next) {
    probe_slots slots;
    const std::array both = { at(7, 0.f), at(9, 20.f) };
    settle(slots, both);
    const uint32_t first = draw_one(slots, both);
    draw_one(slots, both);

    const std::array left = { at(9, 20.f) };
    EXPECT_FALSE(slots.next_face(left, 1).active);
    ASSERT_EQ(slots.shaded().size(), 1u);
    EXPECT_EQ(slots.shaded().front().place_fade.x, 20.f);

    /// a new one has the cube that was let go, and is not read before it is drawn
    const std::array with_new = { at(9, 20.f), at(11, 40.f) };
    const probe_face drawn = slots.next_face(with_new, 1);
    ASSERT_TRUE(drawn.active);
    EXPECT_EQ(drawn.slot, first);
    EXPECT_EQ(slots.shaded().size(), 1u);
  }

  TEST_F(reflection_probe_tests, probes_beyond_the_cubes_there_are_are_left_out) {
    probe_slots slots;
    std::array<probe_source, kMostProbes + 2> probes;
    for (uint32_t i = 0; i < probes.size(); ++i) {
      probes[i] = at(100 + i, static_cast<float>(i) * 10.f);
    }
    settle(slots, probes);
    EXPECT_EQ(slots.left_out(), 2u);
    for (uint32_t i = 0; i < kMostProbes; ++i) {
      draw_one(slots, probes);
    }
    EXPECT_FALSE(slots.next_face(probes, 1).active);
    EXPECT_EQ(slots.shaded().size(), kMostProbes);
    /// the first of the scene's are the ones kept
    EXPECT_EQ(slots.shaded().back().place_fade.x, static_cast<float>(kMostProbes - 1) * 10.f);

    EXPECT_EQ(slots.next_face(std::span(probes).first(3), 1).active, false);
    EXPECT_EQ(slots.left_out(), 0u);
  }

  TEST_F(reflection_probe_tests, forgotten_cubes_are_all_drawn_again) {
    probe_slots slots;
    const std::array probes = { at(7, 0.f), at(9, 20.f) };
    settle(slots, probes);
    draw_one(slots, probes);
    draw_one(slots, probes);

    /// the pipelines were made again: the cubes are new textures with nothing in them
    slots.forget();
    EXPECT_TRUE(slots.shaded().empty());
    draw_one(slots, probes);
    /// the list is of the frame it was asked in: the first is in it from the next
    EXPECT_TRUE(slots.next_face(probes, 1).active);
    EXPECT_EQ(slots.shaded().size(), 1u);
    draw_one(slots, probes);
    EXPECT_FALSE(slots.next_face(probes, 1).active);
    EXPECT_EQ(slots.shaded().size(), 2u);
  }

}  // namespace other
