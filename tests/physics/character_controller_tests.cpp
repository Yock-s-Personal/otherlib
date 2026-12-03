/**
 * \file tests/physics/character_controller_tests.cpp
 *
 * a character controller, added as the editor and a script add one, with the body it
 * brought in: on a floor, at a wall, at a step it can go up and one it cannot, on two
 * slopes, thrown, on a floor that moves, met by a ray, and saved
 **/
#include <algorithm>
#include <cmath>

#include <glm/gtc/quaternion.hpp>

#include "serialization/scene_serializer.hpp"

#include "physics/physics_environment.hpp"
#include "physics_world/physics_body.hpp"
#include "physics_world/physics_shape.hpp"

#include "object/character_controller_component.hpp"
#include "object/physics_component.hpp"
#include "object/transform.hpp"
#include "scene/scene.hpp"

#include "scripting/dotnet_bindings/scene_bindings.hpp"
#include "scripting/other_abi.hpp"

#include "other_test.hpp"

namespace other {

  class character_controller_tests : public other_test {
   protected:
    bool script_and_physics() const override { return true; }

    /// the top of the floor every test stands on, and where a walker's middle is when it
    ///  stands there: half its height up, and its skin
    constexpr static float kFloorTop = 0.5f;
    constexpr static float kStanding = kFloorTop + 0.9f + 0.02f;

    /// a scene the bindings act on for as long as it lives
    struct bound_scene {
      scene s{ "Walked Scene" };

      bound_scene() { detail::set_scene_for_bindings(&s); }
      ~bound_scene() { detail::set_scene_for_bindings(nullptr); }
      bound_scene(const bound_scene&) = delete;
      bound_scene& operator=(const bound_scene&) = delete;
    };

    /// a box that does not move. tilt is degrees round z: the +x end goes up
    static scene_object& add_box(scene& s, const std::string& name, const glm::vec3& at, const glm::vec3& half_extents, float tilt = 0.f,
                                 physics_body::type type = physics_body::STATIC) {
      scene_object& box = s.create_object(name, at);
      s.get_component<transform>(&box)->local_rotation_quat = glm::angleAxis(glm::radians(tilt), glm::vec3{ 0.f, 0.f, 1.f });
      physics_body::settings settings;
      settings.body_type = type;
      settings.shape.half_extents = half_extents;
      s.add_component<physics_component>(&box, settings);
      return box;
    }

    static scene_object& add_floor(scene& s) { return add_box(s, "floor", { 0.f, 0.f, 0.f }, { 40.f, kFloorTop, 40.f }); }

    /// an object with a controller, added as the Object Editor's list and a script add it
    static scene_object& add_walker(scene& s, const glm::vec3& at) {
      scene_object& walker = s.create_object("walker", at);
      EXPECT_TRUE(abi::oe_add_component(walker.id, FNV(std::string{ "character_controller_component" })));
      return walker;
    }

    static void tick(scene& s, int n = 1) {
      scope<asset_handler> assets = nullptr;
      const double step = subsystem<physics_environment>::get()->get_fixed_step();
      for (int i = 0; i < n; ++i) {
        s.update(step, assets);
      }
    }

    /// asked to go by that much every step, for so many steps
    static void walk(scene& s, scene_object& walker, const glm::vec3& by, int steps) {
      for (int i = 0; i < steps; ++i) {
        s.get_component<character_controller_component>(&walker)->move(by);
        tick(s);
      }
    }

    static glm::vec3 place_of(scene& s, scene_object& object) { return s.get_component<transform>(&object)->local_position; }
  };

