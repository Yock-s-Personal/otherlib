/**
 * \file tests/assets/asset_database_tests.cpp
 *
 * the files under a root, by folder and by kind: filled from the disk, kept as the disk
 * changes, asked by folder, name and kind, and changed through it
 **/
#include <chrono>
#include <filesystem>
#include <fstream>
#include <thread>

#include "asset/asset_database.hpp"
#include "other_test.hpp"

namespace other {

  class asset_database_tests : public other_test {
   protected:
    void SetUp() override {
      other_test::SetUp();
      const std::string test_name = ::testing::UnitTest::GetInstance()->current_test_info()->name();
      folder = std::filesystem::temp_directory_path() / "other-asset-database-tests" / test_name;
      std::error_code ec;
      std::filesystem::remove_all(folder, ec);
      std::filesystem::create_directories(folder);
    }

    void TearDown() override {
      std::error_code ec;
      std::filesystem::remove_all(folder, ec);
      other_test::TearDown();
    }

    /// path is under the test's own folder: "game/assets/gold.oass"
    filepath write(const std::string_view path, const std::string_view text = "x") {
      const filepath file = folder / path;
      std::filesystem::create_directories(file.parent_path());
      std::ofstream out(file, std::ios::binary | std::ios::trunc);
      out << text;
      return file;
    }

    /// a small game: a C# project with its output folders, a hidden folder, assets
    void make_game() {
      write("game/Game.csproj", "<Project />");
      write("game/game.toml", "[project]\n");
      write("game/bin/Debug/Game.dll");
      write("game/obj/thing.cs");
      write("game/.other/scene-graph.toml");
      write("game/scripts/player.cs");
      write("game/assets/scenes/menu.oscn");
      write("game/assets/materials/gold.oass", "material gold { }\n");
      write("game/assets/materials/glass.oass", "# clear\nmaterial glass {\n  roughness = 0.1\n}\n");
      write("game/assets/textures/wall.PNG");
      write("game/assets/textures/notes.txt");
      write("game/assets/bin/kept.png");
      std::filesystem::create_directories(folder / "game" / "assets" / "empty");
    }

    asset_root game_root(bool writable = true) const {
      return { .name = "game", .prefix = "", .folder = folder / "game", .writable = writable };
    }

    static std::vector<std::string> paths_of(const ostd::vector<const asset_entry*>& listed) {
      std::vector<std::string> paths;
      for (const asset_entry* entry : listed) {
        paths.push_back(entry->path);
      }
      return paths;
    }

    filepath folder;
  };

  TEST_F(asset_database_tests, a_root_is_filled_from_the_disk_with_each_files_kind) {
    make_game();
    asset_database database;
    const uint64_t before = database.revision();
    const asset_root roots[] = { game_root() };
    database.set_roots(roots);
    EXPECT_GT(database.revision(), before);
    ASSERT_EQ(database.roots().size(), 1u);

    const auto kind_of = [&database](const std::string_view path) -> asset::type {
      const asset_entry* entry = database.find(0, path);
      EXPECT_NE(entry, nullptr) << path;
      return entry != nullptr ? entry->kind : asset::NUM_ASSET_TYPES;
    };
    EXPECT_EQ(kind_of("assets/scenes/menu.oscn"), asset::SCENE);
    EXPECT_EQ(kind_of("assets/materials/gold.oass"), asset::MATERIAL);
    EXPECT_EQ(kind_of("scripts/player.cs"), asset::SCRIPT_FILE);
    EXPECT_EQ(kind_of("Game.csproj"), asset::SCRIPT_PROJECT);
    /// an ending is an ending in any case
    EXPECT_EQ(kind_of("assets/textures/wall.PNG"), asset::TEXTURE);
    /// a file of no kind the engine knows is there all the same
    EXPECT_EQ(kind_of("assets/textures/notes.txt"), asset::EMPTY);

    /// folders are entries, the empty one too
    const asset_entry* materials = database.find(0, "assets/materials");
    ASSERT_NE(materials, nullptr);
    EXPECT_TRUE(materials->folder);
    EXPECT_EQ(materials->name(), "materials");
    EXPECT_EQ(materials->parent(), "assets");
    ASSERT_NE(database.find(0, "assets/empty"), nullptr);
    EXPECT_EQ(database.find(0, "assets")->parent(), "");

    /// left out: a folder whose name begins with a dot, and the output of a C# project.
    ///  a folder that is only called bin, somewhere else, is the project's
    EXPECT_EQ(database.find(0, ".other"), nullptr);
    EXPECT_EQ(database.find(0, ".other/scene-graph.toml"), nullptr);
    EXPECT_EQ(database.find(0, "bin"), nullptr);
    EXPECT_EQ(database.find(0, "obj/thing.cs"), nullptr);
    EXPECT_NE(database.find(0, "assets/bin/kept.png"), nullptr);

    /// in the order of their paths
    const std::span<const asset_entry> all = database.entries(0);
    EXPECT_TRUE(std::ranges::is_sorted(all, {}, &asset_entry::path));
    EXPECT_TRUE(database.entries(7).empty());
  }

