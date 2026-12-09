/**
 * \file tests/editor/editor_services_tests.cpp
 *
 * what an editor window works with that is not the scene itself: the selection and the
 * edits that can be undone, natively, through the editor's C# API (Other.Editor) and as
 * a project's Lua reaches them (Other:Editor())
 **/
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "script/scripting_environment.hpp"

#include "object/script_component.hpp"
#include "scene/scene.hpp"

#include "project/project_lua.hpp"
#include "scripting/dotnet_bindings/scene_bindings.hpp"
#include "scripting/lua_environment_info.hpp"
#include "scripting/other_abi.hpp"

#include "other_test.hpp"
#include "services/editor_bindings.hpp"
#include "services/editor_lua.hpp"
#include "services/editor_services.hpp"

namespace other {

  class editor_services_tests : public other_test {
   protected:
    bool script_and_physics() const override { return true; }

    /// a scene the editor's services and the script bindings act on for as long as it
    ///  lives: "First" and "Second" at the top, "Under" under "Second"
    struct edited_scene {
      scene s{ "Editor Scene" };
      editor_services services;
      natural_t first = 0;
      natural_t second = 0;
      natural_t under = 0;

      edited_scene() {
        first = s.create_object("First").id;
        scene_object& second_object = s.create_object("Second");
        second = second_object.id;
        under = s.create_object("Under", &second_object).id;

        services.current_selection.scene_ptr = &s;
        detail::set_scene_for_bindings(&s);
        bindings::set_editor_services(&services);
      }

      ~edited_scene() {
        bindings::set_editor_services(nullptr);
        detail::set_scene_for_bindings(nullptr);
      }

      edited_scene(const edited_scene&) = delete;
      edited_scene& operator=(const edited_scene&) = delete;

      /// frames in which no widget changes anything, enough for an open edit to be recorded
      void quiet_frames() {
        for (uint32_t i = 0; i <= editor_services::scene_edit_tracker::kIdleFramesToCommit; ++i) {
          services.tick_edit_tracker();
        }
      }
    };

    void SetUp() override {
      other_test::SetUp();
      env = subsystem<scripting_environment>::get();
      ASSERT_NE(env, nullptr);

      /// the editor's API is an assembly of its own, loaded by the editor and bound by it
      api = env->load_dotnet_module(perform_tag_replacement("build/other-editor/api/${build-config}/OtherEditor.dll"));
      ASSERT_NE(api, nullptr);
      ASSERT_EQ(bindings::bind_editor_functions(env->get_dotnet_host()), 0u);
    }

    void TearDown() override {
      if (api != nullptr) {
        env->unload_dotnet_module(api);
        api = nullptr;
      }
      other_test::TearDown();
    }

    int32_t probe(const std::string_view method) {
      return env->call_static_dotnet_method<int32_t>("EditorProbe", method);
    }

    /// a Lua file of a project, in a folder of the test's own
    filepath lua_file(const std::string_view text) {
      const std::string test_name = ::testing::UnitTest::GetInstance()->current_test_info()->name();
      const filepath folder = std::filesystem::temp_directory_path() / "other-editor-lua-tests" / test_name;
      std::filesystem::create_directories(folder);
      const filepath file = folder / "main.lua";
      std::ofstream out(file, std::ios::binary | std::ios::trunc);
      out << text;
      return file;
    }

    /// the file run as a project's Lua, with the editor's services put into its state
    bool run_lua(project_lua& lua, editor_services& services, const std::string_view text) {
      lua.add_binder([&services](project_lua& made) { bind_editor_lua(made, services); });
      const std::vector<filepath> files{ lua_file(text) };
      lua.set_files(files);
      return lua.open();
    }

    template <typename T>
    static T global(project_lua& lua, const std::string_view name, T otherwise) {
      sol::optional<T> found = lua.state()[name];
      return found.value_or(otherwise);
    }

    scripting_environment* env = nullptr;
    ref<assembly> api = nullptr;
    const filepath testing_dll = perform_tag_replacement("build/script-testing/${build-config}/DotnetTesting.dll");
  };

  TEST_F(editor_services_tests, the_selection_is_set_added_to_and_cleared) {
    edited_scene edited;
    editor_services& services = edited.services;
    EXPECT_FALSE(services.has_selection());
    EXPECT_EQ(services.active_selection(), 0u);

    const uint64_t at_start = services.selection_revision();
    services.set_selection(edited.first);
    EXPECT_EQ(services.active_selection(), edited.first);
    EXPECT_NE(services.selection_revision(), at_start);

    services.add_to_selection(edited.second);
    services.add_to_selection(edited.first);
    ASSERT_EQ(services.current_selection.objects.size(), 2u);
    EXPECT_EQ(services.active_selection(), edited.first);

    /// what is no object is not selected, and nothing counts as a change
    const uint64_t before = services.selection_revision();
    services.add_to_selection(4000);
    services.add_to_selection(0);
    EXPECT_EQ(services.current_selection.objects.size(), 2u);
    EXPECT_EQ(services.selection_revision(), before);

    services.remove_from_selection(edited.first);
    EXPECT_EQ(services.active_selection(), edited.second);
    services.clear_selection();
    EXPECT_FALSE(services.has_selection());
  }

  TEST_F(editor_services_tests, an_object_that_is_destroyed_leaves_the_selection) {
    edited_scene edited;
    editor_services& services = edited.services;
    services.set_selection(edited.first);
    /// as a window that writes the list itself does: seen on the next frame
    services.current_selection.objects.push_back(edited.under);
    const uint64_t before = services.selection_revision();
    services.tick_selection();
    EXPECT_NE(services.selection_revision(), before);

    edited.s.destroy_object(edited.under);
    services.tick_selection();
    ASSERT_EQ(services.current_selection.objects.size(), 1u);
    EXPECT_EQ(services.active_selection(), edited.first);
  }

