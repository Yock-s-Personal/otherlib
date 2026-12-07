/**
 * \file tests/core/filesystem_tests.cpp
 *
 * contract: file_system's engine-path query surface (open/file_exists/get_file, plus
 *  directory::get_file(hash)) resolves mount://... paths against cold caches
 **/
#include "core/filesystem_tests.hpp"

#include "core/fnv.hpp"
#include "event/event_system.hpp"
#include "file/path_helpers.hpp"

namespace other {

  namespace {

    file_system* mounted_fs(event_system& events, const filepath& root, std::string_view mount_name) {
      auto* fs = subsystem<file_system>::get();
      fs->initialize_file_events(events);
      fs->mount_directory(mount_name, root);
      return fs;
    }

    /// a mount put on a folder, whether or not the fixture's environment made one of that name
    void mount_again(file_system* fs, const std::string_view mount_name, const filepath& folder) {
      if (fs->is_mounted(mount_name)) {
        fs->unmount(mount_name);
      }
      ASSERT_NE(fs->mount_directory(mount_name, folder), nullptr);
    }

    void unmount_if_there(file_system* fs, const std::string_view mount_name) {
      if (fs->is_mounted(mount_name)) {
        fs->unmount(mount_name);
      }
    }

  }  // namespace

  TEST_F(filesystem_tests, open_top_level_file) {
    asio::io_context io;
    event_system events{ io };
    auto* fs = mounted_fs(events, temp_root, kMountName);

    ref<file_handle> file = fs->open("fstest://root-file.txt");
    ASSERT_NE(file, nullptr);
    ASSERT_EQ(file->name(), "root-file");
    ASSERT_EQ(file->extension(), ".txt");
  }

  TEST_F(filesystem_tests, open_nested_file_on_cold_cache) {
    asio::io_context io;
    event_system events{ io };
    auto* fs = mounted_fs(events, temp_root, kMountName);

    /// mounting does not index subdirectories; open must still resolve through the disk
    ref<file_handle> nested = fs->open("fstest://sub/nested.txt");
    ASSERT_NE(nested, nullptr);
    ASSERT_EQ(nested->name(), "nested");

    ref<file_handle> leaf = fs->open("fstest://sub/deep/leaf.lua");
    ASSERT_NE(leaf, nullptr);
    ASSERT_EQ(leaf->extension(), ".lua");
  }

  TEST_F(filesystem_tests, open_failure_paths_return_null) {
    asio::io_context io;
    event_system events{ io };
    auto* fs = mounted_fs(events, temp_root, kMountName);

    ASSERT_EQ(fs->open("fstest://does-not-exist.txt"), nullptr);
    ASSERT_EQ(fs->open("fstest://sub/does-not-exist.txt"), nullptr);
    ASSERT_EQ(fs->open("nomount://root-file.txt"), nullptr);
    ASSERT_EQ(fs->open("no-separator-path.txt"), nullptr);
  }

  TEST_F(filesystem_tests, file_exists_for_engine_paths) {
    asio::io_context io;
    event_system events{ io };
    auto* fs = mounted_fs(events, temp_root, kMountName);

    ASSERT_TRUE(fs->file_exists("fstest://root-file.txt"));
    ASSERT_TRUE(fs->file_exists("fstest://sub/nested.txt"));
    ASSERT_TRUE(fs->file_exists("fstest://sub/deep/leaf.lua"));

    ASSERT_FALSE(fs->file_exists("fstest://missing.txt"));
    ASSERT_FALSE(fs->file_exists("fstest://sub/missing.txt"));
    ASSERT_FALSE(fs->file_exists("nomount://root-file.txt"));
  }

  TEST_F(filesystem_tests, get_file_registers_and_caches) {
    asio::io_context io;
    event_system events{ io };
    auto* fs = mounted_fs(events, temp_root, kMountName);

    ref<file_handle> first = fs->get_file("fstest://sub/nested.txt");
    ASSERT_NE(first, nullptr);

    /// the first lookup registers the file; the second must hit the cache
    ref<file_handle> second = fs->get_file("fstest://sub/nested.txt");
    ASSERT_NE(second, nullptr);
    ASSERT_EQ(first.raw_ptr(), second.raw_ptr());
  }

