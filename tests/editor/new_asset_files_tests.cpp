/**
 * \file tests/editor/new_asset_files_tests.cpp
 *
 * what the first file of a kind starts as when the Asset Browser makes it: each is held
 * against the engine's own reader of that kind, so what is made is something that is read
 **/
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "input/input_map_declarations.hpp"

#include "gpu_resource/surface_shader.hpp"

#include "render/pipeline_declarations.hpp"

#include "cli/tools/create_project.hpp"
#include "other_test.hpp"
#include "services/new_asset_files.hpp"

namespace other {

  class new_asset_files_tests : public other_test {
   protected:
    void SetUp() override {
      other_test::SetUp();
      const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
      folder = std::filesystem::temp_directory_path() / "other-new-asset-files-tests" / info->name();
      std::filesystem::remove_all(folder);
      std::filesystem::create_directories(folder);
    }

    void TearDown() override {
      other_test::TearDown();
      std::error_code ec;
      std::filesystem::remove_all(folder, ec);
    }

    static std::string read(const filepath& file) {
      std::ifstream in(file, std::ios::binary);
      return std::string{ std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
    }

    filepath folder;
  };

  TEST_F(new_asset_files_tests, a_class_is_named_for_its_file_with_the_words_run_together) {
    EXPECT_EQ(class_name_of("PlayerMover"), "PlayerMover");
    EXPECT_EQ(class_name_of("player mover"), "PlayerMover");
    EXPECT_EQ(class_name_of("player_mover"), "PlayerMover");
    EXPECT_EQ(class_name_of("player-mover-2"), "PlayerMover2");
    EXPECT_EQ(class_name_of("class"), "Class") << "a word the language keeps is not one once it begins with a capital";
    EXPECT_EQ(class_name_of("2fast"), "Fast") << "a class does not begin with a digit";
    EXPECT_EQ(class_name_of("123"), "");
    EXPECT_EQ(class_name_of(" - "), "");
  }

  TEST_F(new_asset_files_tests, a_behavior_of_either_language_is_written_for_that_class_and_one_with_no_letter_is_refused) {
    ASSERT_EQ(write_new_asset_file(new_asset_file::CS_BEHAVIOR, folder / "player_mover.cs"), "");
    const std::string cs = read(folder / "player_mover.cs");
    EXPECT_TRUE(cs.contains("using Other;"));
    EXPECT_TRUE(cs.contains("public class PlayerMover : SceneBehavior"));
    EXPECT_TRUE(cs.contains("protected override void OnUpdate()"));
    EXPECT_EQ(std::ranges::count(cs, '{'), std::ranges::count(cs, '}'));

    ASSERT_EQ(write_new_asset_file(new_asset_file::LUA_BEHAVIOR, folder / "player_mover.lua"), "");
    const std::string lua = read(folder / "player_mover.lua");
    EXPECT_TRUE(lua.starts_with("local PlayerMover = Other.Behavior()"));
    EXPECT_TRUE(lua.contains("function PlayerMover:OnUpdate(delta)"));
    EXPECT_TRUE(lua.ends_with("return PlayerMover\n"));

    EXPECT_TRUE(write_new_asset_file(new_asset_file::CS_BEHAVIOR, folder / "123.cs").contains("no letter"));
    EXPECT_FALSE(std::filesystem::exists(folder / "123.cs")) << "what is refused leaves no file";
  }

  TEST_F(new_asset_files_tests, a_new_input_map_is_one_the_input_system_reads_and_a_project_finds) {
    const filepath file = folder / "assets" / "on-foot.oass";
    std::filesystem::create_directories(file.parent_path());
    ASSERT_EQ(write_new_asset_file(new_asset_file::INPUT_MAP, file), "");

    ostd::vector<std::string> faults;
    const ostd::vector<declared_input_map> maps = read_input_map_declarations(file, &faults);
    EXPECT_TRUE(faults.empty());
    ASSERT_EQ(maps.size(), 1u);
    EXPECT_EQ(maps[0].map.name, "on-foot");

    const ostd::vector<filepath> found = find_input_map_files(folder);
    ASSERT_EQ(found.size(), 1u);
    EXPECT_EQ(found[0].filename(), "on-foot.oass");

    /// the map is named in the file by one word of the command language
    EXPECT_TRUE(write_new_asset_file(new_asset_file::INPUT_MAP, folder / "on foot.oass").contains("cannot be a name"));
    EXPECT_FALSE(std::filesystem::exists(folder / "on foot.oass"));
  }