  TEST_F(editor_services_tests, a_value_that_is_dragged_is_one_step_once_it_stops) {
    edited_scene edited;
    editor_services& services = edited.services;
    /// the first quiet frame keeps what the scene is before any edit
    services.tick_edit_tracker();
    EXPECT_FALSE(services.can_undo_scene_edit());

    for (int32_t x = 1; x <= 5; ++x) {
      env->call_static_dotnet_method<int32_t>("EditorProbe", "ChangeFirstsPlace", int32_t{ x });
      services.tick_edit_tracker();
    }
    EXPECT_EQ(services.editing_history.undo_count(), 0u);
    EXPECT_TRUE(services.has_unsaved_scene_edits());

    edited.quiet_frames();
    EXPECT_EQ(services.editing_history.undo_count(), 1u);
    EXPECT_TRUE(services.editing_history.undo_name().empty());

    EXPECT_EQ(probe("Undo"), 1);
    EXPECT_EQ(probe("FirstsPlace"), 0);
    services.redo_scene_edit();
    EXPECT_EQ(probe("FirstsPlace"), 5);
  }

  TEST_F(editor_services_tests, an_edit_block_is_one_step_at_once_with_its_name) {
    edited_scene edited;
    edited.services.tick_edit_tracker();
    EXPECT_EQ(probe("AnEditIsOneStep"), 1);
  }

  TEST_F(editor_services_tests, an_edit_that_is_dropped_records_nothing_and_the_next_is_measured_from_there) {
    edited_scene edited;
    editor_services& services = edited.services;
    services.tick_edit_tracker();

    /// a drag that was cancelled: moved, and left somewhere that is not quite where it was
    services.begin_edit("Move First");
    edited.s.get_transform(edited.first).local_position = { 5.f, 0.f, 0.f };
    edited.s.get_transform(edited.first).local_position = { 0.f, 0.f, 0.001f };
    services.drop_edit();
    EXPECT_FALSE(services.can_undo_scene_edit());

    /// the next action is one step, and undoing it goes back to where the dropped one left off
    services.begin_edit("Move First");
    edited.s.get_transform(edited.first).local_position = { 2.f, 0.f, 0.f };
    services.end_edit();
    ASSERT_TRUE(services.can_undo_scene_edit());
    services.undo_scene_edit();
    EXPECT_FALSE(services.can_undo_scene_edit());
    const scene_object* first = edited.s.find_object(std::string_view{ "First" });
    ASSERT_NE(first, nullptr);
    EXPECT_FLOAT_EQ(edited.s.get_transform(first->id).local_position.z, 0.001f);
    EXPECT_FLOAT_EQ(edited.s.get_transform(first->id).local_position.x, 0.f);
  }

  TEST_F(editor_services_tests, an_edit_ends_a_drag_that_is_still_open) {
    edited_scene edited;
    editor_services& services = edited.services;
    services.tick_edit_tracker();

    env->call_static_dotnet_method<int32_t>("EditorProbe", "ChangeFirstsPlace", int32_t{ 7 });
    services.begin_edit("Rename");
    edited.s.rename_object(edited.second, "Renamed");
    services.end_edit();

    /// two steps: the drag, then the rename
    ASSERT_EQ(services.editing_history.undo_count(), 2u);
    EXPECT_EQ(services.editing_history.undo_name(), "Rename");
    services.undo_scene_edit();
    EXPECT_NE(edited.s.find_object(std::string_view{ "Second" }), nullptr);
    EXPECT_EQ(probe("FirstsPlace"), 7);
    services.undo_scene_edit();
    EXPECT_EQ(probe("FirstsPlace"), 0);
  }

  TEST_F(editor_services_tests, nothing_is_recorded_while_the_scene_plays) {
    edited_scene edited;
    editor_services& services = edited.services;
    services.tick_edit_tracker();

    edited.s.play();
    services.begin_edit("Rename");
    edited.s.rename_object(edited.first, "Renamed");
    services.end_edit();
    services.notify_scene_edited();
    edited.quiet_frames();
    EXPECT_FALSE(services.can_undo_scene_edit());
    EXPECT_EQ(services.editing_history.undo_count(), 0u);
    edited.s.stop();
  }

  TEST_F(editor_services_tests, the_history_gives_up_its_oldest_edits_past_its_limit) {
    edited_scene edited;
    editor_services& services = edited.services;
    services.tick_edit_tracker();
    const size_t one_edit = edited.s.capture_snapshot().size() * 2;
    /// room for two edits and part of a third
    services.editing_history.set_byte_limit(one_edit * 2 + one_edit / 2);

    for (const std::string_view name : { "One", "Two", "Three", "Four" }) {
      services.begin_edit(name);
      edited.s.rename_object(edited.first, name);
      services.end_edit();
    }
    EXPECT_LE(services.editing_history.kept_bytes(), one_edit * 3);
    EXPECT_LT(services.editing_history.undo_count(), 4u);
    EXPECT_GE(services.editing_history.undo_count(), 1u);
    EXPECT_EQ(services.editing_history.undo_name(), "Four");

    /// what is left undoes as far back as it goes, and no further
    while (services.can_undo_scene_edit()) {
      services.undo_scene_edit();
    }
    EXPECT_EQ(edited.s.find_object(std::string_view{ "First" }), nullptr);

    /// however small the limit, the newest edit can be undone
    services.editing_history.set_byte_limit(1);
    services.begin_edit("Last");
    edited.s.add_object_tag(edited.s.get_children_ids(edited.s.root_object().id).front(), "tagged");
    services.end_edit();
    EXPECT_EQ(services.editing_history.undo_count(), 1u);
  }

