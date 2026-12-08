/**
 * \file tests/project/scene_transitions_tests.cpp
 *
 * a project's scenes and the ways between them: what its file says they are, what a
 * change of scene may do and in what order, and the file written again from a description
 **/
#include "project/scene_transitions.hpp"

#include "other_test.hpp"

namespace other {
  namespace {

    using language = transition_function::language;

    constexpr std::string_view kProject =
      "# a game\n"
      "[project]\n"
      "metadata = [ { key = \"name\", value = \"Sandbox Game\" } ]  # kept as it is\n"
      "\n"
      "[scene-graph]\n"
      "starting-scene = \"Menu\"\n"
      "scenes = [\n"
      "  { name = \"Menu\", path = \"game/scenes/menu.oscn\", on-exit = [ { lua = \"leave_menu\" } ] },\n"
      "  { name = \"Level\", path = \"game/scenes/level.oscn\", on-enter = [ { dotnet = \"Game.Levels.Arrive\" } ] },\n"
      "  { name = \"Credits\", path = \"game/scenes/credits.oscn\" },\n"
      "]\n"
      "transitions = [\n"
      "  { from = \"Menu\", to = \"Level\", on-exit = [ { lua = \"fade_out\" }, { ocmd = \"count_exit\" } ], on-enter = [ { dotnet = \"Game.Levels.Begin\" } ], load = \"with-scene\" },\n"
      "  { from = \"Level\", to = \"Menu\" },\n"
      "  { from = \"Menu\", to = \"Credits\", load = \"when-asked\" },\n"
      "]\n"
      "\n"
      "# what follows the graph\n"
      "[scripting]\n"
      "lua-files = [ \"game/main.lua\" ]\n";

    scene_graph_reading read(const std::string_view text) {
      return read_scene_graph(toml::parse(text));
    }

    std::string replaced(const std::string_view old_part, const std::string_view new_part) {
      std::string text{ kProject };
      const size_t at = text.find(old_part);
      EXPECT_NE(at, std::string::npos) << old_part;
      text.replace(at, old_part.size(), new_part);
      return text;
    }

    std::vector<std::string> names_of(const ostd::vector<transition_function>& functions) {
      std::vector<std::string> names;
      for (const transition_function& function : functions) {
        names.push_back(std::format("{}:{}", transition_language_key(function.written_in), function.name));
      }
      return names;
    }

  }  // namespace

  class scene_transitions_tests : public other_test {};

  TEST_F(scene_transitions_tests, a_projects_scenes_and_transitions_are_read_as_written) {
    const scene_graph_reading reading = read(kProject);
    EXPECT_TRUE(reading.problems.empty()) << reading.problems.front();
    EXPECT_TRUE(reading.notes.empty());
    const scene_graph_description& graph = reading.graph;

    EXPECT_EQ(graph.starting_scene, "Menu");
    ASSERT_EQ(graph.scenes.size(), 3u);
    EXPECT_EQ(graph.scenes[1].name, "Level");
    EXPECT_EQ(graph.scenes[1].path, "game/scenes/level.oscn");
    EXPECT_EQ(names_of(graph.scenes[0].on_exit), (std::vector<std::string>{ "lua:leave_menu" }));
    EXPECT_EQ(names_of(graph.scenes[1].on_enter), (std::vector<std::string>{ "dotnet:Game.Levels.Arrive" }));

    ASSERT_EQ(graph.transitions.size(), 3u);
    const scene_transition* to_level = graph.transition("Menu", "Level");
    ASSERT_NE(to_level, nullptr);
    EXPECT_EQ(names_of(to_level->on_exit), (std::vector<std::string>{ "lua:fade_out", "ocmd:count_exit" }));
    EXPECT_EQ(names_of(to_level->on_enter), (std::vector<std::string>{ "dotnet:Game.Levels.Begin" }));
    EXPECT_FALSE(to_level->load_when_asked);
    ASSERT_NE(graph.transition("Menu", "Credits"), nullptr);
    EXPECT_TRUE(graph.transition("Menu", "Credits")->load_when_asked);

    /// an edge has a direction
    EXPECT_NE(graph.transition("Level", "Menu"), nullptr);
    EXPECT_EQ(graph.transition("Credits", "Menu"), nullptr);
    EXPECT_EQ(graph.leads_to("Menu"), (ostd::vector<std::string>{ "Level", "Credits" }));
    EXPECT_TRUE(graph.leads_to("Credits").empty());
  }

