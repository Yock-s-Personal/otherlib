/**
 * \file tests/project/project_file_changes_tests.cpp
 *
 * what differs between the project file a project was loaded from and the one on disk:
 * what an open project takes as it is, and what waits until the project is opened again
 **/
#include "project/project.hpp"
#include "project/project_file_changes.hpp"

#include "other_test.hpp"

namespace other {
  namespace {

    constexpr std::string_view kLoaded =
      "# a game\n"
      "[project]\n"
      "metadata = [ { key = \"name\", value = \"Sandbox Game\" }, { key = \"version\", value = \"0.1.0\" } ]\n"
      "plugins = [ { name = \"Systems\", path = \"build/game/systems.dll\" } ]\n"
      "\n"
      "[scripting]\n"
      "cs_project = \"game/Game.csproj\"\n"
      "\n"
      "[scene-graph]\n"
      "starting-scene = \"Main\"\n"
      "scenes = [\n"
      "  { name = \"Main\", path = \"game/assets/scenes/main.oscn\" },\n"
      "  { name = \"Second\", path = \"game/assets/scenes/second.oscn\" },\n"
      "]\n";

    std::string with(const std::string_view old_part, const std::string_view new_part) {
      std::string text{ kLoaded };
      const size_t at = text.find(old_part);
      EXPECT_NE(at, std::string::npos) << old_part;
      text.replace(at, old_part.size(), new_part);
      return text;
    }

  }  // namespace

  class project_file_changes_tests : public other_test {};

  TEST_F(project_file_changes_tests, the_same_project_written_another_way_is_no_change) {
    EXPECT_FALSE(compare_project_files(kLoaded, kLoaded).any());
    /// comments, blank lines and spacing are not what a project is loaded from
    const std::string reworded = with("# a game\n", "# the same game, with a note\n\n");
    EXPECT_FALSE(compare_project_files(kLoaded, with("starting-scene = \"Main\"", "starting-scene   =   \"Main\"   # where it starts")).any());
    EXPECT_FALSE(compare_project_files(kLoaded, reworded).any());
  }

  TEST_F(project_file_changes_tests, the_starting_scene_and_the_metadata_can_be_taken_by_an_open_project) {
    const project_file_changes moved = compare_project_files(kLoaded, with("starting-scene = \"Main\"", "starting-scene = \"Second\""));
    ASSERT_TRUE(moved.starting_scene.has_value());
    EXPECT_EQ(*moved.starting_scene, "Second");
    EXPECT_FALSE(moved.metadata_changed);
    EXPECT_TRUE(moved.needs_reopen.empty());
    EXPECT_FALSE(moved.error.has_value());

    const project_file_changes renamed = compare_project_files(kLoaded, with("Sandbox Game", "Another Name"));
    EXPECT_TRUE(renamed.metadata_changed);
    EXPECT_FALSE(renamed.starting_scene.has_value());
    EXPECT_TRUE(renamed.needs_reopen.empty());

    /// a starting scene taken away is a change to none
    const project_file_changes none = compare_project_files(kLoaded, with("starting-scene = \"Main\"\n", ""));
    ASSERT_TRUE(none.starting_scene.has_value());
    EXPECT_TRUE(none.starting_scene->empty());
  }

  TEST_F(project_file_changes_tests, what_is_only_read_when_a_project_is_opened_is_named) {
    const project_file_changes scenes = compare_project_files(kLoaded, with("  { name = \"Second\", path = \"game/assets/scenes/second.oscn\" },\n", ""));
    EXPECT_EQ(scenes.needs_reopen, (ostd::vector<std::string>{ "the scene list" }));

    std::string several = with("game/Game.csproj", "game/Other.csproj");
    several.replace(several.find("build/game/systems.dll"), std::string_view{ "build/game/systems.dll" }.size(), "build/game/other.dll");
    several += "graph = [ { name = \"Main\", incoming = [], outgoing = [ \"Second\" ] } ]\n";
    several += "\n[filesystem]\nworking-directory = \"game\"\n";
    const project_file_changes all = compare_project_files(kLoaded, several);
    /// the ways between the scenes are not among them: an open project takes those as they are
    EXPECT_EQ(all.needs_reopen, (ostd::vector<std::string>{ "the scripting table", "the plugins", "the filesystem table" }));
    EXPECT_FALSE(all.metadata_changed);
    EXPECT_FALSE(all.starting_scene.has_value());
  }