  TEST_F(editor_services_tests, a_scenes_revision_moves_when_what_a_list_shows_changes) {
    edited_scene edited;
    scene& s = edited.s;
    uint64_t seen = s.revision();
    const auto moved = [&s, &seen]() -> bool {
      const bool changed = s.revision() != seen;
      seen = s.revision();
      return changed;
    };
    EXPECT_NE(seen, 0u);

    const natural_t made = s.create_object("Made").id;
    EXPECT_TRUE(moved());
    s.rename_object(made, "Named");
    EXPECT_TRUE(moved());
    EXPECT_TRUE(s.reparent_object(made, edited.first));
    EXPECT_TRUE(moved());
    s.set_object_visible(made, false);
    EXPECT_TRUE(moved());
    s.add_object_tag(made, "tag");
    EXPECT_TRUE(moved());
    s.remove_object_tag(made, "tag");
    EXPECT_TRUE(moved());
    s.destroy_object(made);
    EXPECT_TRUE(moved());

    /// and not for what a list does not show, or for a change that changes nothing
    s.set_transform(edited.first, transform(glm::vec3(1.f, 2.f, 3.f)));
    s.set_object_visible(edited.first, true);
    EXPECT_FALSE(s.reparent_object(edited.first, edited.first));
    EXPECT_FALSE(moved());

    /// no two scenes hold the same number: another scene is another revision
    scene another("Another");
    EXPECT_NE(another.revision(), s.revision());
    EXPECT_EQ(bindings::native_scene_revision(), s.revision());
  }

  TEST_F(editor_services_tests, a_script_selects_through_the_editors_api) {
    edited_scene edited;
    EXPECT_EQ(probe("SelectionRoundTrip"), 1);

    EXPECT_EQ(probe("SelectSecond"), 1);
    EXPECT_EQ(edited.services.active_selection(), edited.second);
    /// what the editor itself selects, a script sees
    edited.services.add_to_selection(edited.first);
    EXPECT_EQ(probe("SelectedCount"), 2);
  }

  TEST_F(editor_services_tests, the_objects_of_the_games_ui_are_made_with_what_each_needs) {
    edited_scene edited;
    EXPECT_EQ(env->call_static_dotnet_method<int32_t>("UIEditProbe", "Made"), 1 | 2 | 4 | 8 | 16 | 32);
  }

  TEST_F(editor_services_tests, a_ui_object_made_in_one_edit_is_one_undo_step_with_everything_made_for_it) {
    edited_scene edited;
    EXPECT_EQ(env->call_static_dotnet_method<int32_t>("UIEditProbe", "MadeIsOneStep"), 1 | 2);
  }

  TEST_F(editor_services_tests, a_ui_component_added_to_an_object_is_given_what_it_needs_to_be_drawn) {
    edited_scene edited;
    EXPECT_EQ(env->call_static_dotnet_method<int32_t>("UIEditProbe", "Completed"), 1 | 2 | 4 | 8 | 16 | 32 | 64 | 128);
  }

  TEST_F(editor_services_tests, an_objects_place_among_its_siblings_is_moved_and_undone) {
    edited_scene edited;
    EXPECT_EQ(env->call_static_dotnet_method<int32_t>("UIEditProbe", "Reordered"), 1 | 2 | 4 | 8);
  }

  TEST_F(editor_services_tests, a_buttons_functions_are_added_read_and_taken_out_from_a_script) {
    edited_scene edited;
    EXPECT_EQ(env->call_static_dotnet_method<int32_t>("UIEditProbe", "Functions"), 1 | 2 | 4 | 8);
  }

  TEST_F(editor_services_tests, a_kept_view_of_the_scene_is_read_again_only_when_it_changes) {
    edited_scene edited;
    EXPECT_EQ(probe("SceneViewFollows"), 1);
  }

  TEST_F(editor_services_tests, component_types_are_listed_added_and_removed_by_id) {
    edited_scene edited;
    EXPECT_EQ(abi::oe_component_type_count(), 23);

    uint64_t id = 0;
    nbool32 removable = true;
    EXPECT_STREQ(abi::oe_component_type_at(0, &id, &removable), "Transform");
    EXPECT_NE(id, 0u);
    EXPECT_FALSE(removable);
    /// an index that is none is no type
    EXPECT_STREQ(abi::oe_component_type_at(99, &id, &removable), "");
    EXPECT_EQ(id, 0u);
    EXPECT_STREQ(abi::oe_component_type_at(-1, &id, &removable), "");

    EXPECT_EQ(probe("ComponentTypes"), 1);
  }

  TEST_F(editor_services_tests, what_the_browser_can_make_is_listed_in_order_asked_and_gone_when_disposed) {
    edited_scene edited;
    EXPECT_EQ(probe("AssetCreatorsAreListedAskedAndGone"), 1);
  }

  TEST_F(editor_services_tests, what_an_assembly_declares_can_be_made_is_listed_with_no_call_written) {
    edited_scene edited;
    EXPECT_EQ(probe("DeclaredAssetCreatorIsListedAndAsked"), 1);
  }

  TEST_F(editor_services_tests, what_the_menu_of_a_file_can_do_is_listed_for_its_kind_or_ending_run_and_gone_when_disposed) {
    edited_scene edited;
    EXPECT_EQ(probe("AssetActionsAreListedRunAndGone"), 1);
  }

  TEST_F(editor_services_tests, what_an_assembly_declares_can_be_done_to_a_file_is_listed_with_no_call_written) {
    edited_scene edited;
    EXPECT_EQ(probe("DeclaredAssetActionIsListedAndRun"), 1);
  }

