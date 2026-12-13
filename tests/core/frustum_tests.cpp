/**
 * \file tests/core/frustum_tests.cpp
 *
 * the six sides of what a matrix shows, and whether a box can be inside them: what a view
 * leaves out of its drawing is decided by this, so it may pass a box that is outside and
 * never refuse one that is in
 **/
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <gtest/gtest.h>

#include "math/bounding_box.hpp"
#include "math/frustum.hpp"

#include "other_test.hpp"

namespace other {

  class frustum_tests : public other_test {
   protected:
    /// a camera at the origin looking down -z: a right angle from top to bottom, square,
    ///  from 1 to 100. at a distance d its view reaches d to each side
    static frustum looking_down_z() {
      frustum seen;
      seen.extract_from_matrix(glm::perspective(glm::radians(90.f), 1.f, 1.f, 100.f) * glm::lookAt(glm::vec3(0.f), glm::vec3(0.f, 0.f, -1.f), glm::vec3(0.f, 1.f, 0.f)));
      return seen;
    }

    const glm::vec3 half{ 0.5f };
  };

  TEST_F(frustum_tests, a_box_in_front_of_the_camera_is_in_its_view) {
    const frustum seen = looking_down_z();
    EXPECT_TRUE(seen.intersects({ 0.f, 0.f, -10.f }, half));
    EXPECT_TRUE(seen.intersects({ 9.f, 0.f, -10.f }, half));
    EXPECT_TRUE(seen.intersects({ 0.f, -9.f, -10.f }, half));
    /// across a side: part of it is in
    EXPECT_TRUE(seen.intersects({ 10.4f, 0.f, -10.f }, half));
    EXPECT_TRUE(seen.intersects({ 0.f, 0.f, -100.3f }, half));
    EXPECT_TRUE(seen.intersects({ 0.f, 0.f, -0.8f }, half));
  }

  TEST_F(frustum_tests, a_box_wholly_past_a_side_is_not) {
    const frustum seen = looking_down_z();
    EXPECT_FALSE(seen.intersects({ 0.f, 0.f, 10.f }, half)) << "behind the camera";
    EXPECT_FALSE(seen.intersects({ 0.f, 0.f, -0.2f }, glm::vec3(0.1f))) << "nearer than the near side";
    EXPECT_FALSE(seen.intersects({ 0.f, 0.f, -101.f }, half)) << "past the far side";
    EXPECT_FALSE(seen.intersects({ 12.f, 0.f, -10.f }, half)) << "to the right";
    EXPECT_FALSE(seen.intersects({ -12.f, 0.f, -10.f }, half)) << "to the left";
    EXPECT_FALSE(seen.intersects({ 0.f, 12.f, -10.f }, half)) << "above";
    EXPECT_FALSE(seen.intersects({ 0.f, -12.f, -10.f }, half)) << "below";
  }

  TEST_F(frustum_tests, a_box_that_holds_the_whole_view_is_in_it) {
    EXPECT_TRUE(looking_down_z().intersects({ 0.f, 0.f, 0.f }, glm::vec3(1000.f)));
  }

  TEST_F(frustum_tests, a_light_that_sees_a_box_of_the_world_has_that_box_for_its_view) {
    /// straight down from 10 up: 5 to each side, 20 deep
    frustum lit;
    lit.extract_from_matrix(glm::ortho(-5.f, 5.f, -5.f, 5.f, 0.f, 20.f) * glm::lookAt(glm::vec3(0.f, 10.f, 0.f), glm::vec3(0.f), glm::vec3(0.f, 0.f, 1.f)));
    EXPECT_TRUE(lit.intersects({ 0.f, 0.f, 0.f }, half));
    EXPECT_TRUE(lit.intersects({ 4.9f, 0.f, -4.9f }, half));
    EXPECT_TRUE(lit.intersects({ 0.f, -9.8f, 0.f }, half));
    EXPECT_FALSE(lit.intersects({ 6.f, 0.f, 0.f }, half));
    EXPECT_FALSE(lit.intersects({ 0.f, 0.f, -6.f }, half));
    EXPECT_FALSE(lit.intersects({ 0.f, 11.f, 0.f }, half)) << "above where the light is";
    EXPECT_FALSE(lit.intersects({ 0.f, -11.f, 0.f }, half)) << "deeper than it reaches";
  }