  TEST_F(project_file_changes_tests, what_only_a_compile_reads_is_not_a_change_to_an_open_project) {
    std::string text = with("[project]\n", "[project]\npublic-name = \"Renamed\"\n");
    text += "\n[rendering]\nmain-pipeline = \"mine\"\n\n[package]\nkeep = [ \"assets/audio/**\" ]\n\n[vm]\nboot-file = \"boot.oasm\"\n";
    EXPECT_FALSE(compare_project_files(kLoaded, text).any());
  }

  TEST_F(project_file_changes_tests, a_file_that_cannot_be_read_is_an_error_and_nothing_else) {
    const project_file_changes broken = compare_project_files(kLoaded, "[project\nthis is not toml");
    ASSERT_TRUE(broken.error.has_value());
    EXPECT_TRUE(broken.error->starts_with("the project file on disk cannot be read: "));
    EXPECT_FALSE(broken.metadata_changed);
    EXPECT_FALSE(broken.starting_scene.has_value());
    EXPECT_TRUE(broken.needs_reopen.empty());
    EXPECT_TRUE(broken.any());
  }

  TEST_F(project_file_changes_tests, the_lua_files_a_project_names_are_not_a_reason_to_open_it_again) {
    const std::string named = with("cs_project = \"game/Game.csproj\"\n", "cs_project = \"game/Game.csproj\"\nlua-files = [ \"game/main.lua\" ]\n");
    EXPECT_FALSE(compare_project_files(kLoaded, named).any());

    const std::string another = with("cs_project = \"game/Game.csproj\"\n", "cs_project = \"game/Game.csproj\"\nlua-files = [ \"game/main.lua\", \"game/menus.lua\" ]\n");
    EXPECT_FALSE(compare_project_files(named, another).any());

    const std::string old_key = with("cs_project = \"game/Game.csproj\"\n", "cs_project = \"game/Game.csproj\"\nprojectrc-path = \"game/main.lua\"\n");
    EXPECT_FALSE(compare_project_files(kLoaded, old_key).any());

    /// the rest of the table is still read only when the project is opened
    const project_file_changes scripts = compare_project_files(named, with("game/Game.csproj", "game/Other.csproj"));
    ASSERT_EQ(scripts.needs_reopen.size(), 1u);
    EXPECT_EQ(scripts.needs_reopen[0], "the scripting table");
  }

  TEST_F(project_file_changes_tests, a_project_names_its_lua_files_in_the_order_they_run) {
    const auto files_of = [](const std::string_view scripting) -> std::vector<std::string> {
      const toml::table table = toml::parse(std::format("[scripting]\n{}\n", scripting));
      std::vector<std::string> files;
      for (const filepath& file : read_project_lua_files(table)) {
        files.push_back(file.generic_string());
      }
      return files;
    };

    EXPECT_EQ(files_of("lua-files = [ \"game/main.lua\", \"game/lua/menus.lua\" ]"), (std::vector<std::string>{ "game/main.lua", "game/lua/menus.lua" }));
    /// how a project named its one file before it could name several
    EXPECT_EQ(files_of("projectrc-path = \"game/project.lua\""), (std::vector<std::string>{ "game/project.lua" }));
    EXPECT_EQ(files_of("lua-files = [ \"game/main.lua\" ]\nprojectrc-path = \"game/project.lua\""), (std::vector<std::string>{ "game/main.lua" }));
    EXPECT_EQ(files_of("lua-files = [ \"game/main.lua\", 3, \"\" ]"), (std::vector<std::string>{ "game/main.lua" }));
    EXPECT_TRUE(files_of("lua-files = \"game/main.lua\"").empty());
    EXPECT_TRUE(files_of("cs_project = \"game/Game.csproj\"").empty());
    EXPECT_TRUE(read_project_lua_files(toml::parse("[project]\n")).empty());
  }

