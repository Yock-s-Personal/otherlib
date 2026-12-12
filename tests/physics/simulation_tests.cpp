/**
 * \file tests/physics/simulation_tests.cpp
 *  doc-01 simulation core: fixed-step cadence, pose seeding, parent-aware write-back,
 *  kinematics, per-world isolation, lifecycle, physics-off tolerance
 **/
#include "physics/physics_environment.hpp"
#include "physics_world/physics_body.hpp"

#include "object/physics_component.hpp"
#include "scene/scene.hpp"

#include "other_test.hpp"

namespace other {

  class physics_simulation_tests : public other_test {
   protected:
    bool script_and_physics() const override { return true; }

    static physics_component& add_body(scene& s, scene_object& obj, physics_body::type type, float mass = 1.f) {
      physics_body::settings settings;
      settings.body_type = type;
      settings.mass = mass;
      return s.add_component<physics_component>(&obj, settings);
    }

    static void tick(scene& s, double dt, int n = 1) {
      scope<asset_handler> assets = nullptr;  /// no asset-backed components in these scenes
      for (int i = 0; i < n; ++i) {
        s.update(dt, assets);
      }
    }

    static float body_y(const physics_component& pc) {
      return pc.body->get_current_position().y;
    }

    static double fixed_step() {
      return subsystem<physics_environment>::get()->get_fixed_step();
    }

    /// a crate over a floor, played until the crate has stopped and a frame has shown it there
    struct rested_crate {
      scene_object* object = nullptr;
      physics_component* crate = nullptr;
      physics_component* floor = nullptr;
      bool was_moving = false;
      bool came_to_rest = false;
    };

    static rested_crate rest_a_crate(scene& s) {
      scene_object& ground = s.create_object("floor", glm::vec3(0.f, 0.f, 0.f));
      physics_body::settings slab;
      slab.body_type = physics_body::STATIC;
      slab.shape.half_extents = { 20.f, 0.5f, 20.f };
      rested_crate made;
      made.floor = &s.add_component<physics_component>(&ground, slab);
      made.object = &s.create_object("crate", glm::vec3(0.f, 2.f, 0.f));
      made.crate = &add_body(s, *made.object, physics_body::DYNAMIC);

      s.play();
      const auto& moving = s.get_storage().physics->moving_bodies();
      for (int i = 0; i < 900 && !made.came_to_rest; ++i) {
        tick(s, fixed_step());
        made.was_moving |= !moving.empty();
        made.came_to_rest = made.was_moving && moving.empty();
      }
      return made;
    }
  };

  TEST_F(physics_simulation_tests, body_spawns_at_entity_pose) {
    scene s("SpawnPose");
    scene_object& obj = s.create_object("box", glm::vec3(10.f, 2.f, -3.f));
    s.get_transform(&obj).set_local_rotation(glm::vec3(0.f, 90.f, 0.f));

    physics_component& pc = add_body(s, obj, physics_body::STATIC);
    ASSERT_NE(pc.body, nullptr);

    glm::vec3 pos = pc.body->get_current_position();
    EXPECT_FLOAT_EQ(pos.x, 10.f);
    EXPECT_FLOAT_EQ(pos.y, 2.f);
    EXPECT_FLOAT_EQ(pos.z, -3.f);
    EXPECT_EQ(pc.body->owner_object_id, obj.id);
  }

  TEST_F(physics_simulation_tests, dynamic_body_falls_deterministically) {
    auto run = [this](const std::string& name) -> float {
      scene s(name);
      scene_object& obj = s.create_object("faller", glm::vec3(0.f, 10.f, 0.f));
      physics_component& pc = add_body(s, obj, physics_body::DYNAMIC);
      s.play();
      tick(s, fixed_step(), 60);
      float y = body_y(pc);
      s.stop();
      return y;
    };

    float first = run("DetFallA");
    float second = run("DetFallB");

    EXPECT_LT(first, 9.f);  /// actually fell under default gravity
    EXPECT_FLOAT_EQ(first, second);
  }

  TEST_F(physics_simulation_tests, a_falling_body_stays_turned_as_it_was) {
    /// nothing turns a body that falls through empty space, so the rotation that comes
    ///  back from the simulation is the one that went in. a rotation with its four numbers
    ///  in the wrong places is still a rotation: one about a single axis could pass by
    ///  chance, so this one is about none
    scene s("StaysTurned");
    scene_object& obj = s.create_object("faller", glm::vec3(0.f, 10.f, 0.f));
    const glm::quat turned = glm::normalize(glm::angleAxis(glm::radians(110.f), glm::normalize(glm::vec3(0.3f, 0.9f, -0.4f))));
    s.get_transform(&obj).local_rotation_quat = turned;
    physics_component& pc = add_body(s, obj, physics_body::DYNAMIC);

    s.play();
    tick(s, fixed_step(), 30);
    EXPECT_LT(body_y(pc), 10.f);

    /// the body's own rotation, and the object's, which is what is drawn
    EXPECT_NEAR(std::abs(glm::dot(pc.body->get_current_rotation(), turned)), 1.f, 1e-4f);
    EXPECT_NEAR(std::abs(glm::dot(s.get_transform(&obj).local_rotation_quat, turned)), 1.f, 1e-4f);
    s.stop();
  }

