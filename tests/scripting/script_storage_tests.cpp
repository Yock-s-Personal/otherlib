/**
 * \file tests/scripting/script_storage_tests.cpp
 *
 * what a game keeps from one run to the next: where it goes, a store's values kept, read,
 * asked for and deleted, a store saved as a file that another run reads, whole files by a
 * name, and the same from C#, from Lua and from a program. everything is kept in a
 * folder of the test's own
 **/
#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>

#include <glm/glm.hpp>
#include <toml++/toml.hpp>

#include "scripting/script_storage.hpp"

#include "script_api_tests.hpp"

namespace other {
  namespace {

    constexpr std::string_view kLuaNames = "local st, T = Other:Storage(), Other:Tell()\n";

    constexpr std::string_view kLuaSetsAll =
      "st:SetInt('settings', 'lives', 3)\n"
      "st:SetFloat('settings', 'volume', 0.25)\n"
      "st:SetBool('settings', 'muted', true)\n"
      "st:SetText('settings', 'name', 'Ada')\n"
      "st:SetVec2('settings', 'corner', Vec2.new(1, 2))\n"
      "st:SetVec3('settings', 'place', Vec3.new(1, 2, 3))\n"
      "st:SetVec4('settings', 'tint', Vec4.new(0.5, 0.25, 0.125, 1))\n";
    constexpr std::string_view kProgramSetsAll =
      "storage set_int \"settings\" \"lives\" 3\n"
      "storage set_float \"settings\" \"volume\" 0.25\n"
      "storage set_bool \"settings\" \"muted\" true\n"
      "storage set_text \"settings\" \"name\" \"Ada\"\n"
      "storage set_vec2 \"settings\" \"corner\" [1.0, 2.0]\n"
      "storage set_vec3 \"settings\" \"place\" [1.0, 2.0, 3.0]\n"
      "storage set_vec4 \"settings\" \"tint\" [0.5, 0.25, 0.125, 1.0]\n";

    /// each asks with something else to give, which is not what is told when the value is there
    constexpr std::string_view kLuaTellsAll =
      "T:Whole(st:GetInt('settings', 'lives', 99))\n"
      "T:Number(st:GetFloat('settings', 'volume', 99))\n"
      "T:Flag(st:GetBool('settings', 'muted', false))\n"
      "T:Text(st:GetText('settings', 'name', 'nobody'))\n"
      "T:Vec2(st:GetVec2('settings', 'corner', Vec2.new(9, 9)))\n"
      "T:Vec3(st:GetVec3('settings', 'place', Vec3.new(9, 9, 9)))\n"
      "T:Vec4(st:GetVec4('settings', 'tint', Vec4.new(9, 9, 9, 9)))\n";
    constexpr std::string_view kProgramTellsAll =
      "tell whole storage.get_int(\"settings\", \"lives\", 99)\n"
      "tell number storage.get_float(\"settings\", \"volume\", 99.0)\n"
      "tell flag storage.get_bool(\"settings\", \"muted\", false)\n"
      "tell text storage.get_text(\"settings\", \"name\", \"nobody\")\n"
      "tell vec2 storage.get_vec2(\"settings\", \"corner\", [9.0, 9.0])\n"
      "tell vec3 storage.get_vec3(\"settings\", \"place\", [9.0, 9.0, 9.0])\n"
      "tell vec4 storage.get_vec4(\"settings\", \"tint\", [9.0, 9.0, 9.0, 9.0])\n";

    const std::vector<std::string> kAllAsTold = { "3", "0.2500", "true", "Ada", "[1.0000, 2.0000]", "[1.0000, 2.0000, 3.0000]", "[0.5000, 0.2500, 0.1250, 1.0000]" };
    const std::vector<std::string> kNoneAsTold = { "99", "99.0000", "false", "nobody", "[9.0000, 9.0000]", "[9.0000, 9.0000, 9.0000]", "[9.0000, 9.0000, 9.0000, 9.0000]" };

    std::string contents_of(const filepath& file) {
      std::ifstream in{ file, std::ios::binary };
      std::ostringstream text;
      text << in.rdbuf();
      return text.str();
    }

    void write(const filepath& file, const std::string_view contents) {
      std::filesystem::create_directories(file.parent_path());
      std::ofstream out{ file, std::ios::binary | std::ios::trunc };
      out << contents;
    }

  }  // namespace

  class script_storage_tests : public script_api_test {
   protected:
    void SetUp() override {
      script_api_test::SetUp();
      kept = folder / "saved";
      script_storage::set_folder(kept);
    }

