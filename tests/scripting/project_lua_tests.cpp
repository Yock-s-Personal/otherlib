/**
 * \file tests/scripting/project_lua_tests.cpp
 *
 * a project's Lua: its files run in a Lua state of their own, one file uses another with
 * require, a changed file runs them all again, and what the state added is taken back
 **/
#include <fstream>
#include <thread>

#include <asio/asio.hpp>

#include "event/event_system.hpp"
#include "thread/thread_safety.hpp"

#include "project/project_lua.hpp"
#include "scripting/interface_registry.hpp"
#include "scripting/interfaces/rendering_interfaces.hpp"
#include "scripting/lua_device_bindings.hpp"
#include "scripting/lua_environment_info.hpp"
#include "vm/builtin_command_devices.hpp"
#include "vm/command_bus.hpp"
#include "vm/command_device.hpp"
#include "vm/vm_error.hpp"

#include "other_test.hpp"

namespace other {

  class project_lua_tests : public other_test {
   protected:
    bool script_and_physics() const override { return true; }

    void SetUp() override {
      other_test::SetUp();
      const std::string test_name = ::testing::UnitTest::GetInstance()->current_test_info()->name();
      folder = std::filesystem::temp_directory_path() / "other-project-lua-tests" / test_name;
      std::error_code ec;
      std::filesystem::remove_all(folder, ec);
      std::filesystem::create_directories(folder / "game" / "sub");
    }

    void TearDown() override {
      std::error_code ec;
      std::filesystem::remove_all(folder, ec);
      other_test::TearDown();
    }

    /// path is from the test's own folder: "game/main.lua"
    filepath write(const std::string_view path, const std::string_view text) {
      const filepath file = folder / path;
      std::ofstream out(file, std::ios::binary | std::ios::trunc);
      out << text;
      return file;
    }

    /// the files are named in the order given, and opened
    bool open(project_lua& lua, std::initializer_list<filepath> named) {
      const std::vector<filepath> files{ named };
      lua.set_files(files);
      return lua.open();
    }

    template <typename T>
    static T global(project_lua& lua, const std::string_view name, T otherwise) {
      sol::optional<T> found = lua.state()[name];
      return found.value_or(otherwise);
    }

    static sol::state& engine() {
      return subsystem<scripting_environment>::get()->get_lua_host().get_lua_state();
    }

    static sol::table console() {
      sol::table bridge = engine()["Other"];
      return bridge["_console"];
    }

    static bool has_command(const std::string_view name) {
      sol::table commands = console()["commands"];
      sol::object command = commands[name];
      return command.valid() && command.get_type() != sol::type::lua_nil;
    }

    static bool type_in_console(const std::string_view line) {
      sol::protected_function handle = console()["HandleCommand"];
      sol::protected_function_result handled = handle(console(), std::string{ line });
      if (!handled.valid()) {
        sol::error problem = handled;
        ADD_FAILURE() << "the console could not handle '" << line << "': " << problem.what();
      }
      return handled.valid();
    }

    filepath folder;
  };

  TEST_F(project_lua_tests, files_run_in_the_order_written_and_share_what_they_set) {
    const filepath first = write("game/first.lua", "order = { 'first' }\nshared = 4\n");
    const filepath second = write("game/second.lua", "table.insert(order, 'second')\ndoubled = shared * 2\n");

    project_lua lua(environment->config);
    ASSERT_TRUE(open(lua, { first, second })) << lua.error();
    EXPECT_TRUE(lua.is_open());
    EXPECT_EQ(global(lua, "doubled", -1), 8);

    sol::table order = lua.state()["order"];
    ASSERT_EQ(order.size(), 2u);
    EXPECT_EQ(order.get<std::string>(1), "first");
    EXPECT_EQ(order.get<std::string>(2), "second");

    ASSERT_EQ(lua.files().size(), 2u);
    for (const project_lua::file& entry : lua.files()) {
      EXPECT_EQ(entry.source, project_lua::file_source::NAMED);
      EXPECT_TRUE(entry.ran);
    }
  }

  TEST_F(project_lua_tests, the_functions_the_files_made_are_listed_and_the_engines_are_not) {
    const filepath first = write("game/first.lua", "function leave_menu(from, to) end\nlocal function hidden() end\nnot_a_function = 4\n");
    const filepath second = write("game/second.lua", "function arrive() end\nfade_out = function() end\nhelpers = { inner = function() end }\n");

    project_lua lua(environment->config);
    EXPECT_TRUE(lua.functions().empty());
    ASSERT_TRUE(open(lua, { first, second })) << lua.error();
    /// in the order of the alphabet, whichever file made each; nothing of the engine's,
    ///  such as print, and nothing that is not a global function
    EXPECT_EQ((std::vector<std::string>{ lua.functions().begin(), lua.functions().end() }), (std::vector<std::string>{ "arrive", "fade_out", "leave_menu" }));
    for (const std::string& name : lua.functions()) {
      EXPECT_TRUE(lua.has_function(name)) << name;
    }
    EXPECT_TRUE(lua.has_function("print"));

    /// opened again, they are what the files make now
    write("game/second.lua", "function depart() end\n");
    ASSERT_TRUE(lua.open()) << lua.error();
    EXPECT_EQ((std::vector<std::string>{ lua.functions().begin(), lua.functions().end() }), (std::vector<std::string>{ "depart", "leave_menu" }));

    /// files that fail leave none
    write("game/second.lua", "function depart() end\nthis is not lua\n");
    EXPECT_FALSE(lua.open());
    EXPECT_TRUE(lua.functions().empty());
  }

  TEST_F(project_lua_tests, a_project_that_names_no_file_has_no_state) {
    project_lua lua(environment->config);
    EXPECT_TRUE(open(lua, {}));
    EXPECT_FALSE(lua.is_open());
    EXPECT_TRUE(lua.error().empty());
  }

