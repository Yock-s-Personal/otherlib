/**
 * \file tests/scene/scene_lighting_tests.cpp
 *
 * what a scene's lights and sky come to in what the renderer is given: the sun a scene
 * says nothing of, a light tagged the sun, how strong a light is, and the sky
 **/
#include <cmath>

#include <glm/glm.hpp>
#include <gtest/gtest.h>

#include "serialization/component_codec.hpp"
#include "serialization/scene_serializer.hpp"

#include "renderer/gpu_structs.hpp"
#include "renderer/renderer.hpp"

#include "object/fog_component.hpp"
#include "object/light_component.hpp"
#include "object/post_effects_component.hpp"
#include "object/post_volume_component.hpp"
#include "object/probe_grid_component.hpp"
#include "object/reflection_probe_component.hpp"
#include "object/sky_component.hpp"
#include "scene/object_tags.hpp"
#include "scene/object_transforms.hpp"
#include "scene/scene.hpp"

#include "asset/asset_handler.hpp"
#include "cli/tools/create_project.hpp"
#include "other_test.hpp"

namespace other {
  namespace {

    void expect_near(const glm::vec4& got, const glm::vec4& wanted, const std::string_view what) {
      for (glm::length_t i = 0; i < 4; ++i) {
        EXPECT_NEAR(got[i], wanted[i], 1e-5f) << what << " [" << i << "]";
      }
    }

  }  // namespace

  class scene_lighting_tests : public other_test {
   protected:
    /// a scene makes a script object for each of its objects
    bool script_and_physics() const override {
      return true;
    }

    static gpu::simulation_environment_buffer environment_of(scene& s) {
      scope<asset_handler> assets = nullptr;
      return s.prepare_render_data(assets).simulation_environment;
    }

    static ostd::vector<gpu::light> lights_of(scene& s) {
      scope<asset_handler> assets = nullptr;
      const render_data data = s.prepare_render_data(assets);
      return ostd::vector<gpu::light>{ data.lights.begin(), data.lights.end() };
    }

    /// a directional light on an object of its own, tagged the sun when asked
    static direction_light& add_direction_light(scene& s, const std::string& name, bool sun) {
      scene_object& object = s.create_object(name);
      direction_light& light = s.add_component<direction_light_component>(&object).light;
      if (sun) {
        EXPECT_TRUE(s.add_object_tag(object.id, object_tags::kSun));
      }
      return light;
    }
  };

  /// the lights and the sky begin as what the environment has of its own: one set of numbers
  TEST_F(scene_lighting_tests, a_light_and_a_sky_begin_as_the_environments_own) {
    const gpu::simulation_environment_buffer own;
    const direction_light light;
    EXPECT_EQ(light.direction, glm::vec3(own.sun_direction));
    EXPECT_EQ(glm::vec3(light.color), glm::vec3(own.sun_color));
    EXPECT_EQ(light.intensity, own.sun_color.w);

    const sky_component sky;
    EXPECT_EQ(sky.zenith_color, glm::vec3(own.zenith_color));
    EXPECT_EQ(sky.horizon_color, glm::vec3(own.horizon_color));
    EXPECT_EQ(sky.ground_color, glm::vec3(own.ground_color));
    EXPECT_NEAR(glm::radians(sky.sun_size), own.sun_direction.w, 1e-7f);
  }

  /// a light added in the editor is as it begins. tagged the sun it was a black sun of no direction
  TEST_F(scene_lighting_tests, a_light_added_as_it_is_and_tagged_the_sun_leaves_the_lighting_as_it_was) {
    scene bare("Bare");
    const gpu::simulation_environment_buffer before = environment_of(bare);
    EXPECT_NEAR(glm::length(glm::vec3(before.sun_direction)), 1.f, 1e-5f);

    scene s("Sun Added");
    add_direction_light(s, "Sun", true);
    s.add_component<sky_component>(&s.create_object("Sky"));
    const gpu::simulation_environment_buffer after = environment_of(s);
    expect_near(after.sun_direction, before.sun_direction, "sun direction");
    expect_near(after.sun_color, before.sun_color, "sun colour");
    expect_near(after.zenith_color, before.zenith_color, "zenith");
    expect_near(after.horizon_color, before.horizon_color, "horizon");
    expect_near(after.ground_color, before.ground_color, "ground");
    expect_near(after.ambient_color, before.ambient_color, "ambient");
    /// the sun lights through the environment and not through the list of lights as well
    EXPECT_TRUE(lights_of(s).empty());
  }