    void TearDown() override {
      script_storage::set_folder({});
      script_api_test::TearDown();
    }

    /// as the next run of the game finds it: nothing in mind, the files as they are
    void run_again() { script_storage::set_folder(kept); }
    /// and as a game that never kept anything finds it
    void start_over() {
      std::error_code ec;
      std::filesystem::remove_all(kept, ec);
      script_storage::set_folder(kept);
    }

    std::vector<std::string> lua_says(const std::string_view code) {
      return lua_tells(std::format("{}{}", kLuaNames, code));
    }
    /// the status the program's last row left. one that is none when it did not build
    uint64_t program_leaves(const std::string_view code) {
      const opt<program_end> end = run_program(code);
      EXPECT_TRUE(end.has_value()) << "the program did not build: " << said;
      return end.has_value() ? end->flag : std::numeric_limits<uint64_t>::max();
    }

    enum class by { CSHARP,
                    LUA,
                    PROGRAM };
    constexpr static by kEach[] = { by::CSHARP, by::LUA, by::PROGRAM };
    static std::string_view name_of(const by who) {
      return who == by::CSHARP ? "C#" : who == by::LUA ? "Lua" :
                                                         "a program";
    }

    /// every value of "settings" as one of the three reads it, each asked with something
    ///  else to give
    std::vector<std::string> all_read_by(const by who) {
      switch (who) {
        case by::CSHARP: {
          const auto read = [this](const int32_t what) -> float {
            return csharp<float>("StorageProbe", "Read", what);
          };
          const glm::vec2 corner = { read(4), read(5) };
          const glm::vec3 place = { read(6), read(7), read(8) };
          const glm::vec4 tint = { read(9), read(10), read(11), read(12) };
          return { std::format("{}", static_cast<int64_t>(read(0))), script_api::as_text(read(1)), read(2) != 0.f ? "true" : "false", read(3) != 0.f ? "Ada" : "not Ada", script_api::as_text(&corner.x, 2),
                   script_api::as_text(&place.x, 3), script_api::as_text(&tint.x, 4) };
        }

        case by::LUA: return lua_says(kLuaTellsAll);
        case by::PROGRAM: return program_tells(kProgramTellsAll);
        default: return {};
      }
    }

    ::testing::AssertionResult all_set_and_saved_by(const by who) {
      switch (who) {
        case by::CSHARP:
          if (csharp<int32_t>("StorageProbe", "SetAll") != 1 || csharp<int32_t>("StorageProbe", "Do", 3) != 1) {
            return ::testing::AssertionFailure() << "C# did not keep or did not save";
          }
          return ::testing::AssertionSuccess();

        case by::LUA: {
          const std::string error = lua_error(std::format("{}{}local done, why = st:Save('settings')\nassert(done, why)", kLuaNames, kLuaSetsAll));
          return error.empty() ? ::testing::AssertionSuccess() : ::testing::AssertionFailure() << "Lua raised: " << error;
        }

        case by::PROGRAM: {
          const uint64_t left = program_leaves(std::format("{}storage save \"settings\"\n", kProgramSetsAll));
          return left == static_cast<uint64_t>(VM_OK) ? ::testing::AssertionSuccess() : ::testing::AssertionFailure() << "the program's last row left " << left;
        }

        default: return ::testing::AssertionFailure() << "nobody to ask";
      }
    }

    filepath kept;
  };

  TEST_F(script_storage_tests, a_project_in_work_keeps_it_in_its_own_folder_and_a_packaged_game_in_the_users) {
    const filepath project_file = filepath{ "C:/games/demo" } / "demo.oproj";
    /// a project opened from its own folder, played in the editor or run from its source
    EXPECT_EQ(script_storage::folder_for("", project_file, "Demo", false), filepath{ "C:/games/demo" } / ".other" / "saved");
    /// a packaged game has no such folder, and its own may not be one it can write to
    EXPECT_EQ(script_storage::folder_for("", project_file, "Demo", true), get_app_data_folder("Demo") / "saved");
    EXPECT_NE(script_storage::folder_for("", project_file, "Demo", true), script_storage::folder_for("", project_file, "Demo", false));
    /// a name is made a folder's name, and a project with none has its file's
    EXPECT_EQ(script_storage::folder_for("", project_file, "Star: Wars?", true), get_app_data_folder("Star_ Wars_") / "saved");
    EXPECT_EQ(script_storage::folder_for("", project_file, "", true), get_app_data_folder("demo") / "saved");
    /// the config's folder is the folder, whichever it is
    EXPECT_EQ(script_storage::folder_for("D:/elsewhere", project_file, "Demo", true), filepath{ "D:/elsewhere" });
    EXPECT_EQ(script_storage::folder_for("D:/elsewhere", project_file, "Demo", false), filepath{ "D:/elsewhere" });
  }