  TEST_F(project_file_changes_tests, a_project_names_its_physics_layers_and_what_each_collides_with) {
    const auto layers_of = [](const std::string_view physics) -> physics_layers {
      return read_project_physics_layers(toml::parse(std::format("[physics]\n{}\n", physics)));
    };

    /// a project that names none has the one every body is in
    EXPECT_EQ(read_project_physics_layers(toml::parse("[project]\n")), physics_layers{});
    EXPECT_EQ(layers_of("layers = []"), physics_layers{});

    /// the nth named is bit n, and one that says nothing collides with them all
    const physics_layers named = layers_of("layers = [ { name = \"walls\" }, { name = \"shots\", collides = [ \"walls\" ] }, { name = \"ghosts\", collides = [] } ]");
    ASSERT_EQ(named.count(), 3u);
    EXPECT_EQ(named.bit_of("walls"), 1u);
    EXPECT_EQ(named.bit_of("shots"), 2u);
    EXPECT_EQ(named.bit_of("ghosts"), 4u);
    EXPECT_FALSE(named.bit_of("default").has_value()) << "a project that names its own has only its own";
    EXPECT_EQ(named.all()[0].collides, physics_layers::kEveryLayer);
    EXPECT_EQ(named.all()[1].collides, 1u);
    EXPECT_EQ(named.all()[2].collides, 0u);
    EXPECT_EQ(named.collides_of(2u | 4u), 1u) << "a body in two collides with what either does";

    /// a layer named later may be collided with by one named before it
    const physics_layers forward = layers_of("layers = [ { name = \"a\", collides = [ \"b\" ] }, { name = \"b\" } ]");
    EXPECT_EQ(forward.all()[0].collides, 2u);

    /// a name twice, no name and a layer there is none of are left out, and the rest stand
    const physics_layers mended = layers_of("layers = [ { name = \"a\" }, { name = \"a\" }, { collides = [ \"a\" ] }, 3, { name = \"b\", collides = [ \"a\", \"nowhere\" ] } ]");
    ASSERT_EQ(mended.count(), 2u);
    EXPECT_EQ(mended.bit_of("b"), 2u);
    EXPECT_EQ(mended.all()[1].collides, 1u);
    EXPECT_EQ(layers_of("layers = [ { collides = [] } ]"), physics_layers{}) << "none that can be taken is none named";

    /// 32 at most
    std::string many = "layers = [ ";
    for (int i = 0; i < 34; ++i) {
      many += std::format("{{ name = \"l{}\" }}, ", i);
    }
    many += "]";
    const physics_layers full = layers_of(many);
    EXPECT_EQ(full.count(), physics_layers::kMaxLayers);
    EXPECT_EQ(full.bit_of("l31"), 1u << 31);
    EXPECT_FALSE(full.bit_of("l32").has_value());
    EXPECT_EQ(full.known(), physics_layers::kEveryLayer);
  }

