/**
 * \file tests/project/scene_recovery_tests.cpp
 *
 * a scene a project dropped because it could not be loaded, and trying it again: what it
 * leaves and comes back to among the project's scenes, its load errors and its starting
 * scene
 **/
#include <filesystem>
#include <fstream>

#include "project/project.hpp"
#include "project/project_file_changes.hpp"

#include "other_test.hpp"

namespace other {

  class scene_recovery_tests : public other_test {
   public:
    void SetUp() override {
      other_test::SetUp();
      folder = std::filesystem::temp_directory_path() / "other-scene-recovery-tests";
      std::filesystem::remove_all(folder);
      std::filesystem::create_directories(folder);

      for (const std::string_view name : { "Main", "Second", "Third" }) {
        const filepath file = file_of(name);
        listed.push_back({ .name = std::string{ name }, .path = file.generic_string() });
        scenes.push_back({ .name = std::string{ name }, .path = file, .scene_id = id_of(name) });
        write(name);
      }
      starting_scene_id = id_of("Main");
    }

    void TearDown() override {
      std::error_code ec;
      std::filesystem::remove_all(folder, ec);
      other_test::TearDown();
    }

   protected:
    filepath folder;
    ostd::vector<project_scene_name> listed;
    ostd::vector<project::scene> scenes;
    ostd::vector<dropped_scene> dropped;
    ostd::vector<load_error> errors;
    natural_t starting_scene_id = 0;

    filepath file_of(const std::string_view name) const {
      return folder / std::format("{}.oscn", name);
    }

    /// as a project numbers a scene: by its file's name
    static natural_t id_of(const std::string_view name) {
      return FNV(std::string{ name });
    }

    void write(const std::string_view name) const {
      std::ofstream file(file_of(name));
      file << "# a scene\n";
    }

    void take_away(const std::string_view name) const {
      std::filesystem::remove(file_of(name));
    }

    project_scene_lists lists() {
      return { .scenes = scenes, .dropped = dropped, .errors = errors, .starting_scene_id = starting_scene_id };
    }

    std::string retry(const std::string_view name) {
      return retry_project_scene(lists(), name, listed, "Main");
    }

    ostd::vector<std::string> names() const {
      ostd::vector<std::string> out;
      for (const project::scene& entry : scenes) {
        out.push_back(entry.name);
      }
      return out;
    }
  };

  TEST_F(scene_recovery_tests, only_the_active_scene_is_wanted_until_an_edge_or_a_keeper_says_more) {
    scene_graph_description graph;
    for (const std::string_view name : { "Main", "Second", "Third" }) {
      graph.scenes.push_back({ .name = std::string{ name }, .path = file_of(name).generic_string() });
    }
    graph.transitions.push_back({ .from = "Main", .to = "Second", .load_when_asked = false });
    graph.transitions.push_back({ .from = "Main", .to = "Third" });
    const auto wanted = [this]() -> ostd::vector<std::string> {
      ostd::vector<std::string> out;
      for (const project::scene& entry : scenes) {
        if (entry.wanted) {
          out.push_back(entry.name);
        }
      }
      return out;
    };

    /// as a game has it: the scene and what its edges load with it
    want_project_scenes(scenes, graph, { .active = id_of("Main") });
    EXPECT_EQ(wanted(), (ostd::vector<std::string>{ "Main", "Second" }));
    const std::vector<std::string> asked = { "Third" };
    want_project_scenes(scenes, graph, { .active = id_of("Main"), .asked = asked });
    EXPECT_EQ(wanted(), (ostd::vector<std::string>{ "Main", "Second", "Third" }));

    /// as an editor has it while nothing plays: the scene alone, whatever its edges say
    want_project_scenes(scenes, graph, { .active = id_of("Main"), .follow_edges = false, .asked = asked });
    EXPECT_EQ(wanted(), (ostd::vector<std::string>{ "Main" }));

    /// one that is kept is wanted with no edge to it, and so is the active one still
    const std::vector<natural_t> kept = { id_of("Main"), 424242u };
    want_project_scenes(scenes, graph, { .active = id_of("Third"), .follow_edges = false, .kept = kept });
    EXPECT_EQ(wanted(), (ostd::vector<std::string>{ "Main", "Third" }));
    want_project_scenes(scenes, graph, { .active = id_of("Third"), .follow_edges = false });
    EXPECT_EQ(wanted(), (ostd::vector<std::string>{ "Third" }));

    /// with no scene active none is wanted but the kept
    want_project_scenes(scenes, graph, { .active = 0, .kept = kept });
    EXPECT_EQ(wanted(), (ostd::vector<std::string>{ "Main" }));
  }