  TEST_F(scene_lighting_tests, a_direction_of_no_length_is_the_default_suns_and_one_of_any_length_is_a_unit) {
    const glm::vec3 own = glm::normalize(glm::vec3(gpu::simulation_environment_buffer{}.sun_direction));

    scene s("No Direction");
    add_direction_light(s, "Sun", true).direction = { 0.f, 0.f, 0.f };
    add_direction_light(s, "Lamp", false).direction = { 0.f, 0.f, 0.f };
    add_direction_light(s, "Long", false).direction = { 0.f, 5.f, 0.f };

    const glm::vec4 sun = environment_of(s).sun_direction;
    for (glm::length_t i = 0; i < 3; ++i) {
      EXPECT_FALSE(std::isnan(sun[i]));
      EXPECT_NEAR(sun[i], own[i], 1e-6f);
    }
    const ostd::vector<gpu::light> lights = lights_of(s);
    ASSERT_EQ(lights.size(), 2u);
    /// the order of the list is the registry's, not the order they were added in
    const size_t lamp = lights[0].direction.y > 0.99f ? 1 : 0;
    expect_near(lights[lamp].direction, glm::vec4(own, 0.f), "a light of no direction");
    expect_near(lights[1 - lamp].direction, glm::vec4(0.f, 1.f, 0.f, 0.f), "a long direction");
  }

  TEST_F(scene_lighting_tests, a_lights_strength_is_its_intensity_and_not_its_alpha) {
    scene s("Strength");
    direction_light& sun = add_direction_light(s, "Sun", true);
    sun.color = { 0.5f, 0.4f, 0.3f, 0.f };
    sun.intensity = 2.f;
    direction_light& fill = add_direction_light(s, "Fill", false);
    fill.color = { 1.f, 0.5f, 0.25f, 0.f };
    fill.intensity = 0.5f;
    point_light& lamp = s.add_component<point_light_component>(&s.create_object("Lamp")).light;
    lamp.color = { 1.f, 0.5f, 0.25f, 1.f };
    lamp.intensity = 2.f;

    expect_near(environment_of(s).sun_color, glm::vec4(0.5f, 0.4f, 0.3f, 2.f), "the sun");
    const ostd::vector<gpu::light> lights = lights_of(s);
    ASSERT_EQ(lights.size(), 2u);
    EXPECT_EQ(lights[0].light_type, gpu::light::kPoint);
    EXPECT_EQ(glm::vec3(lights[0].color), glm::vec3(2.f, 1.f, 0.5f));
    EXPECT_EQ(lights[1].light_type, gpu::light::kDirection);
    EXPECT_EQ(glm::vec3(lights[1].color), glm::vec3(0.5f, 0.25f, 0.125f));

    /// a strength below nothing is nothing
    sun.intensity = -3.f;
    EXPECT_EQ(environment_of(s).sun_color.w, 0.f);
  }

  TEST_F(scene_lighting_tests, a_lamp_has_its_place_and_a_range_that_is_never_nothing) {
    /// what a scene's file from before a lamp had a range is read as
    EXPECT_EQ(point_light{}.range, 10.f);

    scene s("Lamp");
    scene_object& object = s.create_object("Lamp");
    s.set_transform(object.id, transform(glm::vec3(1.f, 2.f, 3.f)));
    point_light& lamp = s.add_component<point_light_component>(&object).light;
    lamp.position = { 0.f, 1.f, 0.f };
    lamp.range = 4.f;

    ostd::vector<gpu::light> lights = lights_of(s);
    ASSERT_EQ(lights.size(), 1u);
    EXPECT_EQ(lights[0].light_type, gpu::light::kPoint);
    expect_near(lights[0].position, glm::vec4(1.f, 3.f, 3.f, 1.f), "the lamp's place");
    EXPECT_EQ(lights[0].range, 4.f);

    /// the shaders divide by it
    lamp.range = -2.f;
    lights = lights_of(s);
    ASSERT_EQ(lights.size(), 1u);
    EXPECT_GT(lights[0].range, 0.f);
  }