  TEST_F(physics_simulation_tests, a_scaled_body_is_turned_as_it_was_before_its_first_step) {
    /// between play and the first step a body's pose is the one it was given, and the
    ///  object it is handed back to has to be turned as it was. the pose a body is given
    ///  has the object's scale in it, which is no part of how it is turned
    scene s("ScaledBeforeStep");
    scene_object& obj = s.create_object("ring", glm::vec3(0.f, 10.f, 0.f));
    const glm::quat turned = glm::angleAxis(glm::radians(90.f), glm::vec3(0.f, 0.f, 1.f));
    s.get_transform(&obj).local_rotation_quat = turned;
    s.get_transform(&obj).local_scale = glm::vec3(0.55f);
    add_body(s, obj, physics_body::DYNAMIC);

    s.play();
    /// less than a step: nothing has been simulated yet
    tick(s, fixed_step() * 0.25);
    EXPECT_NEAR(std::abs(glm::dot(s.get_transform(&obj).local_rotation_quat, turned)), 1.f, 1e-4f);
    EXPECT_FLOAT_EQ(s.get_transform(&obj).local_scale.x, 0.55f);
    s.stop();
  }

  TEST_F(physics_simulation_tests, feeding_patterns_conserve_simulated_time) {
    /// same wall-clock second delivered in regular vs irregular frame chunks lands on the
    ///  same number of fixed steps, so both bodies end at the same pose
    scene regular("ConserveRegular");
    scene_object& obj_a = regular.create_object("a", glm::vec3(0.f, 10.f, 0.f));
    physics_component& pc_a = add_body(regular, obj_a, physics_body::DYNAMIC);

    scene irregular("ConserveIrregular");
    scene_object& obj_b = irregular.create_object("b", glm::vec3(0.f, 10.f, 0.f));
    physics_component& pc_b = add_body(irregular, obj_b, physics_body::DYNAMIC);

    regular.play();
    irregular.play();

    tick(regular, 0.01, 100);  /// exactly 1s in 10ms frames

    constexpr std::array<double, 5> kPattern = { 0.003, 0.007, 0.033, 0.017, 0.040 };  /// 100ms per cycle
    for (int cycle = 0; cycle < 10; ++cycle) {                                         /// exactly 1s total
      for (double dt : kPattern) {
        tick(irregular, dt);
      }
    }

    EXPECT_LT(body_y(pc_a), 9.f);
    /// step counts may differ by the sub-step residue at the cut - allow one step of drift
    float one_step_fall = 9.81f * static_cast<float>(fixed_step()) * static_cast<float>(fixed_step()) * 60.f;
    EXPECT_NEAR(body_y(pc_a), body_y(pc_b), one_step_fall);

    regular.stop();
    irregular.stop();
  }

  TEST_F(physics_simulation_tests, catch_up_clamp_bounds_steps) {
    /// a 500ms frame must not free-run the accumulator: it executes exactly the clamp's
    ///  worth of steps, same as a control scene stepped that many times
    scene spike("ClampSpike");
    scene_object& obj_a = spike.create_object("a", glm::vec3(0.f, 10.f, 0.f));
    physics_component& pc_a = add_body(spike, obj_a, physics_body::DYNAMIC);

    scene control("ClampControl");
    scene_object& obj_b = control.create_object("b", glm::vec3(0.f, 10.f, 0.f));
    physics_component& pc_b = add_body(control, obj_b, physics_body::DYNAMIC);

    spike.play();
    control.play();

    tick(spike, 0.5);                /// one monster frame -> kMaxCatchUpSteps steps + dropped debt
    tick(control, fixed_step(), 5);  /// kMaxCatchUpSteps plain steps

    EXPECT_FLOAT_EQ(body_y(pc_a), body_y(pc_b));

    spike.stop();
    control.stop();
  }

  TEST_F(physics_simulation_tests, presentation_interpolates_between_steps) {
    /// the picture of a step ended in its own frame. a step later is step_beside_frame_tests
    subsystem<physics_environment>::get()->set_step_beside_frame(false);
    scene s("Interp");
    scene_object& obj = s.create_object("faller", glm::vec3(0.f, 10.f, 0.f));
    add_body(s, obj, physics_body::DYNAMIC);
    s.play();

    /// one full step: alpha lands on 0, the entity shows the PREVIOUS pose (start)
    tick(s, fixed_step());
    float y_after_step = s.get_transform(&obj).local_position.y;
    EXPECT_NEAR(y_after_step, 10.f, 1e-4f);

    /// half a step: no new simulation, alpha 0.5 blends toward the stepped pose
    tick(s, fixed_step() * 0.5);
    float y_half = s.get_transform(&obj).local_position.y;
    EXPECT_LT(y_half, y_after_step);

    s.stop();
  }

