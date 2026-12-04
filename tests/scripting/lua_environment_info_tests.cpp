/**
 * \file tests/scripting/lua_environment_info_tests.cpp
 *
 * what Lua is told about the project, the scene and the windows
 **/
#include "scripting/lua_environment_info.hpp"

#include "other_test.hpp"

namespace other {
  namespace {

    /// an id above the largest integer Lua has, as half of all hashed ids are
    constexpr natural_t kLargeId = 0xF123456789ABCDEFull;

  }  // namespace

  class lua_environment_info_tests : public other_test {
   protected:
    bool script_and_physics() const override { return true; }

    static sol::state& engine() {
      return subsystem<scripting_environment>::get()->get_lua_host().get_lua_state();
    }
  };

  TEST_F(lua_environment_info_tests, a_project_is_written_as_a_table_of_copies) {
    const lua_project_info info = {
      .loaded = true,
      .name = "Sandbox Game",
      .file = "game/game.toml",
      .folder = "game",
      .starting_scene = "Main",
      .scenes = {
        { .name = "Main", .scene_name = "main", .path = "game/assets/scenes/main.oscn", .id = 42, .loaded = true, .active = true, .starting = true },
        { .name = "Second", .scene_name = "second", .path = "game/assets/scenes/second.oscn", .id = kLargeId, .loaded = true },
      },
      .lua_files = { "game/main.lua", "game/lua/menus.lua" },
    };

    sol::table project = lua_table_of(sol::state_view{ engine() }, info);
    EXPECT_TRUE(project.get<bool>("Loaded"));
    EXPECT_EQ(project.get<std::string>("Name"), "Sandbox Game");
    EXPECT_EQ(project.get<std::string>("File"), "game/game.toml");
    EXPECT_EQ(project.get<std::string>("Folder"), "game");
    EXPECT_EQ(project.get<std::string>("StartingScene"), "Main");

    sol::table scenes = project["Scenes"];
    ASSERT_EQ(scenes.size(), 2u);
    sol::table main = scenes[1];
    EXPECT_EQ(main.get<std::string>("Name"), "Main");
    EXPECT_EQ(main.get<std::string>("SceneName"), "main");
    EXPECT_EQ(main.get<std::string>("Path"), "game/assets/scenes/main.oscn");
    EXPECT_EQ(main.get<int64_t>("Id"), 42);
    EXPECT_TRUE(main.get<bool>("Loaded"));
    EXPECT_TRUE(main.get<bool>("Active"));
    EXPECT_TRUE(main.get<bool>("Starting"));
    sol::table second = scenes[2];
    EXPECT_FALSE(second.get<bool>("Active"));
    EXPECT_FALSE(second.get<bool>("Starting"));

    sol::table lua_files = project["LuaFiles"];
    ASSERT_EQ(lua_files.size(), 2u);
    EXPECT_EQ(lua_files.get<std::string>(2), "game/lua/menus.lua");
  }

  TEST_F(lua_environment_info_tests, an_id_above_what_lua_counts_to_is_still_that_id) {
    const lua_project_info info = { .loaded = true, .scenes = { { .name = "Far", .id = kLargeId } } };
    engine()["__probe_project"] = lua_table_of(sol::state_view{ engine() }, info);
    natural_t given_back = 0;
    engine().set_function("__probe_give_back", [&given_back](natural_t id) { given_back = id; });

    auto result = engine().safe_script(
      "local id = __probe_project.Scenes[1].Id\n"
      "__probe_kind = math.type(id)\n"
      "__probe_give_back(id)\n",
      sol::script_pass_on_error);
    ASSERT_TRUE(result.valid());
    EXPECT_EQ(engine().get<std::string>("__probe_kind"), "integer");
    EXPECT_EQ(given_back, kLargeId);

    const opt<lua_active_scene_info> active = lua_active_scene_info{ .id = kLargeId, .name = "far", .playing = true };
    sol::table scene = lua_table_of(sol::state_view{ engine() }, active);
    EXPECT_EQ(static_cast<natural_t>(scene.get<int64_t>("Id")), kLargeId);
    EXPECT_EQ(scene.get<std::string>("Name"), "far");
    EXPECT_TRUE(scene.get<bool>("Playing"));

    engine()["__probe_project"] = sol::lua_nil;
    engine()["__probe_give_back"] = sol::lua_nil;
    engine()["__probe_kind"] = sol::lua_nil;
  }

  TEST_F(lua_environment_info_tests, no_active_scene_is_nil_and_no_project_is_an_empty_one) {
    sol::object nothing = lua_table_of(sol::state_view{ engine() }, opt<lua_active_scene_info>{});
    EXPECT_EQ(nothing.get_type(), sol::type::lua_nil);

    sol::table project = lua_table_of(sol::state_view{ engine() }, lua_project_info{});
    EXPECT_FALSE(project.get<bool>("Loaded"));
    EXPECT_EQ(project.get<std::string>("Name"), "");
    sol::table scenes = project["Scenes"];
    sol::table lua_files = project["LuaFiles"];
    EXPECT_EQ(scenes.size(), 0u);
    EXPECT_EQ(lua_files.size(), 0u);
  }

  TEST_F(lua_environment_info_tests, the_windows_are_a_list_of_names_and_whether_each_is_open) {
    const std::vector<lua_window_info> windows = { { .name = "console", .open = true }, { .name = "type-database" } };
    sol::table list = lua_table_of(sol::state_view{ engine() }, std::span<const lua_window_info>{ windows });
    ASSERT_EQ(list.size(), 2u);
    sol::table console = list[1];
    sol::table types = list[2];
    EXPECT_EQ(console.get<std::string>("Name"), "console");
    EXPECT_TRUE(console.get<bool>("Open"));
    EXPECT_EQ(types.get<std::string>("Name"), "type-database");
    EXPECT_FALSE(types.get<bool>("Open"));
  }

}  // namespace other