  TEST_F(asset_database_tests, an_entry_is_named_as_a_scene_names_it_and_has_an_id_that_stays) {
    make_game();
    asset_database database;
    const asset_root roots[] = { game_root(), { .name = "engine", .prefix = "resources/", .folder = folder / "game" / "assets", .writable = false } };
    database.set_roots(roots);

    const asset_entry* gold = database.find(0, "assets/materials/gold.oass");
    ASSERT_NE(gold, nullptr);
    EXPECT_EQ(database.written(*gold), "game://assets/materials/gold.oass");
    EXPECT_EQ(database.mount_path(*gold), "game/assets/materials/gold.oass");
    EXPECT_TRUE(std::filesystem::equivalent(database.file_of(*gold), folder / "game/assets/materials/gold.oass"));
    EXPECT_EQ(database.find(gold->id), gold);
    EXPECT_EQ(database.find_written("game://assets/materials/gold.oass"), gold);
    EXPECT_EQ(database.find_file(folder / "game/assets/materials/gold.oass"), gold);
    EXPECT_EQ(database.find_written("game://assets/materials/lead.oass"), nullptr);
    EXPECT_EQ(database.find_written("other://assets/materials/gold.oass"), nullptr);
    EXPECT_EQ(database.find(natural_t{ 12345 }), nullptr);

    /// the same file under another root is another entry, named with what stands before it
    const asset_entry* engines = database.find(1, "materials/gold.oass");
    ASSERT_NE(engines, nullptr);
    EXPECT_NE(engines->id, gold->id);
    EXPECT_EQ(database.written(*engines), "engine://resources/materials/gold.oass");
    EXPECT_EQ(database.find_written("engine://resources/materials/gold.oass"), engines);

    /// looked at again, and the roots given again, an entry's id is what it was
    const natural_t id = gold->id;
    database.refresh();
    EXPECT_EQ(database.find(0, "assets/materials/gold.oass")->id, id);
    database.set_roots(roots);
    EXPECT_EQ(database.find(0, "assets/materials/gold.oass")->id, id);
  }

