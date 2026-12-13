/**
 * \file tests/physics/step_beside_frame_tests.cpp
 *  a frame's last fixed step left begun and ended at the next frame's start: what is shown,
 *  what is told and when, against the same scene with every step ended in its own frame.
 *  and the thread it runs on meanwhile: who waits for it, and who does not
 **/
#include <atomic>
#include <chrono>
#include <thread>

#include "lua/lua_sandbox.hpp"
#include "physics/physics_environment.hpp"
#include "physics_world/physics_body.hpp"
#include "physics_world/physics_shape.hpp"

#include "object/physics_component.hpp"
#include "scene/scene.hpp"

#include "other_test.hpp"

namespace other {

  class step_beside_frame_tests : public other_test {
   protected:
    bool script_and_physics() const override { return true; }

    static void beside(const bool on) {
      subsystem<physics_environment>::get()->set_step_beside_frame(on);
    }

    static double fixed_step() {
      return subsystem<physics_environment>::get()->get_fixed_step();
    }

    /// the thread that steps is given work that does not end until it is let go, a little
    ///  later and from another thread: whoever waits for the step is then seen to have waited
    struct held_step {
      std::atomic<bool> let_go = false;
      std::atomic<bool> done = false;
      std::thread letting_go;

      void hold() {
        subsystem<physics_environment>::get()->stepper.run([this]() -> void {
          while (!let_go.load()) {
            std::this_thread::yield();
          }
          done.store(true);
        });
      }

      void let_go_soon() {
        letting_go = std::thread([this]() -> void {
          std::this_thread::sleep_for(std::chrono::milliseconds(40));
          let_go.store(true);
        });
      }

      ~held_step() {
        let_go.store(true);
        if (letting_go.joinable()) {
          letting_go.join();
        }
        subsystem<physics_environment>::get()->wait_for_step();
      }
    };

    static void tick(scene& s, const double dt, const int n = 1) {
      scope<asset_handler> assets = nullptr;
      for (int i = 0; i < n; ++i) {
        s.update(dt, assets);
      }
    }

    /// two crates, one over the other, over a floor: they fall, meet and settle
    struct stack {
      scene_object* lower = nullptr;
      scene_object* upper = nullptr;
      physics_component* lower_body = nullptr;
      physics_component* upper_body = nullptr;
    };

    static stack make_stack(scene& s) {
      scene_object& ground = s.create_object("floor", glm::vec3(0.f, 0.f, 0.f));
      physics_body::settings slab;
      slab.body_type = physics_body::STATIC;
      slab.shape.half_extents = { 20.f, 0.5f, 20.f };
      s.add_component<physics_component>(&ground, slab);

      physics_body::settings crate;
      crate.body_type = physics_body::DYNAMIC;
      stack made;
      made.lower = &s.create_object("lower", glm::vec3(0.f, 1.5f, 0.f));
      made.lower_body = &s.add_component<physics_component>(made.lower, crate);
      made.upper = &s.create_object("upper", glm::vec3(0.2f, 3.f, 0.f));
      made.upper_body = &s.add_component<physics_component>(made.upper, crate);
      return made;
    }

    /// where the upper crate's object is after each of some frames
    static ostd::vector<glm::vec3> shown_over(const std::string& name, const bool on, const double dt, const int frames) {
      beside(on);
      scene s(name);
      const stack made = make_stack(s);
      s.play();
      ostd::vector<glm::vec3> shown;
      for (int i = 0; i < frames; ++i) {
        tick(s, dt);
        shown.push_back(s.get_transform(made.upper).local_position);
      }
      s.stop();
      return shown;
    }

    /// what a scene's own script hears, in the order it hears it: each fixed step with the
    ///  steps begun by then and the contacts it was told with, and each update
    struct heard {
      enum stage {
        FIXED,
        UPDATE,
      };
      stage at = FIXED;
      uint64_t steps_begun = 0;
      size_t contacts = 0;
      float upper_y = 0.f;
    };

