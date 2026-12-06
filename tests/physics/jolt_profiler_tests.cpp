/**
 * \file tests/physics/jolt_profiler_tests.cpp
 *
 * jolt's own profiler behind physics.jolt-profiler: with the key set a step's sections are
 * among the engine's numbers by name, in time and in how many; without it none is added
 * and no chart can be asked for
 **/
#include <string>
#include <string_view>

#include "core/config_table.hpp"
#include "core/engine_stats.hpp"

#include "physics/physics_environment.hpp"
#include "physics_world/physics_body.hpp"
#include "physics_world/physics_shape.hpp"

#include "object/physics_component.hpp"
#include "scene/scene.hpp"

#include "asset/asset_handler.hpp"
#include "other_test.hpp"

namespace other {

  class jolt_profiler_tests : public other_test {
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

    /// the backend made again from that configuration, as an engine started with it has it
    static void start_physics_with(const std::string_view text) {
      physics_environment* physics = subsystem<physics_environment>::get();
      physics->unload_backend();
      physics->load_backend(config_table::load_from_source(text));
    }

    /// a crate that falls onto a slab, for that many frames of one step each
    static void step_a_scene(const uint32_t frames) {
      scene s("JoltProfiler");
      physics_body::settings ground;
      ground.body_type = physics_body::STATIC;
      ground.shape.half_extents = { 10.f, 0.5f, 10.f };
      scene_object& floor = s.create_object("floor", glm::vec3(0.f, 0.f, 0.f));
      s.add_component<physics_component>(&floor, ground);

      physics_body::settings falling;
      falling.body_type = physics_body::DYNAMIC;
      scene_object& crate = s.create_object("crate", glm::vec3(0.f, 2.f, 0.f));
      s.add_component<physics_component>(&crate, falling);
      s.play();

      scope<asset_handler> assets = nullptr;
      const double step = subsystem<physics_environment>::get()->get_fixed_step();
      for (uint32_t i = 0; i < frames; ++i) {
        s.update(step, assets);
        engine_stats::get().end_frame();
      }
      s.stop();
    }

    struct jolt_numbers {
      size_t timed = 0;
      double milliseconds = 0.0;
      double calls = 0.0;
      bool has_the_step = false;
    };

    /// what the table has of jolt's sections now
    static jolt_numbers read_jolt() {
      const engine_stats& stats = engine_stats::get();
      jolt_numbers out;
      for (engine_stats::stat_id i = 0; i < stats.size(); ++i) {
        const std::string_view name = stats.name_at(i);
        if (name.starts_with("jolt.") && stats.shown(i) > 0.0) {
          EXPECT_EQ(stats.kind_at(i), engine_stats::kind::TIME) << name;
          ++out.timed;
          out.milliseconds += stats.shown(i);
          out.has_the_step |= name.find("PhysicsSystem::Update") != std::string_view::npos;
          /// a section that took time ended at least once, and its count has its name
          const std::string counted = std::string{ "jolt-calls." } + std::string{ name.substr(5) };
          EXPECT_GT(stats.shown(counted), 0.0) << counted;
        }
        if (name.starts_with("jolt-calls.")) {
          out.calls += stats.shown(i);
        }
      }
      return out;
    }
  };

  TEST_F(jolt_profiler_tests, with_the_key_set_a_steps_sections_are_among_the_numbers) {
    start_physics_with("[physics]\njolt-profiler = true\n");
    engine_stats& stats = engine_stats::get();
    EXPECT_EQ(stats.shown("physics.jolt-profiler"), 1.0);

    step_a_scene(30);
    stats.summarize();

    const jolt_numbers jolt = read_jolt();
    EXPECT_GT(jolt.timed, 3u);
    EXPECT_GT(jolt.milliseconds, 0.0);
    /// a frame was a step, and a step is one call of jolt's update at the least
    EXPECT_GE(jolt.calls, 1.0);
    EXPECT_TRUE(jolt.has_the_step);
    /// its chart can be asked for. it is written after the next step, and none follows here
    EXPECT_TRUE(subsystem<physics_environment>::get()->api()->write_profile_chart());
  }

  TEST_F(jolt_profiler_tests, the_sections_are_taken_again_each_time_physics_starts_with_the_key) {
    for (uint32_t i = 0; i < 2; ++i) {
      start_physics_with("[physics]\njolt-profiler = true\n");
      engine_stats::get().reset();
      step_a_scene(10);
      engine_stats::get().summarize();
      EXPECT_GT(read_jolt().timed, 3u) << "start " << i;
    }
  }

  TEST_F(jolt_profiler_tests, without_the_key_no_section_is_added_and_no_chart_is_written) {
    start_physics_with("[physics]\nbackend = \"jolt\"\n");
    engine_stats& stats = engine_stats::get();
    EXPECT_EQ(stats.shown("physics.jolt-profiler"), 0.0);

    step_a_scene(30);
    stats.summarize();

    const jolt_numbers jolt = read_jolt();
    EXPECT_EQ(jolt.timed, 0u);
    EXPECT_EQ(jolt.calls, 0.0);
    EXPECT_FALSE(subsystem<physics_environment>::get()->api()->write_profile_chart());
  }

}  // namespace other