  TEST_F(script_storage_tests, a_name_is_a_files_name_and_never_a_path) {
    for (const std::string_view name : { "settings", "save-1", "slot_2", "notes.txt", "A9" }) {
      EXPECT_TRUE(script_storage::is_name(name)) << name;
    }
    for (const std::string_view name : { "", ".", "..", ".hidden", "../outside", "a/b", "a\\b", "C:settings", "two words", "caf\xC3\xA9", "name*" }) {
      EXPECT_FALSE(script_storage::is_name(name)) << name;
    }
    EXPECT_TRUE(script_storage::is_name(std::string(64, 'a')));
    EXPECT_FALSE(script_storage::is_name(std::string(65, 'a')));

    /// one that is none keeps nothing and writes nothing, anywhere
    EXPECT_FALSE(script_storage::set_integer("../outside", "lives", 3));
    EXPECT_FALSE(script_storage::has("../outside", "lives"));
    EXPECT_FALSE(script_storage::save("../outside"));
    EXPECT_FALSE(script_storage::write_file("../outside.txt", "no"));
    EXPECT_FALSE(script_storage::read_file("../outside.txt").has_value());
    EXPECT_FALSE(script_storage::set_integer("settings", "", 3));
    EXPECT_FALSE(std::filesystem::exists(folder / "outside.toml"));
    EXPECT_FALSE(std::filesystem::exists(folder / "outside.txt"));
  }

  TEST_F(script_storage_tests, each_kind_of_value_is_kept_read_asked_for_and_deleted) {
    using script_storage::kind;
    EXPECT_FALSE(script_storage::has("settings", "lives"));
    EXPECT_EQ(script_storage::kind_of("settings", "lives"), kind::NONE);
    EXPECT_EQ(script_storage::get_integer("settings", "lives", 7), 7);

    ASSERT_TRUE(script_storage::set_integer("settings", "lives", 3));
    ASSERT_TRUE(script_storage::set_decimal("settings", "volume", 0.25));
    ASSERT_TRUE(script_storage::set_boolean("settings", "muted", true));
    ASSERT_TRUE(script_storage::set_text("settings", "name", "Ada"));
    ASSERT_TRUE(script_storage::set_vector("settings", "corner", { 1.f, 2.f, 8.f, 8.f }, 2));
    ASSERT_TRUE(script_storage::set_vector("settings", "place", { 1.f, 2.f, 3.f, 8.f }, 3));
    ASSERT_TRUE(script_storage::set_vector("settings", "tint", { 0.5f, 0.25f, 0.125f, 1.f }, 4));

    EXPECT_EQ(script_storage::kind_of("settings", "lives"), kind::INTEGER);
    EXPECT_EQ(script_storage::kind_of("settings", "volume"), kind::DECIMAL);
    EXPECT_EQ(script_storage::kind_of("settings", "muted"), kind::BOOLEAN);
    EXPECT_EQ(script_storage::kind_of("settings", "name"), kind::TEXT);
    EXPECT_EQ(script_storage::kind_of("settings", "corner"), kind::VEC2);
    EXPECT_EQ(script_storage::kind_of("settings", "place"), kind::VEC3);
    EXPECT_EQ(script_storage::kind_of("settings", "tint"), kind::VEC4);
    EXPECT_EQ(script_storage::keys("settings").size(), 7u);

    EXPECT_EQ(script_storage::get_integer("settings", "lives", 7), 3);
    EXPECT_EQ(script_storage::get_decimal("settings", "volume", 7.0), 0.25);
    EXPECT_TRUE(script_storage::get_boolean("settings", "muted", false));
    EXPECT_EQ(script_storage::get_text("settings", "name", "nobody"), "Ada");
    /// what was given beyond a vector's own length is not kept
    EXPECT_EQ(script_storage::get_vector("settings", "corner", glm::vec4{ 9.f }, 2), (glm::vec4{ 1.f, 2.f, 0.f, 0.f }));
    EXPECT_EQ(script_storage::get_vector("settings", "place", glm::vec4{ 9.f }, 3), (glm::vec4{ 1.f, 2.f, 3.f, 0.f }));
    EXPECT_EQ(script_storage::get_vector("settings", "tint", glm::vec4{ 9.f }, 4), (glm::vec4{ 0.5f, 0.25f, 0.125f, 1.f }));

    /// a value of another kind is not the one asked for. a whole number is a float, and
    ///  a float with no fraction a whole number
    EXPECT_EQ(script_storage::get_integer("settings", "name", 7), 7);
    EXPECT_EQ(script_storage::get_text("settings", "lives", "nobody"), "nobody");
    EXPECT_FALSE(script_storage::get_boolean("settings", "lives", false));
    EXPECT_EQ(script_storage::get_vector("settings", "place", glm::vec4{ 9.f }, 2), glm::vec4{ 9.f });
    EXPECT_EQ(script_storage::get_decimal("settings", "lives", 7.0), 3.0);
    EXPECT_EQ(script_storage::get_integer("settings", "volume", 7), 7);
    ASSERT_TRUE(script_storage::set_decimal("settings", "whole", 12.0));
    EXPECT_EQ(script_storage::get_integer("settings", "whole", 7), 12);

    /// set again, it is what it was last set to, of whatever kind
    ASSERT_TRUE(script_storage::set_text("settings", "lives", "many"));
    EXPECT_EQ(script_storage::kind_of("settings", "lives"), kind::TEXT);

    /// what no file holds is not kept
    EXPECT_FALSE(script_storage::set_decimal("settings", "bad", std::numeric_limits<double>::infinity()));
    EXPECT_FALSE(script_storage::set_vector("settings", "bad", { 1.f, std::numeric_limits<float>::quiet_NaN(), 0.f, 0.f }, 3));
    EXPECT_FALSE(script_storage::set_vector("settings", "bad", glm::vec4{ 1.f }, 5));
    EXPECT_FALSE(script_storage::has("settings", "bad"));

    EXPECT_TRUE(script_storage::remove("settings", "lives"));
    EXPECT_FALSE(script_storage::remove("settings", "lives"));
    EXPECT_FALSE(script_storage::has("settings", "lives"));
    EXPECT_TRUE(script_storage::has("settings", "volume"));
    EXPECT_TRUE(script_storage::clear("settings"));
    EXPECT_TRUE(script_storage::keys("settings").empty());
    /// another store never had them
    EXPECT_FALSE(script_storage::has("other", "volume"));
  }

