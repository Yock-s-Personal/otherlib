/**
 * \file tests/scripting/script_time_tests.cpp
 *
 * the scene's time read and set from C#, from Lua and from the command language, and the
 * three given the same
 **/
#include "physics/physics_environment.hpp"

#include "scripting/game_time.hpp"
#include "scripting/script_api_tests.hpp"

namespace other {

  class script_time_tests : public script_api_test {
   protected:
    static void tick(scene& s, const double dt, const int n = 1) {
      scope<asset_handler> assets = nullptr;
      for (int i = 0; i < n; ++i) {
        s.update(dt, assets);
      }
    }

    /// one thing of the scene's time, as each of the three says it
    struct three {
      std::string csharp;
      std::string lua;
      std::string program;
    };

    three read(const std::string_view probe_method, const std::string& lua_row, const std::string& program_row) {
      three said;
      said.csharp = text_of(static_cast<double>(csharp<float>("TimeProbe", probe_method)));
      const std::vector<std::string> from_lua = lua_tells(std::format("Other:Tell():Number(Other:Time():{}())", lua_row));
      said.lua = from_lua.size() == 1 ? from_lua[0] : std::format("{} things told", from_lua.size());
      const std::vector<std::string> from_program = program_tells(std::format("tell number time.{}()\n", program_row));
      said.program = from_program.size() == 1 ? from_program[0] : std::format("{} things told", from_program.size());
      return said;
    }

    void expect_all(const three& said, const double wanted, const std::string_view what) {
      EXPECT_EQ(said.csharp, text_of(wanted)) << what << " from C#";
      EXPECT_EQ(said.lua, text_of(wanted)) << what << " from Lua";
      EXPECT_EQ(said.program, text_of(wanted)) << what << " from a program";
    }
  };

  TEST_F(script_time_tests, the_three_languages_read_the_same_scale_step_and_clock) {
    bound_scene at;
    at.s.play();
    ASSERT_TRUE(at.s.set_time_scale(0.5));
    tick(at.s, 0.25, 3);

    expect_all(read("Scale", "Scale", "scale"), 0.5, "the scale");
    expect_all(read("FixedStep", "FixedStep", "fixed_step"), subsystem<physics_environment>::get()->get_fixed_step(), "the fixed step");
    expect_all(read("SceneTime", "SceneTime", "scene_time"), 0.375, "the scene's clock");
    /// with no driver there is no frame to have a length
    expect_all(read("Delta", "Delta", "delta"), 0.0, "the delta");
    expect_all(read("UnscaledDelta", "UnscaledDelta", "unscaled_delta"), 0.0, "the real delta");
    at.s.stop();
  }

  TEST_F(script_time_tests, a_scale_set_in_one_language_is_the_scale_in_the_others) {
    bound_scene at;
    at.s.play();

    EXPECT_FLOAT_EQ(csharp<float>("TimeProbe", "SetScale", 0.25f), 0.25f);
    EXPECT_DOUBLE_EQ(at.s.time_scale(), 0.25);
    expect_all(read("Scale", "Scale", "scale"), 0.25, "the scale C# set");

    EXPECT_TRUE(lua_error("Other:Time():SetScale(2)").empty());
    EXPECT_DOUBLE_EQ(at.s.time_scale(), 2.0);
    expect_all(read("Scale", "Scale", "scale"), 2.0, "the scale Lua set");

    ASSERT_TRUE(run_program("time set_scale 0.75\n").has_value()) << said;
    EXPECT_DOUBLE_EQ(at.s.time_scale(), 0.75);
    expect_all(read("Scale", "Scale", "scale"), 0.75, "the scale a program set");
    at.s.stop();
  }

  TEST_F(script_time_tests, a_scale_outside_its_range_is_refused_in_each_and_the_old_one_stays) {
    bound_scene at;
    at.s.play();
    ASSERT_TRUE(at.s.set_time_scale(0.5));

    EXPECT_FLOAT_EQ(csharp<float>("TimeProbe", "SetScale", -1.f), 0.5f);
    /// a row that gives nothing tells Lua whether it did what it was asked
    EXPECT_EQ(lua_tells("local done = Other:Time():SetScale(101)\nOther:Tell():Flag(done)"), std::vector<std::string>{ "false" });
    const opt<program_end> end = run_program("time set_scale 250.0\n");
    ASSERT_TRUE(end.has_value()) << said;
    EXPECT_DOUBLE_EQ(at.s.time_scale(), 0.5);
    at.s.stop();
  }

  TEST_F(script_time_tests, a_pause_set_in_one_language_is_read_in_the_others) {
    bound_scene at;
    at.s.play();

    const auto paused_in_all = [this](const bool wanted) {
      EXPECT_EQ(csharp<int32_t>("TimeProbe", "Paused"), wanted ? 1 : 0);
      EXPECT_EQ(lua_tells("Other:Tell():Flag(Other:Time():Paused())"), std::vector<std::string>{ wanted ? "true" : "false" });
      EXPECT_EQ(program_tells("tell flag time.paused()\n"), std::vector<std::string>{ wanted ? "true" : "false" });
    };

    paused_in_all(false);
    EXPECT_EQ(csharp<int32_t>("TimeProbe", "SetPaused", 1), 1);
    EXPECT_TRUE(at.s.time_paused());
    paused_in_all(true);

    EXPECT_TRUE(lua_error("Other:Time():SetPaused(false)").empty());
    EXPECT_FALSE(at.s.time_paused());
    paused_in_all(false);

    ASSERT_TRUE(run_program("time set_paused true\n").has_value()) << said;
    EXPECT_TRUE(at.s.time_paused());
    paused_in_all(true);
    at.s.stop();
  }

  TEST_F(script_time_tests, a_scene_that_is_not_playing_has_no_scale_to_set) {
    bound_scene at;
    EXPECT_FLOAT_EQ(csharp<float>("TimeProbe", "SetScale", 0.25f), 1.f);
    EXPECT_EQ(lua_tells("local done = Other:Time():SetScale(0.25)\nOther:Tell():Flag(done)"), std::vector<std::string>{ "false" });
    EXPECT_DOUBLE_EQ(at.s.time_scale(), 1.0);
    EXPECT_FALSE(game_time::set_paused(&at.s, true));
  }

  TEST_F(script_time_tests, with_no_scene_each_reads_a_scale_of_one_and_nothing_fails) {
    expect_all(read("Scale", "Scale", "scale"), 1.0, "the scale of no scene");
    expect_all(read("SceneTime", "SceneTime", "scene_time"), 0.0, "the clock of no scene");
    EXPECT_EQ(csharp<int32_t>("TimeProbe", "Paused"), 0);
  }

}  // namespace other
