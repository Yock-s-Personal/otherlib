/**
 * \file tests/scene/scene_time_tests.cpp
 *
 * a scene's own time: what it is told a frame took under its time scale, how many steps
 * physics takes, the scene's clock, a game's pause, and what Stop puts back
 **/
#include <cmath>

#include "physics/physics_environment.hpp"
#include "physics_world/physics_body.hpp"

#include "object/physics_component.hpp"
#include "scene/scene.hpp"

#include "other_test.hpp"

namespace other {

  class scene_time_tests : public other_test {
   protected:
    bool script_and_physics() const override { return true; }

    static void tick(scene& s, const double dt, const int n = 1) {
      scope<asset_handler> assets = nullptr;
      for (int i = 0; i < n; ++i) {
        s.update(dt, assets);
      }
    }

    static double fixed_step() {
      return subsystem<physics_environment>::get()->get_fixed_step();
    }

    static physics_component& faller(scene& s) {
      scene_object& made = s.create_object("faller", glm::vec3(0.f, 100.f, 0.f));
      physics_body::settings settings;
      settings.body_type = physics_body::DYNAMIC;
      return s.add_component<physics_component>(&made, settings);
    }

    static float height(const physics_component& body) {
      return body.body->get_current_position().y;
    }

    /// where a body is after so many steps of physics, each frame one step long
    float height_after_steps(const int steps) {
      scene control("Time Control");
      physics_component& body = faller(control);
      control.play();
      tick(control, fixed_step(), steps);
      const float at = height(body);
      control.stop();
      return at;
    }
  };

  TEST_F(scene_time_tests, a_scene_is_told_the_frame_by_its_scale) {
    scene s("Time Told");
    s.play();
    EXPECT_DOUBLE_EQ(s.time_scale(), 1.0);

    tick(s, 0.1);
    EXPECT_DOUBLE_EQ(s.last_delta(), 0.1);

    ASSERT_TRUE(s.set_time_scale(0.5));
    tick(s, 0.1);
    EXPECT_DOUBLE_EQ(s.last_delta(), 0.05);

    ASSERT_TRUE(s.set_time_scale(4.0));
    tick(s, 0.1);
    EXPECT_DOUBLE_EQ(s.last_delta(), 0.4);

    ASSERT_TRUE(s.set_time_scale(0.0));
    tick(s, 0.1);
    EXPECT_DOUBLE_EQ(s.last_delta(), 0.0);

    /// the clock is what it was told, added up
    EXPECT_NEAR(s.time_played(), 0.1 + 0.05 + 0.4, 1e-12);
    s.stop();
  }

  TEST_F(scene_time_tests, a_scale_outside_its_range_is_refused_and_the_old_one_stays) {
    scene s("Time Refused");
    s.play();
    ASSERT_TRUE(s.set_time_scale(2.0));
    EXPECT_FALSE(s.set_time_scale(-0.1));
    EXPECT_FALSE(s.set_time_scale(scene::kMaxTimeScale + 1.0));
    EXPECT_FALSE(s.set_time_scale(std::nan("")));
    EXPECT_DOUBLE_EQ(s.time_scale(), 2.0);
    EXPECT_TRUE(s.set_time_scale(scene::kMaxTimeScale));
    s.stop();
  }

  TEST_F(scene_time_tests, physics_takes_steps_of_the_same_size_and_fewer_or_more_of_them) {
    /// a second of real time in frames a step long: at a half the scene takes 30 steps
    ///  where it took 60, and at 2 it takes 120
    const int frames = 60;
    const struct {
      double scale;
      int steps;
    } cases[] = { { 1.0, 60 }, { 0.5, 30 }, { 2.0, 120 } };

    for (const auto& c : cases) {
      scene s("Time Steps");
      physics_component& body = faller(s);
      s.play();
      ASSERT_TRUE(s.set_time_scale(c.scale));
      tick(s, fixed_step(), frames);
      EXPECT_NEAR(height(body), height_after_steps(c.steps), 1e-3f) << "at a scale of " << c.scale;
      s.stop();
    }
  }

