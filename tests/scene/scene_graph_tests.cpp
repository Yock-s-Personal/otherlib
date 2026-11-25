/**
 * \file tests/scene/scene_graph_tests.cpp
 *
 * the scenes of a project found by name, by file and by id: a scene's id is made from its
 * name and is not the number of its place in the graph
 **/
#include <fstream>

#include "scene/scene.hpp"
#include "scene/scene_graph.hpp"

#include "other_test.hpp"

namespace other {

  class scene_graph_tests : public other_test {
   protected:
    bool script_and_physics() const override { return true; }
  };

  TEST_F(scene_graph_tests, a_scene_is_found_by_the_name_it_was_made_with) {
    scene_graph graph;
    const auto [main_id, main] = graph.create_new_scene("main");
    const auto [second_id, second] = graph.create_new_scene("second");
    ASSERT_NE(main, nullptr);
    ASSERT_NE(second, nullptr);
    ASSERT_NE(main, second);

    EXPECT_EQ(graph.find_scene(std::string{ "main" }), main);
    EXPECT_EQ(graph.find_scene(std::string{ "second" }), second);
    EXPECT_EQ(graph.find_scene(std::string{ "second" })->name, "second");
    /// by name and by id are one scene
    EXPECT_EQ(graph.find_scene(second_id), second);
    EXPECT_EQ(graph.get_id_of_scene("second"), second_id);
    EXPECT_EQ(second->id, second_id);
  }

  TEST_F(scene_graph_tests, a_scene_is_found_by_the_file_it_is_named_after) {
    scene_graph graph;
    graph.create_new_scene("main");
    const auto [second_id, second] = graph.create_new_scene("second");

    EXPECT_EQ(graph.find_scene(filepath{ "game/assets/scenes/second.oscn" }), second);
    EXPECT_EQ(graph.find_scene(filepath{ "second.oscnb" }), second);
  }

  TEST_F(scene_graph_tests, a_name_no_scene_has_finds_nothing) {
    scene_graph graph;
    EXPECT_EQ(graph.find_scene(std::string{ "main" }), nullptr);

    graph.create_new_scene("main");
    EXPECT_EQ(graph.find_scene(std::string{ "second" }), nullptr);
    EXPECT_EQ(graph.find_scene(std::string{ "" }), nullptr);
    EXPECT_EQ(graph.find_scene(filepath{ "game/assets/scenes/second.oscn" }), nullptr);
    EXPECT_NE(graph.find_scene(std::string{ "main" }), nullptr);
  }

  TEST_F(scene_graph_tests, a_scene_that_was_removed_is_not_found) {
    scene_graph graph;
    const auto [main_id, main] = graph.create_new_scene("main");
    const auto [second_id, second] = graph.create_new_scene("second");

    graph.remove_scene(main_id);
    EXPECT_EQ(graph.find_scene(std::string{ "main" }), nullptr);
    ASSERT_NE(graph.find_scene(std::string{ "second" }), nullptr);
    EXPECT_EQ(graph.find_scene(std::string{ "second" })->id, second_id);
  }

  TEST_F(scene_graph_tests, a_file_loaded_twice_is_one_scene) {
    const filepath folder = std::filesystem::temp_directory_path() / "other-scene-graph-tests";
    std::filesystem::create_directories(folder);
    const filepath file = folder / "arena.oscn";
    std::ofstream{ file } << "# a scene\n";

    scene_graph graph;
    graph.create_new_scene("main");
    const auto [first_id, first] = graph.load_scene(file);
    const auto [again_id, again] = graph.load_scene(file);
    ASSERT_NE(first, nullptr);
    EXPECT_EQ(again_id, first_id);
    EXPECT_EQ(again, first) << "the scene that is already there is what a second load is given";
    EXPECT_EQ(graph.find_scene(file), first);

    std::error_code ec;
    std::filesystem::remove_all(folder, ec);
  }

}  // namespace other
