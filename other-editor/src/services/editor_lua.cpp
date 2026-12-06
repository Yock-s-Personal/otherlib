/**
 * \file services/editor_lua.cpp
 **/
#include "services/editor_lua.hpp"

#include <string_view>

#include "core/logger.hpp"
#include "core/profiler.hpp"

#include "project/project_lua.hpp"
#include "scripting/lua_environment_info.hpp"

#include "services/editor_bindings.hpp"
#include "services/editor_services.hpp"

namespace other {
  namespace {

    /// Other:Editor() itself. written here and not with the engine's Lua files, which a
    ///  packaged game takes with it
    constexpr std::string_view kEditorLua = R"lua(
local native = __other_native.__editor
local _Editor = {}

--- an object as its id, as one of the tables Selection() gives, or as its name
local function _object(object)
  if type(object) == "number"
  then
    return object
  end
  if type(object) == "table" and type(object.Id) == "number"
  then
    return object.Id
  end
  if type(object) == "string"
  then
    return native.object_id(object)
  end
  return 0
end

--- a command is something the editor can be told to do, by its name, its keys or its menu
--- item: AddCommand{ name = "tools.rebuild", label = "Rebuild", keys = "Ctrl+Shift+B",
--- menu = "Tools", run = function() end, enabled = function() return true end }. only name
--- and run are needed. what comes back takes it out again, and is 0 when it was not
--- added: the log says why
function _Editor:AddCommand(command)
  if type(command) ~= "table" or type(command.name) ~= "string" or command.name == "" or type(command.run) ~= "function"
  then
    OtherLog.Error("A command needs a name and a function to run: AddCommand{ name = \"tools.rebuild\", run = function() end }")
    return 0
  end
  if command.enabled ~= nil and type(command.enabled) ~= "function"
  then
    OtherLog.Error(string.format("The command '%s' was not added: what says whether it is enabled is not a function.", command.name))
    return 0
  end
  return native.add_command(command.name, tostring(command.label or command.name), tostring(command.keys or ""), tostring(command.menu or ""), command.run, command.enabled)
end
function _Editor:RemoveCommand(command) return type(command) == "number" and native.remove_command(command) end
--- something the project's own code makes in a folder: an item where new things are made
--- in the Asset Browser. AddAssetCreator{ menu = "Data/Loot Table", ending = ".toml",
--- order = 0, make = function(file) end }. only menu and make are needed. make is given
--- the whole file to write, and answers with nothing when it was written and otherwise
--- with why it was not. what comes back takes it out again, and is 0 when it was not added
function _Editor:AddAssetCreator(creator)
  if type(creator) ~= "table" or type(creator.menu) ~= "string" or creator.menu == "" or type(creator.make) ~= "function"
  then
    OtherLog.Error("Something to make needs a name and a function that makes it: AddAssetCreator{ menu = \"Data/Loot Table\", ending = \".toml\", make = function(file) end }")
    return 0
  end
  local make = creator.make
  return native.add_asset_creator(creator.menu, tostring(creator.ending or ""), math.floor(tonumber(creator.order) or 0), function(file)
    local why_not = make(file)
    if why_not == false
    then
      return "It was not made."
    end
    return type(why_not) == "string" and why_not or ""
  end)
end
function _Editor:RemoveAssetCreator(creator) return type(creator) == "number" and native.remove_asset_creator(creator) end
--- any command of the editor, by its name: "edit.undo". false when there is none of that
--- name, it is not enabled, or it failed
function _Editor:RunCommand(name) return type(name) == "string" and native.run_command(name) end
--- every command there is, as a list of Name, Label, Keys, Enabled and Outside (true for
--- one whose code is not C#'s)
function _Editor:Commands() return native.commands() end

--- what is selected, as a list of Id and Name, and the one the object editor shows (nil
--- for none)
function _Editor:Selection() return native.selection() end
function _Editor:ActiveObject() return native.active_object() end
function _Editor:Select(object) native.select(_object(object)) end
function _Editor:AddToSelection(object) native.add_to_selection(_object(object)) end
function _Editor:RemoveFromSelection(object) native.remove_from_selection(_object(object)) end
function _Editor:ClearSelection() native.clear_selection() end

function _Editor:Play() native.playback(0) end
function _Editor:Pause() native.playback(1) end
function _Editor:Stop() native.playback(2) end
--- "stopped", "playing" or "paused"
function _Editor:PlaybackState() return native.playback_state() end

function _Editor:Undo() native.undo() end
function _Editor:Redo() native.redo() end
function _Editor:CanUndo() return native.can_undo() end
function _Editor:CanRedo() return native.can_redo() end
--- what the next undo would undo, as the Edit menu would name it. "" for nothing
function _Editor:UndoName() return native.undo_name() end
--- false when the scene could not be written
function _Editor:SaveScene() return native.save_scene() end
function _Editor:HasUnsavedChanges() return native.has_unsaved() end

_Meta._editor = _Editor
)lua";