  TEST_F(scene_time_tests, a_quickened_scene_is_not_dropped_for_being_quick) {
    /// at 8 a frame a step long is 8 steps, more than the 5 a scene at 1 may take in one
    scene s("Time Quick");
    physics_component& body = faller(s);
    s.play();
    ASSERT_TRUE(s.set_time_scale(8.0));
    tick(s, fixed_step(), 10);
    EXPECT_NEAR(height(body), height_after_steps(80), 1e-3f);
    s.stop();
  }

  TEST_F(scene_time_tests, at_a_scale_of_nothing_physics_stands_and_goes_on_from_there) {
    scene s("Time Still");
    physics_component& body = faller(s);
    s.play();
    tick(s, fixed_step(), 20);
    s.end_fixed_step();  /// a frame's last step may be left begun: its pose is asked for now
    const float before = height(body);

    ASSERT_TRUE(s.set_time_scale(0.0));
    tick(s, fixed_step(), 30);
    EXPECT_FLOAT_EQ(height(body), before);

    ASSERT_TRUE(s.set_time_scale(1.0));
    tick(s, fixed_step(), 20);
    EXPECT_NEAR(height(body), height_after_steps(40), 1e-3f);
    s.stop();
  }

  TEST_F(scene_time_tests, a_pause_holds_time_and_gives_the_scale_back) {
    scene s("Time Paused");
    physics_component& body = faller(s);
    s.play();
    ASSERT_TRUE(s.set_time_scale(0.5));
    tick(s, fixed_step(), 20);
    s.end_fixed_step();  /// a frame's last step may be left begun: its pose is asked for now
    const float before = height(body);
    const double clock = s.time_played();

    s.set_time_paused(true);
    EXPECT_TRUE(s.time_paused());
    /// the scale is remembered under the pause, and what counts now is nothing
    EXPECT_DOUBLE_EQ(s.time_scale(), 0.5);
    EXPECT_DOUBLE_EQ(s.time_scale_now(), 0.0);
    tick(s, fixed_step(), 30);
    EXPECT_DOUBLE_EQ(s.last_delta(), 0.0);
    EXPECT_FLOAT_EQ(height(body), before);
    EXPECT_DOUBLE_EQ(s.time_played(), clock);
    /// it is still the game's own pause and not the editor's: the scene plays
    EXPECT_TRUE(s.is_playing());

    s.set_time_paused(false);
    EXPECT_DOUBLE_EQ(s.time_scale_now(), 0.5);
    tick(s, fixed_step());
    EXPECT_DOUBLE_EQ(s.last_delta(), fixed_step() * 0.5);
    s.stop();
  }

  TEST_F(scene_time_tests, stop_puts_the_scale_the_pause_and_the_clock_back) {
    scene s("Time Put Back");
    s.play();
    ASSERT_TRUE(s.set_time_scale(3.0));
    s.set_time_paused(true);
    tick(s, 0.1, 3);
    s.stop();
    EXPECT_DOUBLE_EQ(s.time_scale(), 1.0);
    EXPECT_FALSE(s.time_paused());
    EXPECT_DOUBLE_EQ(s.time_played(), 0.0);

    /// and it begins at 1 when it plays again
    s.play();
    tick(s, 0.1);
    EXPECT_DOUBLE_EQ(s.last_delta(), 0.1);
    EXPECT_DOUBLE_EQ(s.time_played(), 0.1);
    s.stop();
  }

  TEST_F(scene_time_tests, the_editors_pause_keeps_the_scale_for_when_it_goes_on) {
    scene s("Time Editor Pause");
    s.play();
    ASSERT_TRUE(s.set_time_scale(0.25));
    tick(s, 0.1);
    s.pause();
    /// nothing is told while the editor has it paused
    tick(s, 0.1);
    EXPECT_NEAR(s.time_played(), 0.025, 1e-12);
    s.play();
    EXPECT_DOUBLE_EQ(s.time_scale(), 0.25);
    tick(s, 0.1);
    EXPECT_NEAR(s.time_played(), 0.05, 1e-12);
    s.stop();
  }

  TEST_F(scene_time_tests, a_scene_begun_after_a_slowed_one_is_not_slowed) {
    scene first("Time First");
    first.play();
    ASSERT_TRUE(first.set_time_scale(0.1));

    scene second("Time Second");
    second.play();
    EXPECT_DOUBLE_EQ(second.time_scale(), 1.0);
    first.stop();
    second.stop();
  }

}  // namespace other