    static void listen(scene& s, const stack& made, ostd::vector<heard>& log) {
      s.get_sandbox()["OnSceneFixedUpdate"] = [&s, made, &log](double) {
        log.push_back({ heard::FIXED, s.fixed_steps_taken(), s.last_contact_events().size(), made.upper_body->body->get_current_position().y });
      };
      s.get_sandbox()["OnSceneUpdate"] = [&s, made, &log](double) {
        log.push_back({ heard::UPDATE, s.fixed_steps_taken(), 0, made.upper_body->body->get_current_position().y });
      };
    }
  };

  TEST_F(step_beside_frame_tests, a_frames_last_step_is_left_begun_and_ended_at_the_next_frames_start) {
    beside(true);
    scene s("LeftBegun");
    const stack made = make_stack(s);
    s.play();
    physics_world& world = *s.get_storage().physics;

    tick(s, fixed_step());
    EXPECT_TRUE(s.fixed_step_is_begun());
    EXPECT_TRUE(world.step_is_begun());
    EXPECT_EQ(s.fixed_steps_taken(), 1u);
    /// its poses are not taken: the body is where it was made
    EXPECT_FLOAT_EQ(made.upper_body->body->get_current_position().y, 3.f);

    /// three more are owed: the one left begun and two of these are ended, the last is left
    tick(s, fixed_step() * 3.0);
    EXPECT_TRUE(s.fixed_step_is_begun());
    EXPECT_EQ(s.fixed_steps_taken(), 4u);
    EXPECT_LT(made.upper_body->body->get_current_position().y, 3.f);

    /// a frame that owes none ends the one left begun and begins none
    tick(s, fixed_step() * 0.25);
    EXPECT_FALSE(s.fixed_step_is_begun());
    EXPECT_FALSE(world.step_is_begun());
    EXPECT_EQ(s.fixed_steps_taken(), 4u);
    s.stop();
  }

  TEST_F(step_beside_frame_tests, with_the_key_off_every_step_is_ended_in_its_own_frame) {
    beside(false);
    scene s("WholeSteps");
    const stack made = make_stack(s);
    s.play();

    tick(s, fixed_step());
    EXPECT_FALSE(s.fixed_step_is_begun());
    EXPECT_EQ(s.fixed_steps_taken(), 1u);
    EXPECT_LT(made.upper_body->body->get_current_position().y, 3.f);
    s.stop();
  }

  TEST_F(step_beside_frame_tests, the_key_is_read_from_the_configuration_and_is_on_without_it) {
    auto* physics = subsystem<physics_environment>::get();
    physics->initialize_physics_environment(config_table::load_from_source("[physics]\nstep-beside-frame = false\n"));
    EXPECT_FALSE(physics->steps_beside_frame());
    physics->initialize_physics_environment(config_table::load_from_source("[physics]\n"));
    EXPECT_TRUE(physics->steps_beside_frame());
  }

  TEST_F(step_beside_frame_tests, bodies_are_shown_as_they_were_a_step_before) {
    /// half a step a frame: every second frame owes a step, the others show between the
    ///  same two poses further on. a step is two frames, so a step later is two frames later
    constexpr int kFrames = 120;
    const ostd::vector<glm::vec3> whole = shown_over("ShownWhole", false, fixed_step() * 0.5, kFrames);
    const ostd::vector<glm::vec3> later = shown_over("ShownLater", true, fixed_step() * 0.5, kFrames);

    ASSERT_EQ(whole.size(), later.size());
    EXPECT_LT(whole.back().y, 2.9f);  /// it fell
    for (int i = 2; i < kFrames; ++i) {
      EXPECT_NEAR(later[i].x, whole[i - 2].x, 1e-5f) << "frame " << i;
      EXPECT_NEAR(later[i].y, whole[i - 2].y, 1e-5f) << "frame " << i;
      EXPECT_NEAR(later[i].z, whole[i - 2].z, 1e-5f) << "frame " << i;
    }
    /// and it has not moved in the picture before the first step's poses are a step old
    EXPECT_FLOAT_EQ(later[0].y, 3.f);
    EXPECT_FLOAT_EQ(later[1].y, 3.f);
  }