  TEST_F(scene_lighting_tests, a_spot_light_shines_from_its_object_the_way_it_faces) {
    scene s("Spot");
    scene_object& object = s.create_object("Spot");
    s.set_transform(object.id, transform(glm::vec3(0.f, 5.f, 0.f)));
    /// turned to face straight down
    object_transforms::set_world_rotation(s, object.id, object_transforms::look_rotation({ 0.f, -1.f, 0.f }, { 0.f, 0.f, 1.f }));
    spot_light_component& spot = s.add_component<spot_light_component>(&object);
    spot.color = { 1.f, 0.5f, 0.25f, 0.f };
    spot.intensity = 2.f;
    spot.range = 8.f;
    spot.angle = 60.f;
    spot.inner_angle = 30.f;

    ostd::vector<gpu::light> lights = lights_of(s);
    ASSERT_EQ(lights.size(), 1u);
    EXPECT_EQ(lights[0].light_type, gpu::light::kSpot);
    expect_near(lights[0].position, glm::vec4(0.f, 5.f, 0.f, 1.f), "the spot light's place");
    expect_near(lights[0].direction, glm::vec4(0.f, -1.f, 0.f, 0.f), "the way it shines");
    EXPECT_EQ(glm::vec3(lights[0].color), glm::vec3(2.f, 1.f, 0.5f));
    EXPECT_EQ(lights[0].range, 8.f);
    /// both angles are whole widths: the cone's edge is 30 degrees from its middle, and
    ///  it is at full strength within 15
    const float edge = std::cos(glm::radians(30.f));
    EXPECT_NEAR(lights[0].cone_edge, edge, 1e-5f);
    EXPECT_NEAR(lights[0].cone_scale, 1.f / (std::cos(glm::radians(15.f)) - edge), 1e-3f);

    /// an inner part wider than the cone is the cone: a hard edge, and still a number
    spot.inner_angle = 90.f;
    lights = lights_of(s);
    ASSERT_EQ(lights.size(), 1u);
    EXPECT_NEAR(lights[0].cone_edge, edge, 1e-5f);
    EXPECT_TRUE(std::isfinite(lights[0].cone_scale));
    EXPECT_GT(lights[0].cone_scale, 1000.f);

    /// switched off, it is dark
    s.set_object_active(object.id, false);
    EXPECT_TRUE(lights_of(s).empty());
  }

  /// a picture is drawn once it is loaded. one that is not, or that there is none of, leaves
  ///  the sky its three colours
  TEST_F(scene_lighting_tests, a_sky_with_no_picture_loaded_is_its_three_colours) {
    const sky_component own;
    EXPECT_EQ(own.texture_asset_id, 0u);
    EXPECT_EQ(own.rotation, 0.f);
    EXPECT_EQ(own.intensity, 1.f);

    scene s("Sky Picture");
    sky_component& sky = s.add_component<sky_component>(&s.create_object("Sky"));
    sky.texture_asset_id = 123456u;
    sky.rotation = 90.f;
    sky.intensity = 2.f;
    scope<asset_handler> assets = nullptr;
    const render_data data = s.prepare_render_data(assets);
    EXPECT_EQ(data.sky_texture, 0u);
    EXPECT_EQ(data.sky_rotation, 0.f);
    EXPECT_EQ(data.sky_intensity, 1.f);
  }