  TEST_F(character_controller_tests, adding_it_brings_a_kinematic_capsule_that_fits_and_keeps_it_so) {
    bound_scene bound;
    scene& s = bound.s;
    add_floor(s);
    scene_object& walker = add_walker(s, { 0.f, 3.f, 0.f });

    ASSERT_TRUE(s.has_component<character_controller_component>(&walker));
    ASSERT_TRUE(s.has_component<physics_component>(&walker));
    physics_component* body = s.get_component<physics_component>(&walker);
    EXPECT_EQ(body->settings.body_type, static_cast<uint32_t>(physics_body::KINEMATIC));
    EXPECT_EQ(body->settings.shape.shape_kind, static_cast<uint32_t>(PHYSICS_SHAPE_CAPSULE));
    EXPECT_FLOAT_EQ(body->settings.shape.radius, 0.3f);
    EXPECT_FLOAT_EQ(body->settings.shape.half_height, 0.6f);

    /// the body is needed while the controller is there
    EXPECT_FALSE(abi::oe_remove_component(walker.id, FNV(std::string{ "physics_component" })));
    EXPECT_TRUE(s.has_component<physics_component>(&walker));

    /// its height is edited in one place, and a body made something else is put back
    s.get_component<character_controller_component>(&walker)->height = 1.2f;
    body->settings.body_type = physics_body::DYNAMIC;
    body->settings.shape.shape_kind = PHYSICS_SHAPE_BOX;
    s.play();
    tick(s);
    body = s.get_component<physics_component>(&walker);
    EXPECT_EQ(body->settings.body_type, static_cast<uint32_t>(physics_body::KINEMATIC));
    EXPECT_EQ(body->settings.shape.shape_kind, static_cast<uint32_t>(PHYSICS_SHAPE_CAPSULE));
    EXPECT_FLOAT_EQ(body->settings.shape.half_height, 0.3f);
    ASSERT_NE(body->body, nullptr);
    EXPECT_EQ(body->body->body_type, physics_body::KINEMATIC);
    ASSERT_NE(body->shape, nullptr);
    EXPECT_FLOAT_EQ(body->shape->applied.half_height, 0.3f);
    s.stop();
  }

  TEST_F(character_controller_tests, it_falls_onto_a_floor_and_stands_on_it) {
    bound_scene bound;
    scene& s = bound.s;
    scene_object& floor = add_floor(s);
    scene_object& walker = add_walker(s, { 0.f, 3.f, 0.f });

    s.play();
    tick(s, 5);
    const character_controller_component* controller = s.get_component<character_controller_component>(&walker);
    EXPECT_FALSE(controller->grounded);
    EXPECT_LT(controller->velocity.y, 0.f);
    EXPECT_LT(place_of(s, walker).y, 3.f);

    tick(s, 120);
    controller = s.get_component<character_controller_component>(&walker);
    EXPECT_TRUE(controller->grounded);
    EXPECT_EQ(controller->ground_object_id, floor.id);
    EXPECT_GT(controller->ground_normal.y, 0.99f);
    EXPECT_NEAR(place_of(s, walker).y, kStanding, 0.05f);
    EXPECT_NEAR(controller->velocity.y, 0.f, 0.05f);
    EXPECT_NEAR(place_of(s, walker).x, 0.f, 0.001f);

    /// its body is where it is
    const physics_component* body = s.get_component<physics_component>(&walker);
    EXPECT_NEAR(body->body->get_current_position().y, kStanding, 0.06f);
    s.stop();
  }

  TEST_F(character_controller_tests, it_goes_where_it_is_asked_stops_at_a_wall_and_slides_along_it) {
    bound_scene bound;
    scene& s = bound.s;
    add_floor(s);
    /// its face is at x = 2.5
    add_box(s, "wall", { 3.f, 2.5f, 0.f }, { 0.5f, 2.f, 10.f });
    scene_object& walker = add_walker(s, { 0.f, kStanding, 0.f });

    s.play();
    tick(s, 30);
    walk(s, walker, { 0.05f, 0.f, 0.f }, 10);
    /// 0.05 a step is 3 a second
    EXPECT_NEAR(s.get_component<character_controller_component>(&walker)->velocity.x, 3.f, 0.3f);
    EXPECT_NEAR(place_of(s, walker).x, 0.5f, 0.1f);

    walk(s, walker, { 0.05f, 0.f, 0.f }, 200);
    const float stopped_at = place_of(s, walker).x;
    EXPECT_LT(stopped_at, 2.5f - 0.3f + 0.001f);
    EXPECT_GT(stopped_at, 2.5f - 0.3f - 0.1f);
    EXPECT_NEAR(s.get_component<character_controller_component>(&walker)->velocity.x, 0.f, 0.05f);
    EXPECT_TRUE(s.get_component<character_controller_component>(&walker)->grounded);

    /// asked into the wall and along it, it goes along it
    walk(s, walker, { 0.05f, 0.f, 0.05f }, 60);
    EXPECT_NEAR(place_of(s, walker).x, stopped_at, 0.05f);
    EXPECT_GT(place_of(s, walker).z, 2.f);
    EXPECT_NEAR(place_of(s, walker).y, kStanding, 0.05f);
    s.stop();
  }