  TEST_F(scene_transitions_tests, the_older_graph_rows_are_read_as_edges_with_no_functions) {
    const scene_graph_reading reading = read(
      "[scene-graph]\n"
      "scenes = [ { name = \"A\", path = \"a.oscn\" }, { name = \"B\", path = \"b.oscn\" }, { name = \"C\", path = \"c.oscn\" } ]\n"
      "graph = [\n"
      "  { name = \"A\", incoming = [], outgoing = [ \"B\" ] },\n"
      "  { name = \"B\", incoming = [ \"A\", \"C\" ], outgoing = [] },\n"
      "  { name = \"C\", incoming = [], outgoing = [] },\n"
      "]\n");
    EXPECT_TRUE(reading.problems.empty());
    /// A to B was written from both ends and is one edge; C to B was written from B's only
    ASSERT_EQ(reading.graph.transitions.size(), 2u);
    ASSERT_NE(reading.graph.transition("A", "B"), nullptr);
    EXPECT_NE(reading.graph.transition("C", "B"), nullptr);
    EXPECT_TRUE(reading.graph.transition("A", "B")->on_exit.empty());
    EXPECT_EQ(reading.graph.transition("B", "A"), nullptr);

    /// with transitions in the file the older rows are not read, and that is said
    const scene_graph_reading both = read(replaced("transitions = [\n", "graph = [ { name = \"Credits\", incoming = [], outgoing = [ \"Menu\" ] } ]\ntransitions = [\n"));
    EXPECT_TRUE(both.problems.empty());
    ASSERT_EQ(both.notes.size(), 1u);
    EXPECT_EQ(both.graph.transition("Credits", "Menu"), nullptr);
    EXPECT_EQ(both.graph.transitions.size(), 3u);
  }

  TEST_F(scene_transitions_tests, a_row_that_is_wrong_is_left_out_and_said) {
    const auto problems_of = [](const std::string& text) -> scene_graph_reading {
      return read(text);
    };

    scene_graph_reading reading = problems_of(replaced("{ from = \"Level\", to = \"Menu\" }", "{ from = \"Level\", to = \"Nowhere\" }"));
    ASSERT_EQ(reading.problems.size(), 1u);
    EXPECT_TRUE(reading.problems[0].contains("no scene 'Nowhere'")) << reading.problems[0];
    EXPECT_EQ(reading.graph.transitions.size(), 2u);

    reading = problems_of(replaced("{ from = \"Level\", to = \"Menu\" }", "{ from = \"Level\", to = \"Level\" }"));
    ASSERT_EQ(reading.problems.size(), 1u);
    EXPECT_TRUE(reading.problems[0].contains("does not lead to itself")) << reading.problems[0];

    reading = problems_of(replaced("{ from = \"Level\", to = \"Menu\" }", "{ from = \"Menu\", to = \"Credits\", load = \"with-scene\" }"));
    ASSERT_EQ(reading.problems.size(), 1u);
    EXPECT_TRUE(reading.problems[0].contains("written twice")) << reading.problems[0];
    /// the first of the two is the one that is kept: here the one that loads with its scene
    EXPECT_FALSE(reading.graph.transition("Menu", "Credits")->load_when_asked);

    reading = problems_of(replaced("{ from = \"Level\", to = \"Menu\" }", "{ from = \"Level\" }"));
    ASSERT_EQ(reading.problems.size(), 1u);
    EXPECT_EQ(reading.graph.transitions.size(), 2u);

    reading = problems_of(replaced("load = \"when-asked\"", "load = \"sometimes\""));
    ASSERT_EQ(reading.problems.size(), 1u);
    EXPECT_TRUE(reading.problems[0].contains("with-scene")) << reading.problems[0];
    /// what is neither is read as an edge that says nothing: when asked
    EXPECT_TRUE(reading.graph.transition("Menu", "Credits")->load_when_asked);

    /// a function is one name under one language
    reading = problems_of(replaced("{ ocmd = \"count_exit\" }", "{ ocmd = \"count_exit\", lua = \"too\" }, { python = \"no\" }, \"bare\", { lua = \"\" }"));
    EXPECT_EQ(reading.problems.size(), 4u);
    EXPECT_EQ(names_of(reading.graph.transition("Menu", "Level")->on_exit), (std::vector<std::string>{ "lua:fade_out" }));

    reading = problems_of(replaced("starting-scene = \"Menu\"", "starting-scene = \"Nowhere\""));
    ASSERT_EQ(reading.problems.size(), 1u);
    EXPECT_TRUE(reading.problems[0].contains("starting scene")) << reading.problems[0];

    reading = problems_of(replaced("{ name = \"Credits\", path = \"game/scenes/credits.oscn\" }", "{ name = \"Menu\", path = \"game/scenes/credits.oscn\" }"));
    /// the second Menu is left out, and so is the edge that led to Credits
    EXPECT_EQ(reading.graph.scenes.size(), 2u);
    EXPECT_EQ(reading.problems.size(), 2u);
  }

