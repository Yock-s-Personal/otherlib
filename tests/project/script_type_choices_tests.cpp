/**
 * \file tests/project/script_type_choices_tests.cpp
 *
 * the answers a project file keeps for the type names more than one script assembly
 * has: what is read from it, and the file written again with other answers
 **/
#include <sstream>
#include <string>
#include <vector>

#include "project/script_type_choices.hpp"

#include "other_test.hpp"

namespace other {
  namespace {

    constexpr std::string_view kProject =
      "# a game\n"
      "[project]\n"
      "metadata = [ { key = \"name\", value = \"Sandbox Game\" } ]  # kept as it is\n"
      "\n"
      "[script-types]\n"
      "\"Game.Enemy\" = \"Game\"  # the project's\n"
      "\"TestBehavior\" = \"DotnetTesting\"\n"
      "\n"
      "# what follows the answers\n"
      "[scripting]\n"
      "lua-files = [ \"game/main.lua\" ]\n";

    constexpr std::string_view kNoAnswers =
      "[project]\n"
      "metadata = [ { key = \"name\", value = \"Sandbox Game\" } ]\n"
      "\n"
      "[scripting]\n"
      "lua-files = [ \"game/main.lua\" ]";

    ostd::vector<script_type_choice> read(const std::string_view text, ostd::vector<std::string>* problems = nullptr) {
      return read_script_type_choices(toml::parse(text), problems);
    }

    std::string json_of(const std::string_view text, const std::string_view table) {
      const toml::table whole = toml::parse(text);
      const toml::node* node = whole.get(table);
      if (node == nullptr) {
        return "";
      }
      std::ostringstream out;
      out << toml::json_formatter{ *node };
      return out.str();
    }

    std::vector<script_type_choice> as_list(const ostd::vector<script_type_choice>& choices) {
      return { choices.begin(), choices.end() };
    }

  }  // namespace

  class script_type_choices_tests : public other_test {};

  TEST_F(script_type_choices_tests, a_file_with_no_table_has_no_answers) {
    ostd::vector<std::string> problems;
    EXPECT_TRUE(read(kNoAnswers, &problems).empty());
    EXPECT_TRUE(problems.empty());
  }

  TEST_F(script_type_choices_tests, rows_are_read_by_name) {
    ostd::vector<std::string> problems;
    const std::vector<script_type_choice> expected = {
      { .name = "Game.Enemy", .assembly = "Game" },
      { .name = "TestBehavior", .assembly = "DotnetTesting" },
    };
    EXPECT_EQ(as_list(read(kProject, &problems)), expected);
    EXPECT_TRUE(problems.empty());
  }

  TEST_F(script_type_choices_tests, a_name_written_without_quotes_is_read_whole) {
    ostd::vector<std::string> problems;
    const std::vector<script_type_choice> expected = {
      { .name = "Game.AI.Enemy", .assembly = "Game" },
      { .name = "Zed", .assembly = "Mods" },
    };
    EXPECT_EQ(as_list(read("[script-types]\nZed = \"Mods\"\nGame.AI.Enemy = \"Game\"\n", &problems)), expected);
    EXPECT_TRUE(problems.empty());
  }

  TEST_F(script_type_choices_tests, a_row_that_is_not_a_name_with_an_assembly_is_left_out_and_said) {
    ostd::vector<std::string> problems;
    const std::vector<script_type_choice> expected = { { .name = "Good", .assembly = "Game" } };
    EXPECT_EQ(as_list(read("[script-types]\nGood = \"Game\"\nCount = 3\nEmpty = \"\"\n", &problems)), expected);
    ASSERT_EQ(problems.size(), 2u);
    EXPECT_NE(problems[0].find("'Count'"), std::string::npos) << problems[0];
    EXPECT_NE(problems[1].find("'Empty'"), std::string::npos) << problems[1];

    problems.clear();
    EXPECT_TRUE(read("script-types = 4\n", &problems).empty());
    ASSERT_EQ(problems.size(), 1u);
    EXPECT_NE(problems[0].find("not a table"), std::string::npos) << problems[0];
  }

  TEST_F(script_type_choices_tests, writing_what_is_there_changes_no_other_line) {
    const ostd::vector<script_type_choice> there = read(kProject);
    const opt<std::string> written = write_script_type_choices(kProject, there);
    ASSERT_TRUE(written.has_value());
    EXPECT_EQ(as_list(read(*written)), as_list(there));
    /// the rows are written again, without what was said after one of them
    EXPECT_NE(written->find("# a game\n[project]\nmetadata = [ { key = \"name\", value = \"Sandbox Game\" } ]  # kept as it is\n\n[script-types]\n"), std::string::npos) << *written;
    EXPECT_NE(written->find("\n\n# what follows the answers\n[scripting]\nlua-files = [ \"game/main.lua\" ]\n"), std::string::npos) << *written;
  }