  TEST_F(script_storage_tests, a_saved_store_is_a_toml_file_that_the_next_run_reads) {
    ASSERT_TRUE(script_storage::set_integer("settings", "lives", 3));
    ASSERT_TRUE(script_storage::set_decimal("settings", "volume", 0.25));
    ASSERT_TRUE(script_storage::set_boolean("settings", "muted", true));
    ASSERT_TRUE(script_storage::set_text("settings", "name", "Ada \"the first\"\nof two lines"));
    ASSERT_TRUE(script_storage::set_vector("settings", "place", { 0.1f, 2.f, -3.5f, 0.f }, 3));
    /// kept, and in no file until it is saved
    EXPECT_FALSE(std::filesystem::exists(kept / "settings.toml"));
    ASSERT_TRUE(script_storage::save("settings"));
    ASSERT_TRUE(std::filesystem::is_regular_file(kept / "settings.toml"));
    EXPECT_FALSE(std::filesystem::exists(kept / "settings.toml.new"));

    /// it is a file a person reads and changes: a float's part is the float's own digits
    const std::string text = contents_of(kept / "settings.toml");
    EXPECT_NE(text.find("lives = 3"), std::string::npos) << text;
    EXPECT_NE(text.find("muted = true"), std::string::npos) << text;
    EXPECT_NE(text.find("0.1,"), std::string::npos) << text;
    const toml::table read = toml::parse(text);
    EXPECT_EQ(read["lives"].value<int64_t>(), 3);
    EXPECT_EQ(read["volume"].value<double>(), 0.25);
    EXPECT_EQ(read["name"].value<std::string>(), "Ada \"the first\"\nof two lines");
    ASSERT_TRUE(read["place"].is_array());
    EXPECT_EQ(read["place"].as_array()->size(), 3u);

    run_again();
    EXPECT_EQ(script_storage::get_integer("settings", "lives", 7), 3);
    EXPECT_EQ(script_storage::get_decimal("settings", "volume", 7.0), 0.25);
    EXPECT_TRUE(script_storage::get_boolean("settings", "muted", false));
    EXPECT_EQ(script_storage::get_text("settings", "name", "nobody"), "Ada \"the first\"\nof two lines");
    EXPECT_EQ(script_storage::get_vector("settings", "place", glm::vec4{ 9.f }, 3), (glm::vec4{ 0.1f, 2.f, -3.5f, 0.f }));

    /// a file changed by hand is what the next run has: a whole number where a float was
    write(kept / "settings.toml", "lives = 5\nvolume = 1\nplace = [4, 5, 6]\nextra = { no = \"store keeps a table\" }\n");
    run_again();
    EXPECT_EQ(script_storage::get_integer("settings", "lives", 7), 5);
    EXPECT_EQ(script_storage::get_decimal("settings", "volume", 7.0), 1.0);
    EXPECT_EQ(script_storage::get_vector("settings", "place", glm::vec4{ 9.f }, 3), (glm::vec4{ 4.f, 5.f, 6.f, 0.f }));
    EXPECT_FALSE(script_storage::has("settings", "muted"));
    EXPECT_FALSE(script_storage::has("settings", "extra"));
  }