  TEST_F(scene_recovery_tests, a_dropped_scene_leaves_the_scenes_and_its_error_says_why) {
    ASSERT_TRUE(drop_project_scene(lists(), id_of("Second"), "scene document failed to load"));

    EXPECT_EQ(names(), (ostd::vector<std::string>{ "Main", "Third" }));
    ASSERT_EQ(dropped.size(), 1u);
    EXPECT_EQ(dropped[0].name, "Second");
    EXPECT_EQ(dropped[0].path.generic_string(), file_of("Second").generic_string());
    ASSERT_EQ(errors.size(), 1u);
    EXPECT_EQ(errors[0].kind, load_error_kind::SCENE);
    EXPECT_EQ(errors[0].subject, "Second");
    EXPECT_EQ(errors[0].message, "scene document failed to load");
    /// it was not the starting scene
    EXPECT_EQ(starting_scene_id, id_of("Main"));

    /// a scene the project does not have is not dropped
    EXPECT_FALSE(drop_project_scene(lists(), id_of("Fourth"), "anything"));
    EXPECT_EQ(dropped.size(), 1u);
    EXPECT_EQ(errors.size(), 1u);
  }

  TEST_F(scene_recovery_tests, a_mended_scene_tried_again_is_one_of_the_scenes_again_and_not_loaded) {
    take_away("Second");
    ASSERT_TRUE(drop_project_scene(lists(), id_of("Second"), "scene file is missing or is not a scene document"));
    /// what a project says of another thing is not the scene's to take away
    errors.push_back({ .subject = "scene graph", .message = "an edge names no scene", .kind = load_error_kind::SCENE_GRAPH });
    errors.push_back({ .subject = "Second", .message = "C# project file does not exist", .kind = load_error_kind::SCRIPT_PROJECT });

    write("Second");
    EXPECT_EQ(retry("Second"), "");

    EXPECT_EQ(names(), (ostd::vector<std::string>{ "Main", "Second", "Third" }));
    const project::scene& back = scenes[1];
    EXPECT_EQ(back.path.generic_string(), file_of("Second").generic_string());
    EXPECT_EQ(back.scene_id, id_of("Second"));
    EXPECT_EQ(back.load_state, scene_load_state::NOT_LOADED);
    EXPECT_FALSE(back.scene_loaded);
    EXPECT_FALSE(back.wanted);
    EXPECT_TRUE(dropped.empty());
    ASSERT_EQ(errors.size(), 2u);
    EXPECT_EQ(errors[0].kind, load_error_kind::SCENE_GRAPH);
    EXPECT_EQ(errors[1].kind, load_error_kind::SCRIPT_PROJECT);
    EXPECT_EQ(starting_scene_id, id_of("Main"));
  }

  TEST_F(scene_recovery_tests, a_scene_whose_file_is_still_not_there_stays_dropped_and_says_what_is_wrong_now) {
    ASSERT_TRUE(drop_project_scene(lists(), id_of("Third"), "scene document failed to load"));
    take_away("Third");

    const std::string why = retry("Third");
    EXPECT_NE(why.find("there is no scene document"), std::string::npos) << why;
    EXPECT_EQ(names(), (ostd::vector<std::string>{ "Main", "Second" }));
    ASSERT_EQ(dropped.size(), 1u);
    ASSERT_EQ(errors.size(), 1u);
    EXPECT_EQ(errors[0].subject, "Third");
    EXPECT_EQ(errors[0].message, why);

    /// tried over and over, it has the one error
    EXPECT_EQ(retry("Third"), why);
    EXPECT_EQ(errors.size(), 1u);
    EXPECT_EQ(dropped.size(), 1u);

    write("Third");
    EXPECT_EQ(retry("Third"), "");
    EXPECT_TRUE(errors.empty());
    EXPECT_TRUE(dropped.empty());
  }