  TEST_F(scene_transitions_tests, a_file_with_no_scene_graph_has_no_scenes_and_no_problems) {
    const scene_graph_reading reading = read("[project]\n");
    EXPECT_TRUE(reading.problems.empty());
    EXPECT_TRUE(reading.graph.scenes.empty());
    EXPECT_TRUE(reading.graph.transitions.empty());
    EXPECT_TRUE(reading.graph.starting_scene.empty());
  }

  TEST_F(scene_transitions_tests, a_change_follows_an_edge_or_is_refused) {
    const scene_graph_description graph = read(kProject).graph;

    EXPECT_EQ(plan_scene_change(graph, "Menu", "Level").answer, scene_change_answer::ACCEPTED);
    EXPECT_EQ(plan_scene_change(graph, "Level", "Menu").answer, scene_change_answer::ACCEPTED);
    /// there is a way to Credits and none back
    EXPECT_EQ(plan_scene_change(graph, "Menu", "Credits").answer, scene_change_answer::ACCEPTED);
    EXPECT_EQ(plan_scene_change(graph, "Credits", "Menu").answer, scene_change_answer::NO_EDGE);
    EXPECT_EQ(plan_scene_change(graph, "Level", "Credits").answer, scene_change_answer::NO_EDGE);

    EXPECT_EQ(plan_scene_change(graph, "Menu", "Menu").answer, scene_change_answer::ALREADY_THERE);
    EXPECT_EQ(plan_scene_change(graph, "Menu", "Nowhere").answer, scene_change_answer::NO_SUCH_SCENE);
    EXPECT_EQ(plan_scene_change(graph, "", "Menu").answer, scene_change_answer::NOTHING_TO_LEAVE);

    /// a refusal says why in words a person can act on
    EXPECT_EQ(scene_change_refusal(scene_change_answer::NO_EDGE, "Credits", "Menu"), "there is no way from 'Credits' to 'Menu' in the project's scene graph");
    EXPECT_EQ(scene_change_refusal(scene_change_answer::NO_SUCH_SCENE, "Menu", "Nowhere"), "the project has no scene 'Nowhere'");
    EXPECT_TRUE(plan_scene_change(graph, "Credits", "Menu").on_exit.empty());
  }