  TEST_F(editor_services_tests, what_lua_says_can_be_made_is_in_the_one_list_and_goes_with_the_state) {
    edited_scene edited;
    editor_services& services = edited.services;
    EXPECT_EQ(probe("LuaAssetCreatorCount"), 0);

    project_lua lua(environment->config);
    ASSERT_TRUE(run_lua(lua, services,
                        "local editor = Other:Editor()\n"
                        "table_maker = editor:AddAssetCreator{ menu = 'Probe Lua/Table', ending = '.tbl', order = 3, make = function(file)\n"
                        "  asked = (asked or 0) + 1\n"
                        "  last_file = file\n"
                        "  if file:find('refuse') then return 'not that one' end\n"
                        "  if file:find('false') then return false end\n"
                        "  if file:find('throw') then error('not today') end\n"
                        "end }\n"
                        "plain_maker = editor:AddAssetCreator{ menu = 'Probe Lua/Plain', make = function() return true end }\n"
                        "no_name = editor:AddAssetCreator{ make = function() end }\n"
                        "nothing_to_make = editor:AddAssetCreator{ menu = 'Probe Lua/Nothing' }\n"
                        "no_last_name = editor:AddAssetCreator{ menu = 'Probe Lua/', make = function() end }\n"
                        "function take_plain_out() taken = editor:RemoveAssetCreator(plain_maker) end\n"))
      << lua.error();
    EXPECT_NE(global(lua, "table_maker", 0), 0);
    EXPECT_NE(global(lua, "plain_maker", 0), 0);
    EXPECT_EQ(global(lua, "no_name", -1), 0);
    EXPECT_EQ(global(lua, "nothing_to_make", -1), 0);
    EXPECT_EQ(global(lua, "no_last_name", -1), 0);
    EXPECT_EQ(services.asset_creators.count(), 2u);

    EXPECT_EQ(probe("LuaAssetCreatorCount"), 2);
    EXPECT_EQ(probe("LuaAssetCreatorIsListedAndAsked"), 1);
    EXPECT_EQ(global(lua, "asked", 0), 4);
    EXPECT_TRUE(global(lua, "last_file", std::string{}).ends_with("throw.tbl")) << "it is given the whole file";
    EXPECT_TRUE(lua.is_open()) << "one that failed does not close the state";

    /// one taken out is out of the list, and the other stays
    ASSERT_TRUE(lua.call_function("take_plain_out"));
    EXPECT_TRUE(global(lua, "taken", false));
    EXPECT_EQ(probe("LuaAssetCreatorCount"), 1);

    /// the state goes, and what it said can be made with it
    lua.close();
    EXPECT_EQ(services.asset_creators.count(), 0u);
    EXPECT_EQ(probe("LuaAssetCreatorCount"), 0);

    /// run again there is one of each, not two
    ASSERT_TRUE(lua.open()) << lua.error();
    EXPECT_EQ(probe("LuaAssetCreatorCount"), 2);
  }

  TEST_F(editor_services_tests, playback_and_saving_are_asked_of_the_driver) {
    edited_scene edited;
    scene& s = edited.s;
    /// with no driver to ask, asking does nothing
    bindings::native_editor_playback_command(0);
    EXPECT_EQ(bindings::native_editor_playback_state(), 0);
    EXPECT_EQ(probe("SaveScene"), 0);

    edited.services.send_playback_command = [&s](const std::string_view command) {
      if (command == "play") {
        s.play();
      } else if (command == "pause") {
        s.pause();
      } else {
        s.stop();
      }
    };
    EXPECT_EQ(probe("PlaybackFollows"), 1);
    /// a command that is none is not sent
    bindings::native_editor_playback_command(7);
    EXPECT_EQ(bindings::native_editor_playback_state(), 0);

    /// held and played again, stop still puts back the scene from before the first play
    bindings::native_editor_playback_command(0);
    env->call_static_dotnet_method<int32_t>("EditorProbe", "ChangeFirstsPlace", int32_t{ 3 });
    bindings::native_editor_playback_command(1);
    EXPECT_EQ(bindings::native_editor_playback_state(), 2);
    bindings::native_editor_playback_command(0);
    EXPECT_EQ(probe("FirstsPlace"), 3);
    bindings::native_editor_playback_command(2);
    EXPECT_EQ(probe("FirstsPlace"), 0);

    uint32_t saves = 0;
    edited.services.save_scene = [&saves]() -> bool {
      ++saves;
      return true;
    };
    EXPECT_EQ(probe("SaveScene"), 1);
    EXPECT_EQ(saves, 1u);
  }

  TEST_F(editor_services_tests, commands_run_by_name_and_go_with_their_assembly) {
    edited_scene edited;
    /// nothing is called each frame until there is a command
    EXPECT_FALSE(bindings::run_editor_frame_function());
    EXPECT_EQ(probe("CommandsRun"), 1);
    EXPECT_EQ(probe("CommandCount"), 2);
    EXPECT_TRUE(bindings::run_editor_frame_function());

    /// the two that are left were written in the testing assembly
    env->unload_dotnet_module(env->get_dotnet_module_by_asset_path(testing_dll));
    EXPECT_TRUE(bindings::run_editor_frame_function());
    ASSERT_NE(env->load_dotnet_module(testing_dll.string()), nullptr);
    EXPECT_EQ(probe("CommandCount"), 0);

    /// and when the editor's own assembly goes, it leaves nothing to call into
    env->unload_dotnet_module(api);
    api = nullptr;
    EXPECT_FALSE(bindings::run_editor_frame_function());
  }

  TEST_F(editor_services_tests, the_projects_scenes_are_listed_and_one_is_asked_for) {
    edited_scene edited;
    editor_services& services = edited.services;
    /// with no driver to list them there are none
    EXPECT_EQ(probe("ProjectScenesCount"), 0);

    uint32_t asked = 0;
    services.list_scenes = [&asked](ostd::vector<editor_services::scene_listing>& listed) {
      ++asked;
      listed.push_back({ .id = 7, .name = "Menu", .scene_name = "menu", .active = false, .starting = true });
      listed.push_back({ .id = 9, .name = "Level", .scene_name = "Level", .active = true, .starting = false });
    };
    /// the list is kept until the scene in the editor changes
    EXPECT_EQ(probe("ProjectScenesCount"), 0);
    EXPECT_EQ(asked, 0u);
    edited.s.rename_object(edited.first, "Changed");

    EXPECT_FALSE(services.pending_scene_activation.has_value());
    EXPECT_EQ(bindings::native_editor_scenes_opening(), 0u);
    EXPECT_EQ(probe("ProjectScenesListed"), 7);
    EXPECT_EQ(asked, 1u);
    ASSERT_TRUE(services.pending_scene_activation.has_value());
    EXPECT_EQ(*services.pending_scene_activation, 7u);

    /// the one asked for is on its way from the click until it is the active one: it is
    ///  not loaded while another is in the editor
    EXPECT_EQ(bindings::native_editor_scenes_opening(), 7u);
    services.opening_scene = *services.pending_scene_activation;
    services.pending_scene_activation.reset();
    EXPECT_EQ(bindings::native_editor_scenes_opening(), 7u);
    services.opening_scene.reset();
    EXPECT_EQ(bindings::native_editor_scenes_opening(), 0u);

    /// an index that is none is no scene
    natural_t id = 1;
    nbool32 active = true;
    nbool32 starting = true;
    EXPECT_STREQ(bindings::native_editor_scenes_at(5, &id, &active, &starting), "");
    EXPECT_EQ(id, 0u);
    EXPECT_FALSE(active);
    EXPECT_STREQ(bindings::native_editor_scenes_scene_name(-1), "");
  }

