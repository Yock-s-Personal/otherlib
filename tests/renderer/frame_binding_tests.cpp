/**
 * \file tests/renderer/frame_binding_tests.cpp
 *
 * what of a frame's data is sent to the card once and what for every view: that a producer
 * is found with whose its data is, that the views of one filling send the frame's own data
 * once, and that data added to is sent again
 **/
#include <cstdint>
#include <initializer_list>

#include <glm/glm.hpp>
#include <gtest/gtest.h>

#include "gpu_resource/material.hpp"
#include "renderer/frame_binding_registry.hpp"
#include "renderer/renderer.hpp"
#include "renderer/resource_tag.hpp"

#include "other_test.hpp"

namespace other {

  class frame_binding_tests : public other_test {
   protected:
    /// how many of 'fillings', drawn as views in that order, send the frame's own data,
    ///  as render_pipeline::prepare_frame keeps it
    static uint32_t sends_of(const std::initializer_list<natural_t> fillings) {
      uint32_t sends = 0;
      natural_t sent = 0;
      for (const natural_t filling : fillings) {
        if (frame_data_unsent(filling, sent)) {
          ++sends;
        }
        sent = filling;
      }
      return sends;
    }
  };

  TEST_F(frame_binding_tests, a_producer_is_found_with_whose_its_data_is) {
    frame_binding_registry registry;
    uint32_t ran = 0;
    const per_frame_producer_fn counts = [&ran](render_pipeline&, const render_data&, resource_handle) {
      ++ran;
    };
    registry.register_per_frame(resource_tag(resource_tag::kInstanceTag), counts);
    registry.register_per_view(resource_tag(resource_tag::kCameraTag), counts);

    const frame_producer* frames = registry.find(resource_tag(resource_tag::kInstanceTag));
    const frame_producer* views = registry.find(resource_tag(resource_tag::kCameraTag));
    ASSERT_NE(frames, nullptr);
    ASSERT_NE(views, nullptr);
    EXPECT_FALSE(frames->every_view);
    EXPECT_TRUE(views->every_view);
    EXPECT_TRUE(static_cast<bool>(frames->fill));
    EXPECT_TRUE(static_cast<bool>(views->fill));
    EXPECT_EQ(registry.find(resource_tag(resource_tag::kPaletteTag)), nullptr);
  }

  TEST_F(frame_binding_tests, the_views_of_one_filling_send_the_frames_data_once) {
    EXPECT_EQ(sends_of({ 7 }), 1u);
    EXPECT_EQ(sends_of({ 7, 7, 7, 7 }), 1u);
  }

  TEST_F(frame_binding_tests, another_filling_is_sent_again) {
    /// two frames of three views each
    EXPECT_EQ(sends_of({ 7, 7, 7, 8, 8, 8 }), 2u);
    /// a preview with data of its own drawn between two views of the scene: the scene's
    ///  is not what the buffers hold any more
    EXPECT_EQ(sends_of({ 7, 9, 7 }), 3u);
  }

  TEST_F(frame_binding_tests, a_pipeline_made_again_has_sent_nothing) {
    EXPECT_TRUE(frame_data_unsent(7, 0));
    EXPECT_FALSE(frame_data_unsent(7, 7));
  }

  TEST_F(frame_binding_tests, a_filling_that_is_not_said_is_sent_for_every_view) {
    EXPECT_EQ(sends_of({ 0, 0, 0 }), 3u);
    EXPECT_TRUE(frame_data_unsent(0, 0));
  }

  TEST_F(frame_binding_tests, data_that_is_added_to_is_no_longer_what_was_sent) {
    render_data data;
    data.add_instance(glm::mat4(1.f), nullptr);
    data.filling = 5;
    /// a material the frame has already is no change to it
    EXPECT_EQ(data.place_of(nullptr), 0);
    EXPECT_EQ(data.filling, 5u);

    data.add_instance(glm::mat4(1.f), nullptr);
    EXPECT_EQ(data.filling, 0u);

    data.filling = 6;
    const material other_one{};
    EXPECT_EQ(data.place_of(&other_one), 1);
    EXPECT_EQ(data.filling, 0u);
  }

}  // namespace other
