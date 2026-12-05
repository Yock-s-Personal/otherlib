/**
 * \file tests/ui/environment_console_tests.cpp
 *
 * the environment console is handed every line the log window shows: it keeps the last
 * of them and no more, however many come
 **/
#include <format>
#include <thread>

#include "tools/environment_console.hpp"

#include "other_test.hpp"

namespace other {

  class environment_console_tests : public other_test {
   protected:
    void SetUp() override {
      other_test::SetUp();
      /// the console is the program's, and may have been started by a driver that is gone:
      ///  it is put on this thread with no script, and put back after
      was_started = environment_console::console_initialized;
      script_before = environment_console::console_lua_script;
      thread_before = environment_console::console_thread_id;
      environment_console::console_lua_script = nullptr;
      environment_console::console_thread_id = std::this_thread::get_id();
      environment_console::console_initialized = true;
      environment_console::clear_console_output();
    }

    void TearDown() override {
      environment_console::clear_console_output();
      environment_console::console_lua_script = script_before;
      environment_console::console_thread_id = thread_before;
      environment_console::console_initialized = was_started;
      other_test::TearDown();
    }

    static size_t kept() { return environment_console::history_lines().size(); }
    static size_t most() { return environment_console::max_history_lines; }
    static const std::string& last() { return environment_console::history_lines().back().input_text; }

   private:
    bool was_started = false;
    lua_script* script_before = nullptr;
    std::thread::id thread_before;
  };

  TEST_F(environment_console_tests, the_lines_kept_are_the_last_ones_however_many_come) {
    constexpr uint32_t kLines = 5000;
    for (uint32_t i = 0; i < kLines; ++i) {
      environment_console::submit_console_text(std::format("line {}", i), CONSOLE_MESSAGE_INFO);
      if (i % 64 == 0) {
        environment_console::poll();
      }
    }
    environment_console::poll();

    ASSERT_GT(kept(), 0u);
    EXPECT_LE(kept(), most());
    EXPECT_EQ(last(), std::format("line {}", kLines - 1));
  }

  TEST_F(environment_console_tests, a_line_of_nothing_but_space_is_not_kept) {
    environment_console::submit_console_text("  \n ", CONSOLE_MESSAGE_INFO);
    environment_console::poll();
    EXPECT_EQ(kept(), 0u);
  }

}  // namespace other