  TEST_F(project_lua_tests, the_state_is_the_projects_own_and_has_the_engines_api) {
    const filepath main = write("game/main.lua", "project_only = 1\nsaw_engine = engine_only\nhas_api = Other ~= nil and Other:Console() ~= nil and Vec3 ~= nil\n");

    engine()["engine_only"] = 7;
    project_lua lua(environment->config);
    ASSERT_TRUE(open(lua, { main })) << lua.error();
    engine()["engine_only"] = sol::lua_nil;

    EXPECT_EQ(global(lua, "project_only", 0), 1);
    EXPECT_EQ(global(lua, "saw_engine", -1), -1);
    EXPECT_TRUE(global(lua, "has_api", false));
    sol::optional<int> in_engine = engine()["project_only"];
    EXPECT_FALSE(in_engine.has_value());
  }

  TEST_F(project_lua_tests, require_finds_a_file_beside_the_named_ones_and_in_a_folder_below) {
    const filepath main = write("game/main.lua", "local tools = require 'tools'\nlocal build = require 'sub.build'\nanswer = tools.answer + build.answer\n");
    write("game/tools.lua", "return { answer = 40 }\n");
    write("game/sub/build.lua", "return { answer = 2 }\n");

    project_lua lua(environment->config);
    ASSERT_TRUE(open(lua, { main })) << lua.error();
    EXPECT_EQ(global(lua, "answer", 0), 42);

    ASSERT_EQ(lua.files().size(), 3u);
    EXPECT_EQ(lua.files()[0].source, project_lua::file_source::NAMED);
    EXPECT_EQ(lua.files()[1].source, project_lua::file_source::REQUIRED);
    EXPECT_EQ(lua.files()[2].source, project_lua::file_source::REQUIRED);
    EXPECT_TRUE(lua.files()[2].shown.ends_with("game/sub/build.lua")) << lua.files()[2].shown;
  }

  TEST_F(project_lua_tests, require_looks_nowhere_but_the_projects_folders_and_the_engines) {
    /// one above the named file's folder, and one the working directory would find
    write("outside.lua", "return {}\n");
    ASSERT_TRUE(std::filesystem::exists("tests/test1.lua"));

    project_lua lua(environment->config);
    EXPECT_FALSE(open(lua, { write("game/main.lua", "require 'outside'\n") }));
    EXPECT_TRUE(lua.error().contains("outside.lua")) << lua.error();
    EXPECT_TRUE(lua.error().contains("no file")) << lua.error();

    EXPECT_FALSE(open(lua, { write("game/main.lua", "require 'tests.test1'\n") }));
    EXPECT_TRUE(lua.error().contains("no file")) << lua.error();

    EXPECT_FALSE(open(lua, { write("game/main.lua", "require '../outside'\n") }));
    EXPECT_TRUE(lua.error().contains("not a name")) << lua.error();
  }

  TEST_F(project_lua_tests, a_named_file_asked_for_by_another_runs_once) {
    const filepath main = write("game/main.lua", "local second = require 'second'\ngot = second.value\n");
    const filepath second = write("game/second.lua", "count = (count or 0) + 1\nreturn { value = 7 }\n");

    project_lua lua(environment->config);
    ASSERT_TRUE(open(lua, { main, second })) << lua.error();
    EXPECT_EQ(global(lua, "count", 0), 1);
    EXPECT_EQ(global(lua, "got", 0), 7);
    EXPECT_EQ(lua.files().size(), 2u);
  }

  TEST_F(project_lua_tests, two_files_that_ask_for_each_other_are_an_error_and_not_a_hang) {
    const filepath main = write("game/main.lua", "require 'other_half'\n");
    write("game/other_half.lua", "require 'main'\n");

    project_lua lua(environment->config);
    EXPECT_FALSE(open(lua, { main }));
    EXPECT_TRUE(lua.error().contains("ask for each other")) << lua.error();
  }

  TEST_F(project_lua_tests, a_file_of_the_project_is_found_before_the_engines_of_its_name) {
    const filepath main = write("game/main.lua", "mine = require('string_utils').mine == true\nengines = type(require('file_utils').Exists) == 'function'\nbridge_whole = Other:String().strip_leading_and_ending_whitespace(' a ') == 'a'\n");
    write("game/string_utils.lua", "return { mine = true }\n");

    project_lua lua(environment->config);
    ASSERT_TRUE(open(lua, { main })) << lua.error();
    EXPECT_TRUE(global(lua, "mine", false));
    EXPECT_TRUE(global(lua, "engines", false));
    EXPECT_TRUE(global(lua, "bridge_whole", false));
  }

  TEST_F(project_lua_tests, a_file_with_an_error_names_its_line_and_leaves_nothing) {
    const filepath first = write("game/first.lua", "Other:Console():RegisterConsoleCommand('probe-greet', 'says hello', function(args) end)\n");
    const filepath second = write("game/second.lua", "local x = 1\nlocal y = 2\nerror('this is wrong')\n");

    project_lua lua(environment->config);
    opt<bool> told;
    lua.on_load([&told](bool worked) { told = worked; });

    EXPECT_FALSE(open(lua, { first, second }));
    EXPECT_FALSE(lua.is_open());
    EXPECT_TRUE(lua.error().contains("second.lua:3")) << lua.error();
    EXPECT_TRUE(lua.error().contains("this is wrong")) << lua.error();
    EXPECT_FALSE(has_command("probe-greet"));
    ASSERT_TRUE(told.has_value());
    EXPECT_FALSE(*told);

    /// one that is not Lua at all
    write("game/second.lua", "local = 5\n");
    EXPECT_FALSE(lua.open());
    EXPECT_TRUE(lua.error().contains("second.lua:1")) << lua.error();
    EXPECT_FALSE(has_command("probe-greet"));

    write("game/second.lua", "fine = true\n");
    EXPECT_TRUE(lua.open()) << lua.error();
    EXPECT_TRUE(lua.error().empty());
    EXPECT_TRUE(has_command("probe-greet"));
    EXPECT_TRUE(*told);
  }