  TEST_F(script_storage_tests, what_was_changed_is_saved_when_the_play_ends_and_what_was_not_is_left) {
    ASSERT_TRUE(script_storage::set_integer("progress", "level", 4));
    /// read, and not changed
    EXPECT_EQ(script_storage::get_integer("settings", "lives", 7), 7);
    ASSERT_TRUE(script_storage::set_integer("saved", "once", 1));
    ASSERT_TRUE(script_storage::save("saved"));
    const std::filesystem::file_time_type written_at = std::filesystem::last_write_time(kept / "saved.toml");

    script_storage::end_play();
    EXPECT_TRUE(std::filesystem::is_regular_file(kept / "progress.toml"));
    EXPECT_FALSE(std::filesystem::exists(kept / "settings.toml"));
    /// one saved and not changed since is not written again
    EXPECT_EQ(std::filesystem::last_write_time(kept / "saved.toml"), written_at);

    /// the next play reads the files: what a hand changed between the two is what it has
    write(kept / "progress.toml", "level = 9\n");
    EXPECT_EQ(script_storage::get_integer("progress", "level", 7), 9);

    /// every changed store at once, and only those
    ASSERT_TRUE(script_storage::set_integer("progress", "level", 10));
    ASSERT_TRUE(script_storage::set_integer("more", "x", 1));
    EXPECT_TRUE(script_storage::save_all());
    run_again();
    EXPECT_EQ(script_storage::get_integer("progress", "level", 7), 10);
    EXPECT_EQ(script_storage::get_integer("more", "x", 7), 1);
    EXPECT_FALSE(std::filesystem::exists(kept / "settings.toml"));
  }

  TEST_F(script_storage_tests, a_game_that_died_in_the_middle_of_a_save_left_the_old_file_whole) {
    ASSERT_TRUE(script_storage::set_integer("settings", "lives", 3));
    ASSERT_TRUE(script_storage::save("settings"));
    /// what a game that died while writing leaves: the new file half written beside the old
    write(kept / "settings.toml.new", "lives = 4\nname = \"cut of");

    run_again();
    EXPECT_EQ(script_storage::get_integer("settings", "lives", 7), 3);
    /// and the next save takes its place as any other does
    ASSERT_TRUE(script_storage::set_integer("settings", "lives", 2));
    ASSERT_TRUE(script_storage::save("settings"));
    EXPECT_FALSE(std::filesystem::exists(kept / "settings.toml.new"));
    run_again();
    EXPECT_EQ(script_storage::get_integer("settings", "lives", 7), 2);
  }

  TEST_F(script_storage_tests, a_file_that_is_no_toml_is_taken_as_an_empty_store) {
    write(kept / "settings.toml", "lives = = 3\n[[[");
    run_again();
    EXPECT_FALSE(script_storage::has("settings", "lives"));
    EXPECT_EQ(script_storage::get_integer("settings", "lives", 7), 7);
    /// it is not written over until the game saves
    EXPECT_EQ(contents_of(kept / "settings.toml"), "lives = = 3\n[[[");
    ASSERT_TRUE(script_storage::set_integer("settings", "lives", 1));
    ASSERT_TRUE(script_storage::save("settings"));
    run_again();
    EXPECT_EQ(script_storage::get_integer("settings", "lives", 7), 1);
  }

