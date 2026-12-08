/**
 * \file tests/editor/scene_graph_edits_tests.cpp
 *
 * the changes an editor makes to a project's scenes and the ways between them: what each
 * gives back, and what each refuses
 **/
#include "other_test.hpp"
#include "services/scene_graph_edits.hpp"

namespace other {
  namespace {

    using language = transition_function::language;

    /// Menu, Level and Credits. Menu leads to Level with a function each way, and back
    scene_graph_description three_scenes() {
      scene_graph_description graph;
      graph.starting_scene = "Menu";
      graph.scenes.push_back({ .name = "Menu", .path = "game/scenes/menu.oscn" });
      graph.scenes.push_back({ .name = "Level", .path = "game/scenes/level.oscn" });
      graph.scenes.push_back({ .name = "Credits", .path = "game/scenes/credits.oscn" });
      graph.scenes[0].on_exit.push_back({ .written_in = language::LUA, .name = "leave_menu" });

      scene_transition there = { .from = "Menu", .to = "Level" };
      there.on_exit.push_back({ .written_in = language::LUA, .name = "fade_out" });
      there.on_exit.push_back({ .written_in = language::OCMD, .name = "count_exit" });
      there.on_enter.push_back({ .written_in = language::DOTNET, .name = "Levels.Begin" });
      graph.transitions.push_back(std::move(there));
      graph.transitions.push_back({ .from = "Level", .to = "Menu" });
      return graph;
    }

    std::vector<std::string> names_of(const ostd::vector<transition_function>& functions) {
      std::vector<std::string> names;
      for (const transition_function& function : functions) {
        names.push_back(std::format("{}:{}", transition_language_key(function.written_in), function.name));
      }
      return names;
    }

    const function_list_place kMenuToLevelOut = { .scene = "Menu", .leads_to = "Level", .on_enter = false };
    const function_list_place kMenuToLevelIn = { .scene = "Menu", .leads_to = "Level", .on_enter = true };
    const function_list_place kMenuOut = { .scene = "Menu", .leads_to = "", .on_enter = false };
    const function_list_place kLevelIn = { .scene = "Level", .leads_to = "", .on_enter = true };

  }  // namespace

  class scene_graph_edits_tests : public other_test {};

  TEST_F(scene_graph_edits_tests, a_way_is_added_between_two_scenes_of_the_project_once) {
    const scene_graph_description graph = three_scenes();
    const scene_graph_edit added = add_transition(graph, "Menu", "Credits");
    ASSERT_TRUE(added);
    EXPECT_TRUE(added.refusal.empty());
    ASSERT_EQ(added.graph->transitions.size(), 3u);
    const scene_transition* edge = added.graph->transition("Menu", "Credits");
    ASSERT_NE(edge, nullptr);
    EXPECT_TRUE(edge->on_exit.empty());
    EXPECT_TRUE(edge->on_enter.empty());
    /// a new way loads its scene when it is asked for
    EXPECT_TRUE(edge->load_when_asked);
    /// what was given is not what was changed
    EXPECT_EQ(graph.transitions.size(), 2u);

    /// the other way is another way
    EXPECT_TRUE(add_transition(*added.graph, "Credits", "Menu"));

    const scene_graph_edit twice = add_transition(graph, "Menu", "Level");
    EXPECT_FALSE(twice);
    EXPECT_FALSE(twice.refusal.empty());
    EXPECT_FALSE(add_transition(graph, "Menu", "Menu"));
    EXPECT_FALSE(add_transition(graph, "Menu", "Nowhere"));
    EXPECT_FALSE(add_transition(graph, "Nowhere", "Menu"));
  }

  TEST_F(scene_graph_edits_tests, a_way_is_removed_with_its_functions_and_the_rest_stay) {
    const scene_graph_description graph = three_scenes();
    const scene_graph_edit removed = remove_transition(graph, "Menu", "Level");
    ASSERT_TRUE(removed);
    EXPECT_EQ(removed.graph->transition("Menu", "Level"), nullptr);
    EXPECT_NE(removed.graph->transition("Level", "Menu"), nullptr);
    EXPECT_EQ(names_of(removed.graph->scenes[0].on_exit), (std::vector<std::string>{ "lua:leave_menu" }));

    EXPECT_FALSE(remove_transition(graph, "Menu", "Credits"));
    EXPECT_FALSE(remove_transition(*removed.graph, "Menu", "Level"));
  }