  TEST_F(asset_database_tests, a_file_of_declarations_is_the_kind_it_declares_and_toml_is_none) {
    /// the TOML a material and a pipeline once were, which says what it is and is not asked
    write("game/a.toml", "asset-type = \"material\"\nname = \"a\"\n");
    write("game/b.toml", "asset-type = \"rendering-pipeline\"\n");
    write("game/old.omat", "asset-type = \"material\"\nname = \"old\"\n");
    write("game/config.toml", "[application]\nname = \"x\"\n");
    write("game/broken.toml", "[application\nname =");
    write("game/glass.oass", "# a material of glass\n\nmaterial glass {\n  roughness = 0.1\n}\n");
    write("game/pipe.oass", "use \"kinds.oass\"\npipeline main {\n  pass a { }\n}\n");
    write("game/kinds.oass", "struct light {\n  material = 1\n}\nenum shade { A B }\n");
    write("game/later.oass", "struct thing {\n  x = 1\n}\n# pipeline in a comment\nmaterial after { }\n");

    asset_database database;
    const asset_root roots[] = { game_root() };
    database.set_roots(roots);
    EXPECT_EQ(database.find(0, "a.toml")->kind, asset::EMPTY);
    EXPECT_EQ(database.find(0, "b.toml")->kind, asset::EMPTY);
    EXPECT_EQ(database.find(0, "old.omat")->kind, asset::EMPTY);
    EXPECT_EQ(database.find(0, "config.toml")->kind, asset::EMPTY);
    EXPECT_EQ(database.find(0, "broken.toml")->kind, asset::EMPTY);
    EXPECT_EQ(database.find(0, "glass.oass")->kind, asset::MATERIAL);
    EXPECT_EQ(database.find(0, "pipe.oass")->kind, asset::RENDERING_PIPELINE);
    /// a word inside a block, or in a comment, declares nothing
    EXPECT_EQ(database.find(0, "kinds.oass")->kind, asset::EMPTY);
    EXPECT_EQ(database.find(0, "later.oass")->kind, asset::MATERIAL);

    /// a file written again may declare something else
    write("game/glass.oass", "# what was a material of glass\n\npipeline glass {\n  pass a { }\n}\n");
    database.refresh();
    EXPECT_EQ(database.find(0, "glass.oass")->kind, asset::RENDERING_PIPELINE);
  }

  TEST_F(asset_database_tests, looking_again_finds_what_was_added_changed_and_removed_and_says_so) {
    make_game();
    asset_database database;
    const asset_root roots[] = { game_root() };
    database.set_roots(roots);

    /// nothing changed: nothing is said to have
    const uint64_t settled = database.revision();
    database.refresh();
    EXPECT_EQ(database.revision(), settled);

    write("game/assets/materials/lead.oass");
    write("game/assets/new-folder/inside.png");
    write("game/assets/materials/gold.oass", "material gold { }\n# written again, and longer than it was\n");
    std::filesystem::remove(folder / "game/assets/scenes/menu.oscn");
    database.refresh();
    EXPECT_GT(database.revision(), settled);

    EXPECT_NE(database.find(0, "assets/materials/lead.oass"), nullptr);
    EXPECT_NE(database.find(0, "assets/new-folder"), nullptr);
    EXPECT_NE(database.find(0, "assets/new-folder/inside.png"), nullptr);
    EXPECT_EQ(database.find(0, "assets/scenes/menu.oscn"), nullptr);

    const auto said = [&database](asset_change::kind what, const std::string_view path) -> bool {
      return std::ranges::any_of(database.last_changes(), [&](const asset_change& change) -> bool { return change.what == what && change.entry.path == path; });
    };
    EXPECT_TRUE(said(asset_change::kind::ADDED, "assets/materials/lead.oass"));
    EXPECT_TRUE(said(asset_change::kind::ADDED, "assets/new-folder"));
    EXPECT_TRUE(said(asset_change::kind::ADDED, "assets/new-folder/inside.png"));
    EXPECT_TRUE(said(asset_change::kind::CHANGED, "assets/materials/gold.oass"));
    EXPECT_TRUE(said(asset_change::kind::REMOVED, "assets/scenes/menu.oscn"));
    EXPECT_EQ(database.last_changes().size(), 5u);

    /// a folder taken away takes what was in it
    std::filesystem::remove_all(folder / "game/assets/textures");
    database.refresh();
    EXPECT_EQ(database.find(0, "assets/textures"), nullptr);
    EXPECT_EQ(database.find(0, "assets/textures/wall.PNG"), nullptr);
  }