  TEST_F(filesystem_tests, directory_get_file_by_hash_scans_disk) {
    asio::io_context io;
    event_system events{ io };
    auto* fs = mounted_fs(events, temp_root, kMountName);

    ref<directory> mount = fs->get_mount(kMountName);
    ASSERT_NE(mount, nullptr);

    /// file_handle::hash() is FNV of the absolute path string
    filepath abs = std::filesystem::absolute(temp_root / "root-file.txt");
    natural_t hash = FNV(abs.string());

    ref<file_handle> file = mount->get_file(hash);
    ASSERT_NE(file, nullptr);
    ASSERT_EQ(file->hash(), hash);

    /// a miss must return null, not crash
    ASSERT_EQ(mount->get_file(FNV("this-path-does-not-exist")), nullptr);
  }

  TEST_F(filesystem_tests, a_saved_asset_path_names_the_engine_when_the_working_directory_holds_the_file_too) {
    asio::io_context io;
    event_system events{ io };
    auto* fs = mounted_fs(events, temp_root, kMountName);
    /// a driver mounts the working directory as it starts; the tests run from the source tree's root
    if (fs->get_mount(file_system::kCwd) == nullptr) {
      fs->mount_directory(file_system::kCwd, file_system::get_cwd());
    }
    const filepath in_working_directory = file_system::get_cwd() / "tests" / "CMakeLists.txt";
    ASSERT_TRUE(std::filesystem::is_regular_file(in_working_directory));

    /// a file under a mount of its own keeps that mount's name
    EXPECT_EQ(to_saved_asset_path(temp_root / "sub" / "nested.txt"), "fstest://sub/nested.txt");

    /// the engine somewhere else, as when the editor is installed: a file only the working
    ///  directory holds can only be named through it
    fs->unmount(file_system::kEngineMount);
    fs->mount_directory(file_system::kEngineMount, temp_root / "sub" / "deep");
    EXPECT_EQ(to_saved_asset_path(in_working_directory), "cwd://tests/CMakeLists.txt");
    EXPECT_EQ(to_saved_asset_path(temp_root / "sub" / "deep" / "leaf.lua"), "engine://leaf.lua");

    /// a source tree: the engine's root is the working directory. a scene saved there has to
    ///  load in a package, where the engine's files are under the engine mount and the
    ///  working directory is the package's own folder
    fs->unmount(file_system::kEngineMount);
    fs->mount_directory(file_system::kEngineMount, file_system::get_cwd());
    EXPECT_EQ(to_saved_asset_path(in_working_directory), "engine://tests/CMakeLists.txt");
    EXPECT_EQ(to_saved_asset_path(temp_root / "sub" / "nested.txt"), "fstest://sub/nested.txt");
  }

  TEST_F(filesystem_tests, a_file_of_a_project_opened_in_the_working_directory_is_named_by_the_project) {
    asio::io_context io;
    event_system events{ io };
    auto* fs = mounted_fs(events, temp_root, kMountName);
    /// an installed editor is started in the project's own folder: the working directory's
    ///  mount and the project's are then on one folder
    const filepath project_folder = temp_root / "sub";
    mount_again(fs, file_system::kCwd, project_folder);
    mount_again(fs, file_system::kEngineMount, temp_root / "sub" / "deep");

    /// the mounts are kept in the order of their names' hashes, so a name from each side of
    ///  the working directory's is tried
    const natural_t working_directory_hash = FNV(file_system::kCwd);
    bool before = false;
    bool after = false;
    for (const std::string_view name : { "game", "my-game", "a", "b", "zz", "project-one", "The Game" }) {
      (FNV(name) < working_directory_hash ? before : after) = true;
      ASSERT_NE(fs->mount_directory(name, project_folder, mount_scope::PROJECT), nullptr);
      EXPECT_EQ(to_saved_asset_path(project_folder / "nested.txt"), std::format("{}://nested.txt", name));
      EXPECT_EQ(virtualize(project_folder / "nested.txt"), std::format("{}/nested.txt", name));
      /// the engine's own folder under the project's is the deeper mount, and stays the name
      EXPECT_EQ(to_saved_asset_path(project_folder / "deep" / "leaf.lua"), "engine://leaf.lua");
      fs->unmount(name);
    }
    EXPECT_TRUE(before);
    EXPECT_TRUE(after);

    /// with no project there, and no other mount above it, the working directory is all
    ///  that holds the file
    fs->unmount(kMountName);
    EXPECT_EQ(to_saved_asset_path(project_folder / "nested.txt"), "cwd://nested.txt");
  }