  TEST_F(character_controller_tests, it_goes_up_a_step_it_can_and_not_one_it_cannot) {
    {
      bound_scene bound;
      scene& s = bound.s;
      add_floor(s);
      /// from x = 2 to 6, its top 0.2 above the floor: under the 0.3 a walker steps
      add_box(s, "low step", { 4.f, kFloorTop + 0.1f, 0.f }, { 2.f, 0.1f, 5.f });
      scene_object& walker = add_walker(s, { 0.f, kStanding, 0.f });
      s.play();
      tick(s, 30);
      walk(s, walker, { 0.03f, 0.f, 0.f }, 120);
      EXPECT_GT(place_of(s, walker).x, 3.f);
      EXPECT_NEAR(place_of(s, walker).y, kStanding + 0.2f, 0.05f);
      EXPECT_TRUE(s.get_component<character_controller_component>(&walker)->grounded);

      /// and down again off its far end, kept to the floor
      walk(s, walker, { 0.03f, 0.f, 0.f }, 140);
      EXPECT_GT(place_of(s, walker).x, 6.5f);
      EXPECT_NEAR(place_of(s, walker).y, kStanding, 0.05f);
      s.stop();
    }
    {
      bound_scene bound;
      scene& s = bound.s;
      add_floor(s);
      /// its top 0.6 above the floor
      add_box(s, "high step", { 4.f, kFloorTop + 0.3f, 0.f }, { 2.f, 0.3f, 5.f });
      scene_object& walker = add_walker(s, { 0.f, kStanding, 0.f });
      s.play();
      tick(s, 30);
      walk(s, walker, { 0.03f, 0.f, 0.f }, 160);
      EXPECT_LT(place_of(s, walker).x, 2.f - 0.3f + 0.001f);
      EXPECT_GT(place_of(s, walker).x, 2.f - 0.3f - 0.1f);
      EXPECT_NEAR(place_of(s, walker).y, kStanding, 0.05f);
      s.stop();
    }
  }

  TEST_F(character_controller_tests, it_walks_up_a_slope_it_can_and_not_one_it_cannot) {
    /// a ramp 8 long whose low end meets the floor near x = 1
    const auto ramp_at = [](float degrees) -> glm::vec3 {
      const float turn = glm::radians(degrees);
      return { 1.f + 4.f * std::cos(turn), kFloorTop + 4.f * std::sin(turn) - 0.25f * std::cos(turn), 0.f };
    };
    {
      bound_scene bound;
      scene& s = bound.s;
      add_floor(s);
      scene_object& ramp = add_box(s, "gentle ramp", ramp_at(30.f), { 4.f, 0.25f, 5.f }, 30.f);
      scene_object& walker = add_walker(s, { 0.f, kStanding, 0.f });
      s.play();
      tick(s, 30);
      walk(s, walker, { 0.03f, 0.f, 0.f }, 150);
      const character_controller_component* controller = s.get_component<character_controller_component>(&walker);
      EXPECT_GT(place_of(s, walker).y, kStanding + 1.f);
      EXPECT_GT(place_of(s, walker).x, 3.f);
      EXPECT_TRUE(controller->grounded);
      EXPECT_EQ(controller->ground_object_id, ramp.id);
      /// the ground under it leans as the ramp does
      EXPECT_NEAR(controller->ground_normal.y, std::cos(glm::radians(30.f)), 0.03f);
      s.stop();
    }
    {
      bound_scene bound;
      scene& s = bound.s;
      add_floor(s);
      add_box(s, "steep ramp", ramp_at(60.f), { 4.f, 0.25f, 5.f }, 60.f);
      scene_object& walker = add_walker(s, { 0.f, kStanding, 0.f });
      s.play();
      tick(s, 30);
      walk(s, walker, { 0.03f, 0.f, 0.f }, 150);
      EXPECT_LT(place_of(s, walker).y, kStanding + 0.35f);
      EXPECT_LT(place_of(s, walker).x, 1.6f);
      s.stop();
    }
  }