  TEST_F(physics_simulation_tests, parented_body_writes_local_transform) {
    scene s("ParentedFall");
    scene_object& parent = s.create_object("platform", glm::vec3(5.f, 0.f, 0.f));
    scene_object& child = s.create_object("crate", glm::vec3(0.f, 10.f, 0.f), &parent);
    physics_component& pc = add_body(s, child, physics_body::DYNAMIC);

    /// child's WORLD pose includes the parent offset
    EXPECT_FLOAT_EQ(pc.body->get_current_position().x, 5.f);

    s.play();
    tick(s, fixed_step(), 30);

    /// the body fell in world space; the entity's LOCAL transform stays relative to the
    ///  parent (x stays 0 locally while the world pose keeps the parent's x = 5)
    const transform& t = s.get_transform(&child);
    EXPECT_NEAR(t.local_position.x, 0.f, 1e-3f);
    EXPECT_LT(t.local_position.y, 10.f);
    EXPECT_NEAR(pc.body->get_current_position().x, 5.f, 1e-3f);

    s.stop();
  }

  TEST_F(physics_simulation_tests, kinematic_body_follows_entity) {
    scene s("KinematicFollow");
    scene_object& obj = s.create_object("mover", glm::vec3(0.f, 1.f, 0.f));
    physics_component& pc = add_body(s, obj, physics_body::KINEMATIC);
    s.play();

    for (int i = 0; i < 30; ++i) {
      s.get_transform(&obj).local_position.x += 0.1f;
      tick(s, fixed_step());
    }

    EXPECT_NEAR(pc.body->get_current_position().x, s.get_transform(&obj).local_position.x, 0.2f);
    s.stop();
  }

  TEST_F(physics_simulation_tests, two_worlds_step_independently) {
    scene first("WorldPairA");
    scene_object& obj_a = first.create_object("a", glm::vec3(0.f, 10.f, 0.f));
    physics_component& pc_a = add_body(first, obj_a, physics_body::DYNAMIC);

    scene second("WorldPairB");
    scene_object& obj_b = second.create_object("b", glm::vec3(0.f, 20.f, 0.f));
    physics_component& pc_b = add_body(second, obj_b, physics_body::DYNAMIC);

    first.play();
    second.play();

    /// pre-rework this aborted: the backend iterated one global body map across worlds
    tick(first, fixed_step(), 30);
    tick(second, fixed_step(), 30);

    EXPECT_LT(body_y(pc_a), 10.f);
    EXPECT_LT(body_y(pc_b), 20.f);

    first.stop();
    second.stop();
  }

  TEST_F(physics_simulation_tests, world_recreate_is_fresh) {
    /// same scene name -> same FNV scene id -> same backend world id; pre-rework the stale
    ///  world (never shut down) was silently resurrected
    {
      scene s("RecreateMe");
      scene_object& obj = s.create_object("box", glm::vec3(0.f, 10.f, 0.f));
      add_body(s, obj, physics_body::DYNAMIC);
      s.play();
      tick(s, fixed_step(), 10);
      s.stop();
    }

    scene reborn("RecreateMe");
    scene_object& obj = reborn.create_object("box", glm::vec3(0.f, 10.f, 0.f));
    physics_component& pc = add_body(reborn, obj, physics_body::DYNAMIC);
    reborn.play();
    tick(reborn, fixed_step(), 10);
    EXPECT_LT(body_y(pc), 10.f);
    reborn.stop();
  }

  TEST_F(physics_simulation_tests, play_stop_restores_body_pose) {
    scene s("PlayStopRestore");
    scene_object& obj = s.create_object("faller", glm::vec3(0.f, 10.f, 0.f));
    add_body(s, obj, physics_body::DYNAMIC);

    s.play();
    tick(s, fixed_step(), 30);
    EXPECT_LT(s.get_transform(&obj).local_position.y, 10.f);

    s.stop();
    s.reset();

    /// snapshot restore rebuilt the object; re-resolve and check both entity and body pose
    scene_object* restored = s.find_object("faller");
    ASSERT_NE(restored, nullptr);
    EXPECT_NEAR(s.get_transform(restored).local_position.y, 10.f, 1e-4f);

    physics_component* pc = s.get_component<physics_component>(restored);
    ASSERT_NE(pc, nullptr);
    ASSERT_NE(pc->body, nullptr);
    EXPECT_NEAR(pc->body->get_current_position().y, 10.f, 1e-4f);
    /// NB the restored body is default-settings until doc-02's settings serialization +
    ///  revalidation land, so "falls again identically" is asserted there, not here
  }