  TEST_F(scene_lighting_tests, a_reflection_probe_is_its_objects_place_and_a_box_square_to_the_world) {
    const reflection_probe_component own;
    EXPECT_EQ(own.box_size, glm::vec3(10.f));
    EXPECT_EQ(own.fade, 1.f);
    EXPECT_EQ(own.intensity, 1.f);

    scene s("Probes");
    scene_object& off = s.create_object("Off");
    s.add_component<reflection_probe_component>(&off);
    s.set_object_active(off.id, false);
    scene_object& room = s.create_object("Room");
    reflection_probe_component& probe = s.add_component<reflection_probe_component>(&room);
    probe.box_size = { 4.f, 6.f, 8.f };
    probe.fade = 0.5f;
    probe.intensity = 2.f;
    probe.captures = 3;
    object_transforms::set_world_position(s, room.id, { 1.f, 2.f, 3.f });
    /// its turn is nothing to its box
    object_transforms::turn_by(s, room.id, { 0.f, 1.f, 0.f }, 30.f);

    scope<asset_handler> assets = nullptr;
    const render_data data = s.prepare_render_data(assets);
    ASSERT_EQ(data.probes.size(), 1u);
    const probe_source& got = data.probes.front();
    EXPECT_EQ(got.object, room.id);
    expect_near(glm::vec4(got.place, 0.f), glm::vec4(1.f, 2.f, 3.f, 0.f), "place");
    EXPECT_EQ(got.half_size, glm::vec3(2.f, 3.f, 4.f));
    EXPECT_EQ(got.fade, 0.5f);
    EXPECT_EQ(got.intensity, 2.f);
    EXPECT_EQ(got.asked, 3u);
    /// none has its light made until the renderer has drawn it
    EXPECT_TRUE(data.lit_probes.empty());
    EXPECT_FALSE(data.drawing_probe.active);
  }

  TEST_F(scene_lighting_tests, the_first_probe_grid_that_is_switched_on_is_the_scenes) {
    const probe_grid_component own;
    EXPECT_EQ(own.size, glm::vec3(20.f, 5.f, 20.f));
    EXPECT_EQ(own.count_x * own.count_y * own.count_z, 32u);
    EXPECT_EQ(own.fade, 1.f);
    EXPECT_EQ(own.intensity, 1.f);

    scene s("Grids");
    scope<asset_handler> assets = nullptr;
    EXPECT_FALSE(s.prepare_render_data(assets).grid.has_value());

    scene_object& off = s.create_object("Off");
    s.add_component<probe_grid_component>(&off);
    s.set_object_active(off.id, false);
    EXPECT_FALSE(s.prepare_render_data(assets).grid.has_value());

    scene_object& yard = s.create_object("Yard");
    probe_grid_component& grid = s.add_component<probe_grid_component>(&yard);
    grid.size = { 8.f, 2.f, 4.f };
    grid.count_x = 3;
    grid.count_y = 1;
    grid.count_z = 2;
    grid.fade = 0.5f;
    grid.intensity = 2.f;
    grid.captures = 3;
    object_transforms::set_world_position(s, yard.id, { 1.f, 2.f, 3.f });
    /// its turn is nothing to its box
    object_transforms::turn_by(s, yard.id, { 0.f, 1.f, 0.f }, 30.f);

    const render_data data = s.prepare_render_data(assets);
    ASSERT_TRUE(data.grid.has_value());
    EXPECT_EQ(data.grid->object, yard.id);
    expect_near(glm::vec4(data.grid->place, 0.f), glm::vec4(1.f, 2.f, 3.f, 0.f), "place");
    EXPECT_EQ(data.grid->half_size, glm::vec3(4.f, 1.f, 2.f));
    EXPECT_EQ(data.grid->counts, glm::uvec3(3, 1, 2));
    EXPECT_EQ(data.grid->fade, 0.5f);
    EXPECT_EQ(data.grid->intensity, 2.f);
    EXPECT_EQ(data.grid->asked, 3u);
    /// nothing of it is read until the renderer has drawn it
    EXPECT_EQ(data.lit_grid.counts_made.w, 0.f);
  }

