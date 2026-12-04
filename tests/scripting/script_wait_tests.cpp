/**
 * \file tests/scripting/script_wait_tests.cpp
 *
 * waiting from C#, from Lua and from the command language, on a clock the test moves: a
 * call after some seconds and every so often, a coroutine, an await, a wait for a load,
 * and the end of a play
 **/
#include <chrono>
#include <thread>

#include "object/script_component.hpp"
#include "scene/asset_hold_tests.hpp"

#include "scripting/script_assets.hpp"
#include "scripting/script_waits.hpp"
#include "vm/callable_program.hpp"
#include "vm/command_files/callable_blocks.hpp"

#include "script_api_tests.hpp"

namespace other {

  class script_wait_tests : public script_api_test {
   protected:
    using told = std::vector<std::string>;

    void SetUp() override {
      script_api_test::SetUp();
      script_waits::clear();
      csharp<int32_t>("WaitProbe", "Reset");
      /// the first frame: C# takes the thread it is called on as the main one
      pass(0.0);
    }

    void TearDown() override {
      program.reset();
      script_waits::end_play();
      script_waits::clear();
      csharp<int32_t>("WaitProbe", "Reset");
      script_api_test::TearDown();
    }

    /// a frame in which that much of the scene's time passed, and of the real one
    void pass(const double scene_seconds, const opt<double> real_seconds = std::nullopt, const bool playing = true) {
      script_api::told().clear();
      script_waits::pump(scene_seconds, real_seconds.value_or(scene_seconds), playing);
    }

    static const told& heard() { return script_api::told(); }

    /// a program whose functions the timers call, loaded for as long as the test
    struct timing_program {
      other_command_device device;
      callable_program callable;

      explicit timing_program(const std::span<const uint8_t> bytes) {
        vm::initialize_device(&device);
        fill(*device.bus);
        vm::load_program_from_bytes(&device, bytes);
        for (size_t step = 0; step < 4096 && !vm::has_flag(&device, other_command_device::STOPPED); ++step) {
          vm::step(&device);
        }
        callable.attach(&device, obin_callables::decode(obin_callable_bytes(bytes)).value_or(ostd::vector<callable_block>{}), nullptr);
        script_waits::call_program_functions_with([this](const std::string_view name) -> bool {
          return callable.call_all(callable_kind::FUNCTION, name) != 0;
        });
      }
      ~timing_program() {
        script_waits::call_program_functions_with({});
        callable.clear();
        vm::shutdown_device(&device);
      }
      timing_program(const timing_program&) = delete;
      timing_program& operator=(const timing_program&) = delete;
    };

    /// builds the text, runs what is outside its functions and keeps it loaded
    void run_timers(const std::string_view text) {
      said.clear();
      diagnostic_engine diag;
      script_api::telling_sink sink{ said };
      const scoped_diagnostic_sink sink_scope(&diag, "telling-sink", &sink);
      ocmd_toolchain toolchain;
      opt<command_file> file = toolchain.parse_command_source("timers.ocmd", text, &diag);
      ASSERT_TRUE(file.has_value()) << said;
      const command_unit unit = { .name = "timers.ocmd", .file = std::move(*file) };
      ostd::vector<command_hook_record> hooks;
      const ostd::vector<oasm_source> sources = toolchain.lower_command_units(bus(), std::span{ &unit, 1 }, &diag, { .has_entry_unit = true }, &hooks);
      ASSERT_FALSE(sources.empty()) << said;
      ostd::vector<callable_request> requests;
      for (const command_function& function : unit.file.functions) {
        requests.push_back({ .kind = callable_kind::FUNCTION, .key = function.name, .block = std::format("f_{}", function.name) });
      }
      const obin_build_result built = toolchain.build_obin(bus(), sources, &diag, { .callables = std::move(requests) });
      ASSERT_TRUE(built.success) << said;
      program.emplace(built.bytes);
    }

    /// an object with the probe's behaviour, played
    struct walker_scene : bound_scene {
      walker_scene() {
        scene_object& walker = s.create_object("Walker");
        script_component* scripts = s.get_component<script_component>(s.find_object(walker.id));
        scripts->add_behavior("WaitWalker");
        s.play();
      }
      ~walker_scene() {
        if (s.is_playing()) {
          s.stop();
        }
      }
    };