  TEST_F(editor_services_tests, an_objects_place_in_the_tree_is_the_same_after_an_undo) {
    edited_scene edited;
    edited.services.tick_edit_tracker();
    EXPECT_EQ(probe("PathKeysOutliveAnUndo"), 1);
  }

  TEST_F(editor_services_tests, a_compile_has_nothing_to_work_on_with_no_project) {
    edited_scene edited;
    EXPECT_EQ(probe("CompileHasNoProject"), 1);
    uint64_t stamp = 0;
    EXPECT_EQ(bindings::native_editor_compile_poll(&stamp), static_cast<int32_t>(compile_service::state::NO_PROJECT));
    EXPECT_NE(stamp, 0u);
    EXPECT_EQ(bindings::native_editor_compile_result(), static_cast<int32_t>(compile_service::result::NONE));
    EXPECT_EQ(bindings::native_editor_compile_count(static_cast<int32_t>(bindings::compile_text::SCENES)), 0);
    EXPECT_STREQ(bindings::native_editor_compile_text(static_cast<int32_t>(bindings::compile_text::SCENES), 3), "");
    EXPECT_STREQ(bindings::native_editor_compile_text(900, 0), "");
  }

  TEST_F(editor_services_tests, a_picked_folder_is_handed_over_on_a_later_frame_and_once) {
    edited_scene edited;
    editor_services& services = edited.services;
    /// with nothing to show a dialog with, asking says so
    EXPECT_EQ(probe("AskForFolder"), 0);

    uint32_t shown = 0;
    services.show_folder_dialog = [&shown]() {
      ++shown;
    };
    EXPECT_EQ(probe("AskForFolder"), 1);
    EXPECT_EQ(shown, 1u);
    /// nothing was picked yet: a frame hands nothing over
    EXPECT_TRUE(bindings::run_editor_frame_function());
    EXPECT_EQ(env->call_static_dotnet_method<int32_t>("EditorProbe", "PickedIs", int32_t{ 0 }), 1);

    /// the dialog answers on its own thread; C# hears of it on the main one, a frame later
    services.folder_was_picked("C:/games/caf\xc3\xa9");
    EXPECT_EQ(env->call_static_dotnet_method<int32_t>("EditorProbe", "PickedIs", int32_t{ 0 }), 1);
    EXPECT_TRUE(bindings::run_editor_frame_function());
    EXPECT_EQ(env->call_static_dotnet_method<int32_t>("EditorProbe", "PickedIs", int32_t{ 1 }), 1);
    EXPECT_FALSE(services.take_picked_folder().has_value());

    /// a dialog that was cancelled answers nothing, and nothing is handed over
    EXPECT_EQ(probe("AskForFolder"), 1);
    EXPECT_TRUE(bindings::run_editor_frame_function());
    EXPECT_EQ(env->call_static_dotnet_method<int32_t>("EditorProbe", "PickedIs", int32_t{ 0 }), 1);
  }

  TEST_F(editor_services_tests, a_project_is_made_as_the_create_tool_makes_one) {
    edited_scene edited;
    std::error_code ec;
    const filepath folder = std::filesystem::temp_directory_path() / "other-editor-services-tests";
    std::filesystem::remove_all(folder, ec);
    std::filesystem::create_directories(folder, ec);
    ASSERT_FALSE(ec) << ec.message();

    EXPECT_EQ(probe("CreateProject"), 1);
    const filepath made = folder / "probe-game";
    EXPECT_TRUE(std::filesystem::exists(made / "probe-game.toml"));
    EXPECT_TRUE(std::filesystem::exists(made / "probe-game.lua"));
    EXPECT_TRUE(std::filesystem::exists(made / "assets" / "scenes" / "main.oscn"));
    EXPECT_TRUE(std::filesystem::is_directory(made / "src"));
    /// the same file, which is not always the same text: C# names the temporary folder
    ///  in full where this names it as the environment does, and on a CI runner that is
    ///  its short form (RUNNER~1 for runneradmin)
    EXPECT_TRUE(std::filesystem::equivalent(filepath{ edited.services.created_project }, made / "probe-game.toml", ec)) << edited.services.created_project;

    /// what was typed is in the project file, and the suite's environment wired the scripts
    std::ifstream file(made / "probe-game.toml", std::ios::binary);
    const std::string text{ std::istreambuf_iterator<char>{ file }, std::istreambuf_iterator<char>{} };
    /// its paths are written from the folder that holds it, which is where they are read from
    EXPECT_TRUE(text.contains("path = \"probe-game/assets/scenes/main.oscn\""));
    EXPECT_TRUE(text.contains("cs_project = \"probe-game/ProbeGame.csproj\""));
    EXPECT_TRUE(text.contains("lua-files = [ \"probe-game/probe-game.lua\" ]"));
    EXPECT_TRUE(text.contains("Someone"));
    EXPECT_TRUE(text.contains("made by the suite"));
    EXPECT_TRUE(std::filesystem::exists(made / "ProbeGame.csproj"));

    /// a project that could not be made leaves nothing behind
    EXPECT_FALSE(std::filesystem::exists(folder / "9 lives"));
    file.close();
    std::filesystem::remove_all(folder, ec);
  }