  TEST_F(project_lua_tests, a_named_file_that_is_not_there_fails_the_load) {
    project_lua lua(environment->config);
    EXPECT_FALSE(open(lua, { folder / "game" / "missing.lua" }));
    EXPECT_FALSE(lua.is_open());
    EXPECT_TRUE(lua.error().contains("not there")) << lua.error();
    EXPECT_TRUE(lua.error().contains("missing.lua")) << lua.error();
  }

  TEST_F(project_lua_tests, a_console_command_runs_with_its_words_and_goes_with_the_state) {
    const filepath main = write("game/main.lua", "added = Other:Console():RegisterConsoleCommand('probe-greet', 'says hello', function(args) said = table.concat(args, '|') end)\n");
    const int commands_before = console().get<int>("num_commands");

    project_lua lua(environment->config);
    ASSERT_TRUE(open(lua, { main })) << lua.error();
    EXPECT_TRUE(global(lua, "added", false));
    ASSERT_TRUE(has_command("probe-greet"));
    EXPECT_EQ(console().get<int>("num_commands"), commands_before + 1);

    ASSERT_TRUE(type_in_console("probe-greet one \"two words\""));
    EXPECT_EQ(global(lua, "said", std::string{}), "one|two words");

    lua.close();
    EXPECT_FALSE(has_command("probe-greet"));
    EXPECT_EQ(console().get<int>("num_commands"), commands_before);
    /// typed after the state has gone: it is no command, and nothing is called
    EXPECT_TRUE(type_in_console("probe-greet again"));
  }

  TEST_F(project_lua_tests, a_console_command_of_a_taken_name_is_refused) {
    const filepath main = write("game/main.lua", "added = Other:Console():RegisterConsoleCommand('help', 'mine', function(args) mine_ran = true end)\n");

    project_lua lua(environment->config);
    ASSERT_TRUE(open(lua, { main })) << lua.error();
    EXPECT_FALSE(global(lua, "added", true));

    sol::table commands = console()["commands"];
    sol::table help = commands["help"];
    EXPECT_EQ(help.get<std::string>("description"), "Displays this help message");
    lua.close();
    EXPECT_TRUE(has_command("help"));
  }

  TEST_F(project_lua_tests, what_a_state_owns_is_taken_back_last_first_and_a_kept_function_stops) {
    const filepath main = write("game/main.lua", "function hit() hits = (hits or 0) + 1 end\nfunction broken() error('no') end\n");

    project_lua lua(environment->config);
    ASSERT_TRUE(open(lua, { main })) << lua.error();

    sol::protected_function hit = lua.state()["hit"];
    sol::protected_function broken = lua.state()["broken"];
    const natural_t kept = lua.keep(hit);
    const natural_t kept_broken = lua.keep(broken);
    hit = sol::lua_nil;
    broken = sol::lua_nil;

    std::vector<int> order;
    lua.own([&order]() { order.push_back(1); });
    lua.own([&order]() { order.push_back(2); });

    EXPECT_TRUE(lua.call(kept));
    EXPECT_TRUE(lua.call(kept));
    EXPECT_EQ(global(lua, "hits", 0), 2);
    EXPECT_FALSE(lua.call(kept_broken));
    EXPECT_FALSE(lua.call(kept + 100));

    lua.close();
    EXPECT_EQ(order, (std::vector<int>{ 2, 1 }));
    EXPECT_FALSE(lua.call(kept));

    /// a state made after it does not answer to what the old one kept
    ASSERT_TRUE(lua.open()) << lua.error();
    EXPECT_FALSE(lua.call(kept));
    EXPECT_EQ(global(lua, "hits", 0), 0);
  }

  TEST_F(project_lua_tests, a_binder_runs_for_each_state_before_its_files) {
    const filepath main = write("game/main.lua", "saw = from_binder\n");

    project_lua lua(environment->config);
    int made = 0;
    lua.add_binder([&made](project_lua& state_made) { state_made.state()["from_binder"] = ++made; });

    ASSERT_TRUE(open(lua, { main })) << lua.error();
    EXPECT_EQ(global(lua, "saw", 0), 1);
    ASSERT_TRUE(lua.open()) << lua.error();
    EXPECT_EQ(global(lua, "saw", 0), 2);
    EXPECT_EQ(made, 2);
  }

  TEST_F(project_lua_tests, a_function_of_the_files_is_called_by_its_name) {
    const filepath main = write("game/main.lua", "function on_enter(name, count) entered = name .. count end\nfunction on_exit() error('cannot leave') end\nnot_a_function = 3\n");

    project_lua lua(environment->config);
    ASSERT_TRUE(open(lua, { main })) << lua.error();
    EXPECT_TRUE(lua.has_function("on_enter"));
    EXPECT_FALSE(lua.has_function("not_a_function"));
    EXPECT_FALSE(lua.has_function("nothing"));

    EXPECT_TRUE(lua.call_function("on_enter", "Main", 2));
    EXPECT_EQ(global(lua, "entered", std::string{}), "Main2");
    EXPECT_FALSE(lua.call_function("on_exit"));
    EXPECT_FALSE(lua.call_function("nothing"));

    lua.close();
    EXPECT_FALSE(lua.has_function("on_enter"));
    EXPECT_FALSE(lua.call_function("on_enter", "Main", 2));
  }

