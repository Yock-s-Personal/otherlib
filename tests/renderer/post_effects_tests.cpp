/**
 * \file tests/renderer/post_effects_tests.cpp
 *
 * what the shaders are told of how a scene's picture is finished: nothing where the scene
 * says nothing, the vignette and the grain in the game's picture alone, no bloom in a
 * probe's view. and what a camera in a box of other values is drawn with
 **/
#include <array>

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

  TEST_F(post_effects_tests, a_volume_is_nothing_outside_its_box_and_whole_from_its_fade_inward) {
    post_volume box;
    box.place = { 10.f, 0.f, 0.f };
    box.half_size = { 4.f, 2.f, 3.f };
    box.fade = 1.f;
    EXPECT_EQ(volume_weight(box, { 0.f, 0.f, 0.f }), 0.f);
    /// at its side nothing, half way through the fade a half, from the fade inward whole
    EXPECT_EQ(volume_weight(box, { 14.f, 0.f, 0.f }), 0.f);
    EXPECT_FLOAT_EQ(volume_weight(box, { 13.5f, 0.f, 0.f }), 0.5f);
    EXPECT_EQ(volume_weight(box, { 13.f, 0.f, 0.f }), 1.f);
    EXPECT_EQ(volume_weight(box, { 10.f, 0.f, 0.f }), 1.f);
    /// by the side it is nearest to, whichever way that is
    EXPECT_FLOAT_EQ(volume_weight(box, { 10.f, 1.75f, 0.f }), 0.25f);
    EXPECT_EQ(volume_weight(box, { 10.f, 2.5f, 0.f }), 0.f);

    box.weight = 0.5f;
    EXPECT_EQ(volume_weight(box, { 10.f, 0.f, 0.f }), 0.5f);
    EXPECT_FLOAT_EQ(volume_weight(box, { 13.5f, 0.f, 0.f }), 0.25f);
    /// with no fade it is whole up to its side
    box.fade = 0.f;
    box.weight = 1.f;
    EXPECT_EQ(volume_weight(box, { 13.9f, 0.f, 0.f }), 1.f);
  }

  TEST_F(post_effects_tests, a_camera_in_a_volume_has_its_post_effects_mixed_in) {
    post_settings scene;
    scene.from_scene = true;
    scene.exposure = 1.f;
    scene.saturation = 1.f;
    scene.curve = tone_curve::ACES;

    std::array<post_volume, 2> boxes;
    boxes[0].half_size = glm::vec3(4.f);
    boxes[0].fade = 2.f;
    boxes[0].has_post = true;
    boxes[0].post.exposure = 3.f;
    boxes[0].post.saturation = 0.f;
    boxes[0].post.bloom = 2.f;
    boxes[0].post.curve = tone_curve::NONE;
    /// a box with no Post Effects of its own changes none
    boxes[1].half_size = glm::vec3(100.f);
    boxes[1].has_fog = true;

    const post_settings outside = post_at(scene, boxes, { 50.f, 0.f, 0.f });
    EXPECT_EQ(outside.exposure, 1.f);
    EXPECT_EQ(outside.saturation, 1.f);
    EXPECT_EQ(outside.bloom, 0.f);

    const post_settings inside = post_at(scene, boxes, { 0.f, 0.f, 0.f });
    EXPECT_EQ(inside.exposure, 3.f);
    EXPECT_EQ(inside.saturation, 0.f);
    EXPECT_EQ(inside.bloom, 2.f);
    EXPECT_EQ(inside.curve, tone_curve::NONE);

    /// a quarter of the way in: a quarter of the way to its values, and the scene's curve yet
    const post_settings entering = post_at(scene, boxes, { 3.5f, 0.f, 0.f });
    EXPECT_FLOAT_EQ(entering.exposure, 1.5f);
    EXPECT_FLOAT_EQ(entering.saturation, 0.75f);
    EXPECT_FLOAT_EQ(entering.bloom, 0.5f);
    EXPECT_EQ(entering.curve, tone_curve::ACES);
    EXPECT_EQ(post_at(scene, boxes, { 3.f, 0.f, 0.f }).curve, tone_curve::NONE);

    /// in a scene with no Post Effects the box's are mixed from what such a scene is drawn
    ///  with, and the exposure is then the scene's to say
    const post_settings none;
    EXPECT_FALSE(post_at(none, boxes, { 50.f, 0.f, 0.f }).from_scene);
    const post_settings brought = post_at(none, boxes, { 3.f, 0.f, 0.f });
    EXPECT_TRUE(brought.from_scene);
    EXPECT_FLOAT_EQ(brought.exposure, 0.6f + 0.5f * (3.f - 0.6f));
  }

  TEST_F(post_effects_tests, of_two_volumes_about_a_camera_the_later_wins) {
    const post_settings scene;
    std::array<post_volume, 2> boxes;
    boxes[0].half_size = glm::vec3(10.f);
    boxes[0].has_post = true;
    boxes[0].post.contrast = 0.5f;
    boxes[1].half_size = glm::vec3(4.f);
    boxes[1].fade = 2.f;
    boxes[1].has_post = true;
    boxes[1].post.contrast = 2.f;

    EXPECT_EQ(post_at(scene, boxes, { 8.f, 0.f, 0.f }).contrast, 0.5f);
    EXPECT_EQ(post_at(scene, boxes, { 0.f, 0.f, 0.f }).contrast, 2.f);
    /// half way into the inner one: half way from the outer's value to its own
    EXPECT_FLOAT_EQ(post_at(scene, boxes, { 3.f, 0.f, 0.f }).contrast, 1.25f);
  }

  TEST_F(post_effects_tests, a_volumes_fog_comes_in_and_a_volume_with_none_clears_the_scenes) {
    std::array<post_volume, 1> boxes;
    boxes[0].half_size = glm::vec3(4.f);
    boxes[0].fade = 2.f;
    boxes[0].has_fog = true;
    boxes[0].fog.density = 0.2f;
    boxes[0].fog.color = { 1.f, 0.f, 0.f };
    boxes[0].fog.height_falloff = 0.5f;

    /// a scene with no fog: the box's comes in by its density alone, in its own colour
    const fog_settings none;
    EXPECT_EQ(fog_at(none, boxes, { 9.f, 0.f, 0.f }).density, 0.f);
    const fog_settings entering = fog_at(none, boxes, { 3.f, 0.f, 0.f });
    EXPECT_FLOAT_EQ(entering.density, 0.1f);
    EXPECT_EQ(entering.color, glm::vec3(1.f, 0.f, 0.f));
    EXPECT_EQ(entering.height_falloff, 0.5f);
    EXPECT_EQ(fog_at(none, boxes, { 0.f, 0.f, 0.f }).density, 0.2f);

    /// a scene with fog and a box with none: the scene's goes out in its own colour
    fog_settings scene;
    scene.density = 0.4f;
    scene.color = { 0.f, 0.f, 1.f };
    boxes[0].fog.density = 0.f;
    const fog_settings leaving = fog_at(scene, boxes, { 3.f, 0.f, 0.f });
    EXPECT_FLOAT_EQ(leaving.density, 0.2f);
    EXPECT_EQ(leaving.color, glm::vec3(0.f, 0.f, 1.f));
    EXPECT_EQ(fog_at(scene, boxes, { 0.f, 0.f, 0.f }).density, 0.f);

    /// both with fog: every value mixed
    boxes[0].fog.density = 0.2f;
    const fog_settings between = fog_at(scene, boxes, { 3.f, 0.f, 0.f });
    EXPECT_FLOAT_EQ(between.density, 0.3f);
    EXPECT_EQ(between.color, glm::vec3(0.5f, 0.f, 0.5f));
    /// a box with no Fog of its own leaves the scene's
    boxes[0].has_fog = false;
    EXPECT_EQ(fog_at(scene, boxes, { 0.f, 0.f, 0.f }).density, 0.4f);
  }

  TEST_F(post_effects_tests, the_shaders_are_told_no_fog_where_there_is_none) {
    EXPECT_EQ(fog_uniforms_of(fog_settings{}).shape.x, 0.f);

    fog_settings fog;
    fog.color = { 0.2f, 0.4f, 0.6f };
    fog.density = 0.05f;
    fog.start = 3.f;
    fog.height = 1.5f;
    fog.height_falloff = 0.25f;
    fog.max_cover = 0.8f;
    fog.sky = 0.5f;
    const fog_uniforms told = fog_uniforms_of(fog);
    EXPECT_EQ(told.color, glm::vec4(0.2f, 0.4f, 0.6f, 0.8f));
    EXPECT_EQ(told.shape, glm::vec4(0.05f, 3.f, 0.25f, 1.5f));
    EXPECT_EQ(told.more.x, 0.5f);
  }

}  // namespace other