    int32_t probe(const std::string_view method) { return csharp<int32_t>("WaitProbe", method); }
    int32_t count(const int32_t slot) { return csharp<int32_t>("WaitProbe", "Count", slot); }
    int32_t begin(const int32_t slot, const float seconds, const bool repeats = false, const bool unscaled = false) {
      return csharp<int32_t>("WaitProbe", "Begin", slot, seconds, int32_t{ repeats ? 1 : 0 }, int32_t{ unscaled ? 1 : 0 });
    }

    opt<timing_program> program;
  };

  TEST_F(script_wait_tests, a_call_after_and_a_call_every_are_made_when_due_in_each_language) {
    ASSERT_EQ(lua_error("local T = Other:Tell()\n"
                        "Other:After(1, function() T:Text('lua once') end)\n"
                        "Other:Every(0.5, function() T:Text('lua again') end)\n"
                        "local never = Other:After(1, function() T:Text('lua never') end)\n"
                        "T:Flag(Other:Cancel(never))\nT:Flag(Other:Cancel(never))\n"),
              "");
    EXPECT_EQ(heard(), (told{ "true", "false" }));
    run_timers(
      "fn once() {\n  tell text \"program once\"\n}\n"
      "fn again() {\n  tell text \"program again\"\n}\n"
      "fn never() {\n  tell text \"program never\"\n}\n"
      "timer after 1.0 once\n"
      "let repeating = timer.every(0.5, again)\n"
      "let gone = timer.after(1.0, never)\n"
      "tell flag timer.cancel(gone)\n"
      "tell flag timer.cancel(gone)\n");
    ASSERT_TRUE(program.has_value());
    EXPECT_EQ(begin(1, 1.f), 1);
    EXPECT_EQ(begin(2, 0.5f, true), 1);
    EXPECT_EQ(begin(3, 1.f), 1);
    EXPECT_EQ(csharp<int32_t>("WaitProbe", "Cancel", int32_t{ 3 }), 0);

    pass(0.25);
    EXPECT_EQ(heard(), told{}) << "nothing is due a quarter of a second in";
    EXPECT_EQ(probe("Order"), 0);

    pass(0.25);
    EXPECT_EQ(heard(), (told{ "lua again", "program again" }));
    EXPECT_EQ(probe("Order"), 2);

    pass(0.5);
    EXPECT_EQ(heard(), (told{ "lua once", "lua again", "program once", "program again" }));
    EXPECT_EQ(probe("Order"), 212);
    EXPECT_EQ(csharp<int32_t>("WaitProbe", "Active", int32_t{ 1 }), 0) << "one that was called once is over";
    EXPECT_EQ(csharp<int32_t>("WaitProbe", "Active", int32_t{ 2 }), 1);

    /// a frame longer than the wait calls it once
    pass(2.0);
    EXPECT_EQ(heard(), (told{ "lua again", "program again" }));
    EXPECT_EQ(count(2), 3);
    EXPECT_EQ(count(3), 0);
  }

  TEST_F(script_wait_tests, what_is_due_in_one_frame_is_called_the_longest_overdue_first) {
    ASSERT_EQ(lua_error("local T = Other:Tell()\n"
                        "Other:After(2, function() T:Text('lua late') end)\n"
                        "Other:After(1, function() T:Text('lua early') end)\n"),
              "");
    run_timers(
      "fn late() {\n  tell text \"program late\"\n}\n"
      "fn early() {\n  tell text \"program early\"\n}\n"
      "timer after 2.0 late\ntimer after 1.0 early\n");
    ASSERT_TRUE(program.has_value());
    begin(1, 2.f);
    begin(2, 1.f);

    pass(2.5);
    EXPECT_EQ(heard(), (told{ "lua early", "program early", "lua late", "program late" }));
    EXPECT_EQ(probe("Order"), 21);
  }