  TEST_F(scene_graph_edits_tests, when_a_scene_loads_is_a_thing_of_its_edge) {
    const scene_graph_description graph = three_scenes();
    const scene_graph_edit with_scene = set_load_when_asked(graph, "Menu", "Level", false);
    ASSERT_TRUE(with_scene);
    EXPECT_FALSE(with_scene.graph->transition("Menu", "Level")->load_when_asked);
    EXPECT_TRUE(with_scene.graph->transition("Level", "Menu")->load_when_asked);
    EXPECT_TRUE(set_load_when_asked(*with_scene.graph, "Menu", "Level", true).graph->transition("Menu", "Level")->load_when_asked);
    EXPECT_FALSE(set_load_when_asked(graph, "Menu", "Credits", false));
  }

  TEST_F(scene_graph_edits_tests, the_starting_scene_is_one_of_the_projects) {
    const scene_graph_description graph = three_scenes();
    const scene_graph_edit moved = set_starting_scene(graph, "Level");
    ASSERT_TRUE(moved);
    EXPECT_EQ(moved.graph->starting_scene, "Level");
    EXPECT_FALSE(set_starting_scene(graph, "Nowhere"));
  }

  TEST_F(scene_graph_edits_tests, a_renamed_scene_is_renamed_wherever_it_is_named) {
    const scene_graph_description graph = three_scenes();
    const scene_graph_edit renamed = rename_scene(graph, "Menu", "Title Screen");
    ASSERT_TRUE(renamed);
    EXPECT_EQ(renamed.graph->scene("Menu"), nullptr);
    ASSERT_NE(renamed.graph->scene("Title Screen"), nullptr);
    /// its file and its own functions go with it
    EXPECT_EQ(renamed.graph->scene("Title Screen")->path, "game/scenes/menu.oscn");
    EXPECT_EQ(names_of(renamed.graph->scene("Title Screen")->on_exit), (std::vector<std::string>{ "lua:leave_menu" }));
    EXPECT_EQ(renamed.graph->starting_scene, "Title Screen");
    ASSERT_NE(renamed.graph->transition("Title Screen", "Level"), nullptr);
    EXPECT_EQ(renamed.graph->transition("Title Screen", "Level")->on_exit.size(), 2u);
    EXPECT_NE(renamed.graph->transition("Level", "Title Screen"), nullptr);
    EXPECT_EQ(renamed.graph->scenes.size(), 3u);
    EXPECT_EQ(renamed.graph->transitions.size(), 2u);

    /// a scene that is not the starting scene leaves the starting scene alone
    EXPECT_EQ(rename_scene(graph, "Level", "First Level").graph->starting_scene, "Menu");
    /// its own name again is no change and is not refused
    const scene_graph_edit same = rename_scene(graph, "Menu", "Menu");
    ASSERT_TRUE(same);
    EXPECT_TRUE(*same.graph == graph);
  }

  TEST_F(scene_graph_edits_tests, a_name_that_cannot_be_a_scenes_is_refused) {
    const scene_graph_description graph = three_scenes();
    EXPECT_FALSE(rename_scene(graph, "Menu", ""));
    EXPECT_FALSE(rename_scene(graph, "Menu", "Level"));
    EXPECT_FALSE(rename_scene(graph, "Menu", " Menu"));
    EXPECT_FALSE(rename_scene(graph, "Menu", "Menu "));
    EXPECT_FALSE(rename_scene(graph, "Menu", "Two\nLines"));
    EXPECT_FALSE(rename_scene(graph, "Nowhere", "Somewhere"));
    for (const std::string_view name : { "", "Level", " Menu", "Two\nLines" }) {
      EXPECT_FALSE(rename_scene(graph, "Menu", name).refusal.empty()) << name;
    }
  }

  TEST_F(scene_graph_edits_tests, a_scene_is_added_with_a_name_and_a_file_of_its_own) {
    const scene_graph_description graph = three_scenes();
    const scene_graph_edit added = add_scene(graph, "Shop", "game\\scenes\\shop.oscn");
    ASSERT_TRUE(added);
    ASSERT_EQ(added.graph->scenes.size(), 4u);
    const project_scene_row* shop = added.graph->scene("Shop");
    ASSERT_NE(shop, nullptr);
    /// written as a project file writes a file, whichever way it was given
    EXPECT_EQ(shop->path, "game/scenes/shop.oscn");
    EXPECT_TRUE(shop->on_exit.empty() && shop->on_enter.empty());
    /// last in the list, with no way to or from it, and the rest as it was
    EXPECT_EQ(added.graph->scenes.back().name, "Shop");
    EXPECT_EQ(added.graph->transitions.size(), 2u);
    EXPECT_EQ(added.graph->starting_scene, "Menu");

    EXPECT_FALSE(add_scene(graph, "Menu", "game/scenes/shop.oscn"));
    EXPECT_FALSE(add_scene(graph, "", "game/scenes/shop.oscn"));
    EXPECT_FALSE(add_scene(graph, " Shop", "game/scenes/shop.oscn"));
    EXPECT_FALSE(add_scene(graph, "Shop", ""));
    /// a file that is a scene's already, however it is written
    EXPECT_FALSE(add_scene(graph, "Shop", "game/scenes/menu.oscn"));
    EXPECT_FALSE(add_scene(graph, "Shop", "game\\scenes\\menu.oscn"));
    /// and a file named as another scene's is, in another folder: one scene to the engine
    const scene_graph_edit alike = add_scene(graph, "Shop", "other/place/menu.oscn");
    EXPECT_FALSE(alike);
    EXPECT_NE(alike.refusal.find("Menu"), std::string::npos);
  }