  TEST_F(scene_lighting_tests, the_first_post_effects_that_is_switched_on_says_how_the_picture_is_finished) {
    /// one just added changes nothing: its values are those of a scene with none
    const post_effects_component own;
    const post_settings none;
    EXPECT_EQ(own.exposure, none.exposure);
    EXPECT_EQ(own.tone_curve, static_cast<uint32_t>(none.curve));
    EXPECT_EQ(own.anti_aliasing, static_cast<uint32_t>(none.aliasing));
    EXPECT_EQ(own.bloom, 0.f);
    EXPECT_EQ(own.contrast, 1.f);
    EXPECT_EQ(own.saturation, 1.f);
    EXPECT_EQ(own.color_filter, glm::vec3(1.f));
    EXPECT_EQ(own.temperature, 0.f);
    EXPECT_EQ(own.vignette, 0.f);
    EXPECT_EQ(own.grain, 0.f);

    scene s("Post");
    scope<asset_handler> assets = nullptr;
    EXPECT_FALSE(s.prepare_render_data(assets).post.from_scene);
    EXPECT_EQ(s.prepare_render_data(assets).post.exposure, 0.6f);

    scene_object& off = s.create_object("Off");
    s.add_component<post_effects_component>(&off).bloom = 2.f;
    s.set_object_active(off.id, false);
    EXPECT_FALSE(s.prepare_render_data(assets).post.from_scene);

    scene_object& look = s.create_object("Look");
    post_effects_component& post = s.add_component<post_effects_component>(&look);
    post.exposure = 1.5f;
    post.tone_curve = static_cast<uint32_t>(tone_curve::REINHARD);
    post.bloom = 0.5f;
    post.bloom_threshold = 2.f;
    post.bloom_spread = 0.75f;
    post.contrast = 1.25f;
    post.saturation = 0.5f;
    post.color_filter = { 1.f, 0.5f, 0.25f };
    post.temperature = -0.5f;
    post.vignette = 0.4f;
    post.vignette_size = 0.25f;
    post.grain = 0.125f;
    post.auto_exposure = 0.5f;
    post.exposure_min = 0.25f;
    post.exposure_max = 2.f;
    post.exposure_speed = 3.f;
    post.motion_blur = 0.5f;
    post.anti_aliasing = static_cast<uint32_t>(anti_aliasing::TEMPORAL);

    const render_data data = s.prepare_render_data(assets);
    ASSERT_TRUE(data.post.from_scene);
    EXPECT_EQ(data.post.exposure, 1.5f);
    EXPECT_EQ(data.post.curve, tone_curve::REINHARD);
    EXPECT_EQ(data.post.bloom, 0.5f);
    EXPECT_EQ(data.post.bloom_threshold, 2.f);
    EXPECT_EQ(data.post.bloom_spread, 0.75f);
    EXPECT_EQ(data.post.contrast, 1.25f);
    EXPECT_EQ(data.post.saturation, 0.5f);
    EXPECT_EQ(data.post.color_filter, glm::vec3(1.f, 0.5f, 0.25f));
    EXPECT_EQ(data.post.temperature, -0.5f);
    EXPECT_EQ(data.post.vignette, 0.4f);
    EXPECT_EQ(data.post.vignette_size, 0.25f);
    EXPECT_EQ(data.post.grain, 0.125f);
    EXPECT_EQ(data.post.auto_exposure, 0.5f);
    EXPECT_EQ(data.post.exposure_min, 0.25f);
    EXPECT_EQ(data.post.exposure_max, 2.f);
    EXPECT_EQ(data.post.exposure_speed, 3.f);
    EXPECT_EQ(data.post.motion_blur, 0.5f);
    EXPECT_EQ(data.post.aliasing, anti_aliasing::TEMPORAL);

    /// a number that is no curve is the first curve
    post.tone_curve = 99;
    EXPECT_EQ(s.prepare_render_data(assets).post.curve, tone_curve::ACES);
    /// and one that is no anti-aliasing is what a scene with no Post Effects has
    post.anti_aliasing = 99;
    EXPECT_EQ(s.prepare_render_data(assets).post.aliasing, anti_aliasing::SMAA);
  }