  TEST_F(new_asset_files_tests, a_new_pipeline_is_the_engines_own_under_the_name_of_its_file) {
    const filepath file = folder / "mine.oass";
    ASSERT_EQ(write_new_asset_file(new_asset_file::RENDER_PIPELINE, file), "");

    const opt<pipeline_definition> mine = read_pipeline_declarations(file);
    ASSERT_TRUE(mine.has_value());
    EXPECT_EQ(mine->name, "mine");

    const opt<pipeline_definition> engines = read_pipeline_declarations(std::filesystem::current_path() / "resources/editor-assets/default-pipeline.oass");
    ASSERT_TRUE(engines.has_value());
    EXPECT_NE(engines->name, "mine");
    EXPECT_EQ(mine->passes.size(), engines->passes.size());
    EXPECT_EQ(mine->shaders.size(), engines->shaders.size());

    /// with no text of the engine's to copy there is nothing to write
    EXPECT_FALSE(new_asset_file_text(new_asset_file::RENDER_PIPELINE, "mine").refusal.empty());
    EXPECT_FALSE(new_asset_file_text(new_asset_file::RENDER_PIPELINE, "mine", "# no pipeline in this\n").refusal.empty());
  }

  TEST_F(new_asset_files_tests, a_new_surface_shader_is_read_as_one_with_both_functions) {
    const filepath file = folder / "glow.surface";
    ASSERT_EQ(write_new_asset_file(new_asset_file::SURFACE_SHADER, file), "");

    const surface_parse_result made = read_surface_file(file);
    ASSERT_TRUE(made.success()) << made.error;
    EXPECT_TRUE(made.warnings.empty());
    EXPECT_TRUE(made.made->moves_vertices());
    EXPECT_TRUE(made.made->fills_surface());
    /// and it says how a material names it
    EXPECT_TRUE(read(file).contains("surface = \"glow.surface\""));
    ASSERT_EQ(made.made->params.size(), 1);
    EXPECT_EQ(made.made->params[0].name, "strength");
  }

  TEST_F(new_asset_files_tests, a_scene_starts_as_a_new_projects_does_and_a_file_of_declarations_declares_nothing_yet) {
    ASSERT_EQ(write_new_asset_file(new_asset_file::SCENE, folder / "cave.oscn"), "");
    EXPECT_EQ(read(folder / "cave.oscn"), cli::starter_scene_text("cave"));

    ASSERT_EQ(write_new_asset_file(new_asset_file::DECLARATIONS, folder / "kinds.oass"), "");
    const opt<ostd::vector<asset_node>> declared = read_declared_assets(folder / "kinds.oass");
    ASSERT_TRUE(declared.has_value()) << "a file with only a comment in it is still read";
    EXPECT_TRUE(declared->empty());

    ASSERT_EQ(write_new_asset_file(new_asset_file::COMMAND_SCRIPT, folder / "start.ocmd"), "");
    EXPECT_TRUE(read(folder / "start.ocmd").starts_with("# start"));
  }

  TEST_F(new_asset_files_tests, a_file_that_is_there_is_not_written_over) {
    {
      std::ofstream out(folder / "kept.lua", std::ios::binary);
      out << "kept";
    }
    EXPECT_EQ(write_new_asset_file(new_asset_file::LUA_BEHAVIOR, folder / "kept.lua"), "There is a 'kept.lua' there already.");
    EXPECT_EQ(read(folder / "kept.lua"), "kept");
  }

}  // namespace other
