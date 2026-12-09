/**
 * \file tests/renderer/post_effects_tests.cpp
 *
 * what the shaders are told of how a scene's picture is finished: nothing where the scene
 * says nothing, the vignette and the grain in the game's picture alone, no bloom in a
 * probe's view
 **/
#include <glm/glm.hpp>
#include <gtest/gtest.h>

#include "renderer/post_effects.hpp"

#include "other_test.hpp"

namespace other {

  class post_effects_tests : public other_test {};

  TEST_F(post_effects_tests, a_scene_that_says_nothing_has_the_picture_as_it_was) {
    const post_settings none;
    EXPECT_FALSE(none.from_scene);
    EXPECT_EQ(none.exposure, 0.6f);
    EXPECT_EQ(none.curve, tone_curve::ACES);
    EXPECT_FALSE(draws_bloom(none, false));

    const post_uniforms told = post_uniforms_of(none, true, false, 0);
    EXPECT_EQ(told.bloom.x, 0.f);
    EXPECT_EQ(told.bloom.w, static_cast<float>(kBloomLevels));
    /// contrast and saturation of 1, the first curve, a filter that changes nothing
    EXPECT_EQ(told.grade, glm::vec4(1.f, 1.f, 0.f, 0.f));
    EXPECT_EQ(told.filter, glm::vec4(1.f));
    EXPECT_EQ(told.finish.x, 0.f);
    EXPECT_EQ(told.finish.z, 0.f);
  }

  TEST_F(post_effects_tests, bloom_is_drawn_where_it_has_a_strength_and_never_for_a_probe) {
    post_settings post;
    post.bloom = 0.5f;
    post.bloom_threshold = 2.f;
    post.bloom_spread = 3.f;
    EXPECT_TRUE(draws_bloom(post, false));
    EXPECT_FALSE(draws_bloom(post, true));

    /// in the editor's view of the scene as in the game's picture
    EXPECT_EQ(post_uniforms_of(post, false, false, 0).bloom, glm::vec4(0.5f, 2.f, 1.f, static_cast<float>(kBloomLevels)));
    EXPECT_EQ(post_uniforms_of(post, true, false, 0).bloom.x, 0.5f);
    EXPECT_EQ(post_uniforms_of(post, true, true, 0).bloom.x, 0.f);
  }

  TEST_F(post_effects_tests, the_vignette_and_the_grain_are_in_the_games_picture_alone) {
    post_settings post;
    post.vignette = 0.4f;
    post.vignette_size = 0.25f;
    post.grain = 0.3f;

    const post_uniforms game = post_uniforms_of(post, true, false, 7);
    EXPECT_EQ(game.finish, glm::vec4(0.4f, 0.25f, 0.3f, 7.f));
    const post_uniforms scene_view = post_uniforms_of(post, false, false, 7);
    EXPECT_EQ(scene_view.finish.x, 0.f);
    EXPECT_EQ(scene_view.finish.z, 0.f);
    const post_uniforms probe = post_uniforms_of(post, true, true, 7);
    EXPECT_EQ(probe.finish.x, 0.f);
    EXPECT_EQ(probe.finish.z, 0.f);
    /// the grain's number is another every frame and stays a small whole number
    EXPECT_NE(post_uniforms_of(post, true, false, 8).finish.w, game.finish.w);
    EXPECT_EQ(post_uniforms_of(post, true, false, 1024 + 5).finish.w, 5.f);
  }

  TEST_F(post_effects_tests, grading_is_the_same_in_every_view) {
    post_settings post;
    post.contrast = 1.2f;
    post.saturation = 0.5f;
    post.curve = tone_curve::NONE;
    post.color_filter = { 1.f, 0.5f, 0.25f };

    const post_uniforms game = post_uniforms_of(post, true, false, 0);
    const post_uniforms scene_view = post_uniforms_of(post, false, false, 0);
    EXPECT_EQ(game.grade, glm::vec4(1.2f, 0.5f, 2.f, 0.f));
    EXPECT_EQ(scene_view.grade, game.grade);
    EXPECT_EQ(game.filter, glm::vec4(1.f, 0.5f, 0.25f, 1.f));
    EXPECT_EQ(scene_view.filter, game.filter);

    /// a temperature is in the filter: warmer is more red and less blue, cooler the other way
    EXPECT_EQ(temperature_tint(0.f), glm::vec3(1.f));
    const glm::vec3 warm = temperature_tint(1.f);
    EXPECT_GT(warm.r, 1.f);
    EXPECT_LT(warm.b, 1.f);
    const glm::vec3 cool = temperature_tint(-1.f);
    EXPECT_LT(cool.r, 1.f);
    EXPECT_GT(cool.b, 1.f);
    EXPECT_EQ(temperature_tint(5.f), warm);
    post.temperature = 1.f;
    EXPECT_GT(post_uniforms_of(post, true, false, 0).filter.r, 1.f);
  }

}  // namespace other