  TEST_F(scene_graph_edits_tests, a_scene_is_taken_out_with_every_way_to_and_from_it) {
    scene_graph_description graph = three_scenes();
    graph = *add_transition(graph, "Level", "Credits").graph;
    graph = *add_transition(graph, "Credits", "Menu").graph;

    const scene_graph_edit removed = remove_scene(graph, "Level");
    ASSERT_TRUE(removed);
    EXPECT_EQ(removed.graph->scene("Level"), nullptr);
    EXPECT_EQ(removed.graph->scenes.size(), 2u);
    /// Menu to Level, Level to Menu and Level to Credits go; Credits to Menu stays
    ASSERT_EQ(removed.graph->transitions.size(), 1u);
    EXPECT_NE(removed.graph->transition("Credits", "Menu"), nullptr);
    EXPECT_EQ(names_of(removed.graph->scene("Menu")->on_exit), (std::vector<std::string>{ "lua:leave_menu" }));

    /// the starting scene stays until another is that
    const scene_graph_edit starting = remove_scene(graph, "Menu");
    EXPECT_FALSE(starting);
    EXPECT_FALSE(starting.refusal.empty());
    EXPECT_TRUE(remove_scene(*set_starting_scene(graph, "Credits").graph, "Menu"));
    EXPECT_FALSE(remove_scene(graph, "Nowhere"));

    /// put back, it is a scene with no ways: what an undo is for
    const scene_graph_edit back = add_scene(*removed.graph, "Level", "game/scenes/level.oscn");
    ASSERT_TRUE(back);
    EXPECT_EQ(back.graph->transitions.size(), 1u);
  }

  TEST_F(scene_graph_edits_tests, a_function_is_added_to_the_end_of_a_list_or_at_a_place_of_it) {
    const scene_graph_description graph = three_scenes();
    const scene_graph_edit at_end = add_function(graph, kMenuToLevelOut, { .written_in = language::DOTNET, .name = "Levels.Leave" });
    ASSERT_TRUE(at_end);
    EXPECT_EQ(names_of(at_end.graph->transition("Menu", "Level")->on_exit), (std::vector<std::string>{ "lua:fade_out", "ocmd:count_exit", "dotnet:Levels.Leave" }));
    /// the list beside it is another list
    EXPECT_EQ(names_of(at_end.graph->transition("Menu", "Level")->on_enter), (std::vector<std::string>{ "dotnet:Levels.Begin" }));

    const scene_graph_edit first = add_function(graph, kMenuToLevelOut, { .written_in = language::LUA, .name = "first" }, 0);
    ASSERT_TRUE(first);
    EXPECT_EQ(names_of(first.graph->transition("Menu", "Level")->on_exit), (std::vector<std::string>{ "lua:first", "lua:fade_out", "ocmd:count_exit" }));

    /// a scene's own lists, and a list that had nothing
    const scene_graph_edit on_scene = add_function(graph, kLevelIn, { .written_in = language::OCMD, .name = "arrive" });
    ASSERT_TRUE(on_scene);
    EXPECT_EQ(names_of(on_scene.graph->scene("Level")->on_enter), (std::vector<std::string>{ "ocmd:arrive" }));
    EXPECT_TRUE(on_scene.graph->scene("Level")->on_exit.empty());

    /// the same function twice runs twice: it is not refused
    EXPECT_TRUE(add_function(graph, kMenuToLevelOut, { .written_in = language::LUA, .name = "fade_out" }));
  }

  TEST_F(scene_graph_edits_tests, a_function_with_no_name_or_no_list_is_refused) {
    const scene_graph_description graph = three_scenes();
    EXPECT_FALSE(add_function(graph, kMenuToLevelOut, { .written_in = language::LUA, .name = "" }));
    EXPECT_FALSE(add_function(graph, kMenuToLevelOut, { .written_in = language::LUA, .name = "  " }));
    EXPECT_FALSE(add_function(graph, kMenuToLevelOut, { .written_in = language::LUA, .name = "two\nlines" }));
    EXPECT_FALSE(add_function(graph, { .scene = "Menu", .leads_to = "Credits" }, { .written_in = language::LUA, .name = "f" }));
    EXPECT_FALSE(add_function(graph, { .scene = "Nowhere" }, { .written_in = language::LUA, .name = "f" }));
    EXPECT_FALSE(set_function(graph, kMenuToLevelOut, 0, { .written_in = language::LUA, .name = "" }));
  }