  TEST_F(scene_lighting_tests, a_scenes_fog_is_its_fog_component_and_a_scene_with_none_has_none) {
    scene s("Fog");
    scope<asset_handler> assets = nullptr;
    EXPECT_EQ(s.prepare_render_data(assets).fog.density, 0.f);

    scene_object& off = s.create_object("Off");
    s.add_component<fog_component>(&off).density = 5.f;
    s.set_object_active(off.id, false);
    EXPECT_EQ(s.prepare_render_data(assets).fog.density, 0.f);

    /// one just added shows
    fog_component& fog = s.add_component<fog_component>(&s.create_object("Mist"));
    EXPECT_GT(s.prepare_render_data(assets).fog.density, 0.f);

    fog.color = { 0.1f, 0.2f, 0.3f };
    fog.density = 0.25f;
    fog.start = 2.f;
    fog.height = 4.f;
    fog.height_falloff = 0.5f;
    fog.max_cover = 0.75f;
    fog.sky = 0.5f;
    const render_data data = s.prepare_render_data(assets);
    EXPECT_EQ(data.fog.color, glm::vec3(0.1f, 0.2f, 0.3f));
    EXPECT_EQ(data.fog.density, 0.25f);
    EXPECT_EQ(data.fog.start, 2.f);
    EXPECT_EQ(data.fog.height, 4.f);
    EXPECT_EQ(data.fog.height_falloff, 0.5f);
    EXPECT_EQ(data.fog.max_cover, 0.75f);
    EXPECT_EQ(data.fog.sky, 0.5f);
    EXPECT_TRUE(data.volumes.empty());
  }

  TEST_F(scene_lighting_tests, what_is_on_an_object_with_a_post_volume_is_for_its_box_and_not_the_scenes) {
    scene s("Volumes");
    scope<asset_handler> assets = nullptr;

    /// a box with neither a Post Effects nor a Fog is no volume
    scene_object& bare = s.create_object("Bare");
    s.add_component<post_volume_component>(&bare);
    EXPECT_TRUE(s.prepare_render_data(assets).volumes.empty());

    scene_object& cave = s.create_object("Cave");
    object_transforms::set_world_position(s, cave.id, { 3.f, 4.f, 5.f });
    post_volume_component& box = s.add_component<post_volume_component>(&cave);
    box.box_size = { 8.f, 6.f, 4.f };
    box.fade = 1.5f;
    box.weight = 0.5f;
    box.priority = 2;
    s.add_component<post_effects_component>(&cave).saturation = 0.25f;
    s.add_component<fog_component>(&cave).density = 0.5f;

    scene_object& hall = s.create_object("Hall");
    s.add_component<post_volume_component>(&hall).priority = 1;
    s.add_component<fog_component>(&hall).density = 0.125f;

    scene_object& gone = s.create_object("Gone");
    s.add_component<post_volume_component>(&gone);
    s.add_component<fog_component>(&gone);
    s.set_object_active(gone.id, false);

    const render_data data = s.prepare_render_data(assets);
    /// neither is the scene's
    EXPECT_FALSE(data.post.from_scene);
    EXPECT_EQ(data.fog.density, 0.f);
    /// by priority, the lower first
    ASSERT_EQ(data.volumes.size(), 2u);
    EXPECT_EQ(data.volumes[0].priority, 1);
    EXPECT_FALSE(data.volumes[0].has_post);
    ASSERT_TRUE(data.volumes[0].has_fog);
    EXPECT_EQ(data.volumes[0].fog.density, 0.125f);
    EXPECT_EQ(data.volumes[1].priority, 2);
    EXPECT_EQ(data.volumes[1].place, glm::vec3(3.f, 4.f, 5.f));
    EXPECT_EQ(data.volumes[1].half_size, glm::vec3(4.f, 3.f, 2.f));
    EXPECT_EQ(data.volumes[1].fade, 1.5f);
    EXPECT_EQ(data.volumes[1].weight, 0.5f);
    ASSERT_TRUE(data.volumes[1].has_post);
    EXPECT_EQ(data.volumes[1].post.saturation, 0.25f);
    ASSERT_TRUE(data.volumes[1].has_fog);
    EXPECT_EQ(data.volumes[1].fog.density, 0.5f);

    /// a Post Effects and a Fog on an object with no box are the scene's still
    scene_object& world = s.create_object("World");
    s.add_component<post_effects_component>(&world).exposure = 2.f;
    s.add_component<fog_component>(&world).density = 0.0625f;
    const render_data both = s.prepare_render_data(assets);
    EXPECT_TRUE(both.post.from_scene);
    EXPECT_EQ(both.post.exposure, 2.f);
    EXPECT_EQ(both.fog.density, 0.0625f);
    EXPECT_EQ(both.volumes.size(), 2u);
  }

