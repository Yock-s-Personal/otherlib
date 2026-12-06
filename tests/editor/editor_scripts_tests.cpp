/**
 * \file tests/editor/editor_scripts_tests.cpp
 *
 * a project's editor scripts, which are the C# files under its 'editor' folder: which
 * files they are, when they are built again, the C# project the editor writes for them
 * and whether the game's own C# project leaves them out. nothing is built here
 **/
#include <filesystem>
#include <fstream>

#include "other_test.hpp"
#include "services/editor_scripts.hpp"

namespace other {

  class editor_scripts_tests : public other_test {
   protected:
    void SetUp() override {
      other_test::SetUp();
      const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
      project = std::filesystem::temp_directory_path() / "other-editor-scripts-tests" / info->name();
      std::filesystem::remove_all(project);
      std::filesystem::create_directories(project);
    }

    void TearDown() override {
      other_test::TearDown();
      std::error_code ec;
      std::filesystem::remove_all(project, ec);
    }

    /// path is from the project's folder
    void write(const filepath& path, const std::string_view text) {
      const filepath full = project / path;
      std::filesystem::create_directories(full.parent_path());
      std::ofstream out(full, std::ios::binary | std::ios::trunc);
      ASSERT_TRUE(out.is_open()) << full.string();
      out.write(text.data(), static_cast<std::streamsize>(text.size()));
    }

    static std::string game_project(const std::string_view items) {
      return std::format("<Project Sdk=\"Microsoft.NET.Sdk\">\n  <PropertyGroup>\n    <TargetFramework>net9.0</TargetFramework>\n  </PropertyGroup>\n{}</Project>\n", items);
    }

    filepath project;
  };

  TEST_F(editor_scripts_tests, the_scripts_are_every_cs_file_under_the_editor_folder_at_any_depth) {
    EXPECT_TRUE(editor_scripts::sources_in(project).empty()) << "a project with no editor folder has none";
    EXPECT_TRUE(editor_scripts::sources_in({}).empty());

    write("editor/b_tool.cs", "class B {}");
    write("editor/menus/deep/a_menu.CS", "class A {}");
    write("editor/notes.txt", "not a script");
    write("editor/templates/table.toml", "rolls = 1\n");
    write("assets/scripts/game.cs", "class Game {}");
    write("Editor.cs", "class NotInTheFolder {}");

    const auto sources = editor_scripts::sources_in(project);
    ASSERT_EQ(sources.size(), 2u);
    EXPECT_EQ(sources[0], project / "editor" / "b_tool.cs");
    EXPECT_EQ(sources[1], project / "editor" / "menus" / "deep" / "a_menu.CS");
  }

  TEST_F(editor_scripts_tests, they_are_built_again_when_one_is_added_written_or_gone_or_the_games_assembly_is_written) {
    write("editor/tool.cs", "class Tool {}");
    write("bin/Debug/Game.dll", "one build");
    const filepath game = project / "bin" / "Debug" / "Game.dll";
    const auto stamp = [&]() -> std::string {
      return editor_scripts::stamp_of(editor_scripts::sources_in(project), game);
    };

    const std::string first = stamp();
    EXPECT_EQ(stamp(), first) << "nothing changed";

    write("editor/second.cs", "class Second {}");
    const std::string added = stamp();
    EXPECT_NE(added, first);

    write("editor/tool.cs", "class Tool { int more; }");
    const std::string written = stamp();
    EXPECT_NE(written, added);

    write("bin/Debug/Game.dll", "another build of it");
    const std::string game_built = stamp();
    EXPECT_NE(game_built, written);

    std::filesystem::remove(project / "editor" / "second.cs");
    EXPECT_NE(stamp(), game_built);

    /// a file that is not a script is nothing to them
    const std::string before_note = stamp();
    write("editor/notes.txt", "a note");
    EXPECT_EQ(stamp(), before_note);
  }

  TEST_F(editor_scripts_tests, the_project_written_for_them_is_under_obj_and_names_what_they_are_written_against) {
    EXPECT_EQ(editor_scripts::assembly_name(project / "Game.csproj"), "Game.Editor");
    EXPECT_EQ(editor_scripts::assembly_name({}), "Project.Editor");
    EXPECT_EQ(editor_scripts::project_file(project, "Game.Editor"), project / "obj" / "editor" / "Game.Editor.csproj");
    EXPECT_EQ(editor_scripts::built_assembly(project, "Game.Editor", "Release"), project / "obj" / "editor" / "bin" / "Release" / "Game.Editor.dll");

    const editor_scripts_engine engine = {
      .other_cs = "C:/engine/OtherCs.dll",
      .bindings = "C:/engine/OtherCsBindings.dll",
      .editor_api = "C:/engine/R&D/OtherEditor.dll",
    };
    const std::string with_game = editor_scripts::project_text("Game.Editor", engine, project / "bin" / "Debug" / "Game.dll");
    EXPECT_TRUE(with_game.contains("<AssemblyName>Game.Editor</AssemblyName>"));
    EXPECT_TRUE(with_game.contains("<EnableDefaultCompileItems>false</EnableDefaultCompileItems>"));
    EXPECT_TRUE(with_game.contains("<Compile Include=\"../../editor/**/*.cs\" />")) << "the scripts, from two folders under the project's root";
    EXPECT_TRUE(with_game.contains("<Reference Include=\"OtherCs\"><HintPath>C:/engine/OtherCs.dll</HintPath><Private>false</Private></Reference>"));
    EXPECT_TRUE(with_game.contains("<Reference Include=\"OtherCsBindings\">"));
    EXPECT_TRUE(with_game.contains("<HintPath>C:/engine/R&amp;D/OtherEditor.dll</HintPath>")) << "a path is written as XML wants it";
    EXPECT_TRUE(with_game.contains("<Reference Include=\"Game\">")) << "editor code can name the game's types";

    const std::string without = editor_scripts::project_text("Project.Editor", engine, {});
    EXPECT_FALSE(without.contains("<Reference Include=\"Game\">"));
    EXPECT_EQ(std::ranges::count(std::string_view{ without }, '\r'), 0);
  }

  TEST_F(editor_scripts_tests, a_games_project_leaves_the_folder_out_when_it_removes_it_or_lists_its_own_files) {
    EXPECT_FALSE(editor_scripts::leaves_the_folder_out(game_project("")));
    EXPECT_FALSE(editor_scripts::leaves_the_folder_out(game_project("  <ItemGroup>\n    <Compile Remove=\"scripts/old.cs\" />\n  </ItemGroup>\n")));
    EXPECT_FALSE(editor_scripts::leaves_the_folder_out(game_project("  <ItemGroup>\n    <Compile Remove=\"editors/**\" />\n  </ItemGroup>\n")));

    EXPECT_TRUE(editor_scripts::leaves_the_folder_out(game_project("  <ItemGroup>\n    <Compile Remove=\"editor/**\" />\n  </ItemGroup>\n")));
    EXPECT_TRUE(editor_scripts::leaves_the_folder_out(game_project("  <ItemGroup>\n    <Compile Remove=\"Editor\\**\\*.cs\" />\n  </ItemGroup>\n")));
    EXPECT_TRUE(editor_scripts::leaves_the_folder_out(game_project("  <ItemGroup>\n    <Compile Remove=\"scripts/old.cs; ./editor/**\" />\n  </ItemGroup>\n")));
    EXPECT_TRUE(editor_scripts::leaves_the_folder_out("<Project>\n  <PropertyGroup>\n    <EnableDefaultCompileItems>false</EnableDefaultCompileItems>\n  </PropertyGroup>\n</Project>\n"));
  }

}  // namespace other
