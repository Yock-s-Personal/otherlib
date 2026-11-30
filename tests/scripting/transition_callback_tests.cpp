/**
 * \file tests/scripting/transition_callback_tests.cpp
 *
 * a C# method marked with [CallbackBinding] is found by the name it was given, listed
 * among what a transition can run when it takes what a transition gives, and run by it
 **/
#include "script/scripting_environment.hpp"

#include "other_test.hpp"

namespace other {

  class transition_callback_tests : public other_test {
   protected:
    bool script_and_physics() const override { return true; }

    int32_t probe(const std::string_view method) {
      return subsystem<scripting_environment>::get()->call_static_dotnet_method<int32_t>("TransitionProbe", method);
    }

    int32_t last_was(int32_t which) {
      return subsystem<scripting_environment>::get()->call_static_dotnet_method<int32_t>("TransitionProbe", "LastWas", which);
    }

    /// as the scene system asks whether a function a transition names is there
    int32_t has(const std::string_view written) {
      return subsystem<scripting_environment>::get()->call_static_dotnet_method<int32_t>("Other.Scenes", "HasTransition", static_cast<const void*>(written.data()), static_cast<int32_t>(written.size()));
    }

    /// and as it runs one, from "A" to "B": 0 not there, 1 ran, 2 threw
    int32_t run(const std::string_view written) {
      constexpr std::string_view from = "A";
      constexpr std::string_view to = "B";
      return subsystem<scripting_environment>::get()->call_static_dotnet_method<int32_t>("Other.Scenes", "RunTransition", static_cast<const void*>(written.data()), static_cast<int32_t>(written.size()), static_cast<const void*>(from.data()),
                                                                                         static_cast<int32_t>(from.size()), static_cast<const void*>(to.data()), static_cast<int32_t>(to.size()));
    }
  };

  TEST_F(transition_callback_tests, marked_methods_are_found_by_the_names_they_were_given) {
    EXPECT_EQ(probe("Found"), 1 | 2 | 4 | 8 | 16);
  }

  TEST_F(transition_callback_tests, a_transition_is_offered_the_marked_methods_that_take_what_it_gives) {
    /// the two that take the scenes' names or nothing, once each, in order; not the two
    ///  that take a number
    EXPECT_EQ(probe("Listed"), 1 | 2);
  }

  TEST_F(transition_callback_tests, a_transition_runs_a_method_by_its_callback_name_or_by_where_it_is_written) {
    EXPECT_EQ(has("Probe.Leave"), 1);
    EXPECT_EQ(has("Probe.Plain"), 1);
    EXPECT_EQ(has("TransitionProbe.Unmarked"), 1);
    /// a marked method is still found by where it is written
    EXPECT_EQ(has("TransitionProbe.Leave"), 1);
    EXPECT_EQ(has("Probe.Number"), 0);
    EXPECT_EQ(has("Math.Square"), 0);
    EXPECT_EQ(has("Probe.Nothing"), 0);

    probe("Forget");
    EXPECT_EQ(run("Probe.Leave"), 1);
    EXPECT_EQ(last_was(0), 1);
    EXPECT_EQ(run("Probe.Plain"), 1);
    EXPECT_EQ(last_was(1), 1);
    EXPECT_EQ(run("TransitionProbe.Unmarked"), 1);
    EXPECT_EQ(last_was(2), 1);

    probe("Forget");
    EXPECT_EQ(run("Probe.Number"), 0);
    EXPECT_EQ(run("Probe.Nothing"), 0);
    EXPECT_EQ(last_was(3), 1);
  }

}  // namespace other