  TEST_F(project_file_changes_tests, the_ways_between_the_scenes_are_not_a_reason_to_open_a_project_again) {
    const std::string with_transitions = std::string{ kLoaded } + "transitions = [ { from = \"Main\", to = \"Second\", on-exit = [ { lua = \"fade_out\" } ] } ]\n";
    EXPECT_FALSE(compare_project_files(kLoaded, with_transitions).any());

    const std::string another = std::string{ kLoaded } + "transitions = [ { from = \"Second\", to = \"Main\" } ]\n";
    EXPECT_FALSE(compare_project_files(with_transitions, another).any());

    /// the older rows too
    const std::string older = std::string{ kLoaded } + "graph = [ { name = \"Main\", incoming = [], outgoing = [ \"Second\" ] } ]\n";
    EXPECT_FALSE(compare_project_files(kLoaded, older).any());

    /// and the functions written on a scene, which are read with them
    const std::string scene_functions = with("{ name = \"Main\", path = \"game/assets/scenes/main.oscn\" }", "{ name = \"Main\", path = \"game/assets/scenes/main.oscn\", on-enter = [ { lua = \"arrive\" } ] }");
    EXPECT_FALSE(compare_project_files(kLoaded, scene_functions).any());

    /// a scene's name or its file is still what a project is opened with
    const project_file_changes renamed = compare_project_files(kLoaded, with("{ name = \"Second\"", "{ name = \"Third\""));
    ASSERT_EQ(renamed.needs_reopen.size(), 1u);
    EXPECT_EQ(renamed.needs_reopen[0], "the scene list");
    const project_file_changes moved = compare_project_files(kLoaded, with("game/assets/scenes/second.oscn", "game/assets/scenes/other.oscn"));
    ASSERT_EQ(moved.needs_reopen.size(), 1u);
    EXPECT_EQ(moved.needs_reopen[0], "the scene list");
  }

  TEST_F(project_file_changes_tests, how_a_list_of_scenes_became_another_is_worked_out_by_the_files_they_name) {
    using renames = ostd::vector<std::pair<std::string, std::string>>;
    const ostd::vector<project_scene_name> before = { { "Menu", "menu.oscn" }, { "Level", "level.oscn" }, { "Credits", "credits.oscn" } };
    EXPECT_EQ(scene_names_of(toml::parse(kLoaded)).size(), 2u);
    EXPECT_EQ(scene_names_of(toml::parse(kLoaded))[1].name, "Second");
    EXPECT_TRUE(scene_names_of(toml::parse("[project]\n")).empty());

    /// nothing differs
    const opt<scene_list_change> none = scene_list_changes(before, before);
    ASSERT_TRUE(none.has_value());
    EXPECT_FALSE(none->any());

    /// a scene called something else is the scene it was
    const ostd::vector<project_scene_name> one = { { "Title", "menu.oscn" }, { "Level", "level.oscn" }, { "Credits", "credits.oscn" } };
    const opt<scene_list_change> renamed = scene_list_changes(before, one);
    ASSERT_TRUE(renamed.has_value());
    EXPECT_EQ(renamed->renamed, (renames{ { "Menu", "Title" } }));
    EXPECT_TRUE(renamed->added.empty());
    EXPECT_TRUE(renamed->removed.empty());

    /// two that take each other's names are both renamed, and neither left
    const ostd::vector<project_scene_name> swapped = { { "Level", "menu.oscn" }, { "Menu", "level.oscn" }, { "Credits", "credits.oscn" } };
    const opt<scene_list_change> both = scene_list_changes(before, swapped);
    ASSERT_TRUE(both.has_value());
    EXPECT_EQ(both->renamed, (renames{ { "Menu", "Level" }, { "Level", "Menu" } }));
    EXPECT_TRUE(both->added.empty() && both->removed.empty());

    /// moved in the list, a scene is the scene it was
    const ostd::vector<project_scene_name> moved = { { "Level", "level.oscn" }, { "Menu", "menu.oscn" }, { "Credits", "credits.oscn" } };
    ASSERT_TRUE(scene_list_changes(before, moved).has_value());
    EXPECT_FALSE(scene_list_changes(before, moved)->any());
  }