  TEST_F(project_lua_tests, a_changed_file_runs_them_again_once_it_is_still) {
    const filepath main = write("game/main.lua", "value = 1\n");

    project_lua lua(environment->config);
    int made = 0;
    lua.add_binder([&made](project_lua&) { ++made; });
    lua.watch(true, 0.0);
    ASSERT_TRUE(open(lua, { main })) << lua.error();

    /// nothing changed: nothing is run again
    for (int i = 0; i < 4; ++i) {
      lua.tick(0.1);
    }
    EXPECT_EQ(made, 1);

    write("game/main.lua", "value = 2 -- and a longer line, so its size differs\n");
    lua.tick(0.1);
    EXPECT_EQ(global(lua, "value", 0), 1) << "a change is not taken the moment it is seen";
    lua.tick(0.1);
    EXPECT_EQ(global(lua, "value", 0), 2);
    EXPECT_EQ(made, 2);

    for (int i = 0; i < 4; ++i) {
      lua.tick(0.1);
    }
    EXPECT_EQ(made, 2);
  }

  TEST_F(project_lua_tests, a_file_that_is_not_watched_is_not_run_again) {
    const filepath main = write("game/main.lua", "value = 1\n");

    project_lua lua(environment->config);
    lua.watch(false, 0.0);
    ASSERT_TRUE(open(lua, { main })) << lua.error();

    write("game/main.lua", "value = 2 -- and a longer line, so its size differs\n");
    for (int i = 0; i < 4; ++i) {
      lua.tick(0.1);
    }
    EXPECT_EQ(global(lua, "value", 0), 1);
  }

  TEST_F(project_lua_tests, a_file_asked_for_by_another_is_watched_too) {
    const filepath main = write("game/main.lua", "value = require('tools').value\n");
    write("game/tools.lua", "return { value = 1 }\n");

    project_lua lua(environment->config);
    lua.watch(true, 0.0);
    ASSERT_TRUE(open(lua, { main })) << lua.error();
    EXPECT_EQ(global(lua, "value", 0), 1);

    write("game/tools.lua", "return { value = 2 } -- longer, so its size differs\n");
    lua.tick(0.1);
    lua.tick(0.1);
    EXPECT_EQ(global(lua, "value", 0), 2);
  }

  TEST_F(project_lua_tests, a_broken_file_that_is_mended_runs_again) {
    const filepath main = write("game/main.lua", "value = \n");

    project_lua lua(environment->config);
    lua.watch(true, 0.0);
    EXPECT_FALSE(open(lua, { main }));
    EXPECT_FALSE(lua.is_open());

    write("game/main.lua", "value = 3 -- mended\n");
    lua.tick(0.1);
    lua.tick(0.1);
    EXPECT_TRUE(lua.is_open()) << lua.error();
    EXPECT_TRUE(lua.error().empty());
    EXPECT_EQ(global(lua, "value", 0), 3);
  }

  TEST_F(project_lua_tests, a_file_that_is_missing_for_a_moment_is_waited_for) {
    const filepath main = write("game/main.lua", "value = 1\n");

    project_lua lua(environment->config);
    int made = 0;
    lua.add_binder([&made](project_lua&) { ++made; });
    lua.watch(true, 0.0);
    ASSERT_TRUE(open(lua, { main })) << lua.error();

    /// how an editor that saves by replacing the file looks from here
    std::filesystem::remove(main);
    for (int i = 0; i < 5; ++i) {
      lua.tick(0.1);
    }
    EXPECT_EQ(made, 1);
    EXPECT_TRUE(lua.is_open());

    write("game/main.lua", "value = 2 -- back, and longer\n");
    lua.tick(0.1);
    lua.tick(0.1);
    EXPECT_EQ(made, 2);
    EXPECT_EQ(global(lua, "value", 0), 2);
  }

  TEST_F(project_lua_tests, a_file_that_is_gone_for_good_fails_the_load_and_says_which) {
    const filepath main = write("game/main.lua", "value = 1\n");

    project_lua lua(environment->config);
    lua.watch(true, 0.0);
    ASSERT_TRUE(open(lua, { main })) << lua.error();

    std::filesystem::remove(main);
    for (uint32_t i = 0; i < settled_changes::kChecksUntilGone + 2; ++i) {
      lua.tick(0.1);
    }
    EXPECT_FALSE(lua.is_open());
    EXPECT_TRUE(lua.error().contains("main.lua")) << lua.error();
    EXPECT_TRUE(lua.error().contains("not there")) << lua.error();
  }

  TEST_F(project_lua_tests, a_reload_that_is_asked_for_happens_on_the_next_tick) {
    const filepath main = write("game/main.lua", "value = 1\n");

    project_lua lua(environment->config);
    int made = 0;
    lua.add_binder([&made](project_lua&) { ++made; });
    lua.watch(false, 0.0);
    ASSERT_TRUE(open(lua, { main })) << lua.error();

    lua.request_reload();
    EXPECT_EQ(made, 1);
    lua.tick(0.0);
    EXPECT_EQ(made, 2);
    lua.tick(0.0);
    EXPECT_EQ(made, 2);
  }

  TEST_F(project_lua_tests, one_owned_thing_is_taken_back_by_itself_and_only_once) {
    const filepath main = write("game/main.lua", "value = 1\n");

    project_lua lua(environment->config);
    ASSERT_TRUE(open(lua, { main })) << lua.error();

    int first = 0;
    int second = 0;
    const natural_t owned_first = lua.own([&first]() { ++first; });
    const natural_t owned_second = lua.own([&second]() { ++second; });
    EXPECT_NE(owned_first, owned_second);

    EXPECT_TRUE(lua.take_back(owned_first));
    EXPECT_FALSE(lua.take_back(owned_first));
    EXPECT_FALSE(lua.take_back(0));
    EXPECT_EQ(first, 1);
    EXPECT_EQ(second, 0);

    lua.close();
    EXPECT_EQ(first, 1);
    EXPECT_EQ(second, 1);
    EXPECT_FALSE(lua.take_back(owned_second));
  }