  TEST_F(asset_database_tests, entries_are_asked_for_by_folder_name_and_kind) {
    make_game();
    asset_database database;
    const asset_root roots[] = { game_root() };
    database.set_roots(roots);

    /// what is in one folder: its folders and its files of a known kind
    EXPECT_EQ(paths_of(database.list({ .root = 0, .under = "assets" })),
              (std::vector<std::string>{ "assets/bin", "assets/empty", "assets/materials", "assets/scenes", "assets/textures" }));
    EXPECT_EQ(paths_of(database.list({ .root = 0, .under = "assets/textures" })), (std::vector<std::string>{ "assets/textures/wall.PNG" }));
    /// and its other files when they are asked for
    EXPECT_EQ(paths_of(database.list({ .root = 0, .under = "assets/textures", .other_files = true })),
              (std::vector<std::string>{ "assets/textures/notes.txt", "assets/textures/wall.PNG" }));
    /// the top of a root
    EXPECT_EQ(paths_of(database.list({ .root = 0, .folders = false })), (std::vector<std::string>{ "Game.csproj" }));
    /// the folders alone, as a tree of them is drawn from
    EXPECT_EQ(paths_of(database.list({ .root = 0, .recursive = true, .files = false })),
              (std::vector<std::string>{ "assets", "assets/bin", "assets/empty", "assets/materials", "assets/scenes", "assets/textures", "scripts" }));

    /// everything below a folder, of one kind or of two
    const uint32_t materials = asset_query::kind_bit(asset::MATERIAL);
    const uint32_t textures = asset_query::kind_bit(asset::TEXTURE);
    EXPECT_EQ(paths_of(database.list({ .root = 0, .under = "assets", .recursive = true, .kinds = materials, .folders = false })),
              (std::vector<std::string>{ "assets/materials/glass.oass", "assets/materials/gold.oass" }));
    EXPECT_EQ(paths_of(database.list({ .recursive = true, .kinds = materials | textures, .folders = false })),
              (std::vector<std::string>{ "assets/bin/kept.png", "assets/materials/glass.oass", "assets/materials/gold.oass", "assets/textures/wall.PNG" }));

    /// by a part of the name, in any case; of the name, and not of the folders above it
    EXPECT_EQ(paths_of(database.list({ .recursive = true, .text = "GOL" })), (std::vector<std::string>{ "assets/materials/gold.oass" }));
    EXPECT_EQ(paths_of(database.list({ .recursive = true, .text = "materials", .folders = false })), (std::vector<std::string>{}));
    EXPECT_EQ(paths_of(database.list({ .recursive = true, .text = "terial" })), (std::vector<std::string>{ "assets/materials" }));

    /// a folder that is not there has nothing in it, and a folder's name is not a beginning
    EXPECT_TRUE(database.list({ .root = 0, .under = "assets/nowhere" }).empty());
    EXPECT_TRUE(database.list({ .root = 0, .under = "assets/mat" }).empty());
    EXPECT_TRUE(database.list({ .root = 3 }).empty());
  }