  TEST_F(editor_services_tests, with_no_editor_the_api_answers_nothing) {
    {
      edited_scene edited;
      EXPECT_EQ(probe("SelectSecond"), 1);
    }
    /// the services are gone: nothing is selected, nothing can be undone, nothing breaks
    EXPECT_EQ(bindings::get_editor_services(), nullptr);
    EXPECT_EQ(bindings::native_editor_selection_active(), 0u);
    EXPECT_EQ(bindings::native_editor_selection_revision(), 0u);
    EXPECT_FALSE(bindings::native_editor_edits_can_undo());
    EXPECT_NO_FATAL_FAILURE(bindings::native_editor_edits_begin("Nothing"));
    EXPECT_NO_FATAL_FAILURE(bindings::native_editor_edits_end());
    EXPECT_NO_FATAL_FAILURE(bindings::native_editor_selection_set(3));
    EXPECT_EQ(bindings::native_editor_playback_state(), 0);
    EXPECT_NO_FATAL_FAILURE(bindings::native_editor_playback_command(0));
    EXPECT_FALSE(bindings::native_editor_scene_save());
    EXPECT_EQ(bindings::native_editor_scenes_read(), 0);
    EXPECT_NO_FATAL_FAILURE(bindings::native_editor_scenes_activate(3));
    uint64_t stamp = 7;
    EXPECT_EQ(bindings::native_editor_compile_poll(&stamp), 0);
    EXPECT_EQ(stamp, 0u);
    EXPECT_FALSE(bindings::native_editor_pick_folder());
    EXPECT_STRNE(bindings::native_editor_create_project("a-game", "somewhere", "", ""), "");
  }

  TEST_F(editor_services_tests, lua_reads_and_sets_the_selection) {
    edited_scene edited;
    editor_services& services = edited.services;
    project_lua lua(environment->config);
    lua.add_binder([&edited](project_lua& made) { made.state()["second_id"] = lua_id(edited.second); });
    ASSERT_TRUE(run_lua(lua, services,
                        "local editor = Other:Editor()\n"
                        "empty_at_first = #editor:Selection() == 0 and editor:ActiveObject() == nil\n"
                        "editor:Select('First')\n"
                        "one_name = #editor:Selection() == 1 and editor:Selection()[1].Name or 'none'\n"
                        "active_name = editor:ActiveObject().Name\n"
                        "editor:AddToSelection(second_id)\n"
                        "two = #editor:Selection()\n"
                        "second_listed = editor:Selection()[2].Id == second_id\n"
                        "function take_first_out() editor:RemoveFromSelection(editor:Selection()[1]) end\n"
                        "function clear() editor:ClearSelection() end\n"
                        "function names() local all = {} for _, object in ipairs(editor:Selection()) do table.insert(all, object.Name) end return table.concat(all, ',') end\n"))
      << lua.error();

    EXPECT_TRUE(global(lua, "empty_at_first", false));
    EXPECT_EQ(global(lua, "one_name", std::string{}), "First");
    EXPECT_EQ(global(lua, "active_name", std::string{}), "First");
    EXPECT_EQ(global(lua, "two", 0), 2);
    EXPECT_TRUE(global(lua, "second_listed", false));
    ASSERT_EQ(services.current_selection.objects.size(), 2u);

    /// by one of the tables the list gave
    EXPECT_TRUE(lua.call_function("take_first_out"));
    ASSERT_EQ(services.current_selection.objects.size(), 1u);
    EXPECT_EQ(services.active_selection(), edited.second);

    /// what C# or a window selects is what Lua is told
    services.set_selection(edited.under);
    sol::protected_function names = lua.state()["names"];
    sol::protected_function_result named = names();
    ASSERT_TRUE(named.valid());
    EXPECT_EQ(named.get<std::string>(), "Under");

    EXPECT_TRUE(lua.call_function("clear"));
    EXPECT_FALSE(services.has_selection());
  }

  TEST_F(editor_services_tests, lua_plays_pauses_and_stops) {
    edited_scene edited;
    scene& s = edited.s;
    edited.services.send_playback_command = [&s](const std::string_view command) {
      if (command == "play") {
        s.play();
      } else if (command == "pause") {
        s.pause();
      } else {
        s.stop();
      }
    };

    project_lua lua(environment->config);
    ASSERT_TRUE(run_lua(lua, edited.services,
                        "local editor = Other:Editor()\n"
                        "at_first = editor:PlaybackState()\n"
                        "editor:Play()\n"
                        "playing = editor:PlaybackState()\n"
                        "editor:Pause()\n"
                        "paused = editor:PlaybackState()\n"
                        "editor:Stop()\n"
                        "stopped = editor:PlaybackState()\n"))
      << lua.error();
    EXPECT_EQ(global(lua, "at_first", std::string{}), "stopped");
    EXPECT_EQ(global(lua, "playing", std::string{}), "playing");
    EXPECT_EQ(global(lua, "paused", std::string{}), "paused");
    EXPECT_EQ(global(lua, "stopped", std::string{}), "stopped");
    EXPECT_FALSE(s.is_playing());
  }