  TEST_F(script_storage_tests, with_no_project_open_a_store_lasts_while_the_game_runs_and_is_not_saved) {
    script_storage::set_folder({});
    ASSERT_TRUE(script_storage::set_integer("settings", "lives", 3));
    EXPECT_EQ(script_storage::get_integer("settings", "lives", 7), 3);
    EXPECT_FALSE(script_storage::save("settings"));
    EXPECT_FALSE(script_storage::save_all());
    EXPECT_FALSE(script_storage::write_file("notes.txt", "kept"));
    EXPECT_FALSE(script_storage::has_file("notes.txt"));
    EXPECT_FALSE(script_storage::read_file("notes.txt").has_value());
    script_storage::end_play();
    EXPECT_FALSE(script_storage::has("settings", "lives"));
    EXPECT_FALSE(std::filesystem::exists(kept));
    EXPECT_FALSE(std::filesystem::exists("settings.toml"));
  }

  TEST_F(script_storage_tests, a_whole_file_is_written_read_and_deleted_by_its_name) {
    EXPECT_FALSE(script_storage::has_file("notes.txt"));
    EXPECT_FALSE(script_storage::read_file("notes.txt").has_value());
    EXPECT_FALSE(script_storage::delete_file("notes.txt"));

    /// bytes go in as they are, a zero and a line's end among them
    const std::string bytes{ "a\0b\r\n\xFF", 6 };
    ASSERT_TRUE(script_storage::write_file("notes.txt", bytes));
    EXPECT_TRUE(script_storage::has_file("notes.txt"));
    EXPECT_EQ(contents_of(kept / "notes.txt"), bytes);
    EXPECT_EQ(script_storage::read_file("notes.txt"), bytes);
    EXPECT_FALSE(std::filesystem::exists(kept / "notes.txt.new"));

    /// written again it is the new one whole, shorter or not
    ASSERT_TRUE(script_storage::write_file("notes.txt", "x"));
    EXPECT_EQ(script_storage::read_file("notes.txt"), "x");
    ASSERT_TRUE(script_storage::write_file("notes.txt", ""));
    EXPECT_EQ(script_storage::read_file("notes.txt"), "");

    EXPECT_TRUE(script_storage::delete_file("notes.txt"));
    EXPECT_FALSE(script_storage::has_file("notes.txt"));
    EXPECT_FALSE(std::filesystem::exists(kept / "notes.txt"));
  }

  TEST_F(script_storage_tests, what_one_keeps_and_saves_each_of_the_three_reads_in_the_next_run) {
    for (const by who : kEach) {
      start_over();
      ASSERT_TRUE(all_set_and_saved_by(who)) << name_of(who);
      ASSERT_TRUE(std::filesystem::is_regular_file(kept / "settings.toml")) << name_of(who);
      /// in the engine it is what was said, whoever said it
      EXPECT_EQ(script_storage::get_integer("settings", "lives", 7), 3) << name_of(who);
      EXPECT_EQ(script_storage::get_decimal("settings", "volume", 7.0), 0.25) << name_of(who);
      EXPECT_EQ(script_storage::get_vector("settings", "tint", glm::vec4{ 9.f }, 4), (glm::vec4{ 0.5f, 0.25f, 0.125f, 1.f })) << name_of(who);

      for (const by reader : kEach) {
        run_again();
        EXPECT_EQ(all_read_by(reader), kAllAsTold) << name_of(who) << " kept it and " << name_of(reader) << " read it";
      }
    }
  }

  TEST_F(script_storage_tests, each_is_given_what_it_asked_for_when_the_store_has_no_such_value) {
    EXPECT_EQ(csharp<int32_t>("StorageProbe", "Otherwise"), 1);
    EXPECT_EQ(lua_says(kLuaTellsAll), kNoneAsTold);
    EXPECT_EQ(program_tells(kProgramTellsAll), kNoneAsTold);
    /// and asking kept nothing and wrote nothing
    script_storage::end_play();
    EXPECT_FALSE(std::filesystem::exists(kept / "settings.toml"));
    EXPECT_FALSE(std::filesystem::exists(kept / "empty.toml"));
  }