  TEST_F(project_lua_tests, the_consoles_own_state_refuses_a_name_that_is_taken) {
    const int commands_before = console().get<int>("num_commands");
    auto result = engine().safe_script(
      "__probe_taken = Other:Console():RegisterConsoleCommand('help', 'mine', function() end)\n"
      "__probe_new = Other:Console():RegisterConsoleCommand('probe-engine', 'a probe', function() end)\n",
      sol::script_pass_on_error);
    ASSERT_TRUE(result.valid());

    sol::optional<bool> taken = engine()["__probe_taken"];
    sol::optional<bool> added = engine()["__probe_new"];
    EXPECT_FALSE(taken.value_or(true));
    EXPECT_TRUE(added.value_or(false));
    sol::table commands = console()["commands"];
    sol::table help = commands["help"];
    EXPECT_EQ(help.get<std::string>("description"), "Displays this help message");
    EXPECT_EQ(console().get<int>("num_commands"), commands_before + 1);

    /// the order help lists them in has each name once
    sol::table order = console()["command_order"];
    int helps = 0;
    for (size_t i = 1; i <= order.size(); ++i) {
      helps += order.get<std::string>(i) == "help" ? 1 : 0;
    }
    EXPECT_EQ(helps, 1);

    sol::protected_function remove = console()["UnregisterConsoleCommand"];
    sol::protected_function_result removed = remove(console(), "probe-engine");
    ASSERT_TRUE(removed.valid());
    EXPECT_TRUE(removed.get<bool>());
    EXPECT_EQ(console().get<int>("num_commands"), commands_before);
    engine()["__probe_taken"] = sol::lua_nil;
    engine()["__probe_new"] = sol::lua_nil;
  }

  TEST_F(project_lua_tests, a_project_takes_out_a_console_command_of_its_own_and_no_other) {
    const filepath main = write("game/main.lua",
                                "Other:Console():RegisterConsoleCommand('probe-mine', 'mine', function(args) end)\n"
                                "removed = Other:Console():UnregisterConsoleCommand('probe-mine')\n"
                                "removed_again = Other:Console():UnregisterConsoleCommand('probe-mine')\n"
                                "not_mine = Other:Console():UnregisterConsoleCommand('help')\n");

    project_lua lua(environment->config);
    ASSERT_TRUE(open(lua, { main })) << lua.error();
    EXPECT_TRUE(global(lua, "removed", false));
    EXPECT_FALSE(global(lua, "removed_again", true));
    EXPECT_FALSE(global(lua, "not_mine", true));
    EXPECT_FALSE(has_command("probe-mine"));
    EXPECT_TRUE(has_command("help"));
  }

  TEST_F(project_lua_tests, a_menu_written_as_a_table_is_added_an_item_at_a_time) {
    const filepath main = write("game/main.lua",
                                "one = Other:Menus():Add('Tools/Build', 'Rebuild', function() ran = 'rebuild' end)\n"
                                "Other:Driver():AddMainMenuBarMenu('File', {\n"
                                "  { Name = 'Project', SubItems = { { Name = 'New', Action = function() ran = 'new' end } } },\n"
                                "  { Name = 'Exit', Action = function() ran = 'exit' end },\n"
                                "  { Name = 'Nothing' },\n"
                                "})\n"
                                "no_action = Other:Menus():Add('Tools', 'No action', 5)\n"
                                "no_label = Other:Menus():Add('Tools', '', function() end)\n"
                                "taken = Other:Menus():Remove(one)\n");

    /// what the driver gives a state, stood in for: where each item was put, and by what number
    std::vector<std::string> added;
    std::vector<natural_t> removed;
    project_lua lua(environment->config);
    lua.add_binder([&added, &removed](project_lua& made) {
      sol::table driver_table = made.state()["__other_native"]["__driver"];
      driver_table.set_function("add_menu_item", [&added](const std::string& path, const std::string& label, sol::protected_function) -> natural_t {
        added.push_back(std::format("{} > {}", path, label));
        return added.size();
      });
      driver_table.set_function("remove_menu_item", [&removed](natural_t id) -> bool {
        removed.push_back(id);
        return true;
      });
    });

    ASSERT_TRUE(open(lua, { main })) << lua.error();
    EXPECT_EQ(added, (std::vector<std::string>{ "Tools/Build > Rebuild", "File/Project > New", "File > Exit" }));
    EXPECT_EQ(global(lua, "one", 0), 1);
    EXPECT_EQ(global(lua, "no_action", -1), 0);
    EXPECT_EQ(global(lua, "no_label", -1), 0);
    EXPECT_TRUE(global(lua, "taken", false));
    EXPECT_EQ(removed, (std::vector<natural_t>{ 1 }));
  }

  TEST_F(project_lua_tests, a_state_with_no_menu_bar_to_add_to_adds_nothing_and_runs_on) {
    const filepath main = write("game/main.lua", "item = Other:Menus():Add('Tools', 'Rebuild', function() end)\nafter = true\n");

    project_lua lua(environment->config);
    ASSERT_TRUE(open(lua, { main })) << lua.error();
    EXPECT_EQ(global(lua, "item", -1), 0);
    EXPECT_TRUE(global(lua, "after", false));
  }