  TEST_F(scene_lighting_tests, the_first_sky_that_is_switched_on_says_what_the_sky_is) {
    const gpu::simulation_environment_buffer own;
    scene s("Sky");
    scene_object& off = s.create_object("Off");
    s.add_component<sky_component>(&off).zenith_color = { 1.f, 0.f, 0.f };
    s.set_object_active(off.id, false);
    sky_component& sky = s.add_component<sky_component>(&s.create_object("Sky"));
    sky.zenith_color = { 0.1f, 0.2f, 0.3f };
    sky.horizon_color = { 0.4f, 0.5f, 0.6f };
    sky.ground_color = { 0.7f, 0.8f, 0.9f };
    sky.sun_size = 2.f;

    const gpu::simulation_environment_buffer got = environment_of(s);
    expect_near(got.zenith_color, glm::vec4(0.1f, 0.2f, 0.3f, own.zenith_color.w), "zenith");
    expect_near(got.horizon_color, glm::vec4(0.4f, 0.5f, 0.6f, own.horizon_color.w), "horizon");
    expect_near(got.ground_color, glm::vec4(0.7f, 0.8f, 0.9f, own.ground_color.w), "ground");
    EXPECT_NEAR(got.sun_direction.w, glm::radians(2.f), 1e-6f);
    /// the sun's place and colour are no part of the sky's
    expect_near(glm::vec4(glm::vec3(got.sun_direction), 0.f), glm::vec4(glm::normalize(glm::vec3(own.sun_direction)), 0.f), "sun direction");
    expect_near(got.sun_color, own.sun_color, "sun colour");
  }

  /// a new project's scene and a scene added in the editor are this text
  TEST_F(scene_lighting_tests, a_new_scene_has_a_sun_and_a_sky_that_look_as_a_scene_with_none) {
    const serialization::scene_parse_result parsed = serialization::parse_scene_toml(cli::starter_scene_text("fresh"));
    ASSERT_TRUE(parsed.document.has_value()) << parsed.error;
    scene s("fresh");
    serialization::instantiate_scene(s, *parsed.document, serialization::default_codec_services());

    scene_object* sun = s.find_object("Sun");
    ASSERT_NE(sun, nullptr);
    EXPECT_TRUE(s.object_has_tag(sun->id, object_tags::kSun));
    ASSERT_TRUE(s.has_component<direction_light_component>(sun->id));
    ASSERT_TRUE(s.has_component<sky_component>(sun->id));
    EXPECT_FLOAT_EQ(s.get_component<direction_light_component>(sun->id)->light.intensity, 1.6f);

    scene bare("Bare");
    const gpu::simulation_environment_buffer before = environment_of(bare);
    const gpu::simulation_environment_buffer after = environment_of(s);
    expect_near(after.sun_direction, before.sun_direction, "sun direction");
    expect_near(after.sun_color, before.sun_color, "sun colour");
    expect_near(after.zenith_color, before.zenith_color, "zenith");
    expect_near(after.horizon_color, before.horizon_color, "horizon");
    expect_near(after.ground_color, before.ground_color, "ground");

    /// what the file is given back as says the strength and the sky
    const std::string written = serialization::write_scene_toml(serialization::capture_scene(s, serialization::default_codec_services()));
    EXPECT_NE(written.find("intensity = 1.6"), std::string::npos) << written;
    EXPECT_NE(written.find("[objects.components.sky]"), std::string::npos) << written;
  }

}  // namespace other