  TEST_F(scene_recovery_tests, a_scene_that_fails_twice_is_dropped_again_with_its_error) {
    ASSERT_TRUE(drop_project_scene(lists(), id_of("Second"), "scene document failed to load"));
    ASSERT_EQ(retry("Second"), "");
    ASSERT_TRUE(errors.empty());

    /// its load fails as it did, which is the same drop as the first
    ASSERT_TRUE(drop_project_scene(lists(), id_of("Second"), "scene document failed to load"));
    EXPECT_EQ(names(), (ostd::vector<std::string>{ "Main", "Third" }));
    ASSERT_EQ(dropped.size(), 1u);
    EXPECT_EQ(dropped[0].name, "Second");
    ASSERT_EQ(errors.size(), 1u);
    EXPECT_EQ(errors[0].subject, "Second");
    EXPECT_EQ(errors[0].message, "scene document failed to load");

    /// and it can be tried a third time
    EXPECT_EQ(retry("Second"), "");
    EXPECT_EQ(names(), (ostd::vector<std::string>{ "Main", "Second", "Third" }));
    EXPECT_TRUE(errors.empty());
  }

  TEST_F(scene_recovery_tests, the_starting_scene_tried_again_is_the_starting_scene_again) {
    ASSERT_TRUE(drop_project_scene(lists(), id_of("Main"), "scene document failed to load"));
    EXPECT_EQ(starting_scene_id, 0u);
    ASSERT_TRUE(drop_project_scene(lists(), id_of("Second"), "scene document failed to load"));

    /// a scene the file does not start with leaves the project with no starting scene
    EXPECT_EQ(retry("Second"), "");
    EXPECT_EQ(starting_scene_id, 0u);

    EXPECT_EQ(retry("Main"), "");
    EXPECT_EQ(starting_scene_id, id_of("Main"));
    EXPECT_EQ(names(), (ostd::vector<std::string>{ "Main", "Second", "Third" }));
  }

  TEST_F(scene_recovery_tests, a_starting_scene_chosen_since_is_kept_when_the_old_one_comes_back) {
    ASSERT_TRUE(drop_project_scene(lists(), id_of("Main"), "scene document failed to load"));
    starting_scene_id = id_of("Third");

    EXPECT_EQ(retry("Main"), "");
    EXPECT_EQ(starting_scene_id, id_of("Third"));
  }

  TEST_F(scene_recovery_tests, scenes_tried_again_go_back_where_the_file_lists_them) {
    ASSERT_TRUE(drop_project_scene(lists(), id_of("Main"), "scene document failed to load"));
    ASSERT_TRUE(drop_project_scene(lists(), id_of("Second"), "scene document failed to load"));
    ASSERT_EQ(names(), (ostd::vector<std::string>{ "Third" }));

    EXPECT_EQ(retry("Second"), "");
    EXPECT_EQ(names(), (ostd::vector<std::string>{ "Second", "Third" }));
    EXPECT_EQ(retry("Main"), "");
    EXPECT_EQ(names(), (ostd::vector<std::string>{ "Main", "Second", "Third" }));
  }

  TEST_F(scene_recovery_tests, a_scene_that_was_not_dropped_is_not_tried_again) {
    EXPECT_NE(retry("Second"), "");
    EXPECT_NE(retry("Fourth"), "");
    EXPECT_EQ(names(), (ostd::vector<std::string>{ "Main", "Second", "Third" }));
    EXPECT_TRUE(errors.empty());
    EXPECT_TRUE(dropped.empty());
  }

  TEST_F(scene_recovery_tests, a_name_handed_in_from_the_dropped_list_itself_is_tried_again) {
    ASSERT_TRUE(drop_project_scene(lists(), id_of("Second"), "scene document failed to load"));
    /// the list the name lives in is changed as the scene is put back
    EXPECT_EQ(retry(dropped[0].name), "");
    EXPECT_EQ(names(), (ostd::vector<std::string>{ "Main", "Second", "Third" }));
  }

}  // namespace other