  TEST_F(project_lua_tests, a_listener_is_called_with_what_the_event_carries) {
    const filepath main = write("game/main.lua",
                                "heard = {}\n"
                                "Other:Events():On('probe.number', function(n) heard.number = n end)\n"
                                "Other:Events():On('probe.text', function(t) heard.text = t end)\n"
                                "Other:Events():On('probe.flag', function(f) heard.flag = f end)\n"
                                "Other:Events():On('probe.real', function(r) heard.real = r end)\n"
                                "Other:Events():On('probe.place', function(v) heard.x = v.x heard.z = v.z end)\n"
                                "Other:Events():On('probe.nothing', function(n) heard.nothing = (n == nil) end)\n"
                                "Other:Events():On('probe.id', function(id) heard.id_kind = math.type(id) __give_back(id) end)\n"
                                "bad = Other:Events():On('probe.number', 5)\n");

    asio::io_context io;
    event_system events{ io };
    project_lua lua(environment->config);
    lua.listeners().attach(&events);
    natural_t given_back = 0;
    lua.add_binder([&given_back](project_lua& made) {
      made.state().set_function("__give_back", [&given_back](natural_t id) { given_back = id; });
    });
    ASSERT_TRUE(open(lua, { main })) << lua.error();
    EXPECT_EQ(lua.listeners().count(), 7u);
    EXPECT_EQ(global(lua, "bad", -1), 0);

    events.trigger_event("probe.number", uint64_t{ 42 });
    events.trigger_event("probe.text", std::string{ "hello" });
    events.trigger_event("probe.flag", true);
    events.trigger_event("probe.real", 0.5f);
    events.trigger_event("probe.place", glm::vec3{ 1.f, 2.f, 3.f });
    events.trigger_event("probe.nothing");
    /// an id above the largest integer Lua has, as half of all hashed ids are
    const natural_t large_id = 0xF123456789ABCDEFull;
    events.trigger_event("probe.id", large_id);

    sol::table heard = lua.state()["heard"];
    EXPECT_EQ(heard.get_or("number", 0), 42);
    EXPECT_EQ(heard.get_or("text", std::string{}), "hello");
    EXPECT_TRUE(heard.get_or("flag", false));
    EXPECT_DOUBLE_EQ(heard.get_or("real", 0.0), 0.5);
    EXPECT_DOUBLE_EQ(heard.get_or("x", 0.0), 1.0);
    EXPECT_DOUBLE_EQ(heard.get_or("z", 0.0), 3.0);
    EXPECT_TRUE(heard.get_or("nothing", false));
    EXPECT_EQ(heard.get_or("id_kind", std::string{}), "integer");
    EXPECT_EQ(given_back, large_id) << "an id that crossed to Lua and back is not the id it was";
  }

  TEST_F(project_lua_tests, a_listener_stops_when_it_is_told_to_and_when_the_state_goes) {
    const filepath main = write("game/main.lua",
                                "first = 0\nsecond = 0\n"
                                "local listening = Other:Events():On('probe.count', function() first = first + 1 end)\n"
                                "Other:Events():On('probe.count', function() second = second + 1 end)\n"
                                "function stop_first() return Other:Events():Off(listening) end\n");

    asio::io_context io;
    event_system events{ io };
    project_lua lua(environment->config);
    lua.listeners().attach(&events);
    ASSERT_TRUE(open(lua, { main })) << lua.error();

    events.trigger_event("probe.count");
    EXPECT_EQ(global(lua, "first", 0), 1);
    EXPECT_EQ(global(lua, "second", 0), 1);

    EXPECT_TRUE(lua.call_function("stop_first"));
    events.trigger_event("probe.count");
    EXPECT_EQ(global(lua, "first", 0), 1);
    EXPECT_EQ(global(lua, "second", 0), 2);
    EXPECT_EQ(lua.listeners().count(), 1u);

    lua.close();
    EXPECT_EQ(lua.listeners().count(), 0u);
    events.trigger_event("probe.count");

    /// run again, there is one of each and not two
    ASSERT_TRUE(lua.open()) << lua.error();
    events.trigger_event("probe.count");
    EXPECT_EQ(global(lua, "first", 0), 1);
    EXPECT_EQ(global(lua, "second", 0), 1);
  }

  TEST_F(project_lua_tests, a_listener_that_fails_is_still_listening) {
    const filepath main = write("game/main.lua", "calls = 0\nOther:Events():On('probe.fails', function() calls = calls + 1 error('not this time') end)\n");

    asio::io_context io;
    event_system events{ io };
    project_lua lua(environment->config);
    lua.listeners().attach(&events);
    ASSERT_TRUE(open(lua, { main })) << lua.error();

    events.trigger_event("probe.fails");
    events.trigger_event("probe.fails");
    EXPECT_EQ(global(lua, "calls", 0), 2);
    EXPECT_TRUE(lua.is_open());
  }

  TEST_F(project_lua_tests, an_event_raised_on_another_thread_is_heard_on_the_main_one) {
    const filepath main = write("game/main.lua", "heard = 0\nOther:Events():On('probe.elsewhere', function(n) heard = n end)\n");

    asio::io_context io;
    event_system events{ io };
    project_lua lua(environment->config);
    lua.listeners().attach(&events);
    lua.watch(false, 0.0);
    ASSERT_TRUE(open(lua, { main })) << lua.error();

    /// the suite runs with the thread check off; this is about which thread it is
    register_main_thread();
    enable_thread_check();
    std::thread raiser([&events]() { events.trigger_event("probe.elsewhere", int32_t{ 9 }); });
    raiser.join();
    disable_thread_check();
    EXPECT_EQ(global(lua, "heard", -1), 0) << "a Lua state is only ever called on the main thread";
    lua.tick(0.0);
    EXPECT_EQ(global(lua, "heard", -1), 9);
  }