  TEST_F(step_beside_frame_tests, a_body_is_shown_moving_evenly_whether_or_not_its_frame_began_a_step) {
    /// no gravity and a speed of its own: every frame of a quarter of a step shows it a
    ///  quarter of a step's way further, through frames that begin a step and frames that do not
    beside(true);
    scene s("Even");
    scene_object& obj = s.create_object("glider", glm::vec3(0.f, 5.f, 0.f));
    physics_body::settings settings;
    settings.body_type = physics_body::DYNAMIC;
    settings.gravity_factor = 0.f;
    settings.linear_damping = 0.f;
    physics_component& glider = s.add_component<physics_component>(&obj, settings);
    s.play();
    s.get_storage().physics->set_linear_velocity(glider.body, glm::vec3(3.f, 0.f, 0.f));

    const double dt = fixed_step() / 4.0;
    const float a_frame = 3.f * static_cast<float>(dt);
    tick(s, dt, 16);  /// past the first steps, where it is shown at its start
    float last = s.get_transform(&obj).local_position.x;
    EXPECT_GT(last, 0.f);
    for (int i = 0; i < 40; ++i) {
      tick(s, dt);
      const float now = s.get_transform(&obj).local_position.x;
      EXPECT_NEAR(now - last, a_frame, 1e-4f) << "frame " << i;
      last = now;
    }
    s.stop();
  }

  TEST_F(step_beside_frame_tests, the_simulation_is_the_same_with_the_key_on_and_off) {
    constexpr int kSteps = 180;
    auto run = [](const std::string& name, const bool on) -> std::pair<glm::mat4, glm::mat4> {
      beside(on);
      scene s(name);
      const stack made = make_stack(s);
      s.play();
      /// with the key on the last step's poses are taken a frame later
      tick(s, fixed_step(), kSteps);
      if (on) {
        tick(s, fixed_step() * 0.25);
      }
      EXPECT_EQ(s.fixed_steps_taken(), static_cast<uint64_t>(kSteps));
      const std::pair<glm::mat4, glm::mat4> poses = { made.lower_body->body->current_transform, made.upper_body->body->current_transform };
      s.stop();
      return poses;
    };

    const auto whole = run("SameWhole", false);
    const auto later = run("SameLater", true);
    EXPECT_LT(whole.second[3].y, 2.9f);  /// they fell and met
    EXPECT_TRUE(whole.first == later.first);
    EXPECT_TRUE(whole.second == later.second);
  }

  TEST_F(step_beside_frame_tests, a_step_tells_the_same_in_the_same_order_a_frame_later) {
    constexpr int kFrames = 150;
    auto run = [](const std::string& name, const bool on) -> ostd::vector<heard> {
      beside(on);
      scene s(name);
      const stack made = make_stack(s);
      s.keep_physics_notices(true);  /// every contact is heard
      ostd::vector<heard> log;
      listen(s, made, log);
      s.play();
      tick(s, fixed_step(), kFrames);
      s.stop();
      return log;
    };

    const ostd::vector<heard> whole = run("ToldWhole", false);
    const ostd::vector<heard> later = run("ToldLater", true);

    /// every step ended in its frame: a frame's step is told before its update
    ASSERT_GE(whole.size(), 4u);
    EXPECT_EQ(whole[0].at, heard::FIXED);
    EXPECT_EQ(whole[1].at, heard::UPDATE);
    /// left begun: the frame's update comes first, and the step is told at the next frame's start
    ASSERT_GE(later.size(), 4u);
    EXPECT_EQ(later[0].at, heard::UPDATE);
    EXPECT_EQ(later[1].at, heard::FIXED);
    EXPECT_EQ(later[1].steps_begun, 1u);  /// told of the first before the second is begun

    /// what each step told, and where the bodies were when it did, is the same
    ostd::vector<heard> whole_steps, later_steps;
    for (const heard& one : whole) {
      if (one.at == heard::FIXED) {
        whole_steps.push_back(one);
      }
    }
    for (const heard& one : later) {
      if (one.at == heard::FIXED) {
        later_steps.push_back(one);
      }
    }
    ASSERT_EQ(whole_steps.size(), static_cast<size_t>(kFrames));
    ASSERT_EQ(later_steps.size(), static_cast<size_t>(kFrames - 1));  /// the last was begun when the scene stopped
    size_t contacts = 0;
    for (size_t i = 0; i < later_steps.size(); ++i) {
      EXPECT_EQ(later_steps[i].steps_begun, whole_steps[i].steps_begun) << "step " << i;
      EXPECT_EQ(later_steps[i].contacts, whole_steps[i].contacts) << "step " << i;
      EXPECT_EQ(later_steps[i].upper_y, whole_steps[i].upper_y) << "step " << i;
      contacts += later_steps[i].contacts;
    }
    EXPECT_GT(contacts, 0u);  /// the crates met something
  }