  TEST_F(character_controller_tests, a_launch_lifts_it_falling_brings_it_back_and_without_gravity_it_stays) {
    bound_scene bound;
    scene& s = bound.s;
    add_floor(s);
    scene_object& walker = add_walker(s, { 0.f, kStanding, 0.f });
    s.play();
    tick(s, 30);
    ASSERT_TRUE(s.get_component<character_controller_component>(&walker)->grounded);

    /// 5 a second up is a little over 1.2 high
    s.get_component<character_controller_component>(&walker)->launch({ 0.f, 5.f, 0.f });
    float highest = 0.f;
    bool left_the_ground = false;
    for (int i = 0; i < 150; ++i) {
      tick(s);
      highest = std::max(highest, place_of(s, walker).y);
      left_the_ground |= !s.get_component<character_controller_component>(&walker)->grounded;
    }
    EXPECT_TRUE(left_the_ground);
    EXPECT_GT(highest, kStanding + 1.f);
    EXPECT_LT(highest, kStanding + 1.5f);
    EXPECT_TRUE(s.get_component<character_controller_component>(&walker)->grounded);
    EXPECT_NEAR(place_of(s, walker).y, kStanding, 0.05f);

    /// under a ceiling a throw ends at the ceiling, and it comes down at once
    add_box(s, "ceiling", { 0.f, kStanding + 0.9f + 0.4f + 0.25f, 0.f }, { 3.f, 0.25f, 3.f });
    tick(s, 2);
    s.get_component<character_controller_component>(&walker)->launch({ 0.f, 8.f, 0.f });
    highest = 0.f;
    for (int i = 0; i < 90; ++i) {
      tick(s);
      highest = std::max(highest, place_of(s, walker).y);
    }
    EXPECT_LT(highest, kStanding + 0.45f);
    EXPECT_GT(highest, kStanding + 0.2f);
    EXPECT_TRUE(s.get_component<character_controller_component>(&walker)->grounded);

    /// with no gravity of its own it is where it is put, and goes only as it is asked
    scene_object& floater = s.create_object("floater", glm::vec3{ 10.f, 6.f, 0.f });
    ASSERT_TRUE(abi::oe_add_component(floater.id, FNV(std::string{ "character_controller_component" })));
    s.get_component<character_controller_component>(&floater)->gravity_factor = 0.f;
    tick(s, 60);
    EXPECT_NEAR(place_of(s, floater).y, 6.f, 0.001f);
    walk(s, floater, { 0.f, 0.02f, 0.f }, 50);
    /// where it is, and where it is shown: a step behind, as a body is
    EXPECT_NEAR(s.get_component<character_controller_component>(&floater)->current_position.y, 7.f, 0.005f);
    EXPECT_NEAR(place_of(s, floater).y, 7.f, 0.025f);
    EXPECT_FALSE(s.get_component<character_controller_component>(&floater)->grounded);
    s.stop();
  }

  TEST_F(character_controller_tests, a_ray_meets_it_as_any_body_and_one_put_elsewhere_is_there) {
    bound_scene bound;
    scene& s = bound.s;
    add_floor(s);
    scene_object& walker = add_walker(s, { 0.f, kStanding, 0.f });
    s.play();
    tick(s, 30);

    const raycast_hit hit = s.physics()->cast_ray({ -5.f, kStanding, 0.f }, { 1.f, 0.f, 0.f }, 20.f);
    ASSERT_TRUE(hit.hit);
    EXPECT_EQ(s.physics()->body_by_id(hit.body_id)->owner_object_id, walker.id);
    EXPECT_NEAR(hit.distance, 5.f - 0.3f, 0.05f);

    /// a script puts it somewhere: it is there, and falls from there
    s.get_component<transform>(&walker)->local_position = { 4.f, 6.f, 3.f };
    tick(s);
    EXPECT_NEAR(place_of(s, walker).x, 4.f, 0.001f);
    EXPECT_NEAR(place_of(s, walker).z, 3.f, 0.001f);
    EXPECT_NEAR(place_of(s, walker).y, 6.f, 0.05f);
    tick(s, 150);
    EXPECT_NEAR(place_of(s, walker).x, 4.f, 0.001f);
    EXPECT_NEAR(place_of(s, walker).y, kStanding, 0.05f);
    EXPECT_TRUE(s.get_component<character_controller_component>(&walker)->grounded);
    s.stop();
  }