  TEST_F(script_type_choices_tests, an_answer_is_changed_and_another_added_where_the_table_is) {
    const std::vector<script_type_choice> asked = {
      { .name = "TestBehavior", .assembly = "Sandbox" },
      { .name = "Game.Door", .assembly = "Mods" },
      { .name = "Game.Enemy", .assembly = "Game" },
    };
    const opt<std::string> written = write_script_type_choices(kProject, asked);
    ASSERT_TRUE(written.has_value());
    const std::vector<script_type_choice> expected = {
      { .name = "Game.Door", .assembly = "Mods" },
      { .name = "Game.Enemy", .assembly = "Game" },
      { .name = "TestBehavior", .assembly = "Sandbox" },
    };
    EXPECT_EQ(as_list(read(*written)), expected);
    EXPECT_EQ(json_of(*written, "project"), json_of(kProject, "project"));
    EXPECT_EQ(json_of(*written, "scripting"), json_of(kProject, "scripting"));
    EXPECT_LT(written->find("[script-types]"), written->find("[scripting]"));
    EXPECT_NE(written->find("\"TestBehavior\" = \"Sandbox\"\n"), std::string::npos) << *written;
  }

  TEST_F(script_type_choices_tests, no_answers_takes_the_table_out) {
    const opt<std::string> written = write_script_type_choices(kProject, {});
    ASSERT_TRUE(written.has_value());
    EXPECT_EQ(written->find("script-types"), std::string::npos) << *written;
    EXPECT_TRUE(read(*written).empty());
    EXPECT_EQ(json_of(*written, "project"), json_of(kProject, "project"));
    EXPECT_EQ(json_of(*written, "scripting"), json_of(kProject, "scripting"));
    EXPECT_NE(written->find("# what follows the answers\n[scripting]\n"), std::string::npos) << *written;

    /// and a file that has none is given back as it is
    const opt<std::string> same = write_script_type_choices(kNoAnswers, {});
    ASSERT_TRUE(same.has_value());
    EXPECT_EQ(*same, kNoAnswers);
  }

  TEST_F(script_type_choices_tests, a_file_with_no_table_gets_one_at_its_end) {
    const std::vector<script_type_choice> asked = { { .name = "TestBehavior", .assembly = "Sandbox" } };
    const opt<std::string> written = write_script_type_choices(kNoAnswers, asked);
    ASSERT_TRUE(written.has_value());
    EXPECT_TRUE(written->starts_with(kNoAnswers)) << *written;
    EXPECT_TRUE(written->ends_with("\n\n[script-types]\n\"TestBehavior\" = \"Sandbox\"\n")) << *written;
    EXPECT_EQ(as_list(read(*written)), asked);

    const opt<std::string> alone = write_script_type_choices("", asked);
    ASSERT_TRUE(alone.has_value());
    EXPECT_EQ(*alone, "[script-types]\n\"TestBehavior\" = \"Sandbox\"\n");
  }

  TEST_F(script_type_choices_tests, a_file_keeps_its_line_endings) {
    std::string windows;
    for (const char c : kProject) {
      windows += c == '\n' ? std::string{ "\r\n" } : std::string{ c };
    }
    const std::vector<script_type_choice> asked = { { .name = "TestBehavior", .assembly = "Sandbox" } };
    const opt<std::string> written = write_script_type_choices(windows, asked);
    ASSERT_TRUE(written.has_value());
    EXPECT_EQ(as_list(read(*written)), asked);
    EXPECT_NE(written->find("[script-types]\r\n\"TestBehavior\" = \"Sandbox\"\r\n"), std::string::npos);
    for (size_t at = written->find('\n'); at != std::string::npos; at = written->find('\n', at + 1)) {
      ASSERT_GT(at, 0u);
      EXPECT_EQ((*written)[at - 1], '\r') << "a line of the file ends another way at " << at;
    }
  }

  TEST_F(script_type_choices_tests, a_name_is_written_so_that_it_reads_back) {
    const std::vector<script_type_choice> asked = {
      { .name = "Game.Outer+Inner`1", .assembly = "Game \"Two\"" },
      { .name = "Back\\Slash", .assembly = "Mods" },
    };
    const opt<std::string> written = write_script_type_choices(kNoAnswers, asked);
    ASSERT_TRUE(written.has_value());
    const std::vector<script_type_choice> expected = {
      { .name = "Back\\Slash", .assembly = "Mods" },
      { .name = "Game.Outer+Inner`1", .assembly = "Game \"Two\"" },
    };
    EXPECT_EQ(as_list(read(*written)), expected);
  }

  TEST_F(script_type_choices_tests, a_file_that_cannot_be_read_or_would_not_read_back_is_not_written) {
    const std::vector<script_type_choice> asked = { { .name = "TestBehavior", .assembly = "Sandbox" } };
    EXPECT_FALSE(write_script_type_choices("[project\nname = ", asked).has_value());
    /// an answer with no assembly is not one, and would not be read back
    const std::vector<script_type_choice> empty = { { .name = "TestBehavior", .assembly = "" } };
    EXPECT_FALSE(write_script_type_choices(kNoAnswers, empty).has_value());
    /// a part of the table written under a header of its own is not what a row is
    EXPECT_FALSE(write_script_type_choices("[script-types]\nA = \"One\"\n\n[script-types.Game]\nEnemy = \"Game\"\n", asked).has_value());
  }

}  // namespace other