  TEST_F(project_lua_tests, a_state_closed_by_what_it_is_running_goes_when_that_returns) {
    const filepath main = write("game/main.lua",
                                "Other:Events():On('probe.close', function() __close_me() reached = true end)\n"
                                "function close_from_a_call() __close_me() return true end\n");

    asio::io_context io;
    event_system events{ io };
    project_lua lua(environment->config);
    lua.listeners().attach(&events);
    int taken_back = 0;
    lua.add_binder([&taken_back](project_lua& made) {
      made.state().set_function("__close_me", [&made]() { made.close(); });
      made.own([&taken_back]() { ++taken_back; });
    });
    ASSERT_TRUE(open(lua, { main })) << lua.error();

    /// from a listener: what it registered is gone at once, the state when it has returned
    events.trigger_event("probe.close");
    EXPECT_FALSE(lua.is_open());
    EXPECT_EQ(taken_back, 1);
    EXPECT_EQ(lua.listeners().count(), 0u);
    lua.finish_close();
    EXPECT_FALSE(lua.has_function("close_from_a_call"));

    /// and from a function called by name
    ASSERT_TRUE(lua.open()) << lua.error();
    EXPECT_TRUE(lua.call_function("close_from_a_call"));
    EXPECT_FALSE(lua.is_open());
    EXPECT_EQ(taken_back, 2);
    lua.tick(0.0);

    ASSERT_TRUE(lua.open()) << lua.error();
    EXPECT_TRUE(lua.is_open());
    EXPECT_TRUE(lua.has_function("close_from_a_call"));
  }

  TEST_F(project_lua_tests, an_interface_table_is_let_go_when_it_is_taken_back) {
    interface_registry registry;
    registry.register_interface(get_ui_window_interface());

    auto made = engine().safe_script("return { OnOpenWindow = function() end, OnCloseWindow = function() end, OnRender = function() end }", sol::script_pass_on_error);
    ASSERT_TRUE(made.valid());
    sol::table window = made;

    const natural_t binding = registry.register_interface_binding("Other.UI.Window", window);
    ASSERT_NE(binding, 0u);
    EXPECT_TRUE(registry.unregister_interface_binding(binding));
    EXPECT_FALSE(registry.unregister_interface_binding(binding));
    EXPECT_FALSE(registry.unregister_interface_binding(0));
  }

  TEST_F(project_lua_tests, a_file_asks_what_the_project_the_scene_and_the_windows_are) {
    const filepath main = write("game/main.lua",
                                "local project = Other:Project()\n"
                                "loaded = project:IsLoaded()\n"
                                "name = project:Name()\n"
                                "file = project:File()\n"
                                "folder = project:Folder()\n"
                                "starting = project:StartingScene()\n"
                                "scene_count = #project:Scenes()\n"
                                "second_path = project:Scene('Second').Path\n"
                                "by_its_own_name = project:Scene('second').Name\n"
                                "no_such = project:Scene('Third') == nil\n"
                                "lua_file = project:LuaFiles()[1]\n"
                                "whole = project:Info().Name\n"
                                "active_id = Other:Scene():Id()\n"
                                "active_name = Other:Scene():Name()\n"
                                "playing = Other:Scene():IsPlaying()\n"
                                "same_id = Other:Scene():IdOf('second') == project:Scene('Second').Id\n"
                                "unknown_id = Other:Scene():IdOf('nowhere')\n"
                                "console_open = Other:Windows():IsOpen('console')\n"
                                "types_open = Other:Windows():IsOpen('type-database')\n"
                                "window_count = #Other:Windows():All()\n"
                                "second_window = Other:Windows():All()[2].Name\n");

    const lua_project_info info = {
      .loaded = true,
      .name = "Sandbox Game",
      .file = "game/game.toml",
      .folder = "game",
      .starting_scene = "Main",
      .scenes = {
        { .name = "Main", .scene_name = "main", .path = "game/assets/scenes/main.oscn", .id = 42, .loaded = true, .active = true, .starting = true },
        { .name = "Second", .scene_name = "second", .path = "game/assets/scenes/second.oscn", .id = 0xF123456789ABCDEFull, .loaded = true },
      },
      .lua_files = { "game/main.lua" },
    };
    const std::vector<lua_window_info> windows = { { .name = "console", .open = true }, { .name = "type-database" } };

    /// what the driver gives a state, stood in for with answers of the test's own
    project_lua lua(environment->config);
    lua.add_binder([&info, &windows](project_lua& made) {
      sol::table driver_table = made.state()["__other_native"]["__driver"];
      driver_table.set_function("project_info", [&info](sol::this_state state) { return lua_table_of(sol::state_view{ state }, info); });
      driver_table.set_function("active_scene", [](sol::this_state state) {
        return lua_table_of(sol::state_view{ state }, opt<lua_active_scene_info>{ lua_active_scene_info{ .id = 42, .name = "main", .playing = true } });
      });
      driver_table.set_function("scene_id", [&info](const std::string& scene_name) -> int64_t {
        const auto found = std::ranges::find(info.scenes, scene_name, &lua_scene_info::scene_name);
        return found != info.scenes.end() ? lua_id(found->id) : 0;
      });
      driver_table.set_function("windows", [&windows](sol::this_state state) {
        return lua_table_of(sol::state_view{ state }, std::span<const lua_window_info>{ windows });
      });
      driver_table.set_function("is_window_open", [&windows](const std::string& window_name) -> bool {
        const auto found = std::ranges::find(windows, window_name, &lua_window_info::name);
        return found != windows.end() && found->open;
      });
    });
    ASSERT_TRUE(open(lua, { main })) << lua.error();

    EXPECT_TRUE(global(lua, "loaded", false));
    EXPECT_EQ(global(lua, "name", std::string{}), "Sandbox Game");
    EXPECT_EQ(global(lua, "file", std::string{}), "game/game.toml");
    EXPECT_EQ(global(lua, "folder", std::string{}), "game");
    EXPECT_EQ(global(lua, "starting", std::string{}), "Main");
    EXPECT_EQ(global(lua, "scene_count", 0), 2);
    EXPECT_EQ(global(lua, "second_path", std::string{}), "game/assets/scenes/second.oscn");
    EXPECT_EQ(global(lua, "by_its_own_name", std::string{}), "Second");
    EXPECT_TRUE(global(lua, "no_such", false));
    EXPECT_EQ(global(lua, "lua_file", std::string{}), "game/main.lua");
    EXPECT_EQ(global(lua, "whole", std::string{}), "Sandbox Game");
    EXPECT_EQ(global(lua, "active_id", 0), 42);
    EXPECT_EQ(global(lua, "active_name", std::string{}), "main");
    EXPECT_TRUE(global(lua, "playing", false));
    EXPECT_TRUE(global(lua, "same_id", false)) << "the id a scene is listed with and the id asked for by its name are one id";
    EXPECT_EQ(global(lua, "unknown_id", -1), 0);
    EXPECT_TRUE(global(lua, "console_open", false));
    EXPECT_FALSE(global(lua, "types_open", true));
    EXPECT_EQ(global(lua, "window_count", 0), 2);
    EXPECT_EQ(global(lua, "second_window", std::string{}), "type-database");
  }

