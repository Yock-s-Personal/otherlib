/**
 * \file tests/renderer/animation_graph_declarations_tests.cpp
 *
 * an animation graph as its file declares it, read into the engine's own, what is wrong
 * with one said, and the file the engine writes read back as the same graph
 **/
#include <filesystem>
#include <fstream>
#include <sstream>

#include "render/animation_graph_declarations.hpp"
#include "render/pipeline_declarations.hpp"

#include "asset/asset.hpp"
#include "other_test.hpp"

namespace other {
  namespace {

    constexpr std::string_view kWalker = R"(# a graph with one of everything
animation-graph walker {
  entry = idle

  parameter speed number 0.5
  parameter steps whole 2
  parameter armed flag
  parameter jump trigger

  state idle { clip = "Idle Pose" }
  state move {
    speed = 1.5
    blend-by = speed
    blend-clip { at = 2.0  file = "clips/run.oanim" }
    blend-clip { at = 0.0  clip = "walk" }
  }
  state leap {
    file = "clips/leap.oanim"
    looping = false
  }

  transition {
    from = idle
    to = move
    length = 0.25
    condition { parameter = speed  is = greater  value = 0.1 }
    condition { parameter = speed  is = less  value = 4 }
  }
  transition {
    to = leap
    exit-time = 0.5
    condition { parameter = jump  is = triggered }
  }
}
)";

  }  // namespace

  class animation_graph_declarations_tests : public other_test {
   protected:
    void SetUp() override {
      other_test::SetUp();
      register_declaration_readers();
      const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
      sandbox = std::filesystem::temp_directory_path() / "other-animation-graph-declaration-tests" / info->name();
      std::filesystem::remove_all(sandbox);
      std::filesystem::create_directories(sandbox);
    }

    void TearDown() override {
      std::error_code ec;
      std::filesystem::remove_all(sandbox, ec);
      other_test::TearDown();
    }

    filepath write_file(const std::string_view name, const std::string_view text) const {
      const filepath path = sandbox / name;
      std::ofstream file(path, std::ios::binary | std::ios::trunc);
      file << text;
      return path;
    }

    static std::string text_of(const filepath& path) {
      std::ifstream file(path, std::ios::binary);
      std::stringstream held;
      held << file.rdbuf();
      return held.str();
    }

    /// what reading a graph's text says is wrong with it; empty when it is read
    std::string refusal_of(const std::string_view name, const std::string_view text) const {
      const animation_graph_parse_result result = read_animation_graph_declarations(write_file(name, text));
      EXPECT_EQ(result.success(), result.error.empty());
      return result.error;
    }

    filepath sandbox;
  };

  TEST_F(animation_graph_declarations_tests, a_graph_is_what_its_file_declares) {
    const filepath file = write_file("walker.oass", kWalker);
    const animation_graph_parse_result read = read_animation_graph_declarations(file);
    ASSERT_TRUE(read.success()) << read.error;
    EXPECT_TRUE(read.warnings.empty()) << (read.warnings.empty() ? "" : read.warnings.front());
    const animation_graph& graph = *read.graph;

    EXPECT_EQ(graph.name, "walker");
    EXPECT_TRUE(graph.linked);
    EXPECT_EQ(graph.entry, "idle");
    EXPECT_EQ(graph.entry_index, 0);

    ASSERT_EQ(graph.parameters.size(), 4u);
    EXPECT_EQ(graph.parameters[0].name, "speed");
    EXPECT_EQ(graph.parameters[0].kind, graph_parameter::NUMBER);
    EXPECT_FLOAT_EQ(graph.parameters[0].starts_at, 0.5f);
    EXPECT_EQ(graph.parameters[1].kind, graph_parameter::WHOLE);
    EXPECT_FLOAT_EQ(graph.parameters[1].starts_at, 2.f);
    EXPECT_EQ(graph.parameters[2].kind, graph_parameter::FLAG);
    EXPECT_FLOAT_EQ(graph.parameters[2].starts_at, 0.f);
    EXPECT_EQ(graph.parameters[3].name, "jump");
    EXPECT_EQ(graph.parameters[3].kind, graph_parameter::TRIGGER);

    ASSERT_EQ(graph.states.size(), 3u);
    EXPECT_EQ(graph.states[0].name, "idle");
    EXPECT_EQ(graph.states[0].clip.name, "Idle Pose");
    EXPECT_TRUE(graph.states[0].clip.path.empty());
    EXPECT_FLOAT_EQ(graph.states[0].speed, 1.f);
    EXPECT_TRUE(graph.states[0].looping);
    EXPECT_TRUE(graph.states[0].blend.empty());

    const graph_state& move = graph.states[1];
    EXPECT_FLOAT_EQ(move.speed, 1.5f);
    EXPECT_EQ(move.blend_by, "speed");
    EXPECT_EQ(move.blend_parameter, 0);
    /// a blend's clips are in the order of their values, whatever order they were written in
    ASSERT_EQ(move.blend.size(), 2u);
    EXPECT_FLOAT_EQ(move.blend[0].at, 0.f);
    EXPECT_EQ(move.blend[0].clip.name, "walk");
    EXPECT_FLOAT_EQ(move.blend[1].at, 2.f);
    EXPECT_EQ(move.blend[1].clip.path, "clips/run.oanim");
    EXPECT_EQ(move.blend[1].clip.asset, 0u) << "the hash is the loader's to find";

    EXPECT_EQ(graph.states[2].clip.path, "clips/leap.oanim");
    EXPECT_FALSE(graph.states[2].looping);

    ASSERT_EQ(graph.transitions.size(), 2u);
    const graph_transition& first = graph.transitions[0];
    EXPECT_EQ(first.from, "idle");
    EXPECT_EQ(first.to, "move");
    EXPECT_EQ(first.from_index, 0);
    EXPECT_EQ(first.to_index, 1);
    EXPECT_FLOAT_EQ(first.length, 0.25f);
    EXPECT_FLOAT_EQ(first.exit_time, 0.f);
    /// two conditions on one parameter: a value between two others
    ASSERT_EQ(first.conditions.size(), 2u);
    EXPECT_EQ(first.conditions[0].parameter, "speed");
    EXPECT_EQ(first.conditions[0].how, graph_condition::GREATER);
    EXPECT_FLOAT_EQ(first.conditions[0].value, 0.1f);
    EXPECT_EQ(first.conditions[1].how, graph_condition::LESS);
    EXPECT_FLOAT_EQ(first.conditions[1].value, 4.f);

    const graph_transition& second = graph.transitions[1];
    EXPECT_TRUE(second.from.empty()) << "from any state";
    EXPECT_EQ(second.from_index, -1);
    EXPECT_EQ(second.to_index, 2);
    EXPECT_FLOAT_EQ(second.exit_time, 0.5f);
    ASSERT_EQ(second.conditions.size(), 1u);
    EXPECT_EQ(second.conditions[0].parameter, "jump");
    EXPECT_EQ(second.conditions[0].how, graph_condition::TRIGGERED);

    /// the asset handler is told what the file is, and the renderer's reader is this one
    EXPECT_EQ(asset::get_type_from_declaration(file), asset::ANIMATION_GRAPH);
    EXPECT_EQ(asset::get_type_of_file(file), asset::ANIMATION_GRAPH);
    EXPECT_EQ(asset::get_name_from_declaration(file), "walker");
    const animation_graph_parse_result through = read_animation_graph_file(file);
    ASSERT_TRUE(through.success()) << through.error;
    EXPECT_TRUE(same_animation_graph(*through.graph, graph));

    set_animation_graph_reader(nullptr);
    const animation_graph_parse_result unread = read_animation_graph_file(file);
    EXPECT_FALSE(unread.success());
    EXPECT_FALSE(unread.error.empty());
    register_declaration_readers();
    EXPECT_TRUE(read_animation_graph_file(file).success());
  }

  TEST_F(animation_graph_declarations_tests, what_is_wrong_with_a_graph_is_said) {
    EXPECT_FALSE(read_animation_graph_declarations(sandbox / "not-there.oass").success());
    EXPECT_TRUE(refusal_of("material.oass", "material gold { roughness = 0.3 }\n").contains("declares no animation graph"));

    /// what the language holds a declaration to: a state that is named is declared, an
    ///  entry is said, and a word is one of its enum's
    EXPECT_FALSE(refusal_of("no-state.oass", "animation-graph g {\n  entry = idle\n  state idle { clip = \"a\" }\n  transition { to = nowhere }\n}\n").empty());
    EXPECT_FALSE(refusal_of("no-entry.oass", "animation-graph g {\n  state idle { clip = \"a\" }\n}\n").empty());
    EXPECT_FALSE(refusal_of("no-parameter.oass", "animation-graph g {\n  entry = idle\n  state idle { clip = \"a\" }\n  transition { to = idle  condition { parameter = speed } }\n}\n").empty());
    EXPECT_FALSE(refusal_of("no-kind.oass", "animation-graph g {\n  entry = idle\n  parameter speed colour\n  state idle { clip = \"a\" }\n}\n").empty());

    /// what only the graph can say, each with the rest: the file is not mended a run at a time
    const std::string both = refusal_of("both.oass",
                                        "animation-graph g {\n"
                                        "  entry = idle\n"
                                        "  parameter armed flag\n"
                                        "  parameter speed number\n"
                                        "  state idle { clip = \"a\" }\n"
                                        "  state move {\n    blend-by = armed\n    blend-clip { at = 0.0  clip = \"a\" }\n  }\n"
                                        "  transition { from = idle  to = move  condition { parameter = speed  is = triggered } }\n"
                                        "}\n");
    EXPECT_TRUE(both.contains("2 wrong with it")) << both;
    EXPECT_TRUE(both.contains("blends by 'armed', which is not a number")) << both;
    EXPECT_TRUE(both.contains("a condition on 'speed' does not suit what it is")) << both;

    /// a state that says both a clip and a blend is read, and is told which is played
    const animation_graph_parse_result twice = read_animation_graph_declarations(write_file(
      "twice.oass", "animation-graph g {\n  entry = move\n  parameter speed number\n  state move {\n    clip = \"a\"\n    blend-by = speed\n    blend-clip { at = 0.0  clip = \"b\" }\n  }\n}\n"));
    ASSERT_TRUE(twice.success()) << twice.error;
    ASSERT_EQ(twice.warnings.size(), 1u);
    EXPECT_TRUE(twice.warnings[0].contains("move"));
  }

  TEST_F(animation_graph_declarations_tests, a_graph_that_is_written_is_read_back_the_same) {
    const animation_graph_parse_result read = read_animation_graph_declarations(write_file("walker.oass", kWalker));
    ASSERT_TRUE(read.success()) << read.error;

    const filepath written = sandbox / "written.oass";
    ASSERT_EQ(write_animation_graph_file(written, *read.graph), "");
    const animation_graph_parse_result again = read_animation_graph_declarations(written);
    ASSERT_TRUE(again.success()) << again.error << "\n"
                                 << text_of(written);
    EXPECT_TRUE(again.warnings.empty());
    EXPECT_TRUE(same_animation_graph(*again.graph, *read.graph)) << text_of(written);
    /// and what is written of what was read back is the same text
    EXPECT_EQ(animation_graph_declaration_text(*again.graph), text_of(written));

    /// one made in code, with a clip's name that needs its quotes and numbers below zero
    animation_graph made;
    made.name = "made-here";
    made.parameters.push_back({ .name = "lean", .kind = graph_parameter::NUMBER, .starts_at = -0.25f });
    made.states.push_back({ .name = "back_wards", .speed = -2.f, .looping = false, .clip = { .name = "Armature|Walk \"old\"" } });
    made.transitions.push_back({ .to = "back_wards", .conditions = { { .parameter = "lean", .how = graph_condition::NOT_EQUAL, .value = -1.f } }, .exit_time = 0.125f });
    made.entry = "back_wards";
    ASSERT_TRUE(made.link().empty());
    const filepath second = sandbox / "made.oass";
    ASSERT_EQ(write_animation_graph_file(second, made), "");
    const animation_graph_parse_result made_again = read_animation_graph_declarations(second);
    ASSERT_TRUE(made_again.success()) << made_again.error << "\n"
                                      << text_of(second);
    EXPECT_TRUE(same_animation_graph(*made_again.graph, made)) << text_of(second);

    /// a name is one word of the language, and a graph with one that is not is not written
    EXPECT_FALSE(animation_graph_name_problem("walk-fast").has_value());
    EXPECT_FALSE(animation_graph_name_problem("_idle2").has_value());
    for (const std::string_view bad : { "two words", "9lives", "on", "", "walk.fast", "idle-" }) {
      EXPECT_TRUE(animation_graph_name_problem(bad).has_value()) << bad;
    }
    made.states[0].name = "two words";
    const filepath refused = sandbox / "refused.oass";
    EXPECT_NE(write_animation_graph_file(refused, made), "");
    EXPECT_FALSE(std::filesystem::exists(refused));
  }

}  // namespace other