  TEST_F(scene_transitions_tests, a_change_runs_the_scenes_own_functions_outside_the_edges) {
    const scene_graph_description graph = read(kProject).graph;
    const scene_change_plan plan = plan_scene_change(graph, "Menu", "Level");
    ASSERT_EQ(plan.answer, scene_change_answer::ACCEPTED);
    EXPECT_EQ(plan.from, "Menu");
    EXPECT_EQ(plan.to, "Level");
    /// out: the scene's own, then the edge's, each in the order written
    EXPECT_EQ(names_of(plan.on_exit), (std::vector<std::string>{ "lua:leave_menu", "lua:fade_out", "ocmd:count_exit" }));
    /// in: the edge's, then the scene's own
    EXPECT_EQ(names_of(plan.on_enter), (std::vector<std::string>{ "dotnet:Game.Levels.Begin", "dotnet:Game.Levels.Arrive" }));

    /// an edge with no functions still runs the scenes' own
    const scene_change_plan back = plan_scene_change(graph, "Level", "Menu");
    EXPECT_TRUE(back.on_exit.empty());
    EXPECT_TRUE(back.on_enter.empty());
    const scene_change_plan credits = plan_scene_change(graph, "Menu", "Credits");
    EXPECT_EQ(names_of(credits.on_exit), (std::vector<std::string>{ "lua:leave_menu" }));
  }

  TEST_F(scene_transitions_tests, the_table_is_written_and_read_back_as_the_same_graph) {
    const scene_graph_description graph = read(kProject).graph;
    const std::string table = scene_graph_text(graph);
    const scene_graph_reading back = read(table);
    EXPECT_TRUE(back.problems.empty());
    EXPECT_TRUE(back.graph == graph);

    /// a name or a path with a quote or a backslash in it is still that name
    scene_graph_description odd = graph;
    odd.scenes[2].name = "The \"End\"";
    odd.scenes[2].path = "game\\scenes\\end.oscn";
    odd.transitions[2].to = "The \"End\"";
    odd.transitions[2].on_enter.push_back({ .written_in = language::LUA, .name = "roll\tcredits" });
    const scene_graph_reading odd_back = read(scene_graph_text(odd));
    EXPECT_TRUE(odd_back.problems.empty());
    EXPECT_TRUE(odd_back.graph == odd);
  }

  TEST_F(scene_transitions_tests, a_project_file_is_written_with_everything_else_as_it_was) {
    scene_graph_description graph = read(kProject).graph;
    graph.transitions.push_back({ .from = "Credits", .to = "Menu", .on_enter = { { .written_in = language::LUA, .name = "welcome_back" } } });
    graph.starting_scene = "Level";

    const opt<std::string> written = write_scene_graph(kProject, graph);
    ASSERT_TRUE(written.has_value());
    const scene_graph_reading back = read(*written);
    EXPECT_TRUE(back.problems.empty());
    EXPECT_TRUE(back.graph == graph);

    /// what stands before the table and after it is the text it was, comments too
    const std::string_view before = kProject.substr(0, kProject.find("[scene-graph]"));
    const std::string_view after = kProject.substr(kProject.find("\n# what follows the graph"));
    EXPECT_TRUE(written->starts_with(before));
    EXPECT_TRUE(written->ends_with(after)) << *written;
    EXPECT_EQ(written->find("[scene-graph]"), written->rfind("[scene-graph]"));

    /// written a second time from the same description it does not change
    const opt<std::string> again = write_scene_graph(*written, graph);
    ASSERT_TRUE(again.has_value());
    EXPECT_EQ(*again, *written);
  }