  TEST_F(project_file_changes_tests, scenes_added_and_taken_out_are_told_from_scenes_renamed) {
    const ostd::vector<project_scene_name> before = { { "Menu", "menu.oscn" }, { "Level", "level.oscn" }, { "Credits", "credits.oscn" } };

    const ostd::vector<project_scene_name> more = { { "Menu", "menu.oscn" }, { "Shop", "shop.oscn" }, { "Level", "level.oscn" }, { "Credits", "credits.oscn" } };
    const opt<scene_list_change> added = scene_list_changes(before, more);
    ASSERT_TRUE(added.has_value());
    EXPECT_EQ(added->added, (ostd::vector<project_scene_name>{ { "Shop", "shop.oscn" } }));
    EXPECT_TRUE(added->removed.empty() && added->renamed.empty());

    const ostd::vector<project_scene_name> fewer = { { "Menu", "menu.oscn" }, { "Credits", "credits.oscn" } };
    const opt<scene_list_change> removed = scene_list_changes(before, fewer);
    ASSERT_TRUE(removed.has_value());
    EXPECT_EQ(removed->removed, (ostd::vector<project_scene_name>{ { "Level", "level.oscn" } }));
    EXPECT_TRUE(removed->added.empty() && removed->renamed.empty());

    /// a scene given another file is another scene: the one it was left, and one is new
    const ostd::vector<project_scene_name> other_file = { { "Menu", "menu.oscn" }, { "Level", "other.oscn" }, { "Credits", "credits.oscn" } };
    const opt<scene_list_change> replaced = scene_list_changes(before, other_file);
    ASSERT_TRUE(replaced.has_value());
    EXPECT_EQ(replaced->removed, (ostd::vector<project_scene_name>{ { "Level", "level.oscn" } }));
    EXPECT_EQ(replaced->added, (ostd::vector<project_scene_name>{ { "Level", "other.oscn" } }));
    EXPECT_TRUE(replaced->renamed.empty());

    /// all three at once
    const ostd::vector<project_scene_name> mixed = { { "Title", "menu.oscn" }, { "Shop", "shop.oscn" }, { "Credits", "credits.oscn" } };
    const opt<scene_list_change> all = scene_list_changes(before, mixed);
    ASSERT_TRUE(all.has_value());
    EXPECT_EQ(all->renamed.size(), 1u);
    EXPECT_EQ(all->added.size(), 1u);
    EXPECT_EQ(all->removed.size(), 1u);

    /// two rows of one file: the one that is as it was stays itself
    const ostd::vector<project_scene_name> twice = { { "Menu", "menu.oscn" }, { "Menu Again", "menu.oscn" } };
    const ostd::vector<project_scene_name> twice_renamed = { { "Menu", "menu.oscn" }, { "Second Menu", "menu.oscn" } };
    const opt<scene_list_change> second = scene_list_changes(twice, twice_renamed);
    ASSERT_TRUE(second.has_value());
    ASSERT_EQ(second->renamed.size(), 1u);
    EXPECT_EQ(second->renamed[0].first, "Menu Again");
    EXPECT_TRUE(second->added.empty() && second->removed.empty());

    /// from nothing, and to nothing
    EXPECT_EQ(scene_list_changes({}, before)->added.size(), 3u);
    EXPECT_EQ(scene_list_changes(before, {})->removed.size(), 3u);
  }

  TEST_F(project_file_changes_tests, a_list_with_a_scene_unnamed_or_a_name_twice_is_no_projects) {
    const ostd::vector<project_scene_name> before = { { "Menu", "menu.oscn" }, { "Level", "level.oscn" } };
    const ostd::vector<project_scene_name> shared = { { "Level", "menu.oscn" }, { "Level", "level.oscn" } };
    const ostd::vector<project_scene_name> unnamed = { { "", "menu.oscn" }, { "Level", "level.oscn" } };
    const ostd::vector<project_scene_name> added_twice = { { "Menu", "menu.oscn" }, { "Level", "level.oscn" }, { "Menu", "other.oscn" } };
    EXPECT_FALSE(scene_list_changes(before, shared).has_value());
    EXPECT_FALSE(scene_list_changes(before, unnamed).has_value());
    EXPECT_FALSE(scene_list_changes(before, added_twice).has_value());
  }

}  // namespace other
