/**
 * \file tests/core/engine_stats_tests.cpp
 *
 * the numbers the engine keeps of its own work: a time and a count are the average
 * frame's, a value stands as it was set, and a scene that is stepped is timed and counted
 **/
#include <chrono>
#include <thread>

#include "core/engine_stats.hpp"

#include "physics/physics_environment.hpp"
#include "script/scripting_environment.hpp"

#include "object/physics_component.hpp"
#include "scene/scene.hpp"

#include "scripting/dotnet_bindings/driver_bindings.hpp"

#include "asset/asset_handler.hpp"
#include "other_test.hpp"

namespace other {

  class engine_stats_tests : public other_test {
   protected:
    bool script_and_physics() const override { return true; }

    void SetUp() override {
      other_test::SetUp();
      engine_stats::get().reset();
    }

    void TearDown() override {
      engine_stats::get().reset();
      other_test::TearDown();
    }

    static void frames(const uint32_t count) {
      for (uint32_t i = 0; i < count; ++i) {
        engine_stats::get().end_frame();
      }
    }
  };

  TEST_F(engine_stats_tests, a_name_is_one_number_and_keeps_its_place) {
    engine_stats& stats = engine_stats::get();
    const engine_stats::stat_id first = stats.find_or_add("test.one-number", engine_stats::kind::COUNT);
    ASSERT_NE(first, engine_stats::kNone);
    EXPECT_EQ(stats.find_or_add("test.one-number", engine_stats::kind::COUNT), first);
    EXPECT_EQ(stats.find("test.one-number"), first);
    EXPECT_EQ(stats.name_at(first), "test.one-number");
    EXPECT_EQ(stats.kind_at(first), engine_stats::kind::COUNT);

    EXPECT_EQ(stats.find("test.no-such-number"), engine_stats::kNone);
    EXPECT_EQ(stats.shown("test.no-such-number"), 0.0);
    EXPECT_TRUE(stats.name_at(engine_stats::kNone).empty());
  }

  TEST_F(engine_stats_tests, a_time_is_the_average_frames_in_milliseconds) {
    engine_stats& stats = engine_stats::get();
    const engine_stats::stat_id id = stats.find_or_add("test.time", engine_stats::kind::TIME);
    for (uint32_t i = 0; i < 4; ++i) {
      stats.add_seconds(id, 0.002);
      stats.add_seconds(id, 0.001);
      stats.end_frame();
    }
    /// nothing is shown before the frames are summed up
    EXPECT_EQ(stats.shown(id), 0.0);

    const uint64_t before = stats.revision();
    stats.summarize();
    EXPECT_NEAR(stats.shown(id), 3.0, 1e-6);
    EXPECT_NE(stats.revision(), before);

    /// and the adding begins again: frames with none of it show none
    frames(3);
    stats.summarize();
    EXPECT_EQ(stats.shown(id), 0.0);
  }

  TEST_F(engine_stats_tests, a_count_is_the_average_frames) {
    engine_stats& stats = engine_stats::get();
    const engine_stats::stat_id id = stats.find_or_add("test.count", engine_stats::kind::COUNT);
    stats.add_count(id, 10);
    stats.end_frame();
    stats.add_count(id, 20);
    stats.add_count(id);
    stats.end_frame();
    stats.summarize();
    EXPECT_NEAR(stats.shown(id), 15.5, 1e-9);

    /// a summary of no frames shows nothing, and divides by nothing
    stats.add_count(id, 5);
    stats.summarize();
    EXPECT_EQ(stats.shown(id), 0.0);
  }

  TEST_F(engine_stats_tests, a_value_stands_as_it_was_set) {
    engine_stats& stats = engine_stats::get();
    const engine_stats::stat_id id = stats.find_or_add("test.value", engine_stats::kind::VALUE);
    stats.set_value(id, 42.0);
    EXPECT_EQ(stats.shown(id), 42.0);
    frames(5);
    stats.summarize();
    EXPECT_EQ(stats.shown(id), 42.0);

    /// one that is not there takes nothing
    stats.set_value(engine_stats::kNone, 1.0);
    stats.add_count(engine_stats::kNone, 1);
    stats.add_seconds(engine_stats::kNone, 1.0);
  }