  TEST_F(scene_transitions_tests, the_older_rows_are_written_as_transitions) {
    const std::string older =
      "[scene-graph]\r\n"
      "starting-scene = \"A\"\r\n"
      "scenes = [\r\n"
      "  { name = \"A\", path = \"a.oscn\" },\r\n"
      "  { name = \"B\", path = \"b.oscn\" },\r\n"
      "]\r\n"
      "graph = [\r\n"
      "  { name = \"A\", incoming = [], outgoing = [ \"B\" ] },\r\n"
      "  { name = \"B\", incoming = [ \"A\" ], outgoing = [] },\r\n"
      "]\r\n"
      "# scene-transitions = [\r\n"
      "#   { from = \"A\", to = \"B\" }\r\n"
      "# ]\r\n";
    const scene_graph_description graph = read(older).graph;
    const opt<std::string> written = write_scene_graph(older, graph);
    ASSERT_TRUE(written.has_value());
    EXPECT_FALSE(written->contains("graph = [")) << *written;
    EXPECT_TRUE(written->contains("transitions = [\r\n  { from = \"A\", to = \"B\" },\r\n]"));
    /// the file's own line ends are kept, and so is the comment that ends it
    EXPECT_EQ(std::ranges::count(*written, '\n'), std::ranges::count(*written, '\r'));
    EXPECT_TRUE(written->ends_with("# scene-transitions = [\r\n#   { from = \"A\", to = \"B\" }\r\n# ]\r\n"));
    EXPECT_TRUE(read(*written).graph == graph);
  }

  TEST_F(scene_transitions_tests, a_file_with_no_table_gets_one_and_one_that_is_last_is_replaced) {
    const scene_graph_description graph = read(kProject).graph;

    const std::string none = "[project]\nmetadata = []\n";
    const opt<std::string> added = write_scene_graph(none, graph);
    ASSERT_TRUE(added.has_value());
    EXPECT_TRUE(added->starts_with(none));
    EXPECT_TRUE(read(*added).graph == graph);

    /// a list that runs over lines, with a line that begins with a bracket, is one value
    const std::string nested =
      "[vm]\n"
      "sources = [\n"
      "  [ \"a\", \"b\" ],\n"
      "  [ \"[scene-graph]\" ],\n"
      "]\n"
      "note = \"\"\"\n"
      "[scene-graph]\n"
      "is not a table here\n"
      "\"\"\"\n"
      "[scene-graph]\n"
      "scenes = [ { name = \"Old\", path = \"old.oscn\" } ]\n"
      "\n"
      "[scene-graph.extra]\n"
      "kept = false\n"
      "\n"
      "[filesystem]\n"
      "working-directory = \"game\"\n";
    const opt<std::string> replaced_table = write_scene_graph(nested, graph);
    ASSERT_TRUE(replaced_table.has_value());
    EXPECT_TRUE(replaced_table->starts_with(nested.substr(0, nested.rfind("[scene-graph]\nscenes"))));
    EXPECT_TRUE(replaced_table->ends_with("\n[filesystem]\nworking-directory = \"game\"\n"));
    EXPECT_FALSE(replaced_table->contains("Old"));
    EXPECT_TRUE(read(*replaced_table).graph == graph);
  }

  TEST_F(scene_transitions_tests, what_cannot_be_written_is_refused_and_not_half_written) {
    const scene_graph_description graph = read(kProject).graph;
    EXPECT_FALSE(write_scene_graph("[project\nthis is not toml", graph).has_value());

    /// a description that would read back with something left out is not written
    scene_graph_description wrong = graph;
    wrong.transitions.push_back({ .from = "Menu", .to = "Nowhere" });
    EXPECT_FALSE(write_scene_graph(kProject, wrong).has_value());
  }

  TEST_F(scene_transitions_tests, what_is_loaded_is_the_active_scene_and_what_its_edges_load_with_it) {
    const scene_graph_description graph = read(kProject).graph;
    /// the edge to Level says it loads with its scene; the one to Credits loads only when asked
    EXPECT_EQ(scenes_wanted(graph, "Menu"), (ostd::vector<std::string>{ "Menu", "Level" }));
    /// an edge that says nothing of loading loads nothing: the way back to Menu is one
    EXPECT_EQ(scenes_wanted(graph, "Level"), (ostd::vector<std::string>{ "Level" }));
    /// asked for, it is loaded, in the order the project lists its scenes
    const std::vector<std::string> back = { "Menu" };
    EXPECT_EQ(scenes_wanted(graph, "Level", back), (ostd::vector<std::string>{ "Menu", "Level" }));
    /// an edge has a direction: nothing leads on from Credits
    EXPECT_EQ(scenes_wanted(graph, "Credits"), (ostd::vector<std::string>{ "Credits" }));
    EXPECT_TRUE(scenes_wanted(graph, "Cellar").empty());
    EXPECT_TRUE(scenes_wanted(graph, "").empty());
  }