  TEST_F(script_storage_tests, each_asks_whether_a_value_is_there_deletes_it_and_empties_a_store) {
    for (const by who : kEach) {
      start_over();
      ASSERT_TRUE(script_storage::set_integer("settings", "lives", 3));
      ASSERT_TRUE(script_storage::set_decimal("settings", "volume", 0.25));
      switch (who) {
        case by::CSHARP:
          EXPECT_EQ(csharp<int32_t>("StorageProbe", "Do", 0), 1);
          EXPECT_EQ(csharp<int32_t>("StorageProbe", "Do", 1), 1);
          EXPECT_EQ(csharp<int32_t>("StorageProbe", "Do", 1), 0);
          EXPECT_EQ(csharp<int32_t>("StorageProbe", "Do", 0), 0);
          break;

        case by::LUA:
          EXPECT_EQ(lua_says("T:Flag(st:Has('settings', 'lives'))\nT:Flag(st:Remove('settings', 'lives'))\nT:Flag(st:Remove('settings', 'lives'))\nT:Flag(st:Has('settings', 'lives'))"),
                    (std::vector<std::string>{ "true", "true", "false", "false" }));
          break;

        case by::PROGRAM:
          EXPECT_EQ(program_tells("tell flag storage.has(\"settings\", \"lives\")\ntell flag storage.remove(\"settings\", \"lives\")\ntell flag storage.remove(\"settings\", \"lives\")\n"
                                  "tell flag storage.has(\"settings\", \"lives\")\n"),
                    (std::vector<std::string>{ "true", "true", "false", "false" }));
          break;

        default: break;
      }
      EXPECT_FALSE(script_storage::has("settings", "lives")) << name_of(who);
      EXPECT_TRUE(script_storage::has("settings", "volume")) << name_of(who);

      switch (who) {
        case by::CSHARP: EXPECT_EQ(csharp<int32_t>("StorageProbe", "Do", 2), 1); break;
        case by::LUA: EXPECT_TRUE(lua_error(std::format("{}st:Empty('settings')", kLuaNames)).empty()); break;
        case by::PROGRAM: EXPECT_EQ(program_leaves("storage empty \"settings\"\n"), static_cast<uint64_t>(VM_OK)); break;
        default: break;
      }
      EXPECT_TRUE(script_storage::keys("settings").empty()) << name_of(who);
    }
  }

  TEST_F(script_storage_tests, every_changed_store_is_saved_at_once_by_each) {
    for (const by who : kEach) {
      start_over();
      ASSERT_TRUE(script_storage::set_integer("settings", "lives", 3));
      ASSERT_TRUE(script_storage::set_integer("progress", "level", 4));
      switch (who) {
        case by::CSHARP: EXPECT_EQ(csharp<int32_t>("StorageProbe", "Do", 4), 1); break;
        case by::LUA: EXPECT_TRUE(lua_error(std::format("{}local done, why = st:SaveAll()\nassert(done, why)", kLuaNames)).empty()); break;
        case by::PROGRAM: EXPECT_EQ(program_leaves("storage save_all\n"), static_cast<uint64_t>(VM_OK)); break;
        default: break;
      }
      EXPECT_TRUE(std::filesystem::is_regular_file(kept / "settings.toml")) << name_of(who);
      EXPECT_TRUE(std::filesystem::is_regular_file(kept / "progress.toml")) << name_of(who);
    }
  }

  TEST_F(script_storage_tests, a_float_of_each_is_the_number_that_was_written_in_the_file) {
    ASSERT_EQ(csharp<int32_t>("StorageProbe", "SetTenth"), 1);
    EXPECT_EQ(script_storage::get_decimal("settings", "tenth", 7.0), 0.1);
    ASSERT_TRUE(lua_error(std::format("{}st:SetFloat('settings', 'fifth', 0.2)", kLuaNames)).empty());
    EXPECT_EQ(script_storage::get_decimal("settings", "fifth", 7.0), 0.2);
    ASSERT_EQ(program_leaves("storage set_float \"settings\" \"third\" 0.3\n"), static_cast<uint64_t>(VM_OK));
    EXPECT_NEAR(script_storage::get_decimal("settings", "third", 7.0), 0.3, 1e-7);
    ASSERT_TRUE(script_storage::save("settings"));
    const std::string text = contents_of(kept / "settings.toml");
    EXPECT_NE(text.find("tenth = 0.1\n"), std::string::npos) << text;
    EXPECT_NE(text.find("fifth = 0.2\n"), std::string::npos) << text;
  }