  TEST_F(character_controller_tests, a_floor_that_moves_carries_it) {
    bound_scene bound;
    scene& s = bound.s;
    scene_object& raft = add_box(s, "raft", { 0.f, 0.f, 0.f }, { 5.f, kFloorTop, 5.f }, 0.f, physics_body::KINEMATIC);
    scene_object& walker = add_walker(s, { 0.f, kStanding, 0.f });
    s.play();
    tick(s, 30);
    ASSERT_TRUE(s.get_component<character_controller_component>(&walker)->grounded);

    /// the raft goes 0.02 a step along x, and what stands on it goes with it
    for (int i = 0; i < 120; ++i) {
      s.get_component<transform>(&raft)->local_position.x += 0.02f;
      tick(s);
    }
    const character_controller_component* controller = s.get_component<character_controller_component>(&walker);
    EXPECT_TRUE(controller->grounded);
    EXPECT_EQ(controller->ground_object_id, raft.id);
    EXPECT_NEAR(place_of(s, raft).x, 2.4f, 0.001f);
    EXPECT_NEAR(place_of(s, walker).x, 2.4f, 0.25f);
    EXPECT_NEAR(place_of(s, walker).y, kStanding, 0.05f);
    s.stop();
  }

  TEST_F(character_controller_tests, it_is_shown_between_its_last_two_steps) {
    bound_scene bound;
    scene& s = bound.s;
    add_floor(s);
    scene_object& walker = add_walker(s, { 0.f, kStanding, 0.f });
    s.play();
    tick(s, 30);
    walk(s, walker, { 0.06f, 0.f, 0.f }, 20);

    /// a frame a step and a half long: one step is taken, and half of the next is owed
    character_controller_component* controller = s.get_component<character_controller_component>(&walker);
    controller->move({ 0.06f, 0.f, 0.f });
    scope<asset_handler> assets = nullptr;
    const double step = subsystem<physics_environment>::get()->get_fixed_step();
    s.update(step * 1.5, assets);
    controller = s.get_component<character_controller_component>(&walker);
    EXPECT_NEAR(controller->current_position.x - controller->previous_position.x, 0.06f, 0.005f);
    EXPECT_NEAR(place_of(s, walker).x, (controller->previous_position.x + controller->current_position.x) * 0.5f, 0.002f);

    /// the next step starts from where it is, not from where it was shown
    controller->move({ 0.06f, 0.f, 0.f });
    const float was = controller->current_position.x;
    s.update(step * 0.5, assets);
    controller = s.get_component<character_controller_component>(&walker);
    EXPECT_NEAR(controller->current_position.x, was + 0.06f, 0.005f);
    s.stop();
  }

  TEST_F(character_controller_tests, its_fields_are_saved_and_what_it_was_doing_is_not) {
    using namespace serialization;
    bound_scene bound;
    scene& s = bound.s;
    add_floor(s);
    scene_object& walker = add_walker(s, { 0.f, kStanding, 0.f });
    character_controller_component* controller = s.get_component<character_controller_component>(&walker);
    controller->height = 1.4f;
    controller->slope_limit = 30.f;
    controller->kept_velocity = { 1.f, 2.f, 3.f };

    const std::string text = write_scene_toml(capture_scene(s, default_codec_services()));
    for (const std::string_view expected : { "[objects.components.character-controller]", "height = 1.4", "slope_limit = 30.0", "step_height = 0.3", "gravity_factor = 1.0" }) {
      EXPECT_NE(text.find(expected), std::string::npos) << "the text scene lacks: " << expected << "\n"
                                                        << text;
    }
    for (const std::string_view unsaved : { "kept_velocity", "pending_move", "walking", "ground_object_id" }) {
      EXPECT_EQ(text.find(unsaved), std::string::npos) << unsaved << " is saved";
    }

    const scene_parse_result parsed = parse_scene_toml(text);
    ASSERT_TRUE(parsed.success()) << parsed.error;
    scene loaded("Loaded");
    instantiate_scene(loaded, *parsed.document, default_codec_services());
    scene_object* again = loaded.find_object("walker");
    ASSERT_NE(again, nullptr);
    const character_controller_component* read = loaded.try_get_component<character_controller_component>(again->id);
    ASSERT_NE(read, nullptr);
    EXPECT_FLOAT_EQ(read->height, 1.4f);
    EXPECT_FLOAT_EQ(read->slope_limit, 30.f);
    EXPECT_EQ(read->kept_velocity, glm::vec3{});
    ASSERT_TRUE(loaded.has_component<physics_component>(again));
    EXPECT_EQ(loaded.get_component<physics_component>(again)->settings.shape.shape_kind, static_cast<uint32_t>(PHYSICS_SHAPE_CAPSULE));
  }

}  // namespace other