  TEST_F(project_lua_tests, with_nothing_to_ask_the_answers_are_empty_and_nothing_fails) {
    const filepath main = write("game/main.lua",
                                "loaded = Other:Project():IsLoaded()\n"
                                "name = Other:Project():Name()\n"
                                "scene_count = #Other:Project():Scenes()\n"
                                "no_scene = Other:Project():Scene('Main') == nil\n"
                                "active = Other:Scene():Active() == nil\n"
                                "active_id = Other:Scene():Id()\n"
                                "active_name = Other:Scene():Name()\n"
                                "playing = Other:Scene():IsPlaying()\n"
                                "some_id = Other:Scene():IdOf('main')\n"
                                "console_open = Other:Windows():IsOpen('console')\n"
                                "window_count = #Other:Windows():All()\n"
                                "reached = true\n");

    project_lua lua(environment->config);
    ASSERT_TRUE(open(lua, { main })) << lua.error();
    EXPECT_FALSE(global(lua, "loaded", true));
    EXPECT_EQ(global(lua, "name", std::string{ "?" }), "");
    EXPECT_EQ(global(lua, "scene_count", -1), 0);
    EXPECT_TRUE(global(lua, "no_scene", false));
    EXPECT_TRUE(global(lua, "active", false));
    EXPECT_EQ(global(lua, "active_id", -1), 0);
    EXPECT_EQ(global(lua, "active_name", std::string{ "?" }), "");
    EXPECT_FALSE(global(lua, "playing", true));
    EXPECT_EQ(global(lua, "some_id", -1), 0);
    EXPECT_FALSE(global(lua, "console_open", true));
    EXPECT_EQ(global(lua, "window_count", -1), 0);
    EXPECT_TRUE(global(lua, "reached", false));
  }

  TEST_F(project_lua_tests, a_file_asks_for_a_change_of_scene_and_is_told_whether_it_was_taken) {
    const filepath main = write("game/main.lua",
                                "taken = Other:Scene():Change('Level')\n"
                                "refused, why = Other:Scene():Change('Nowhere')\n"
                                "not_a_name = pcall(function() return Other:Scene():Change(5) end)\n");

    /// the scene device, stood in for: it takes a change to one scene only
    class asked_scene_device : public command_device {
     public:
      explicit asked_scene_device(std::vector<std::string>* asked) : asked(asked) {}

      std::string_view device_name() const override { return "scene"; }
      uint8_t device_id() const override { return builtin_command_device_id::OTHER_DEVICE_SCENE; }
      std::span<const function_descriptor> functions() const override {
        constexpr static value_descriptor kScene[] = { { device_value_kind::TEXT, "scene" } };
        constexpr static function_descriptor kFunctions[] = {
          { 0x08, "change", kScene, { device_value_kind::BOOLEAN, "taken" }, &change },
        };
        return kFunctions;
      }

     private:
      static void change(command_device& self, device_call& call) {
        static_cast<asked_scene_device&>(self).asked->push_back(std::string{ call.text(0) });
        call.give_boolean(call.text(0) == "Level");
        if (call.text(0) != "Level") {
          call.fail(VM_BAD_ARGUMENT);
        }
      }

      std::vector<std::string>* asked;
    };

    std::vector<std::string> asked;
    command_bus bus;
    bus.register_device(make_scope<asked_scene_device>(&asked));
    project_lua lua(environment->config);
    lua.add_binder([&bus](project_lua& made) {
      bind_command_devices_lua(made.state(), bus, nullptr);
    });
    ASSERT_TRUE(open(lua, { main })) << lua.error();
    EXPECT_TRUE(global(lua, "taken", false));
    EXPECT_FALSE(global(lua, "refused", true));
    EXPECT_EQ(global(lua, "why", std::string{}), get_vm_error_name(VM_BAD_ARGUMENT));
    /// what is no name is a mistake in the file, and says so there
    EXPECT_FALSE(global(lua, "not_a_name", true));
    EXPECT_EQ(asked, (std::vector<std::string>{ "Level", "Nowhere" }));

    /// in a state no driver has bound, there is nothing to ask
    project_lua alone(environment->config);
    ASSERT_TRUE(open(alone, { write("game/alone.lua", "there = Other:Scene().Change ~= nil\n") })) << alone.error();
    EXPECT_FALSE(global(alone, "there", true));
  }

}  // namespace other