  TEST_F(editor_services_tests, lua_undoes_redoes_and_saves) {
    edited_scene edited;
    editor_services& services = edited.services;
    services.tick_edit_tracker();
    int saves = 0;
    services.save_scene = [&saves, &services]() -> bool {
      ++saves;
      services.mark_scene_saved();
      return true;
    };

    project_lua lua(environment->config);
    ASSERT_TRUE(run_lua(lua, services,
                        "local editor = Other:Editor()\n"
                        "nothing_to_undo = not editor:CanUndo() and not editor:CanRedo() and editor:UndoName() == '' and not editor:HasUnsavedChanges()\n"
                        "function undo() editor:Undo() end\n"
                        "function redo() editor:Redo() end\n"
                        "function save() saved = editor:SaveScene() end\n"
                        "function look() can_undo = editor:CanUndo() can_redo = editor:CanRedo() undo_name = editor:UndoName() unsaved = editor:HasUnsavedChanges() end\n"))
      << lua.error();
    EXPECT_TRUE(global(lua, "nothing_to_undo", false));

    services.begin_edit("Rename");
    edited.s.rename_object(edited.first, "Renamed");
    services.end_edit();
    ASSERT_TRUE(lua.call_function("look"));
    EXPECT_TRUE(global(lua, "can_undo", false));
    EXPECT_FALSE(global(lua, "can_redo", true));
    EXPECT_EQ(global(lua, "undo_name", std::string{}), "Rename");
    EXPECT_TRUE(global(lua, "unsaved", false));

    ASSERT_TRUE(lua.call_function("undo"));
    EXPECT_NE(edited.s.find_object(std::string_view{ "First" }), nullptr);
    EXPECT_EQ(edited.s.find_object(std::string_view{ "Renamed" }), nullptr);
    ASSERT_TRUE(lua.call_function("look"));
    EXPECT_FALSE(global(lua, "can_undo", true));
    EXPECT_TRUE(global(lua, "can_redo", false));

    ASSERT_TRUE(lua.call_function("redo"));
    EXPECT_NE(edited.s.find_object(std::string_view{ "Renamed" }), nullptr);

    ASSERT_TRUE(lua.call_function("save"));
    EXPECT_TRUE(global(lua, "saved", false));
    EXPECT_EQ(saves, 1);
    ASSERT_TRUE(lua.call_function("look"));
    EXPECT_FALSE(global(lua, "unsaved", true));
  }

  TEST_F(editor_services_tests, a_command_from_lua_is_in_the_editors_one_list_and_goes_with_the_state) {
    edited_scene edited;
    editor_services& services = edited.services;
    /// the list is there once C# has added to it; this leaves two of C#'s in it
    ASSERT_EQ(probe("CommandsRun"), 1);
    ASSERT_TRUE(services.commands.has_list());

    project_lua lua(environment->config);
    ASSERT_TRUE(run_lua(lua, services,
                        "local editor = Other:Editor()\n"
                        "hello = editor:AddCommand{ name = 'lua.hello', label = 'Hello', keys = 'Ctrl+Shift+L', run = function() ran = (ran or 0) + 1 end }\n"
                        "gated = editor:AddCommand{ name = 'lua.gated', run = function() gated_ran = true end, enabled = function() return allowed == true end }\n"
                        "name_taken = editor:AddCommand{ name = 'probe.count', run = function() end }\n"
                        "own_name_taken = editor:AddCommand{ name = 'lua.hello', run = function() end }\n"
                        "nothing_to_run = editor:AddCommand{ name = 'lua.nothing' }\n"
                        "same_keys = editor:AddCommand{ name = 'lua.same-keys', keys = 'ctrl + shift + l', run = function() end }\n"
                        "no_such_keys = editor:AddCommand{ name = 'lua.no-such-keys', keys = 'Ctrl+Nothing', run = function() end }\n"
                        "digit = editor:AddCommand{ name = 'lua.digit', keys = 'Alt+5', run = function() end }\n"
                        "ran_hello = editor:RunCommand('lua.hello')\n"
                        "ran_gated_shut = editor:RunCommand('lua.gated')\n"
                        "allowed = true\n"
                        "ran_gated_open = editor:RunCommand('lua.gated')\n"
                        "ran_one_of_csharps = editor:RunCommand('probe.count')\n"
                        "ran_none = editor:RunCommand('lua.none')\n"
                        "local listed = {}\n"
                        "for _, command in ipairs(editor:Commands()) do listed[command.Name] = command end\n"
                        "total = #editor:Commands()\n"
                        "hello_label = listed['lua.hello'].Label\n"
                        "hello_keys = listed['lua.hello'].Keys\n"
                        "hello_outside = listed['lua.hello'].Outside\n"
                        "csharp_outside = listed['probe.count'].Outside\n"
                        "same_keys_keys = listed['lua.same-keys'].Keys\n"
                        "no_such_keys_keys = listed['lua.no-such-keys'].Keys\n"
                        "digit_keys = listed['lua.digit'].Keys\n"
                        "gated_label = listed['lua.gated'].Label\n"
                        "gated_enabled = listed['lua.gated'].Enabled\n"))
      << lua.error();

    EXPECT_NE(global(lua, "hello", 0), 0);
    EXPECT_NE(global(lua, "gated", 0), 0);
    EXPECT_EQ(global(lua, "name_taken", -1), 0) << "a name that is one of C#'s commands is taken";
    EXPECT_EQ(global(lua, "own_name_taken", -1), 0);
    EXPECT_EQ(global(lua, "nothing_to_run", -1), 0);
    EXPECT_NE(global(lua, "same_keys", 0), 0);
    EXPECT_NE(global(lua, "no_such_keys", 0), 0);
    EXPECT_NE(global(lua, "digit", 0), 0);

    EXPECT_TRUE(global(lua, "ran_hello", false));
    EXPECT_EQ(global(lua, "ran", 0), 1);
    EXPECT_FALSE(global(lua, "ran_gated_shut", true));
    EXPECT_TRUE(global(lua, "ran_gated_open", false));
    EXPECT_TRUE(global(lua, "gated_ran", false));
    EXPECT_TRUE(global(lua, "ran_one_of_csharps", false)) << "Lua runs any command of the list by its name, C#'s too";
    EXPECT_FALSE(global(lua, "ran_none", true));

    /// C#'s two and Lua's five
    EXPECT_EQ(global(lua, "total", 0), 7);
    EXPECT_EQ(probe("CommandCount"), 7);
    EXPECT_EQ(global(lua, "hello_label", std::string{}), "Hello");
    EXPECT_EQ(global(lua, "hello_keys", std::string{}), "Ctrl+Shift+L");
    EXPECT_TRUE(global(lua, "hello_outside", false));
    EXPECT_FALSE(global(lua, "csharp_outside", true));
    EXPECT_EQ(global(lua, "same_keys_keys", std::string{ "?" }), "") << "keys that are one command's are not given to another";
    EXPECT_EQ(global(lua, "no_such_keys_keys", std::string{ "?" }), "");
    EXPECT_EQ(global(lua, "digit_keys", std::string{}), "Alt+D5");
    EXPECT_EQ(global(lua, "gated_label", std::string{}), "lua.gated") << "a command with no label is called by its name";
    EXPECT_TRUE(global(lua, "gated_enabled", false));

    /// C# runs Lua's by name as it runs its own
    EXPECT_TRUE(services.commands.run("lua.hello"));
    EXPECT_EQ(global(lua, "ran", 0), 2);

    /// the state goes, and its commands with it; C#'s stay
    lua.close();
    EXPECT_EQ(probe("CommandCount"), 2);
    EXPECT_EQ(services.commands.count(), 0u);
    EXPECT_FALSE(services.commands.run("lua.hello"));
    EXPECT_TRUE(services.commands.run("probe.count"));

    /// run again there is one of each, not two
    ASSERT_TRUE(lua.open()) << lua.error();
    EXPECT_EQ(probe("CommandCount"), 7);
    EXPECT_EQ(global(lua, "total", 0), 7);
  }