  TEST_F(script_wait_tests, a_scale_of_zero_holds_a_wait_and_an_unscaled_one_runs_through_it) {
    ASSERT_EQ(lua_error("local T = Other:Tell()\n"
                        "Other:After(1, function() T:Text('lua scaled') end)\n"
                        "Other:AfterUnscaled(1, function() T:Text('lua real') end)\n"),
              "");
    run_timers(
      "fn scaled() {\n  tell text \"program scaled\"\n}\n"
      "fn real() {\n  tell text \"program real\"\n}\n"
      "timer after 1.0 scaled\ntimer after_unscaled 1.0 real\n");
    ASSERT_TRUE(program.has_value());
    begin(1, 1.f);
    begin(2, 1.f, false, true);

    /// two seconds pass and the scene is told that none did
    pass(0.0, 2.0);
    EXPECT_EQ(heard(), (told{ "lua real", "program real" }));
    EXPECT_EQ(count(1), 0);
    EXPECT_EQ(count(2), 1);

    pass(1.0, 1.0);
    EXPECT_EQ(heard(), (told{ "lua scaled", "program scaled" }));
    EXPECT_EQ(count(1), 1);
  }

  TEST_F(script_wait_tests, a_timer_takes_seconds_that_are_no_less_than_none_and_a_function_by_its_bare_name) {
    EXPECT_NE(lua_error("Other:After(-1, function() end)").find("no time to wait"), std::string::npos);
    EXPECT_NE(lua_error("Other:After(1, 'name')").find("a function to call"), std::string::npos);
    EXPECT_EQ(begin(1, -1.f), 0);

    const opt<program_end> negative = run_program("fn f() {\n}\nlet begun = timer.after(-1.0, f)\n");
    ASSERT_TRUE(negative.has_value()) << said;
    EXPECT_EQ(negative->flag, static_cast<uint64_t>(VM_BAD_ARGUMENT));

    EXPECT_TRUE(refused("timer after 1.0 nothing_by_this_name\n", "bare name of a function"));
    EXPECT_TRUE(refused("fn f() {\n}\ntimer after 1.0 \"f\"\n", "bare name of a function"));
    EXPECT_TRUE(refused("fn takes(a) {\n}\ntimer after 1.0 takes\n", "with nothing"));
    EXPECT_EQ(script_waits::waiting(), 0u);
  }

  TEST_F(script_wait_tests, a_lua_coroutine_goes_on_after_each_wait_and_a_wait_outside_one_says_so) {
    ASSERT_EQ(lua_error("local T = Other:Tell()\n"
                        "Other:Start(function(name)\n"
                        "  T:Text(name .. ' began')\n"
                        "  Other:Wait(1)\n"
                        "  T:Text(name .. ' waited')\n"
                        "  Other:NextFrame()\n"
                        "  T:Text(name .. ' next')\n"
                        "  Other:WaitUnscaled(1)\n"
                        "  T:Text(name .. ' real')\n"
                        "end, 'lua')\n"),
              "");
    EXPECT_EQ(heard(), (told{ "lua began" }));

    pass(0.5);
    EXPECT_EQ(heard(), told{});
    pass(0.5);
    EXPECT_EQ(heard(), (told{ "lua waited" }));
    pass(0.0);
    EXPECT_EQ(heard(), (told{ "lua next" }));
    pass(5.0, 0.5);
    EXPECT_EQ(heard(), told{});
    pass(0.0, 0.5);
    EXPECT_EQ(heard(), (told{ "lua real" }));
    EXPECT_EQ(script_waits::waiting(), 0u);

    for (const std::string_view call : { "Other:Wait(1)", "Other:WaitUnscaled(1)", "Other:NextFrame()", "Other:WaitFor(1)" }) {
      EXPECT_NE(lua_error(std::string{ call }).find("outside a coroutine"), std::string::npos) << call;
    }
  }