  TEST_F(asset_database_tests, the_watching_finds_a_change_without_being_asked_to_look) {
    make_game();
    asset_database database;
    const asset_root roots[] = { game_root() };
    database.set_roots(roots);
    database.watch(0.05);

    /// takes what the watching found, for as long as it takes to find the file
    const auto wait_for = [&database](const std::string_view path, bool there) -> bool {
      const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
      while (std::chrono::steady_clock::now() < deadline) {
        database.tick();
        if ((database.find(0, path) != nullptr) == there) {
          return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
      }
      return false;
    };

    write("game/assets/materials/lead.oass");
    EXPECT_TRUE(wait_for("assets/materials/lead.oass", true));
    std::filesystem::rename(folder / "game/assets/materials/lead.oass", folder / "game/assets/materials/tin.oass");
    EXPECT_TRUE(wait_for("assets/materials/tin.oass", true));
    EXPECT_TRUE(wait_for("assets/materials/lead.oass", false));
    std::filesystem::remove(folder / "game/assets/materials/tin.oass");
    EXPECT_TRUE(wait_for("assets/materials/tin.oass", false));

    /// with nothing changing, nothing is handed over
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    database.tick();
    const uint64_t settled = database.revision();
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    EXPECT_FALSE(database.tick());
    EXPECT_EQ(database.revision(), settled);

    /// stopped, it finds nothing more until it is asked to look
    database.watch(0.0);
    write("game/assets/materials/zinc.oass");
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    EXPECT_FALSE(database.tick());
    EXPECT_EQ(database.find(0, "assets/materials/zinc.oass"), nullptr);
    database.refresh();
    EXPECT_NE(database.find(0, "assets/materials/zinc.oass"), nullptr);
  }

  TEST_F(asset_database_tests, a_folder_is_made_where_there_is_none_of_that_name) {
    make_game();
    asset_database database;
    const asset_root roots[] = { game_root(), { .name = "engine", .prefix = "", .folder = folder / "game" / "assets", .writable = false } };
    database.set_roots(roots);

    EXPECT_TRUE(database.make_folder(0, "assets", "sounds").empty());
    EXPECT_TRUE(std::filesystem::is_directory(folder / "game/assets/sounds"));
    ASSERT_NE(database.find(0, "assets/sounds"), nullptr);
    EXPECT_TRUE(database.find(0, "assets/sounds")->folder);
    EXPECT_TRUE(database.make_folder(0, "", "at-the-top").empty());
    EXPECT_NE(database.find(0, "at-the-top"), nullptr);

    EXPECT_FALSE(database.make_folder(0, "assets", "sounds").empty());
    EXPECT_FALSE(database.make_folder(0, "assets", "materials").empty());
    EXPECT_FALSE(database.make_folder(0, "assets/nowhere", "x").empty());
    EXPECT_FALSE(database.make_folder(0, "assets/materials/gold.oass", "x").empty());
    for (const std::string_view name : { "", ".", "..", "a/b", "a\\b", "what?", " lead", "trail ", "dot." }) {
      EXPECT_FALSE(database.make_folder(0, "assets", name).empty()) << name;
    }
    /// under a root that is not to be changed, nothing is
    const std::string refused = database.make_folder(1, "", "sounds2");
    EXPECT_NE(refused.find("engine"), std::string::npos);
    EXPECT_FALSE(std::filesystem::exists(folder / "game/assets/sounds2"));
    EXPECT_FALSE(database.make_folder(5, "", "x").empty());
  }

  TEST_F(asset_database_tests, a_file_is_renamed_and_keeps_its_ending_and_a_folder_takes_what_is_in_it) {
    make_game();
    asset_database database;
    const asset_root roots[] = { game_root() };
    database.set_roots(roots);

    const natural_t gold = database.find(0, "assets/materials/gold.oass")->id;
    EXPECT_TRUE(database.rename(gold, "brass.oass").empty());
    EXPECT_TRUE(std::filesystem::exists(folder / "game/assets/materials/brass.oass"));
    EXPECT_FALSE(std::filesystem::exists(folder / "game/assets/materials/gold.oass"));
    EXPECT_EQ(database.find(0, "assets/materials/gold.oass"), nullptr);
    const asset_entry* brass = database.find(0, "assets/materials/brass.oass");
    ASSERT_NE(brass, nullptr);
    /// another name is another entry: what named the old one no longer finds it
    EXPECT_NE(brass->id, gold);
    EXPECT_FALSE(database.rename(gold, "again.oass").empty());

    EXPECT_FALSE(database.rename(brass->id, "brass.oscn").empty());
    EXPECT_FALSE(database.rename(brass->id, "brass").empty());
    EXPECT_FALSE(database.rename(brass->id, "glass.oass").empty());
    EXPECT_FALSE(database.rename(brass->id, "a/b.oass").empty());
    /// its own name again is no change and no refusal, and its letters' case can change
    EXPECT_TRUE(database.rename(brass->id, "brass.oass").empty());
    EXPECT_TRUE(database.rename(brass->id, "Brass.OASS").empty());
    EXPECT_NE(database.find(0, "assets/materials/Brass.OASS"), nullptr);

    const natural_t textures = database.find(0, "assets/textures")->id;
    EXPECT_FALSE(database.rename(textures, "materials").empty());
    EXPECT_TRUE(database.rename(textures, "images").empty());
    EXPECT_EQ(database.find(0, "assets/textures/wall.PNG"), nullptr);
    EXPECT_NE(database.find(0, "assets/images/wall.PNG"), nullptr);
  }

  TEST_F(asset_database_tests, a_file_is_moved_to_another_folder_of_its_root) {
    make_game();
    asset_database database;
    const asset_root roots[] = { game_root() };
    database.set_roots(roots);

    const natural_t wall = database.find(0, "assets/textures/wall.PNG")->id;
    EXPECT_TRUE(database.move(wall, "assets/materials").empty());
    EXPECT_TRUE(std::filesystem::exists(folder / "game/assets/materials/wall.PNG"));
    EXPECT_NE(database.find(0, "assets/materials/wall.PNG"), nullptr);
    EXPECT_EQ(database.find(0, "assets/textures/wall.PNG"), nullptr);

    /// to the top of the root, and to where it is already
    const natural_t moved = database.find(0, "assets/materials/wall.PNG")->id;
    EXPECT_TRUE(database.move(moved, "").empty());
    const natural_t at_top = database.find(0, "wall.PNG")->id;
    EXPECT_TRUE(database.move(at_top, "").empty());

    write("game/assets/scenes/wall.PNG");
    database.refresh();
    EXPECT_FALSE(database.move(at_top, "assets/scenes").empty());
    EXPECT_FALSE(database.move(at_top, "assets/nowhere").empty());
    EXPECT_FALSE(database.move(at_top, "assets/materials/gold.oass").empty());

    /// a folder goes with what is in it, and not into itself
    const natural_t materials = database.find(0, "assets/materials")->id;
    EXPECT_FALSE(database.move(materials, "assets/materials").empty());
    std::filesystem::create_directories(folder / "game/assets/materials/metals");
    database.refresh();
    EXPECT_FALSE(database.move(materials, "assets/materials/metals").empty());
    EXPECT_TRUE(database.move(materials, "assets/empty").empty());
    EXPECT_NE(database.find(0, "assets/empty/materials/gold.oass"), nullptr);
    EXPECT_EQ(database.find(0, "assets/materials"), nullptr);
  }

  TEST_F(asset_database_tests, a_file_is_taken_away_by_whatever_the_database_is_given_to_do_it_with) {
    make_game();
    asset_database database;
    const asset_root roots[] = { game_root(), { .name = "engine", .prefix = "", .folder = folder / "game" / "assets", .writable = false } };
    database.set_roots(roots);
    const natural_t gold = database.find(0, "assets/materials/gold.oass")->id;

    /// given nothing, it deletes nothing
    EXPECT_FALSE(database.remove(gold).empty());
    EXPECT_TRUE(std::filesystem::exists(folder / "game/assets/materials/gold.oass"));

    std::vector<filepath> taken;
    database.take_away = [&taken](const filepath& file) -> bool {
      taken.push_back(file);
      std::error_code ec;
      return std::filesystem::remove_all(file, ec) > 0;
    };
    EXPECT_TRUE(database.remove(gold).empty());
    ASSERT_EQ(taken.size(), 1u);
    EXPECT_EQ(taken[0].filename(), "gold.oass");
    EXPECT_EQ(database.find(0, "assets/materials/gold.oass"), nullptr);
    EXPECT_FALSE(database.remove(gold).empty());

    /// a folder with what is in it
    EXPECT_TRUE(database.remove(database.find(0, "assets/textures")->id).empty());
    EXPECT_EQ(database.find(0, "assets/textures/wall.PNG"), nullptr);

    /// what could not be taken away is still there, and said so
    database.take_away = [](const filepath&) -> bool {
      return false;
    };
    EXPECT_FALSE(database.remove(database.find(0, "assets/scenes/menu.oscn")->id).empty());
    EXPECT_NE(database.find(0, "assets/scenes/menu.oscn"), nullptr);

    /// nothing of a root that is not to be changed is renamed, moved or taken away
    database.take_away = [&taken](const filepath& file) -> bool {
      taken.push_back(file);
      return true;
    };
    const natural_t engines = database.find(1, "scenes/menu.oscn")->id;
    EXPECT_FALSE(database.remove(engines).empty());
    EXPECT_FALSE(database.rename(engines, "main.oscn").empty());
    EXPECT_FALSE(database.move(engines, "").empty());
    EXPECT_EQ(taken.size(), 2u);
  }

  TEST_F(asset_database_tests, what_refers_to_a_file_is_read_from_the_scenes_and_materials_and_read_once) {
    make_game();
    write("game/assets/scenes/level.oscn");
    asset_database database;
    const asset_root roots[] = { game_root() };
    database.set_roots(roots);

    /// the menu uses gold; gold has the wall as its texture; the level uses nothing
    int32_t reads = 0;
    database.read_references = [&reads](const filepath& file, asset::type kind) -> ostd::vector<std::string> {
      ++reads;
      if (file.filename() == "menu.oscn") {
        EXPECT_EQ(kind, asset::SCENE);
        return { "game/assets/materials/gold.oass" };
      }
      if (file.filename() == "gold.oass") {
        EXPECT_EQ(kind, asset::MATERIAL);
        return { "game/assets/textures/wall.PNG", "game/assets/textures/gone.png" };
      }
      return {};
    };

    const asset_entry* gold = database.find(0, "assets/materials/gold.oass");
    const asset_entry* wall = database.find(0, "assets/textures/wall.PNG");
    EXPECT_EQ(paths_of(database.referrers_of(*gold)), (std::vector<std::string>{ "assets/scenes/menu.oscn" }));
    EXPECT_EQ(paths_of(database.referrers_of(*wall)), (std::vector<std::string>{ "assets/materials/gold.oass" }));
    EXPECT_TRUE(database.referrers_of(*database.find(0, "assets/scenes/level.oscn")).empty());
    /// a folder is referred to by whatever refers to something in it, from outside or in
    EXPECT_EQ(paths_of(database.referrers_of(*database.find(0, "assets/textures"))), (std::vector<std::string>{ "assets/materials/gold.oass" }));
    EXPECT_EQ(paths_of(database.referrers_of(*database.find(0, "assets"))), (std::vector<std::string>{ "assets/materials/gold.oass", "assets/scenes/menu.oscn" }));

    /// the two scenes and the two materials were each read once, however often it was asked
    EXPECT_EQ(reads, 4);
    static_cast<void>(database.referrers_of(*gold));
    EXPECT_EQ(reads, 4);

    /// a file that was written since is read again, and only that one
    database.read_references = [&reads](const filepath&, asset::type) -> ostd::vector<std::string> {
      ++reads;
      return {};
    };
    write("game/assets/scenes/menu.oscn", "written again, and longer than it was");
    database.refresh();
    EXPECT_TRUE(database.referrers_of(*database.find(0, "assets/materials/gold.oass")).empty());
    EXPECT_EQ(reads, 5);

    /// whoever asks every frame is told to wait: a file is read a tick, and none by asking
    write("game/assets/scenes/level.oscn", "written again too, and longer than it was");
    database.refresh();
    const asset_entry* gold_again = database.find(0, "assets/materials/gold.oass");
    EXPECT_FALSE(database.referrers_when_read(*gold_again).has_value());
    EXPECT_EQ(reads, 5);
    database.tick();
    EXPECT_EQ(reads, 6);
    /// the tick after the last file was read finds none left
    database.tick();
    EXPECT_EQ(reads, 6);
    ASSERT_TRUE(database.referrers_when_read(*gold_again).has_value());
    EXPECT_TRUE(database.referrers_when_read(*gold_again)->empty());
    EXPECT_EQ(reads, 6);

    /// with no way to read a file, nothing refers to anything
    asset_database plain;
    plain.set_roots(roots);
    EXPECT_TRUE(plain.referrers_of(*plain.find(0, "assets/materials/gold.oass")).empty());
  }

}  // namespace other
