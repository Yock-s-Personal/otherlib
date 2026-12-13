/**
 * \file tests/renderer/shader_file_watch_tests.cpp
 *
 * contract: a file a shader was made of is told of once after it was written, and only
 *  when its time of writing has stayed the same from one look to the next
 **/
#include <chrono>
#include <filesystem>
#include <fstream>

#include <gtest/gtest.h>

#include "renderer/shader_file_watch.hpp"

#include "other_test.hpp"

namespace other {

  class shader_file_watch_tests : public other_test {
   protected:
    void SetUp() override {
      other_test::SetUp();
      folder = std::filesystem::temp_directory_path() / "other-shader-file-watch-tests";
      std::filesystem::remove_all(folder);
      std::filesystem::create_directories(folder);
      file = folder / "a.frag";
      write_at(0);
    }

    void TearDown() override {
      std::filesystem::remove_all(folder);
      other_test::TearDown();
    }

    /// written, at a time the test says: a file system's clock is too coarse to wait on
    void write_at(int32_t seconds) const {
      {
        std::ofstream made(file, std::ios::binary);
        made << "void main() {}\n";
      }
      std::filesystem::last_write_time(file, std::filesystem::file_time_type{} + std::chrono::hours(24 * 365 * 400) + std::chrono::seconds(seconds));
    }

    filepath folder;
    filepath file;
  };

  TEST_F(shader_file_watch_tests, a_file_first_seen_is_not_a_changed_one) {
    shader_file_watch watch;
    const filepath watched[] = { file };
    EXPECT_TRUE(watch.changed(watched).empty());
    EXPECT_TRUE(watch.changed(watched).empty());
  }

  TEST_F(shader_file_watch_tests, a_written_file_is_told_of_once_when_it_has_stayed_the_same_for_a_look) {
    shader_file_watch watch;
    const filepath watched[] = { file };
    EXPECT_TRUE(watch.changed(watched).empty());

    write_at(2);
    EXPECT_TRUE(watch.changed(watched).empty());
    /// written again before it settled: the wait begins again
    write_at(4);
    EXPECT_TRUE(watch.changed(watched).empty());
    const ostd::vector<filepath> settled = watch.changed(watched);
    ASSERT_EQ(settled.size(), 1);
    EXPECT_EQ(settled.front(), file);
    EXPECT_TRUE(watch.changed(watched).empty());
  }

  TEST_F(shader_file_watch_tests, a_file_named_twice_is_looked_at_once) {
    shader_file_watch watch;
    const filepath watched[] = { file, file };
    EXPECT_TRUE(watch.changed(watched).empty());
    write_at(2);
    EXPECT_TRUE(watch.changed(watched).empty());
    EXPECT_EQ(watch.changed(watched).size(), 1);
  }

  TEST_F(shader_file_watch_tests, a_file_gone_for_a_moment_is_as_it_was_and_is_told_of_when_it_is_back_and_another) {
    shader_file_watch watch;
    const filepath watched[] = { file };
    EXPECT_TRUE(watch.changed(watched).empty());

    std::filesystem::remove(file);
    EXPECT_TRUE(watch.changed(watched).empty());
    write_at(0);
    /// back as it was: nothing to tell
    EXPECT_TRUE(watch.changed(watched).empty());
    EXPECT_TRUE(watch.changed(watched).empty());

    std::filesystem::remove(file);
    EXPECT_TRUE(watch.changed(watched).empty());
    write_at(6);
    EXPECT_TRUE(watch.changed(watched).empty());
    EXPECT_EQ(watch.changed(watched).size(), 1);
  }

  TEST_F(shader_file_watch_tests, a_file_no_longer_watched_is_forgotten_and_first_seen_when_it_is_watched_again) {
    shader_file_watch watch;
    const filepath watched[] = { file };
    EXPECT_TRUE(watch.changed(watched).empty());
    EXPECT_TRUE(watch.changed({}).empty());
    write_at(2);
    EXPECT_TRUE(watch.changed(watched).empty());
    EXPECT_TRUE(watch.changed(watched).empty());
  }

}  // namespace other