  TEST_F(script_wait_tests, a_lua_function_registered_for_each_frame_is_called_while_a_scene_plays) {
    ASSERT_EQ(lua_error("local T = Other:Tell()\n"
                        "each_frame = Other:OnUpdate(function(dt) T:Number(dt) end)\n"
                        "Other:OnUpdate(function(dt) T:Text('second') end)\n"),
              "");
    pass(0.25, 0.3);
    EXPECT_EQ(heard(), (told{ text_of(0.25), "second" }));
    pass(0.25, 0.3, false);
    EXPECT_EQ(heard(), told{}) << "no scene plays";
    ASSERT_EQ(lua_error("Other:Tell():Flag(Other:Cancel(each_frame))"), "");
    pass(0.5);
    EXPECT_EQ(heard(), (told{ "second" }));
  }

  TEST_F(script_wait_tests, a_csharp_coroutine_is_stepped_a_frame_at_a_time_and_stops_with_its_behaviour) {
    walker_scene at;
    ASSERT_EQ(probe("StartSteps"), 1) << "it runs as far as its first yield as it is begun";

    pass(0.1);
    EXPECT_EQ(probe("Step"), 2);
    pass(0.5);
    EXPECT_EQ(probe("Step"), 2);
    pass(0.5);
    EXPECT_EQ(probe("Step"), 4) << "a routine it yields is run inside it";
    pass(0.1);
    EXPECT_EQ(probe("Step"), 5);
    pass(5.0, 0.5);
    EXPECT_EQ(probe("Step"), 5) << "an unscaled wait counts the real time";
    pass(0.0, 0.5);
    EXPECT_EQ(probe("Step"), 6);
    EXPECT_EQ(probe("Running"), 0);

    /// begun again, and its behaviour switched off: the routine and the behaviour's own timer end
    ASSERT_EQ(probe("StartSteps"), 1);
    pass(0.1);
    EXPECT_EQ(probe("Step"), 2);
    EXPECT_EQ(probe("Disable"), 0);
    EXPECT_EQ(probe("Running"), 0);
    const int32_t ticks = count(7);
    EXPECT_GT(ticks, 0);
    pass(2.0);
    pass(2.0);
    EXPECT_EQ(probe("Step"), 2);
    EXPECT_EQ(count(7), ticks) << "the behaviour's timers went with it";
  }

  TEST_F(script_wait_tests, an_await_goes_on_on_the_main_thread_and_a_post_from_a_thread_is_run_at_the_frame) {
    csharp<void>("WaitProbe", "AwaitDelay", 1.f);
    csharp<void>("WaitProbe", "AwaitNextFrame");
    EXPECT_EQ(probe("Awaited"), 0);
    pass(0.5);
    EXPECT_EQ(probe("Awaited"), 1) << "the next frame";
    pass(0.5);
    EXPECT_EQ(probe("Awaited"), 2);
    EXPECT_EQ(probe("AwaitedOnMain"), 2);

    EXPECT_EQ(probe("PostFromThread"), 0) << "the post waits for the frame";
    pass(0.0);
    EXPECT_EQ(probe("Posted"), 1);

    /// work on another thread, and the rest of the method back on this one
    csharp<void>("WaitProbe", "AwaitWork");
    for (int tries = 0; tries < 500 && probe("Back") == 0; ++tries) {
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
      pass(0.0);
    }
    EXPECT_EQ(probe("WorkedOffMain"), 1);
    EXPECT_EQ(probe("Back"), 1);
  }

  TEST_F(script_wait_tests, a_wait_for_a_load_goes_on_once_the_asset_is_loaded) {
    asset_rig rig;
    rig.clip("walk");
    detail::set_assets_for_bindings(rig.handler.get());
    {
      walker_scene at;
      ASSERT_EQ(lua_error("local T, a = Other:Tell(), Other:Assets()\n"
                          "Other:Start(function()\n"
                          "  local held = a:Load('heldassets://walk.oanim', Other.Enums.AssetKind.ANIMATION)\n"
                          "  T:Flag(a:Loaded(held))\n"
                          "  T:Flag(Other:WaitFor(held))\n"
                          "  a:Release(held)\n"
                          "end)\n"),
                "");
      EXPECT_EQ(heard(), (told{ "false" }));
      ASSERT_EQ(probe("WaitForWalk"), 1);

      pass(0.1);
      EXPECT_EQ(heard(), told{});
      EXPECT_EQ(probe("LoadedInRoutine"), 0);
      EXPECT_EQ(probe("LoadedInAwait"), 0);

      const natural_t walk = rig.handler->get_asset_id_from_path(rig.folder / "walk.oanim");
      ASSERT_NE(walk, 0u);
      ASSERT_TRUE(rig.loaded(walk));
      pass(0.1);
      EXPECT_EQ(heard(), (told{ "true" }));
      EXPECT_EQ(probe("LoadedInRoutine"), 1);
      EXPECT_EQ(probe("LoadedInAwait"), 1);
      csharp<int32_t>("WaitProbe", "Reset");
    }
    detail::set_assets_for_bindings(nullptr);
  }

