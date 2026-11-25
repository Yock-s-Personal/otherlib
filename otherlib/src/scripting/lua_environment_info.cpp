/**
 * \file scripting/lua_environment_info.cpp
 **/
#include "scripting/lua_environment_info.hpp"

namespace other {

  sol::table lua_table_of(sol::state_view lua, const lua_project_info& info) {
    sol::table scenes = lua.create_table();
    for (size_t i = 0; i < info.scenes.size(); ++i) {
      const lua_scene_info& scene = info.scenes[i];
      sol::table entry = lua.create_table();
      entry["Name"] = scene.name;
      entry["SceneName"] = scene.scene_name;
      entry["Path"] = scene.path;
      entry["Id"] = lua_id(scene.id);
      entry["Loaded"] = scene.loaded;
      entry["Active"] = scene.active;
      entry["Starting"] = scene.starting;
      scenes[i + 1] = entry;
    }

    sol::table lua_files = lua.create_table();
    for (size_t i = 0; i < info.lua_files.size(); ++i) {
      lua_files[i + 1] = info.lua_files[i];
    }

    sol::table project = lua.create_table();
    project["Loaded"] = info.loaded;
    project["Name"] = info.name;
    project["File"] = info.file;
    project["Folder"] = info.folder;
    project["StartingScene"] = info.starting_scene;
    project["Scenes"] = scenes;
    project["LuaFiles"] = lua_files;
    return project;
  }

  sol::object lua_table_of(sol::state_view lua, const opt<lua_active_scene_info>& info) {
    if (!info.has_value()) {
      return sol::make_object(lua, sol::lua_nil);
    }

    sol::table scene = lua.create_table();
    scene["Id"] = lua_id(info->id);
    scene["Name"] = info->name;
    scene["Playing"] = info->playing;
    return scene;
  }

  sol::table lua_table_of(sol::state_view lua, std::span<const lua_window_info> windows) {
    sol::table list = lua.create_table();
    for (size_t i = 0; i < windows.size(); ++i) {
      sol::table entry = lua.create_table();
      entry["Name"] = windows[i].name;
      entry["Open"] = windows[i].open;
      list[i + 1] = entry;
    }
    return list;
  }

}  // namespace other
