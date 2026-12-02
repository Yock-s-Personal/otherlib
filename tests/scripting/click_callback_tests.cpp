/**
 * \file tests/scripting/click_callback_tests.cpp
 *
 * a function a button of the game's UI names is found in C# as a scene change's is, by its
 * callback binding or by where it is written, when it takes the object clicked or nothing
 **/
#include "script/scripting_environment.hpp"

#include "other_test.hpp"

namespace other {

  class click_callback_tests : public other_test {
   protected:
    bool script_and_physics() const override { return true; }

    void forget() {
      subsystem<scripting_environment>::get()->call_static_dotnet_method<void>("ClickProbe", "Forget");
    }

    int32_t last_was(int32_t which) {
      return subsystem<scripting_environment>::get()->call_static_dotnet_method<int32_t>("ClickProbe", "LastWas", which);
    }

    /// as the scene system runs one for a click, of an object the engine does not know:
    ///  0 not there, 1 ran, 2 threw
    int32_t run(const std::string_view written) {
      return subsystem<scripting_environment>::get()->call_static_dotnet_method<int32_t>("Other.GameUI", "RunClick", static_cast<const void*>(written.data()),
                                                                                         static_cast<int32_t>(written.size()), uint64_t{ 0 });
    }
  };

  TEST_F(click_callback_tests, a_click_runs_a_method_by_its_callback_name_or_by_where_it_is_written) {
    forget();
    EXPECT_EQ(run("Probe.Click"), 1);
    EXPECT_EQ(last_was(0), 1);
    EXPECT_EQ(run("Probe.ClickPlain"), 1);
    EXPECT_EQ(last_was(1), 1);
    EXPECT_EQ(run("ClickProbe.Unmarked"), 1);
    EXPECT_EQ(last_was(2), 1);
    /// a marked method is still found by where it is written
    forget();
    EXPECT_EQ(run("ClickProbe.Click"), 1);
    EXPECT_EQ(last_was(0), 1);
  }

  TEST_F(click_callback_tests, a_method_that_takes_something_else_is_not_a_clicks_and_one_that_throws_is_said_to_have) {
    forget();
    /// a scene change's, by its two names; nothing of that name; no name at all
    EXPECT_EQ(run("Probe.ClickNames"), 0);
    EXPECT_EQ(run("Probe.NoSuchClick"), 0);
    EXPECT_EQ(run("ClickProbe.NoSuchMethod"), 0);
    EXPECT_EQ(run(""), 0);
    EXPECT_EQ(last_was(3), 1);

    EXPECT_EQ(run("ClickProbe.Throws"), 2);
  }

}  // namespace other