  TEST_F(scene_graph_edits_tests, a_function_is_taken_out_moved_and_changed_by_its_place) {
    const scene_graph_description graph = three_scenes();
    const scene_graph_edit removed = remove_function(graph, kMenuToLevelOut, 0);
    ASSERT_TRUE(removed);
    EXPECT_EQ(names_of(removed.graph->transition("Menu", "Level")->on_exit), (std::vector<std::string>{ "ocmd:count_exit" }));
    EXPECT_FALSE(remove_function(graph, kMenuToLevelOut, 2));
    EXPECT_FALSE(remove_function(graph, kLevelIn, 0));

    scene_graph_description longer = *add_function(graph, kMenuToLevelOut, { .written_in = language::DOTNET, .name = "Levels.Leave" }).graph;
    const scene_graph_edit down = move_function(longer, kMenuToLevelOut, 0, 2);
    ASSERT_TRUE(down);
    EXPECT_EQ(names_of(down.graph->transition("Menu", "Level")->on_exit), (std::vector<std::string>{ "ocmd:count_exit", "dotnet:Levels.Leave", "lua:fade_out" }));
    const scene_graph_edit up = move_function(longer, kMenuToLevelOut, 2, 0);
    ASSERT_TRUE(up);
    EXPECT_EQ(names_of(up.graph->transition("Menu", "Level")->on_exit), (std::vector<std::string>{ "dotnet:Levels.Leave", "lua:fade_out", "ocmd:count_exit" }));
    EXPECT_TRUE(*move_function(longer, kMenuToLevelOut, 1, 1).graph == longer);
    EXPECT_FALSE(move_function(longer, kMenuToLevelOut, 0, 3));
    EXPECT_FALSE(move_function(longer, kMenuToLevelOut, 3, 0));

    const scene_graph_edit changed = set_function(graph, kMenuToLevelIn, 0, { .written_in = language::LUA, .name = "begin_level" });
    ASSERT_TRUE(changed);
    EXPECT_EQ(names_of(changed.graph->transition("Menu", "Level")->on_enter), (std::vector<std::string>{ "lua:begin_level" }));
    EXPECT_FALSE(set_function(graph, kMenuToLevelIn, 1, { .written_in = language::LUA, .name = "begin_level" }));
  }

  TEST_F(scene_graph_edits_tests, a_list_is_found_by_its_place) {
    const scene_graph_description graph = three_scenes();
    ASSERT_NE(function_list(graph, kMenuToLevelOut), nullptr);
    EXPECT_EQ(function_list(graph, kMenuToLevelOut)->size(), 2u);
    EXPECT_EQ(function_list(graph, kMenuToLevelIn)->size(), 1u);
    EXPECT_EQ(function_list(graph, kMenuOut)->size(), 1u);
    EXPECT_TRUE(function_list(graph, kLevelIn)->empty());
    EXPECT_EQ(function_list(graph, { .scene = "Menu", .leads_to = "Credits" }), nullptr);
    EXPECT_EQ(function_list(graph, { .scene = "Nowhere" }), nullptr);
  }

  TEST_F(scene_graph_edits_tests, what_an_edit_gives_is_what_the_project_file_reads_back) {
    constexpr std::string_view kFile =
      "[scene-graph]\n"
      "starting-scene = \"Menu\"\n"
      "scenes = [\n"
      "  { name = \"Menu\", path = \"game/scenes/menu.oscn\" },\n"
      "  { name = \"Level\", path = \"game/scenes/level.oscn\" },\n"
      "]\n";
    scene_graph_description graph = read_scene_graph(toml::parse(kFile)).graph;
    graph = *add_transition(graph, "Menu", "Level").graph;
    graph = *add_function(graph, { .scene = "Menu", .leads_to = "Level" }, { .written_in = language::DOTNET, .name = "Levels.Begin" }).graph;
    graph = *set_load_when_asked(graph, "Menu", "Level", false).graph;
    graph = *rename_scene(graph, "Level", "First \"Level\"").graph;
    graph = *set_starting_scene(graph, "First \"Level\"").graph;

    const opt<std::string> written = write_scene_graph(kFile, graph);
    ASSERT_TRUE(written.has_value());
    const scene_graph_reading read = read_scene_graph(toml::parse(*written));
    EXPECT_TRUE(read.problems.empty());
    EXPECT_TRUE(read.graph == graph);
  }

}  // namespace other