  TEST_F(scene_transitions_tests, a_scene_that_was_asked_for_is_kept_while_an_edge_leads_to_it) {
    const scene_graph_description graph = read(kProject).graph;
    const std::vector<std::string> asked = { "Credits", "Cellar" };
    EXPECT_EQ(scenes_wanted(graph, "Menu", asked), (ostd::vector<std::string>{ "Menu", "Level", "Credits" }));
    /// from Level no edge leads to it, asked for or not
    EXPECT_EQ(scenes_wanted(graph, "Level", asked), (ostd::vector<std::string>{ "Level" }));
    /// asking for what is loaded anyway changes nothing
    const std::vector<std::string> already = { "Level" };
    EXPECT_EQ(scenes_wanted(graph, "Menu", already), (ostd::vector<std::string>{ "Menu", "Level" }));
  }

  TEST_F(scene_transitions_tests, a_scene_two_edges_away_is_not_loaded) {
    const scene_graph_description graph = read(
                                            "[scene-graph]\n"
                                            "starting-scene = \"One\"\n"
                                            "scenes = [\n"
                                            "  { name = \"One\", path = \"one.oscn\" },\n"
                                            "  { name = \"Two\", path = \"two.oscn\" },\n"
                                            "  { name = \"Three\", path = \"three.oscn\" },\n"
                                            "  { name = \"Four\", path = \"four.oscn\" },\n"
                                            "  { name = \"Side\", path = \"side.oscn\" },\n"
                                            "]\n"
                                            "transitions = [\n"
                                            "  { from = \"One\", to = \"Two\", load = \"with-scene\" },\n"
                                            "  { from = \"Two\", to = \"Three\", load = \"with-scene\" },\n"
                                            "  { from = \"Three\", to = \"Four\", load = \"with-scene\" },\n"
                                            "  { from = \"Two\", to = \"Side\" },\n"
                                            "]\n")
                                            .graph;
    EXPECT_EQ(scenes_wanted(graph, "One"), (ostd::vector<std::string>{ "One", "Two" }));
    /// after one change the next is loaded, and the one left behind is no neighbour
    EXPECT_EQ(scenes_wanted(graph, "Two"), (ostd::vector<std::string>{ "Two", "Three" }));
    EXPECT_EQ(scenes_wanted(graph, "Three"), (ostd::vector<std::string>{ "Three", "Four" }));
    EXPECT_EQ(scenes_wanted(graph, "Four"), (ostd::vector<std::string>{ "Four" }));
    const std::vector<std::string> asked = { "Side" };
    EXPECT_EQ(scenes_wanted(graph, "Two", asked), (ostd::vector<std::string>{ "Two", "Three", "Side" }));
    EXPECT_EQ(scenes_wanted(graph, "Three", asked), (ostd::vector<std::string>{ "Three", "Four" }));
  }

  TEST_F(scene_transitions_tests, a_scenes_state_has_a_word_for_each_language) {
    EXPECT_EQ(scene_load_state_name(scene_load_state::NOT_LOADED), "not-loaded");
    EXPECT_EQ(scene_load_state_name(scene_load_state::LOADING), "loading");
    EXPECT_EQ(scene_load_state_name(scene_load_state::LOADED), "loaded");
    EXPECT_EQ(scene_load_state_name(scene_load_state::UNLOADING), "unloading");
    EXPECT_EQ(scene_load_state_name(scene_load_state::FAILED), "failed");
    EXPECT_EQ(scene_load_state_name(scene_load_state::UNKNOWN), "unknown");
  }

}  // namespace other