  TEST_F(step_beside_frame_tests, a_step_left_begun_when_its_scene_stops_tells_nobody) {
    beside(true);
    scene s("StoppedBegun");
    const stack made = make_stack(s);
    ostd::vector<heard> log;
    listen(s, made, log);
    s.play();
    tick(s, fixed_step(), 3);
    ASSERT_TRUE(s.fixed_step_is_begun());
    const size_t told = log.size();

    s.stop();
    EXPECT_FALSE(s.fixed_step_is_begun());
    EXPECT_FALSE(s.get_storage().physics->step_is_begun());
    EXPECT_EQ(log.size(), told);
    EXPECT_TRUE(s.last_contact_events().empty());

    /// and it plays again from the start
    physics_component* upper = s.get_component<physics_component>(s.find_object("upper"));
    ASSERT_NE(upper, nullptr);
    s.play();
    tick(s, fixed_step());
    EXPECT_TRUE(s.fixed_step_is_begun());
    EXPECT_FLOAT_EQ(upper->body->get_current_position().y, 3.f);
    s.stop();
  }

  TEST_F(step_beside_frame_tests, a_step_left_begun_over_a_pause_is_told_when_the_scene_plays_on) {
    beside(true);
    scene s("PausedBegun");
    const stack made = make_stack(s);
    ostd::vector<heard> log;
    listen(s, made, log);
    s.play();
    tick(s, fixed_step(), 2);
    ASSERT_TRUE(s.fixed_step_is_begun());
    size_t fixed_told = 0;
    for (const heard& one : log) {
      fixed_told += one.at == heard::FIXED ? 1 : 0;
    }
    EXPECT_EQ(fixed_told, 1u);

    s.pause();
    tick(s, fixed_step(), 3);  /// held: nothing is told and nothing ended
    EXPECT_TRUE(s.fixed_step_is_begun());
    s.play();
    tick(s, fixed_step() * 0.25);
    EXPECT_FALSE(s.fixed_step_is_begun());
    fixed_told = 0;
    for (const heard& one : log) {
      fixed_told += one.at == heard::FIXED ? 1 : 0;
    }
    EXPECT_EQ(fixed_told, 2u);
    s.stop();
  }

  TEST_F(step_beside_frame_tests, the_key_turned_off_while_a_step_is_begun_ends_it_at_the_next_frame) {
    beside(true);
    scene s("TurnedOff");
    const stack made = make_stack(s);
    s.play();
    tick(s, fixed_step(), 2);
    ASSERT_TRUE(s.fixed_step_is_begun());

    beside(false);
    tick(s, fixed_step());
    EXPECT_FALSE(s.fixed_step_is_begun());
    EXPECT_EQ(s.fixed_steps_taken(), 3u);
    EXPECT_LT(made.upper_body->body->get_current_position().y, 3.f);
    s.stop();
  }

  TEST_F(step_beside_frame_tests, a_step_left_begun_is_done_when_it_is_waited_for) {
    beside(true);
    auto* physics = subsystem<physics_environment>::get();
    scene s("Waited");
    const stack made = make_stack(s);
    s.play();
    tick(s, fixed_step(), 2);
    ASSERT_TRUE(s.fixed_step_is_begun());

    physics->wait_for_step();
    EXPECT_FALSE(physics->step_is_running());
    /// done, and its poses still not taken: that is the frame's to do
    EXPECT_TRUE(s.get_storage().physics->step_is_begun());
    s.stop();
    EXPECT_FALSE(physics->step_is_running());
  }