  TEST_F(script_storage_tests, each_writes_reads_and_deletes_a_whole_file) {
    const std::string wanted = "kept\nfor later";
    for (const by who : kEach) {
      start_over();
      switch (who) {
        case by::CSHARP:
          EXPECT_EQ(csharp<int32_t>("StorageProbe", "File", 6), 1);
          EXPECT_EQ(csharp<int32_t>("StorageProbe", "File", 1), 0);
          ASSERT_EQ(csharp<int32_t>("StorageProbe", "File", 0), 1);
          EXPECT_EQ(contents_of(kept / "notes.txt"), wanted);
          EXPECT_EQ(csharp<int32_t>("StorageProbe", "File", 1), 1);
          EXPECT_EQ(csharp<int32_t>("StorageProbe", "File", 2), 1);
          /// bytes are C#'s alone: any of them, as they are
          ASSERT_EQ(csharp<int32_t>("StorageProbe", "File", 3), 1);
          EXPECT_EQ(contents_of(kept / "notes.txt"), (std::string{ "\0\xFF\n\r\x07", 5 }));
          EXPECT_EQ(csharp<int32_t>("StorageProbe", "File", 4), 1);
          EXPECT_EQ(csharp<int32_t>("StorageProbe", "File", 5), 1);
          EXPECT_EQ(csharp<int32_t>("StorageProbe", "File", 5), 0);
          break;

        case by::LUA:
          EXPECT_EQ(lua_says("local text, why = st:ReadText('notes.txt')\nT:Text(text)\nT:Flag(why ~= nil)\nT:Flag(st:HasFile('notes.txt'))"), (std::vector<std::string>{ "", "true", "false" }));
          ASSERT_TRUE(lua_error(std::format("{}local done, why = st:WriteText('notes.txt', 'kept\\nfor later')\nassert(done, why)", kLuaNames)).empty());
          EXPECT_EQ(contents_of(kept / "notes.txt"), wanted);
          EXPECT_EQ(lua_says("T:Flag(st:HasFile('notes.txt'))\nT:Text(st:ReadText('notes.txt'))\nT:Flag(st:DeleteFile('notes.txt'))\nT:Flag(st:DeleteFile('notes.txt'))"),
                    (std::vector<std::string>{ "true", wanted, "true", "false" }));
          break;

        case by::PROGRAM:
          EXPECT_EQ(program_tells("tell text storage.read_text(\"notes.txt\")\ntell flag storage.has_file(\"notes.txt\")\n"), (std::vector<std::string>{ "", "false" }));
          ASSERT_EQ(program_leaves("storage write_text \"notes.txt\" \"kept\\nfor later\"\n"), static_cast<uint64_t>(VM_OK));
          EXPECT_EQ(contents_of(kept / "notes.txt"), wanted);
          EXPECT_EQ(program_tells("tell flag storage.has_file(\"notes.txt\")\ntell text storage.read_text(\"notes.txt\")\ntell flag storage.delete_file(\"notes.txt\")\n"
                                  "tell flag storage.delete_file(\"notes.txt\")\n"),
                    (std::vector<std::string>{ "true", wanted, "true", "false" }));
          break;

        default: break;
      }
      EXPECT_FALSE(std::filesystem::exists(kept / "notes.txt")) << name_of(who);
    }
  }

  TEST_F(script_storage_tests, a_name_that_is_a_path_is_refused_to_each) {
    EXPECT_EQ(csharp<int32_t>("StorageProbe", "Do", 5), 0);
    EXPECT_EQ(csharp<int32_t>("StorageProbe", "File", 7), 0);
    EXPECT_EQ(lua_says("local done, why = st:SetInt('../outside', 'lives', 3)\nT:Flag(done)\nT:Flag(why ~= nil)"), (std::vector<std::string>{ "false", "true" }));
    EXPECT_EQ(lua_says("local done, why = st:WriteText('../outside.txt', 'no')\nT:Flag(done)\nT:Flag(why ~= nil)"), (std::vector<std::string>{ "false", "true" }));
    EXPECT_EQ(lua_says("local done, why = st:Save('../outside')\nT:Flag(done)\nT:Flag(why ~= nil)"), (std::vector<std::string>{ "false", "true" }));
    EXPECT_EQ(program_leaves("storage set_int \"../outside\" \"lives\" 3\n"), static_cast<uint64_t>(VM_BAD_ARGUMENT));
    EXPECT_EQ(program_leaves("storage write_text \"../outside.txt\" \"no\"\n"), static_cast<uint64_t>(VM_BAD_ARGUMENT));
    EXPECT_EQ(program_leaves("storage save \"../outside\"\n"), static_cast<uint64_t>(VM_BAD_ARGUMENT));
    EXPECT_FALSE(std::filesystem::exists(folder / "outside.toml"));
    EXPECT_FALSE(std::filesystem::exists(folder / "outside.txt"));
  }

  TEST_F(script_storage_tests, each_is_told_where_it_is_kept) {
    const std::string wanted = kept.generic_string();
    EXPECT_EQ(csharp<int32_t>("StorageProbe", "FolderLength"), static_cast<int32_t>(wanted.size()));
    EXPECT_EQ(lua_says("T:Text(st:Folder())"), std::vector<std::string>{ wanted });
    EXPECT_EQ(program_tells("tell text storage.folder()\n"), std::vector<std::string>{ wanted });
  }

}  // namespace other