  TEST_F(script_wait_tests, the_end_of_a_play_takes_every_wait_the_play_began_and_no_other) {
    walker_scene at;
    /// before the play: these are not the play's
    pass(0.0, std::nullopt, false);
    ASSERT_EQ(lua_error("local T = Other:Tell()\nOther:After(1, function() T:Text('lua kept') end)\n"), "");
    begin(1, 1.f);

    script_waits::begin_play();
    ASSERT_EQ(lua_error("local T = Other:Tell()\n"
                        "Other:After(1, function() T:Text('lua timer') end)\n"
                        "Other:Every(1, function() T:Text('lua every') end)\n"
                        "Other:OnUpdate(function() T:Text('lua frame') end)\n"
                        "Other:Start(function()\n  Other:Wait(1)\n  T:Text('lua coroutine')\nend)\n"),
              "");
    run_timers("fn called() {\n  tell text \"program timer\"\n}\ntimer after 1.0 called\ntimer every 1.0 called\n");
    ASSERT_TRUE(program.has_value());
    begin(2, 1.f);
    begin(3, 1.f, true);
    ASSERT_EQ(probe("StartSteps"), 1);
    csharp<void>("WaitProbe", "AwaitDelay", 1.f);
    EXPECT_GT(script_waits::waiting(), 1u);

    script_waits::end_play();
    EXPECT_EQ(script_waits::waiting(), 1u);
    EXPECT_EQ(probe("Waiting"), 1);

    pass(5.0, 5.0, false);
    EXPECT_EQ(heard(), (told{ "lua kept" }));
    EXPECT_EQ(count(1), 1);
    EXPECT_EQ(count(2) + count(3) + count(7), 0);
    EXPECT_EQ(probe("Step"), 1);
    EXPECT_EQ(probe("Awaited"), 0);
  }

  TEST_F(script_wait_tests, an_assembly_that_is_unloaded_takes_what_waited_in_it) {
    walker_scene at;
    begin(1, 1.f);
    begin(2, 1.f, true);
    ASSERT_EQ(probe("StartSteps"), 1);
    csharp<void>("WaitProbe", "AwaitDelay", 1.f);
    EXPECT_EQ(probe("PostFromThread"), 0);
    EXPECT_GT(probe("Waiting"), 3);

    /// what Timers does when it is told the probe's assembly goes
    EXPECT_EQ(probe("DropOwn"), 0);
    pass(2.0);
    pass(2.0);
    EXPECT_EQ(count(1) + count(2) + count(7), 0);
    EXPECT_EQ(probe("Step"), 1);
    EXPECT_EQ(probe("Awaited"), 0);
    EXPECT_EQ(probe("Posted"), 0);
  }

  TEST_F(script_wait_tests, a_lua_state_that_is_closed_takes_its_waits_with_it) {
    ASSERT_EQ(lua_error("Other:After(1, function() Other:Tell():Text('lua timer') end)\n"
                        "Other:OnUpdate(function() Other:Tell():Text('lua frame') end)\n"
                        "Other:Start(function()\n  Other:Wait(1)\n  Other:Tell():Text('lua coroutine')\nend)\n"),
              "");
    EXPECT_EQ(script_waits::waiting(), 3u);
    ASSERT_TRUE(project->open()) << project->error();
    EXPECT_EQ(script_waits::waiting(), 0u);
    pass(5.0);
    EXPECT_EQ(heard(), told{});
  }

}  // namespace other