  TEST_F(step_beside_frame_tests, whoever_reaches_the_backend_waits_for_the_step) {
    beside(true);
    auto* physics = subsystem<physics_environment>::get();
    scene s("Reaches");
    const stack made = make_stack(s);
    s.play();
    physics_world& world = *s.get_storage().physics;

    held_step held;
    held.hold();
    ASSERT_TRUE(physics->step_is_running());
    held.let_go_soon();
    const raycast_hit hit = world.cast_ray(glm::vec3(0.f, 10.f, 0.f), glm::vec3(0.f, -1.f, 0.f), 50.f);
    EXPECT_TRUE(held.done.load());
    EXPECT_FALSE(physics->step_is_running());
    EXPECT_TRUE(hit.hit);
    s.stop();
  }

  TEST_F(step_beside_frame_tests, how_many_are_awake_is_told_without_waiting_for_the_step) {
    beside(true);
    auto* physics = subsystem<physics_environment>::get();
    scene s("Awake");
    const stack made = make_stack(s);
    s.play();
    physics_world& world = *s.get_storage().physics;
    tick(s, fixed_step(), 2);
    ASSERT_TRUE(world.step_is_begun());
    physics->wait_for_step();

    {
      held_step held;
      held.hold();
      ASSERT_TRUE(physics->step_is_running());
      EXPECT_EQ(world.awake_body_count(), 2u);
      EXPECT_FALSE(held.done.load());
      EXPECT_TRUE(physics->step_is_running());
    }
    s.stop();
  }

  TEST_F(step_beside_frame_tests, a_scene_stopped_while_a_step_runs_waits_for_it) {
    beside(true);
    auto* physics = subsystem<physics_environment>::get();
    scene s("StoppedRunning");
    const stack made = make_stack(s);
    s.play();
    tick(s, fixed_step(), 2);
    ASSERT_TRUE(s.fixed_step_is_begun());
    physics->wait_for_step();

    held_step held;
    held.hold();
    held.let_go_soon();
    s.stop();
    EXPECT_TRUE(held.done.load());
    EXPECT_FALSE(s.fixed_step_is_begun());
    EXPECT_FALSE(physics->step_is_running());
  }

  TEST_F(step_beside_frame_tests, a_scene_let_go_while_a_step_runs_waits_for_it) {
    beside(true);
    auto* physics = subsystem<physics_environment>::get();
    held_step held;
    {
      scene s("LetGoRunning");
      const stack made = make_stack(s);
      s.play();
      tick(s, fixed_step(), 2);
      ASSERT_TRUE(s.fixed_step_is_begun());
      physics->wait_for_step();

      held.hold();
      held.let_go_soon();
    }
    EXPECT_TRUE(held.done.load());
    EXPECT_FALSE(physics->step_is_running());
  }

  TEST_F(step_beside_frame_tests, a_push_given_in_a_frame_acts_on_the_next_step_either_way) {
    constexpr int kSteps = 90;
    auto run = [](const std::string& name, const bool on) -> glm::mat4 {
      beside(on);
      scene s(name);
      const stack made = make_stack(s);
      s.play();
      physics_world& world = *s.get_storage().physics;
      for (int i = 0; i < kSteps; ++i) {
        tick(s, fixed_step());
        /// after the frame's step is begun, as a script's Update is
        if (i % 10 == 4) {
          world.add_impulse(made.upper_body->body, glm::vec3(0.4f, 1.5f, 0.f));
        }
      }
      if (on) {
        tick(s, fixed_step() * 0.25);
      }
      const glm::mat4 pose = made.upper_body->body->current_transform;
      s.stop();
      return pose;
    };

    const glm::mat4 whole = run("PushWhole", false);
    const glm::mat4 later = run("PushLater", true);
    EXPECT_GT(whole[3].x, 0.3f);  /// the pushes moved it
    EXPECT_TRUE(whole == later);
  }

}  // namespace other
