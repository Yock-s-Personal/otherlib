/**
 * \file tests/project/project_paths_tests.cpp
 *
 * where a path written in a project file leads: the same file wherever the process was
 * started, for a project written from its own folder and for one written from the folder
 * beside it
 **/
#include <filesystem>
#include <fstream>

#include "project/project.hpp"

#include "other_test.hpp"

namespace other {

  class project_paths_tests : public other_test {
   public:
    void SetUp() override {
      other_test::SetUp();
      beside = std::filesystem::temp_directory_path() / "other-project-paths-tests";
      std::filesystem::remove_all(beside);
      folder = beside / "game";
      std::filesystem::create_directories(folder);
    }

    void TearDown() override {
      std::error_code ec;
      std::filesystem::remove_all(beside, ec);
      other_test::TearDown();
    }

   protected:
    filepath beside;
    filepath folder;

    /// path is from the folder beside the project
    filepath write(const filepath& path) const {
      const filepath file = (beside / path).lexically_normal();
      std::filesystem::create_directories(file.parent_path());
      std::ofstream out(file);
      out << "# a file\n";
      return file;
    }
  };

  TEST_F(project_paths_tests, a_path_is_found_from_the_projects_folder_and_from_the_folder_beside_it) {
    const filepath scene = write("game/assets/scenes/main.oscn");
    /// as a project writes it from its own folder, and as `oecli new` writes it
    EXPECT_EQ(project::find_named_file(folder, "assets/scenes/main.oscn"), scene);
    EXPECT_EQ(project::find_named_file(folder, "game/assets/scenes/main.oscn"), scene);
    /// a folder is found as a file is
    EXPECT_EQ(project::find_named_file(folder, "assets/scenes"), scene.parent_path());
    /// a whole path is itself
    EXPECT_EQ(project::find_named_file(folder, scene), scene);
  }

  TEST_F(project_paths_tests, the_projects_own_folder_is_looked_in_first) {
    const filepath beside_it = write("assets/scenes/main.oscn");
    EXPECT_EQ(project::find_named_file(folder, "assets/scenes/main.oscn"), beside_it);
    const filepath own = write("game/assets/scenes/main.oscn");
    EXPECT_EQ(project::find_named_file(folder, "assets/scenes/main.oscn"), own);
  }

  TEST_F(project_paths_tests, a_path_that_leads_nowhere_or_names_a_mount_is_not_found) {
    write("game/assets/scenes/main.oscn");
    EXPECT_FALSE(project::find_named_file(folder, "assets/scenes/missing.oscn").has_value());
    EXPECT_FALSE(project::find_named_file(folder, folder / "assets/scenes/missing.oscn").has_value());
    EXPECT_FALSE(project::find_named_file(folder, "").has_value());
    /// a mount's path is the resolver's to follow
    EXPECT_FALSE(project::find_named_file(folder, "game://assets/scenes/main.oscn").has_value());
  }

}  // namespace other