  TEST_F(engine_stats_tests, a_timer_adds_what_passed_under_its_name) {
    engine_stats& stats = engine_stats::get();
    for (uint32_t i = 0; i < 2; ++i) {
      {
        OTHER_STAT_TIME("test.timed-block");
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
      }
      OTHER_STAT_COUNT("test.counted-block", 3);
      stats.end_frame();
    }
    stats.summarize();
    EXPECT_GE(stats.shown("test.timed-block"), 4.0);
    EXPECT_LT(stats.shown("test.timed-block"), 200.0);
    EXPECT_NEAR(stats.shown("test.counted-block"), 3.0, 1e-9);
    EXPECT_EQ(stats.kind_at(stats.find("test.timed-block")), engine_stats::kind::TIME);
    EXPECT_EQ(stats.kind_at(stats.find("test.counted-block")), engine_stats::kind::COUNT);
  }

  TEST_F(engine_stats_tests, a_scene_that_is_stepped_is_timed_and_its_steps_counted) {
    engine_stats& stats = engine_stats::get();
    scene s("Stepped");
    scene_object& faller = s.create_object("faller", glm::vec3(0.f, 100.f, 0.f));
    physics_body::settings settings;
    settings.body_type = physics_body::DYNAMIC;
    s.add_component<physics_component>(&faller, settings);
    s.play();

    scope<asset_handler> assets = nullptr;
    const double step = subsystem<physics_environment>::get()->get_fixed_step();
    constexpr uint32_t kFrames = 20;
    for (uint32_t i = 0; i < kFrames; ++i) {
      s.update(step, assets);
      s.late_update(step);
      s.render_update(step);
      stats.end_frame();
    }
    stats.summarize();

    /// a frame as long as a step takes one step, give or take what the adding of doubles leaves
    EXPECT_NEAR(stats.shown("physics.steps"), 1.0, 0.11);
    EXPECT_GT(stats.shown("scene.physics"), 0.0);
    EXPECT_NE(stats.find("scene.animation"), engine_stats::kNone);
    ASSERT_NE(s.physics(), nullptr);
    EXPECT_GE(s.physics()->body_count(), 1u);
    s.stop();
  }

  TEST_F(engine_stats_tests, a_script_is_handed_the_table_by_place_and_by_name) {
    engine_stats& stats = engine_stats::get();
    const engine_stats::stat_id id = stats.find_or_add("test.handed", engine_stats::kind::VALUE);
    stats.set_value(id, 7.5);

    const int32_t place = bindings::native_engine_stats_find("test.handed");
    ASSERT_EQ(place, static_cast<int32_t>(id));
    EXPECT_STREQ(bindings::native_engine_stats_name(place), "test.handed");
    EXPECT_EQ(bindings::native_engine_stats_kind(place), static_cast<int32_t>(engine_stats::kind::VALUE));
    EXPECT_EQ(bindings::native_engine_stats_value(place), 7.5);
    EXPECT_EQ(bindings::native_engine_stats_count(), static_cast<int32_t>(stats.size()));
    EXPECT_EQ(bindings::native_engine_stats_revision(), stats.revision());

    EXPECT_EQ(bindings::native_engine_stats_find("test.not-handed"), -1);
    EXPECT_EQ(bindings::native_engine_stats_find(nullptr), -1);
    EXPECT_STREQ(bindings::native_engine_stats_name(-1), "");
    EXPECT_STREQ(bindings::native_engine_stats_name(100000), "");
    EXPECT_EQ(bindings::native_engine_stats_value(-1), 0.0);
  }

}  // namespace other