    sol::object object_table(sol::state_view lua, const scene* edited, natural_t id) {
      const scene_object* object = edited != nullptr && id != 0 ? edited->find_object(id) : nullptr;
      if (object == nullptr) {
        return sol::make_object(lua, sol::lua_nil);
      }
      sol::table entry = lua.create_table();
      entry["Id"] = lua_id(id);
      entry["Name"] = object->name;
      return entry;
    }

  }  // namespace

  void bind_editor_lua(project_lua& made, editor_services& services) {
    PROFILE_SECTION("bind_editor_lua");
    sol::state& lua_state = made.state();
    sol::table native = lua_state["__other_native"];
    sol::table editor_table = lua_state.create_table();

    /// the selection, the edits and play and stop are asked the way the editor's C# asks
    ///  them, so the two cannot come to answer differently
    editor_table.set_function("selection", [&services](sol::this_state lua) {
      sol::state_view view{ lua };
      sol::table list = view.create_table();
      const scene* edited = services.current_selection.scene_ptr;
      size_t count = 0;
      for (const natural_t object_id : services.current_selection.objects) {
        sol::object entry = object_table(view, edited, object_id);
        if (entry.get_type() != sol::type::lua_nil) {
          list[++count] = entry;
        }
      }
      return list;
    });
    editor_table.set_function("active_object", [&services](sol::this_state lua) {
      return object_table(sol::state_view{ lua }, services.current_selection.scene_ptr, bindings::native_editor_selection_active());
    });
    editor_table.set_function("object_id", [&services](const std::string& name) -> int64_t {
      const scene* edited = services.current_selection.scene_ptr;
      const scene_object* object = edited != nullptr ? edited->find_object(std::string_view{ name }) : nullptr;
      return object != nullptr ? lua_id(object->id) : 0;
    });
    editor_table.set_function("select", [](natural_t object_id) { bindings::native_editor_selection_set(object_id); });
    editor_table.set_function("add_to_selection", [](natural_t object_id) { bindings::native_editor_selection_add(object_id); });
    editor_table.set_function("remove_from_selection", [](natural_t object_id) { bindings::native_editor_selection_remove(object_id); });
    editor_table.set_function("clear_selection", []() { bindings::native_editor_selection_clear(); });

    editor_table.set_function("playback", [](int32_t command) { bindings::native_editor_playback_command(command); });
    editor_table.set_function("playback_state", []() -> std::string {
      constexpr std::string_view states[] = { "stopped", "playing", "paused" };
      const int32_t state = bindings::native_editor_playback_state();
      return std::string{ state >= 0 && state < 3 ? states[state] : states[0] };
    });

    editor_table.set_function("undo", []() { bindings::native_editor_edits_undo(); });
    editor_table.set_function("redo", []() { bindings::native_editor_edits_redo(); });
    editor_table.set_function("can_undo", []() -> bool { return bindings::native_editor_edits_can_undo(); });
    editor_table.set_function("can_redo", []() -> bool { return bindings::native_editor_edits_can_redo(); });
    editor_table.set_function("undo_name", [&services]() -> std::string { return std::string{ services.editing_history.undo_name() }; });
    editor_table.set_function("save_scene", []() -> bool { return bindings::native_editor_scene_save(); });
    editor_table.set_function("has_unsaved", []() -> bool { return bindings::native_editor_edits_has_unsaved(); });

    /// a command of the state's own: in the editor's list while the state is there
    editor_table.set_function("add_command", [&made, &services](const std::string& name, const std::string& label, const std::string& keys, const std::string& menu, sol::protected_function run, sol::optional<sol::protected_function> enabled) -> natural_t {
      const natural_t run_kept = made.keep(std::move(run));
      const natural_t enabled_kept = enabled.has_value() ? made.keep(std::move(*enabled)) : 0;
      outside_command command = {
        .name = name,
        .label = label,
        .keys = keys,
        .menu = menu,
        .run = [&made, run_kept]() { made.call(run_kept); },
      };
      if (enabled_kept != 0) {
        /// one that fails is let go by the state, and the command is then never enabled
        command.enabled = [&made, enabled_kept]() -> bool {
          return made.ask(enabled_kept).value_or(false);
        };
      }

      const natural_t id = services.commands.add(std::move(command));
      /// refused by the list, which has said why. with no list yet it waits for one
      if (id == 0 || (services.commands.has_list() && !services.commands.in_list(id))) {
        services.commands.remove(id);
        made.drop(run_kept);
        made.drop(enabled_kept);
        return 0;
      }
      return made.own([&made, &services, id, run_kept, enabled_kept]() {
        services.commands.remove(id);
        made.drop(run_kept);
        made.drop(enabled_kept);
      });
    });
    editor_table.set_function("remove_command", [&made](natural_t owned_command) -> bool { return made.take_back(owned_command); });

    /// something the state's own code makes in a folder: where new things are made while
    ///  the state is there
    editor_table.set_function("add_asset_creator", [&made, &services](const std::string& menu, const std::string& ending, int32_t order, sol::protected_function make) -> natural_t {
      const natural_t make_kept = made.keep(std::move(make));
      const natural_t id = services.asset_creators.add({
        .menu = menu,
        .ending = ending,
        .order = order,
        .make = [&made, make_kept](const std::string& file) -> std::string {
          /// one that fails has said why in the log
          return made.ask_text(make_kept, file).value_or("It could not be made: see the log.");
        },
      });
      if (id == 0) {
        made.drop(make_kept);
        return 0;
      }
      return made.own([&made, &services, id, make_kept]() {
        services.asset_creators.remove(id);
        made.drop(make_kept);
      });
    });
    editor_table.set_function("remove_asset_creator", [&made](natural_t owned_creator) -> bool { return made.take_back(owned_creator); });
    editor_table.set_function("run_command", [&services](const std::string& name) -> bool { return services.commands.run(name); });
    editor_table.set_function("commands", [&services](sol::this_state lua) {
      sol::state_view view{ lua };
      sol::table list = view.create_table();
      size_t count = 0;
      for (const listed_command& command : services.commands.list()) {
        sol::table entry = view.create_table();
        entry["Name"] = command.name;
        entry["Label"] = command.label;
        entry["Keys"] = command.keys;
        entry["Enabled"] = command.enabled;
        entry["Outside"] = command.outside;
        list[++count] = entry;
      }
      return list;
    });
    native["__editor"] = editor_table;

    sol::protected_function_result ran = lua_state.safe_script(kEditorLua, sol::script_pass_on_error);
    if (!ran.valid()) {
      sol::error problem = ran;
      CORE_LOG_ERROR("[EDITOR] Other:Editor() could not be made for the project's Lua: {}", problem.what());
    }
  }

}  // namespace other