  TEST_F(frustum_tests, a_box_is_its_own_six_sides) {
    frustum volume;
    volume.set_from_box(bounding_box{ { -1.f, -2.f, -3.f }, { 1.f, 2.f, 3.f } });
    EXPECT_TRUE(volume.intersects({ 0.f, 0.f, 0.f }, half));
    EXPECT_TRUE(volume.intersects({ 1.4f, 0.f, 0.f }, half));
    EXPECT_TRUE(volume.intersects({ 0.f, -2.4f, 3.4f }, half));
    EXPECT_FALSE(volume.intersects({ 1.6f, 0.f, 0.f }, half));
    EXPECT_FALSE(volume.intersects({ 0.f, 2.6f, 0.f }, half));
    EXPECT_FALSE(volume.intersects({ 0.f, 0.f, -3.6f }, half));
  }

  TEST_F(frustum_tests, a_view_with_no_far_side_refuses_nothing_for_being_far) {
    frustum seen;
    seen.extract_from_matrix(glm::infinitePerspective(glm::radians(90.f), 1.f, 1.f) * glm::lookAt(glm::vec3(0.f), glm::vec3(0.f, 0.f, -1.f), glm::vec3(0.f, 1.f, 0.f)));
    EXPECT_TRUE(seen.intersects({ 0.f, 0.f, -1.0e6f }, half));
    EXPECT_FALSE(seen.intersects({ 0.f, 0.f, 10.f }, half));
    EXPECT_FALSE(seen.intersects({ 12.f, 0.f, -10.f }, half));
  }

  /// many boxes against a camera that is nowhere in particular: one with a corner the matrix
  ///  itself puts in the picture is never refused
  TEST_F(frustum_tests, a_box_with_a_corner_in_view_is_never_refused) {
    const glm::mat4 clip =
      glm::perspective(glm::radians(55.f), 16.f / 9.f, 0.1f, 80.f) * glm::lookAt(glm::vec3(3.f, 7.f, -2.f), glm::vec3(-10.f, 1.f, 14.f), glm::vec3(0.f, 1.f, 0.f));
    frustum seen;
    seen.extract_from_matrix(clip);

    uint32_t state = 12345u;
    const auto next = [&state]() -> float {
      state = state * 1664525u + 1013904223u;
      return static_cast<float>(state >> 8) / static_cast<float>(1u << 24);
    };

    size_t in_view = 0;
    size_t refused = 0;
    for (size_t i = 0; i < 4000; ++i) {
      const glm::vec3 center{ next() * 160.f - 80.f, next() * 60.f - 30.f, next() * 160.f - 80.f };
      const glm::vec3 size{ next() * 4.f + 0.05f, next() * 4.f + 0.05f, next() * 4.f + 0.05f };
      bool corner_in = false;
      for (int32_t corner = 0; corner < 8; ++corner) {
        const glm::vec3 at = center + size * glm::vec3((corner & 1) != 0 ? 1.f : -1.f, (corner & 2) != 0 ? 1.f : -1.f, (corner & 4) != 0 ? 1.f : -1.f);
        const glm::vec4 shown = clip * glm::vec4(at, 1.f);
        corner_in = corner_in || (shown.w > 0.f && std::abs(shown.x) <= shown.w && std::abs(shown.y) <= shown.w && std::abs(shown.z) <= shown.w);
      }
      const bool passed = seen.intersects(center, size);
      if (corner_in) {
        ++in_view;
        EXPECT_TRUE(passed) << "box " << i << " at " << center.x << ", " << center.y << ", " << center.z;
      }
      if (!passed) {
        ++refused;
      }
    }
    /// and the boxes were of both kinds, or this showed nothing
    EXPECT_GT(in_view, 100u);
    EXPECT_GT(refused, 1000u);
  }

}  // namespace other
