/**
 * \file tests/renderer/camera_tests.cpp
 *
 * a camera's picture: one that narrows with distance and one that does not, a point of the
 * picture as a line into the world and back, and a camera's rectangle of the screen
 **/
#include <glm/glm.hpp>
#include <gtest/gtest.h>

#include "renderer/camera.hpp"
#include "renderer/renderer.hpp"

#include "other_test.hpp"

namespace other {

  class camera_tests : public other_test {
   protected:
    constexpr static glm::vec2 kPicture{ 1600.f, 800.f };

    /// at 10 along z, looking back at the origin: +x is right in its picture, +y up
    static camera looking_at_the_origin(const camera_projection projection) {
      camera eye;
      eye.projection = static_cast<uint32_t>(projection);
      eye.size = 4.f;
      eye.clip = { .near_plane = 0.1f, .far_plane = 100.f };
      eye.look({ 0.f, 0.f, 10.f }, { 0.f, 0.f, 0.f });
      eye.set_viewport_size(kPicture);
      eye.calculate_matrices(glm::ivec2(kPicture));
      return eye;
    }
  };

  TEST_F(camera_tests, an_orthographic_camera_draws_a_thing_the_same_size_however_far) {
    camera eye = looking_at_the_origin(camera_projection::ORTHOGRAPHIC);
    ASSERT_TRUE(eye.orthographic());
    const gpu::camera_data seen = eye.to_gpu_data();
    /// its size up and twice that across, in a picture twice as wide as high: the
    ///  picture's corner, near the camera and far from it
    for (const float z : { 5.f, -50.f }) {
      const glm::vec4 clip = seen.projection_matrix * seen.view_matrix * glm::vec4(8.f, 4.f, z, 1.f);
      EXPECT_NEAR(clip.x / clip.w, 1.f, 1e-4f);
      EXPECT_NEAR(clip.y / clip.w, 1.f, 1e-4f);
    }

    /// and one that narrows draws it nearer the middle the farther it is
    camera narrowing = looking_at_the_origin(camera_projection::PERSPECTIVE);
    ASSERT_FALSE(narrowing.orthographic());
    const gpu::camera_data narrowed = narrowing.to_gpu_data();
    const glm::vec4 near_by = narrowed.projection_matrix * narrowed.view_matrix * glm::vec4(1.f, 1.f, 5.f, 1.f);
    const glm::vec4 far_off = narrowed.projection_matrix * narrowed.view_matrix * glm::vec4(1.f, 1.f, -50.f, 1.f);
    EXPECT_GT(near_by.y / near_by.w, far_off.y / far_off.w * 2.f);
  }

  TEST_F(camera_tests, a_point_of_an_orthographic_picture_is_a_line_from_that_point_and_back) {
    const camera eye = looking_at_the_origin(camera_projection::ORTHOGRAPHIC);

    const ray middle = eye.screen_ray(kPicture * 0.5f, kPicture);
    EXPECT_NEAR(glm::distance(middle.origin, glm::vec3(0.f, 0.f, 10.f)), 0.f, 1e-4f);
    EXPECT_NEAR(glm::distance(middle.direction, glm::vec3(0.f, 0.f, -1.f)), 0.f, 1e-4f);

    /// the top right corner: the same way, from the corner of what it sees
    const ray corner = eye.screen_ray({ kPicture.x, 0.f }, kPicture);
    EXPECT_NEAR(glm::distance(corner.origin, glm::vec3(8.f, 4.f, 10.f)), 0.f, 1e-4f);
    EXPECT_NEAR(glm::distance(corner.direction, glm::vec3(0.f, 0.f, -1.f)), 0.f, 1e-4f);

    /// and a place on that line is drawn at that corner, however far along it
    for (const float z : { 5.f, -3.f }) {
      const glm::vec3 drawn = eye.world_to_screen({ 8.f, 4.f, z }, kPicture);
      EXPECT_NEAR(drawn.x, kPicture.x, 1e-2f);
      EXPECT_NEAR(drawn.y, 0.f, 1e-2f);
      EXPECT_NEAR(drawn.z, 10.f - z, 1e-4f);
    }
  }

  TEST_F(camera_tests, a_camera_keeps_its_pictures_shape_when_it_looks_elsewhere) {
    camera eye = looking_at_the_origin(camera_projection::PERSPECTIVE);
    const float across_before = eye.to_gpu_data().projection_matrix[0][0];
    eye.look({ 3.f, 2.f, 1.f }, { 0.f, 0.f, 0.f });
    EXPECT_EQ(eye.image_size, kPicture);
    EXPECT_FLOAT_EQ(eye.to_gpu_data().projection_matrix[0][0], across_before);
  }

