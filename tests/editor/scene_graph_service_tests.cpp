/**
 * \file tests/editor/scene_graph_service_tests.cpp
 *
 * a project's scene graph as the editor changes it: each change written to the project
 * file and undone from an undo of the graph's own, and where its nodes are drawn kept in
 * the editor's folder beside the project file
 **/
#include <filesystem>
#include <fstream>
#include <iterator>

#include "other_test.hpp"
#include "services/graph_layout.hpp"
#include "services/scene_graph_service.hpp"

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
      "  { name = \"Menu\", path = \"game/scenes/menu.oscn\" },\n"
      "  { name = \"Level\", path = \"game/scenes/level.oscn\" },\n"
      "  { name = \"Credits\", path = \"game/scenes/credits.oscn\" },\n"
      "]\n"
      "\n"
      "# what follows the graph\n"
      "[scripting]\n"
      "lua-files = [ \"game/main.lua\" ]\n";

  }  // namespace

  class scene_graph_service_tests : public other_test {
   protected:
    void SetUp() override {
      other_test::SetUp();
      const std::string test_name = ::testing::UnitTest::GetInstance()->current_test_info()->name();
      folder = std::filesystem::temp_directory_path() / "other-scene-graph-service-tests" / test_name;
      std::error_code ec;
      std::filesystem::remove_all(folder, ec);
      std::filesystem::create_directories(folder);
      project_file = folder / "game.toml";
      write(project_file, kProject);
    }

    void TearDown() override {
      std::error_code ec;
      std::filesystem::remove_all(folder, ec);
      other_test::TearDown();
    }

    static void write(const filepath& file, const std::string_view text) {
      std::ofstream out(file, std::ios::binary | std::ios::trunc);
      out << text;
    }

    static std::string text_of(const filepath& file) {
      std::ifstream in(file, std::ios::binary);
      return std::string{ std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
    }

    /// the graph as the project file has it now
    scene_graph_description on_disk() const {
      return read_scene_graph(toml::parse(text_of(project_file))).graph;
    }

    filepath layout_file() const { return folder / ".other" / "scene-graph.toml"; }

    filepath folder;
    filepath project_file;
  };

  TEST_F(scene_graph_service_tests, the_graph_is_the_project_files) {
    scene_graph_service graph;
    EXPECT_FALSE(graph.has_project());
    EXPECT_TRUE(graph.graph().scenes.empty());
    EXPECT_FALSE(graph.apply("Add Transition", add_transition(graph.graph(), "Menu", "Level")).empty());

    const uint64_t before = graph.revision();
    graph.follow(project_file, 1);
    EXPECT_TRUE(graph.has_project());
    EXPECT_GT(graph.revision(), before);
    ASSERT_EQ(graph.graph().scenes.size(), 3u);
    EXPECT_EQ(graph.graph().starting_scene, "Menu");
    EXPECT_TRUE(graph.graph().transitions.empty());
    EXPECT_TRUE(graph.problems().empty());
    EXPECT_EQ(graph.layout_file(), layout_file());

    /// asked again with nothing changed, nothing is read and nothing is said to change
    const uint64_t read = graph.revision();
    graph.follow(project_file, 1);
    EXPECT_EQ(graph.revision(), read);
  }

  TEST_F(scene_graph_service_tests, a_change_is_written_to_the_project_file_and_nothing_else_of_it_is_touched) {
    scene_graph_service graph;
    int32_t told = 0;
    graph.file_was_written = [&told]() {
      ++told;
    };
    graph.follow(project_file, 1);

    const uint64_t before = graph.revision();
    EXPECT_TRUE(graph.apply("Add Transition", add_transition(graph.graph(), "Menu", "Level")).empty());
    EXPECT_GT(graph.revision(), before);
    EXPECT_EQ(told, 1);
    ASSERT_NE(graph.graph().transition("Menu", "Level"), nullptr);
    EXPECT_TRUE(on_disk() == graph.graph());

    const std::string text = text_of(project_file);
    EXPECT_NE(text.find("# a game\n"), std::string::npos);
    EXPECT_NE(text.find("# kept as it is"), std::string::npos);
    EXPECT_NE(text.find("# what follows the graph\n[scripting]\nlua-files = [ \"game/main.lua\" ]\n"), std::string::npos);

    /// a change that is refused changes nothing and writes nothing
    const std::string refusal = graph.apply("Add Transition", add_transition(graph.graph(), "Menu", "Level"));
    EXPECT_FALSE(refusal.empty());
    EXPECT_EQ(told, 1);
    EXPECT_EQ(text_of(project_file), text);
    /// and one that changes nothing is not a step
    EXPECT_TRUE(graph.apply("Change the Starting Scene", set_starting_scene(graph.graph(), "Menu")).empty());
    EXPECT_EQ(told, 1);
    EXPECT_EQ(graph.undo_name(), "Add Transition");
  }

  TEST_F(scene_graph_service_tests, each_change_is_a_step_of_the_graphs_own_undo) {
    scene_graph_service graph;
    graph.follow(project_file, 1);
    EXPECT_FALSE(graph.can_undo());

    ASSERT_TRUE(graph.apply("Add Transition", add_transition(graph.graph(), "Menu", "Level")).empty());
    ASSERT_TRUE(graph.apply("Add Exit Function", add_function(graph.graph(), { .scene = "Menu", .leads_to = "Level" }, { .written_in = language::LUA, .name = "fade_out" })).empty());
    EXPECT_TRUE(graph.can_undo());
    EXPECT_FALSE(graph.can_redo());
    EXPECT_EQ(graph.undo_name(), "Add Exit Function");

    graph.undo();
    ASSERT_NE(graph.graph().transition("Menu", "Level"), nullptr);
    EXPECT_TRUE(graph.graph().transition("Menu", "Level")->on_exit.empty());
    EXPECT_TRUE(on_disk() == graph.graph());
    EXPECT_EQ(graph.undo_name(), "Add Transition");

    graph.undo();
    EXPECT_TRUE(graph.graph().transitions.empty());
    EXPECT_TRUE(on_disk().transitions.empty());
    EXPECT_FALSE(graph.can_undo());
    EXPECT_TRUE(graph.can_redo());

    graph.redo();
    graph.redo();
    ASSERT_NE(graph.graph().transition("Menu", "Level"), nullptr);
    EXPECT_EQ(graph.graph().transition("Menu", "Level")->on_exit.size(), 1u);
    EXPECT_TRUE(on_disk() == graph.graph());
    EXPECT_FALSE(graph.can_redo());

    /// a change after an undo ends what could be done again
    graph.undo();
    ASSERT_TRUE(graph.apply("Change the Starting Scene", set_starting_scene(graph.graph(), "Level")).empty());
    EXPECT_FALSE(graph.can_redo());
    EXPECT_EQ(on_disk().starting_scene, "Level");
  }

  TEST_F(scene_graph_service_tests, several_changes_made_as_one_step_are_written_once_and_undone_together) {
    scene_graph_service graph;
    int32_t told = 0;
    graph.file_was_written = [&told]() {
      ++told;
    };
    graph.follow(project_file, 1);
    ASSERT_TRUE(graph.apply("Add Transition", add_transition(graph.graph(), "Menu", "Level")).empty());
    ASSERT_TRUE(graph.apply("Add Transition", add_transition(graph.graph(), "Level", "Menu")).empty());
    told = 0;

    graph.begin_step("Remove Transitions");
    EXPECT_TRUE(graph.apply("Remove Transition", remove_transition(graph.graph(), "Menu", "Level")).empty());
    /// the second is worked out from what the first left, and the file is as it was
    EXPECT_EQ(graph.graph().transitions.size(), 1u);
    EXPECT_EQ(on_disk().transitions.size(), 2u);
    EXPECT_TRUE(graph.apply("Remove Transition", remove_transition(graph.graph(), "Level", "Menu")).empty());
    EXPECT_EQ(told, 0);
    EXPECT_TRUE(graph.end_step().empty());

    EXPECT_EQ(told, 1);
    EXPECT_TRUE(graph.graph().transitions.empty());
    EXPECT_TRUE(on_disk().transitions.empty());
    EXPECT_EQ(graph.undo_name(), "Remove Transitions");
    graph.undo();
    EXPECT_EQ(graph.graph().transitions.size(), 2u);
    EXPECT_EQ(on_disk().transitions.size(), 2u);
  }

  TEST_F(scene_graph_service_tests, the_file_changed_by_hand_is_read_again_and_a_change_is_made_to_what_it_has_now) {
    scene_graph_service graph;
    graph.follow(project_file, 1);

    std::string by_hand{ kProject };
    by_hand.replace(by_hand.find("starting-scene = \"Menu\""), 23, "starting-scene = \"Credits\"");
    by_hand.replace(by_hand.find("# a game"), 8, "# a game, with a note");
    write(project_file, by_hand);

    /// until it is said to have changed, the graph is what was read
    graph.follow(project_file, 1);
    EXPECT_EQ(graph.graph().starting_scene, "Menu");
    const uint64_t before = graph.revision();
    graph.follow(project_file, 2);
    EXPECT_EQ(graph.graph().starting_scene, "Credits");
    EXPECT_GT(graph.revision(), before);

    ASSERT_TRUE(graph.apply("Add Transition", add_transition(graph.graph(), "Menu", "Level")).empty());
    EXPECT_EQ(on_disk().starting_scene, "Credits");
    EXPECT_NE(text_of(project_file).find("# a game, with a note"), std::string::npos);

    /// a file that cannot be read, as one caught half written, leaves the graph as it was
    write(project_file, "[scene-graph\nscenes = [");
    graph.follow(project_file, 3);
    EXPECT_EQ(graph.graph().scenes.size(), 3u);
    EXPECT_FALSE(graph.apply("Add Transition", add_transition(graph.graph(), "Level", "Menu")).empty());
    EXPECT_EQ(graph.graph().transition("Level", "Menu"), nullptr);
  }

  TEST_F(scene_graph_service_tests, what_the_file_says_wrong_is_kept_to_be_shown) {
    std::string wrong{ kProject };
    wrong.replace(wrong.find("]\n\n# what follows"), 2, "]\ntransitions = [ { from = \"Menu\", to = \"Nowhere\" }, { from = \"Menu\", to = \"Level\" } ]\n");
    write(project_file, wrong);

    scene_graph_service graph;
    graph.follow(project_file, 1);
    ASSERT_EQ(graph.problems().size(), 1u);
    EXPECT_NE(graph.problems()[0].find("Nowhere"), std::string::npos);
    EXPECT_EQ(graph.graph().transitions.size(), 1u);
  }

  TEST_F(scene_graph_service_tests, where_a_person_put_the_nodes_is_kept_beside_the_project_and_can_be_undone) {
    scene_graph_service graph;
    int32_t told = 0;
    graph.file_was_written = [&told]() {
      ++told;
    };
    graph.follow(project_file, 1);
    EXPECT_EQ(graph.layout().place_of("Menu"), nullptr);

    /// where the canvas put them by itself is known and nothing more: no file, no step
    graph.begin_places();
    graph.place("Menu", { 40.f, 40.f });
    graph.place("Level", { 300.f, 40.f });
    graph.place("Credits", { 40.f, 200.f });
    graph.end_places("Arrange", false);
    ASSERT_NE(graph.layout().place_of("Level"), nullptr);
    EXPECT_EQ(*graph.layout().place_of("Level"), (glm::vec2{ 300.f, 40.f }));
    EXPECT_FALSE(std::filesystem::exists(layout_file()));
    EXPECT_FALSE(graph.can_undo());

    /// a move is a person's: written, one step, and not a change of the project
    const std::string project_text = text_of(project_file);
    const uint64_t before = graph.revision();
    graph.begin_places();
    graph.place("Level", { 520.f, 120.f });
    graph.end_places("Move Scene", true);
    EXPECT_GT(graph.revision(), before);
    EXPECT_EQ(*graph.layout().place_of("Level"), (glm::vec2{ 520.f, 120.f }));
    ASSERT_TRUE(std::filesystem::exists(layout_file()));
    EXPECT_TRUE(read_graph_layout(text_of(layout_file())).layout == graph.layout());
    EXPECT_EQ(text_of(project_file), project_text);
    EXPECT_EQ(told, 0);
    EXPECT_EQ(graph.undo_name(), "Move Scene");

    graph.undo();
    EXPECT_EQ(*graph.layout().place_of("Level"), (glm::vec2{ 300.f, 40.f }));
    EXPECT_EQ(*read_graph_layout(text_of(layout_file())).layout.place_of("Level"), (glm::vec2{ 300.f, 40.f }));
    graph.redo();
    EXPECT_EQ(*graph.layout().place_of("Level"), (glm::vec2{ 520.f, 120.f }));

    /// places said that are the places there are, are no step
    graph.begin_places();
    graph.place("Level", { 520.f, 120.f });
    graph.end_places("Move Scene", true);
    graph.undo();
    EXPECT_EQ(*graph.layout().place_of("Level"), (glm::vec2{ 300.f, 40.f }));
  }

  TEST_F(scene_graph_service_tests, a_project_opens_with_its_nodes_where_they_were_left) {
    std::filesystem::create_directories(folder / ".other");
    write(layout_file(), "[[node]]\nname = \"Menu\"\nposition = [ 12.0, 34.0 ]\n\n[[node]]\nname = \"Gone\"\nposition = [ 5.0, 6.0 ]\n");

    scene_graph_service graph;
    graph.follow(project_file, 1);
    ASSERT_NE(graph.layout().place_of("Menu"), nullptr);
    EXPECT_EQ(*graph.layout().place_of("Menu"), (glm::vec2{ 12.f, 34.f }));
    EXPECT_EQ(graph.layout().place_of("Level"), nullptr);
    /// a scene the project no longer has keeps its place for when it is back
    EXPECT_NE(graph.layout().place_of("Gone"), nullptr);

    graph.begin_places();
    graph.place("Level", { 70.f, 80.f });
    graph.end_places("Move Scene", true);
    const graph_layout written = read_graph_layout(text_of(layout_file())).layout;
    EXPECT_NE(written.place_of("Gone"), nullptr);
    EXPECT_NE(written.place_of("Level"), nullptr);
  }

  TEST_F(scene_graph_service_tests, a_renamed_scene_keeps_its_place_and_the_rename_is_one_step) {
    scene_graph_service graph;
    graph.follow(project_file, 1);
    ASSERT_TRUE(graph.apply("Add Transition", add_transition(graph.graph(), "Menu", "Level")).empty());
    graph.begin_places();
    graph.place("Menu", { 40.f, 40.f });
    graph.place("Level", { 300.f, 40.f });
    graph.end_places("Move Scene", true);

    EXPECT_TRUE(graph.rename_scene("Level", "First Level").empty());
    EXPECT_NE(graph.graph().transition("Menu", "First Level"), nullptr);
    EXPECT_NE(on_disk().scene("First Level"), nullptr);
    EXPECT_EQ(graph.layout().place_of("Level"), nullptr);
    ASSERT_NE(graph.layout().place_of("First Level"), nullptr);
    EXPECT_EQ(*graph.layout().place_of("First Level"), (glm::vec2{ 300.f, 40.f }));
    EXPECT_NE(read_graph_layout(text_of(layout_file())).layout.place_of("First Level"), nullptr);
    EXPECT_EQ(graph.undo_name(), "Rename Scene");

    graph.undo();
    EXPECT_NE(on_disk().scene("Level"), nullptr);
    EXPECT_EQ(on_disk().scene("First Level"), nullptr);
    ASSERT_NE(graph.layout().place_of("Level"), nullptr);
    EXPECT_EQ(graph.layout().place_of("First Level"), nullptr);

    EXPECT_FALSE(graph.rename_scene("Level", "Menu").empty());
    EXPECT_FALSE(graph.rename_scene("Level", "").empty());
    EXPECT_NE(on_disk().scene("Level"), nullptr);
  }

  TEST_F(scene_graph_service_tests, a_scene_of_a_file_that_is_there_is_added_and_one_that_is_not_is_refused) {
    scene_graph_service graph;
    graph.follow(project_file, 1);
    std::filesystem::create_directories(folder / "scenes");
    const filepath shop = folder / "scenes" / "shop.oscn";
    write(shop, "[scene]\nname = \"shop\"\n");
    write(folder / "scenes" / "notes.txt", "not a scene");

    EXPECT_TRUE(graph.add_scene("Shop", shop).empty());
    ASSERT_NE(graph.graph().scene("Shop"), nullptr);
    ASSERT_NE(on_disk().scene("Shop"), nullptr);
    /// the file is where the project file says it is
    EXPECT_TRUE(std::filesystem::equivalent(on_disk().scene("Shop")->path, shop));
    EXPECT_EQ(graph.undo_name(), "Add Scene");

    EXPECT_FALSE(graph.add_scene("Gone", folder / "scenes" / "gone.oscn").empty());
    EXPECT_FALSE(graph.add_scene("Notes", folder / "scenes" / "notes.txt").empty());
    EXPECT_FALSE(graph.add_scene("Shop Again", shop).empty());
    EXPECT_FALSE(graph.add_scene("Menu", shop).empty());
    EXPECT_EQ(on_disk().scenes.size(), 4u);

    graph.undo();
    EXPECT_EQ(on_disk().scene("Shop"), nullptr);
    /// taking a scene out of the project, by an undo too, leaves its file
    EXPECT_TRUE(std::filesystem::exists(shop));
    graph.redo();
    EXPECT_NE(on_disk().scene("Shop"), nullptr);
  }

  TEST_F(scene_graph_service_tests, a_new_scene_is_a_file_written_under_the_projects_scenes_and_never_over_one) {
    scene_graph_service graph;
    graph.follow(project_file, 1);
    const filepath file = folder / "assets" / "scenes" / "boss-fight-2.oscn";
    EXPECT_EQ(graph.new_scene_file("Boss Fight  2!"), file);
    EXPECT_EQ(graph.new_scene_file("???").filename(), filepath{ "scene.oscn" });

    EXPECT_TRUE(graph.add_new_scene("Boss Fight  2!").empty());
    ASSERT_TRUE(std::filesystem::exists(file));
    /// it is a scene a game can show: it has a camera that is the main one
    const std::string text = text_of(file);
    EXPECT_NE(text.find("main-camera"), std::string::npos);
    EXPECT_NO_THROW(static_cast<void>(toml::parse(text)));
    ASSERT_NE(on_disk().scene("Boss Fight  2!"), nullptr);
    EXPECT_TRUE(std::filesystem::equivalent(on_disk().scene("Boss Fight  2!")->path, file));
    EXPECT_EQ(graph.undo_name(), "Add New Scene");

    /// a name that is refused leaves no file
    EXPECT_FALSE(graph.add_new_scene("Menu").empty());
    EXPECT_FALSE(graph.add_new_scene("").empty());
    EXPECT_FALSE(std::filesystem::exists(folder / "assets" / "scenes" / "menu.oscn"));

    /// a file that is there is not written over
    write(folder / "assets" / "scenes" / "kept.oscn", "mine");
    EXPECT_FALSE(graph.add_new_scene("Kept").empty());
    EXPECT_EQ(text_of(folder / "assets" / "scenes" / "kept.oscn"), "mine");
    EXPECT_EQ(on_disk().scene("Kept"), nullptr);

    /// an undo takes the scene out of the project and leaves the file it wrote
    graph.undo();
    EXPECT_EQ(on_disk().scene("Boss Fight  2!"), nullptr);
    EXPECT_TRUE(std::filesystem::exists(file));
  }

  TEST_F(scene_graph_service_tests, a_scene_added_by_its_name_alone_has_its_file_in_the_projects_scenes) {
    scene_graph_service graph;
    graph.follow(project_file, 1);
    const filepath written = folder / "assets" / "scenes" / "boss-room.oscn";

    /// no such file yet: it is written new
    EXPECT_TRUE(graph.add_scene("Boss Room", {}).empty());
    ASSERT_TRUE(std::filesystem::exists(written));
    EXPECT_NE(text_of(written).find("main-camera"), std::string::npos);
    ASSERT_NE(on_disk().scene("Boss Room"), nullptr);
    EXPECT_TRUE(std::filesystem::equivalent(on_disk().scene("Boss Room")->path, written));
    EXPECT_EQ(graph.undo_name(), "Add New Scene");

    /// a file of that name that is there is the scene's, as it is: it is not written over
    const filepath there = folder / "assets" / "scenes" / "shop.oscn";
    write(there, "[scene]\nname = \"mine\"\n");
    EXPECT_TRUE(graph.add_scene("Shop", {}).empty());
    EXPECT_EQ(text_of(there), "[scene]\nname = \"mine\"\n");
    ASSERT_NE(on_disk().scene("Shop"), nullptr);
    EXPECT_TRUE(std::filesystem::equivalent(on_disk().scene("Shop")->path, there));
    EXPECT_EQ(graph.undo_name(), "Add Scene");

    /// taken out and added by name again, it is the same file again
    ASSERT_TRUE(graph.remove_scene("Boss Room").empty());
    const std::string kept = text_of(written);
    EXPECT_TRUE(graph.add_scene("Boss Room", {}).empty());
    EXPECT_EQ(text_of(written), kept);
    EXPECT_NE(on_disk().scene("Boss Room"), nullptr);

    /// a name a scene cannot have is refused whichever way its file would have come
    EXPECT_FALSE(graph.add_scene("", {}).empty());
    EXPECT_FALSE(graph.add_scene("Menu", {}).empty());
    EXPECT_FALSE(std::filesystem::exists(folder / "assets" / "scenes" / "menu.oscn"));
    EXPECT_FALSE(std::filesystem::exists(folder / "assets" / "scenes" / "scene.oscn"));
  }

  TEST_F(scene_graph_service_tests, a_scene_is_taken_out_with_its_ways_but_not_the_one_in_the_editor) {
    scene_graph_service graph;
    graph.standing_of = [](const std::string_view name) -> scene_graph_service::scene_standing {
      return { .active = name == "Credits", .loaded = scene_load_state::LOADED };
    };
    graph.follow(project_file, 1);
    ASSERT_TRUE(graph.apply("Add Transition", add_transition(graph.graph(), "Menu", "Level")).empty());
    ASSERT_TRUE(graph.apply("Add Transition", add_transition(graph.graph(), "Level", "Credits")).empty());
    graph.begin_places();
    graph.place("Level", { 300.f, 40.f });
    graph.end_places("Move Scene", true);

    const std::string active = graph.remove_scene("Credits");
    EXPECT_NE(active.find("in the editor"), std::string::npos);
    EXPECT_FALSE(graph.remove_scene("Menu").empty());
    EXPECT_EQ(on_disk().scenes.size(), 3u);

    EXPECT_TRUE(graph.remove_scene("Level").empty());
    EXPECT_EQ(on_disk().scene("Level"), nullptr);
    EXPECT_TRUE(on_disk().transitions.empty());
    EXPECT_EQ(graph.undo_name(), "Remove Scene");
    /// its place is kept for when it is back
    EXPECT_NE(graph.layout().place_of("Level"), nullptr);

    graph.undo();
    EXPECT_NE(on_disk().scene("Level"), nullptr);
    EXPECT_EQ(on_disk().transitions.size(), 2u);
    EXPECT_EQ(*graph.layout().place_of("Level"), (glm::vec2{ 300.f, 40.f }));
  }

  TEST_F(scene_graph_service_tests, another_project_is_another_graph_with_an_undo_of_its_own) {
    scene_graph_service graph;
    graph.follow(project_file, 1);
    ASSERT_TRUE(graph.apply("Add Transition", add_transition(graph.graph(), "Menu", "Level")).empty());
    graph.begin_places();
    graph.place("Menu", { 40.f, 40.f });
    graph.end_places("Move Scene", true);
    ASSERT_TRUE(graph.can_undo());

    const filepath other_file = folder / "other" / "other.toml";
    std::filesystem::create_directories(other_file.parent_path());
    write(other_file, "[scene-graph]\nstarting-scene = \"Only\"\nscenes = [ { name = \"Only\", path = \"only.oscn\" } ]\n");
    graph.follow(other_file, 1);
    EXPECT_FALSE(graph.can_undo());
    ASSERT_EQ(graph.graph().scenes.size(), 1u);
    EXPECT_EQ(graph.layout().place_of("Menu"), nullptr);
    EXPECT_EQ(graph.layout_file(), folder / "other" / ".other" / "scene-graph.toml");

    graph.follow(std::nullopt, 0);
    EXPECT_FALSE(graph.has_project());
    EXPECT_TRUE(graph.graph().scenes.empty());
  }

  class graph_layout_tests : public other_test {};

  TEST_F(graph_layout_tests, a_layout_reads_back_as_it_was_written) {
    graph_layout layout;
    layout.place("Menu", { 40.f, 40.f });
    layout.place("A \"quoted\" \\ name", { -12.5f, 300.f });
    layout.place("Menu", { 41.f, 42.f });
    ASSERT_EQ(layout.nodes.size(), 2u);

    const graph_layout_reading read = read_graph_layout(graph_layout_text(layout));
    EXPECT_TRUE(read.problems.empty());
    EXPECT_TRUE(read.layout == layout);
    EXPECT_EQ(*read.layout.place_of("Menu"), (glm::vec2{ 41.f, 42.f }));
    EXPECT_EQ(read.layout.place_of("Level"), nullptr);
    EXPECT_TRUE(read_graph_layout(graph_layout_text({})).layout.nodes.empty());
  }

  TEST_F(graph_layout_tests, a_row_that_is_wrong_is_left_out_and_the_rest_is_read) {
    const graph_layout_reading read = read_graph_layout(
      "[[node]]\nname = \"Menu\"\nposition = [ 1.0, 2.0 ]\n"
      "[[node]]\nname = \"No Place\"\n"
      "[[node]]\nname = \"Three\"\nposition = [ 1.0, 2.0, 3.0 ]\n"
      "[[node]]\nposition = [ 1.0, 2.0 ]\n"
      "[[node]]\nname = \"Menu\"\nposition = [ 9.0, 9.0 ]\n"
      "[[node]]\nname = \"Whole Numbers\"\nposition = [ 7, 8 ]\n");
    EXPECT_EQ(read.problems.size(), 4u);
    ASSERT_EQ(read.layout.nodes.size(), 2u);
    EXPECT_EQ(*read.layout.place_of("Menu"), (glm::vec2{ 1.f, 2.f }));
    EXPECT_EQ(*read.layout.place_of("Whole Numbers"), (glm::vec2{ 7.f, 8.f }));

    /// a file that is not one at all gives no layout and says so
    const graph_layout_reading broken = read_graph_layout("[[node\nname =");
    EXPECT_TRUE(broken.layout.nodes.empty());
    EXPECT_EQ(broken.problems.size(), 1u);
    EXPECT_TRUE(read_graph_layout("").problems.empty());
  }

  TEST_F(graph_layout_tests, a_place_goes_with_its_node_to_a_new_name) {
    graph_layout layout;
    layout.place("Menu", { 1.f, 2.f });
    layout.place("Level", { 3.f, 4.f });
    layout.rename("Menu", "Title");
    EXPECT_EQ(layout.place_of("Menu"), nullptr);
    EXPECT_EQ(*layout.place_of("Title"), (glm::vec2{ 1.f, 2.f }));
    /// over whatever had that name
    layout.rename("Title", "Level");
    ASSERT_EQ(layout.nodes.size(), 1u);
    EXPECT_EQ(*layout.place_of("Level"), (glm::vec2{ 1.f, 2.f }));
    layout.rename("Nothing", "Something");
    EXPECT_EQ(layout.nodes.size(), 1u);

    EXPECT_EQ(editor_data_folder("projects/game/game.toml"), filepath{ "projects/game/.other" });
  }

}  // namespace other