  TEST_F(physics_simulation_tests, a_body_that_comes_to_rest_is_gone_through_no_more) {
    scene s("ComesToRest");
    const rested_crate made = rest_a_crate(s);
    ASSERT_TRUE(made.was_moving);
    ASSERT_TRUE(made.came_to_rest);

    /// neither is among the moving: the floor never was
    EXPECT_EQ(made.crate->body->moving_at, -1);
    EXPECT_EQ(made.floor->body->moving_at, -1);

    /// and the object was left where its body stopped, on the floor
    const glm::vec3 stopped = made.crate->body->get_current_position();
    EXPECT_NEAR(stopped.y, 1.f, 0.05f);
    const transform& shown = s.get_transform(made.object);
    EXPECT_NEAR(shown.local_position.x, stopped.x, 1e-4f);
    EXPECT_NEAR(shown.local_position.y, stopped.y, 1e-4f);
    EXPECT_NEAR(shown.local_position.z, stopped.z, 1e-4f);

    /// frames go by and it stays so
    tick(s, fixed_step(), 30);
    EXPECT_TRUE(s.get_storage().physics->moving_bodies().empty());
    EXPECT_NEAR(s.get_transform(made.object).local_position.y, stopped.y, 1e-4f);
    s.stop();
  }

  TEST_F(physics_simulation_tests, a_resting_body_s_object_is_put_back_where_its_body_is) {
    scene s("PutBack");
    const rested_crate made = rest_a_crate(s);
    ASSERT_TRUE(made.came_to_rest);
    const glm::vec3 stopped = made.crate->body->get_current_position();

    /// something writes the object's place and not the body's: a dynamic body's object is
    ///  where its body is, at rest as much as in flight
    s.get_transform(made.object).local_position = { 7.f, 9.f, -4.f };
    tick(s, fixed_step());
    const transform& shown = s.get_transform(made.object);
    EXPECT_NEAR(shown.local_position.x, stopped.x, 1e-4f);
    EXPECT_NEAR(shown.local_position.y, stopped.y, 1e-4f);
    EXPECT_NEAR(shown.local_position.z, stopped.z, 1e-4f);
    s.stop();
  }

  TEST_F(physics_simulation_tests, a_body_woken_from_rest_is_followed_again) {
    scene s("WokenAgain");
    const rested_crate made = rest_a_crate(s);
    ASSERT_TRUE(made.came_to_rest);
    const float rest_y = s.get_transform(made.object).local_position.y;

    s.get_storage().physics->add_impulse(made.crate->body, { 0.f, 6.f, 0.f });
    tick(s, fixed_step(), 10);
    EXPECT_GE(made.crate->body->moving_at, 0);
    const float flown_y = s.get_transform(made.object).local_position.y;
    EXPECT_GT(flown_y, rest_y + 0.2f);
    /// a whole step a frame shows the pose before the last one
    EXPECT_NEAR(flown_y, made.crate->body->previous_transform[3].y, 1e-4f);
    s.stop();
  }

  TEST_F(physics_simulation_tests, a_resting_body_teleported_is_shown_where_it_was_put) {
    scene s("TeleportedAtRest");
    const rested_crate made = rest_a_crate(s);
    ASSERT_TRUE(made.came_to_rest);

    /// the body is moved and not woken, and nothing tells the object: the next frame does
    glm::mat4 there(1.f);
    there[3] = glm::vec4(3.f, 1.f, 3.f, 1.f);
    s.get_storage().physics->teleport_body(made.crate->body, there);
    tick(s, fixed_step());
    const transform& shown = s.get_transform(made.object);
    EXPECT_NEAR(shown.local_position.x, 3.f, 1e-3f);
    EXPECT_NEAR(shown.local_position.z, 3.f, 1e-3f);
    s.stop();
  }

  TEST_F(physics_simulation_tests, physics_off_scene_is_legal) {
    /// the harness force-activates every subsystem; re-inert physics for this test's scope
    subsystem<physics_environment>::inert = true;

    {
      scene s("NoPhysics");
      scene_object& obj = s.create_object("box", glm::vec3(0.f, 10.f, 0.f));
      physics_component& pc = add_body(s, obj, physics_body::DYNAMIC);
      EXPECT_EQ(pc.body, nullptr);  /// component stays inert data

      s.play();
      tick(s, 1.0 / 60.0, 5);  /// literal step: the subsystem is inert, get_fixed_step is unreachable
      EXPECT_FLOAT_EQ(s.get_transform(&obj).local_position.y, 10.f);
      s.stop();
    }

    subsystem<physics_environment>::inert = false;
  }

}  // namespace other