  TEST_F(editor_services_tests, a_command_lua_adds_before_the_list_is_there_is_given_to_it_when_it_is) {
    edited_scene edited;
    editor_services& services = edited.services;
    ASSERT_FALSE(services.commands.has_list());

    project_lua lua(environment->config);
    ASSERT_TRUE(run_lua(lua, services,
                        "early = Other:Editor():AddCommand{ name = 'lua.early', run = function() ran = true end }\n"
                        "ran_at_once = Other:Editor():RunCommand('lua.early')\n"
                        "listed_at_once = #Other:Editor():Commands()\n"))
      << lua.error();
    EXPECT_NE(global(lua, "early", 0), 0);
    EXPECT_FALSE(global(lua, "ran_at_once", true));
    EXPECT_EQ(global(lua, "listed_at_once", -1), 0);
    EXPECT_EQ(services.commands.count(), 1u);

    /// the list comes to be, with two of C#'s in it
    ASSERT_EQ(probe("CommandsRun"), 1);
    ASSERT_TRUE(services.commands.has_list());
    EXPECT_EQ(probe("CommandCount"), 2);
    services.commands.give_waiting();
    EXPECT_EQ(probe("CommandCount"), 3);
    EXPECT_TRUE(services.commands.run("lua.early"));
    EXPECT_TRUE(global(lua, "ran", false));

    /// given once: a frame later it is not given again
    services.commands.give_waiting();
    EXPECT_EQ(probe("CommandCount"), 3);
  }

  TEST_F(editor_services_tests, a_command_whose_lua_fails_is_not_run_and_the_editor_goes_on) {
    edited_scene edited;
    editor_services& services = edited.services;
    ASSERT_EQ(probe("CommandsRun"), 1);

    project_lua lua(environment->config);
    ASSERT_TRUE(run_lua(lua, services,
                        "local editor = Other:Editor()\n"
                        "editor:AddCommand{ name = 'lua.throws', run = function() tried = (tried or 0) + 1 error('not today') end }\n"
                        "editor:AddCommand{ name = 'lua.cannot-say', run = function() said_ran = true end, enabled = function() asked = (asked or 0) + 1 error('cannot say') end }\n"
                        "local mine\n"
                        "mine = editor:AddCommand{ name = 'lua.once', run = function() once = (once or 0) + 1 editor:RemoveCommand(mine) end }\n"))
      << lua.error();

    services.commands.run("lua.throws");
    services.commands.run("lua.throws");
    EXPECT_EQ(global(lua, "tried", 0), 2);

    /// one that cannot say whether it is enabled is not, and is asked once
    EXPECT_FALSE(services.commands.run("lua.cannot-say"));
    EXPECT_FALSE(services.commands.run("lua.cannot-say"));
    EXPECT_EQ(global(lua, "asked", 0), 1);
    EXPECT_FALSE(global(lua, "said_ran", false));

    /// a command may take itself out while it runs
    EXPECT_TRUE(services.commands.run("lua.once"));
    EXPECT_FALSE(services.commands.run("lua.once"));
    EXPECT_EQ(global(lua, "once", 0), 1);
    EXPECT_TRUE(lua.is_open());
    EXPECT_EQ(probe("CommandCount"), 4);
  }

  TEST_F(editor_services_tests, where_there_is_no_editor_lua_has_no_other_editor) {
    project_lua lua(environment->config);
    const std::vector<filepath> files{ lua_file("no_editor = Other:Editor() == nil\n") };
    lua.set_files(files);
    ASSERT_TRUE(lua.open()) << lua.error();
    EXPECT_TRUE(global(lua, "no_editor", false));
  }

  TEST_F(editor_services_tests, the_selection_stays_on_its_object_where_two_have_one_name) {
    edited_scene edited;
    editor_services& services = edited.services;
    scene& s = edited.s;
    /// a second object named as the first is: by its name it is never the one found
    const natural_t twin = s.create_object("First").id;
    const natural_t twins_file_id = s.find_object(twin)->file_id;
    services.tick_edit_tracker();

    services.begin_edit("Move Second");
    s.get_transform(edited.second).local_position = { 2.f, 0.f, 0.f };
    services.end_edit();
    services.set_selection(twin);
    ASSERT_TRUE(services.can_undo_scene_edit());
    services.undo_scene_edit();
    ASSERT_EQ(services.current_selection.objects.size(), 1u);
    const scene_object* after_undo = s.find_object(services.active_selection());
    ASSERT_NE(after_undo, nullptr);
    EXPECT_EQ(after_undo->file_id, twins_file_id);
    EXPECT_NE(after_undo, s.find_object(std::string_view{ "First" }));

    /// and over a play and a stop
    services.capture_playback_selection();
    s.play();
    s.stop();
    services.restore_playback_selection();
    ASSERT_EQ(services.current_selection.objects.size(), 1u);
    const scene_object* after_stop = s.find_object(services.active_selection());
    ASSERT_NE(after_stop, nullptr);
    EXPECT_EQ(after_stop->file_id, twins_file_id);
    EXPECT_NE(after_stop, s.find_object(std::string_view{ "First" }));
  }

}  // namespace other