  TEST_F(camera_tests, the_depth_a_picture_keeps_is_reckoned_back_to_how_far_ahead_a_thing_is) {
    for (const camera_projection kind : { camera_projection::PERSPECTIVE, camera_projection::ORTHOGRAPHIC }) {
      camera eye = looking_at_the_origin(kind);
      const gpu::camera_data seen = eye.to_gpu_data();
      const glm::mat4& projection = seen.projection_matrix;
      /// things 2, 10 and 40 ahead of it, as the graphics API keeps their depth
      for (const float ahead : { 2.f, 10.f, 40.f }) {
        const glm::vec4 clip = projection * glm::vec4{ 0.f, 0.f, -ahead, 1.f };
        const float kept = (clip.z / clip.w) * 0.5f + 0.5f;
        ASSERT_GT(kept, 0.f) << ahead;
        ASSERT_LT(kept, 1.f) << ahead;
        EXPECT_NEAR(depth_ahead(projection, kept), ahead, ahead * 0.001f) << ahead;
      }
      /// nothing drawn is the far plane, and the nearest there can be the near one
      EXPECT_GT(depth_ahead(projection, 1.f), 40.f);
      EXPECT_LT(depth_ahead(projection, 0.f), 2.f);
      EXPECT_GT(depth_ahead(projection, 0.f), 0.f);
    }
  }

  TEST_F(camera_tests, a_screen_rectangle_is_counted_from_the_top_left_and_kept_inside_the_picture) {
    const glm::ivec2 size{ 1920, 1080 };
    EXPECT_EQ(screen_rectangle_pixels({ 0.f, 0.f, 1.f, 1.f }, size), glm::ivec4(0, 0, 1920, 1080));
    /// the top right quarter is the texture's upper rows, the bottom left its first ones
    EXPECT_EQ(screen_rectangle_pixels({ 0.5f, 0.f, 0.5f, 0.5f }, size), glm::ivec4(960, 540, 960, 540));
    EXPECT_EQ(screen_rectangle_pixels({ 0.f, 0.5f, 0.5f, 0.5f }, size), glm::ivec4(0, 0, 960, 540));
    /// two halves side by side share an edge and leave no column between them
    const glm::ivec4 left = screen_rectangle_pixels({ 0.f, 0.f, 0.5f, 1.f }, { 1921, 1080 });
    const glm::ivec4 right = screen_rectangle_pixels({ 0.5f, 0.f, 0.5f, 1.f }, { 1921, 1080 });
    EXPECT_EQ(left.x + left.z, right.x);
    EXPECT_EQ(right.x + right.z, 1921);

    /// one that goes past the picture's edge is cut at it, and one of no size is nothing
    EXPECT_EQ(screen_rectangle_pixels({ 0.75f, 0.75f, 1.f, 1.f }, { 1000, 1000 }), glm::ivec4(750, 0, 250, 250));
    EXPECT_EQ(screen_rectangle_pixels({ -0.5f, 0.f, 1.f, 1.f }, { 1000, 1000 }), glm::ivec4(0, 0, 1000, 1000));
    EXPECT_EQ(screen_rectangle_pixels({ 0.2f, 0.2f, 0.f, -1.f }, { 1000, 1000 }).z, 0);
    EXPECT_EQ(screen_rectangle_pixels({ 0.2f, 0.2f, 0.f, -1.f }, { 1000, 1000 }).w, 0);
  }

  TEST_F(camera_tests, a_view_in_a_rectangle_is_drawn_at_the_rectangles_own_size) {
    const glm::ivec2 window{ 1920, 1080 };
    /// a picture the window's size: the rectangle's own pixels
    const glm::ivec4 corner = screen_rectangle_pixels({ 0.74f, 0.03f, 0.24f, 0.3f }, window);
    EXPECT_EQ(rectangle_window_size(corner, 1.f), glm::ivec2(corner.z, corner.w));
    EXPECT_EQ(rectangle_window_size({ 0, 0, 1920, 1080 }, 1.f), window);
    /// a picture a render scale has halved: the window's size the rectangle is drawn for
    ///  is the one that is scaled to the rectangle again
    const glm::ivec2 halved = renderer::scaled_size(window, 0.5f);
    const glm::ivec4 quarter = screen_rectangle_pixels({ 0.5f, 0.f, 0.5f, 0.5f }, halved);
    const glm::ivec2 own = rectangle_window_size(quarter, 0.5f);
    EXPECT_EQ(own, glm::ivec2(960, 540));
    EXPECT_EQ(renderer::scaled_size(own, 0.5f), glm::ivec2(quarter.z, quarter.w));
    /// never nothing, whatever it is given
    EXPECT_EQ(rectangle_window_size({ 0, 0, 0, 0 }, 1.f), glm::ivec2(1, 1));
    EXPECT_EQ(rectangle_window_size({ 0, 0, 10, 10 }, 0.f).x >= 1, true);
  }

}  // namespace other