  TEST_F(filesystem_tests, a_project_on_the_engines_folder_names_its_files_before_the_engine) {
    asio::io_context io;
    event_system events{ io };
    auto* fs = mounted_fs(events, temp_root, kMountName);
    const filepath folder = temp_root / "sub";
    mount_again(fs, file_system::kCwd, folder);
    mount_again(fs, file_system::kEngineMount, folder);
    EXPECT_EQ(to_saved_asset_path(folder / "nested.txt"), "engine://nested.txt");

    ASSERT_NE(fs->mount_directory("game", folder, mount_scope::PROJECT), nullptr);
    EXPECT_EQ(to_saved_asset_path(folder / "nested.txt"), "game://nested.txt");
    EXPECT_EQ(virtualize(folder / "nested.txt"), "game/nested.txt");
  }

  TEST_F(filesystem_tests, the_working_directory_names_a_file_only_when_no_other_mount_holds_it) {
    asio::io_context io;
    event_system events{ io };
    auto* fs = mounted_fs(events, temp_root, kMountName);
    unmount_if_there(fs, file_system::kEngineMount);

    /// on the same folder as a mount of another name
    mount_again(fs, file_system::kCwd, temp_root);
    EXPECT_EQ(to_saved_asset_path(temp_root / "root-file.txt"), "fstest://root-file.txt");

    /// and deeper than it: a process started in a folder of a mount is still not the name
    mount_again(fs, file_system::kCwd, temp_root / "sub");
    EXPECT_EQ(to_saved_asset_path(temp_root / "sub" / "nested.txt"), "fstest://sub/nested.txt");
    EXPECT_EQ(virtualize(temp_root / "sub" / "deep" / "leaf.lua"), "fstest/sub/deep/leaf.lua");
  }

  TEST_F(filesystem_tests, a_path_written_through_the_working_directory_is_named_again_from_its_file) {
    asio::io_context io;
    event_system events{ io };
    auto* fs = mounted_fs(events, temp_root, kMountName);
    const filepath project_folder = temp_root / "sub";
    mount_again(fs, file_system::kCwd, project_folder);
    mount_again(fs, file_system::kEngineMount, temp_root / "sub" / "deep");
    ASSERT_NE(fs->mount_directory("game", project_folder, mount_scope::PROJECT), nullptr);

    /// what an editor in the project's own folder wrote before the project's mount named its files
    EXPECT_EQ(rename_from_working_directory("cwd://nested.txt"), "game://nested.txt");
    EXPECT_EQ(rename_from_working_directory("cwd://deep/leaf.lua"), "engine://leaf.lua");
    /// one that leads to no file, and one written any other way, is left as it is
    EXPECT_EQ(rename_from_working_directory("cwd://gone.txt"), "cwd://gone.txt");
    EXPECT_EQ(rename_from_working_directory("game://nested.txt"), "game://nested.txt");
    EXPECT_EQ(rename_from_working_directory("nested.txt"), "nested.txt");
    EXPECT_EQ(rename_from_working_directory("cwdish://nested.txt"), "cwdish://nested.txt");
    EXPECT_EQ(rename_from_working_directory(""), "");

    /// a file only the working directory holds keeps the one name it has
    fs->unmount("game");
    fs->unmount(kMountName);
    EXPECT_EQ(rename_from_working_directory("cwd://nested.txt"), "cwd://nested.txt");
  }

}  // namespace other
