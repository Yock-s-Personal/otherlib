/**
 * \file scripting/lua_environment_info.hpp
 * what Lua is told when it asks what the project, the scene and the windows are: plain
 * copies, written as Lua tables
 **/
#ifndef OTHERLIB_SCRIPTING_LUA_ENVIRONMENT_INFO_HPP
#define OTHERLIB_SCRIPTING_LUA_ENVIRONMENT_INFO_HPP

#include <span>
#include <string>

#include <sol/sol.hpp>

#include "core/defines.hpp"
#include "data-structures/std_container.hpp"

namespace other {

  struct lua_scene_info {
    /// what the project calls it
    std::string name;
    /// what the scene calls itself, which is what its id is made from
    std::string scene_name;
    std::string path;
    natural_t id = 0;
    bool loaded = false;
    bool active = false;
    bool starting = false;
  };

  struct lua_project_info {
    bool loaded = false;
    std::string name;
    std::string file;
    std::string folder;
    std::string starting_scene;
    ostd::vector<lua_scene_info> scenes;
    ostd::vector<std::string> lua_files;
  };

  struct lua_active_scene_info {
    natural_t id = 0;
    std::string name;
    bool playing = false;
  };

  struct lua_window_info {
    std::string name;
    bool open = false;
  };

  /// an id as Lua holds one: every bit of it. above the largest integer Lua has it reads
  ///  as a negative one, and is the same id when Lua hands it back; as a decimal it would
  ///  be another id
  constexpr int64_t lua_id(natural_t id) {
    return static_cast<int64_t>(id);
  }

  /// Loaded, Name, File, Folder, StartingScene, Scenes (a list of Name, SceneName, Path,
  ///  Id, Loaded, Active, Starting) and LuaFiles (a list of paths)
  sol::table lua_table_of(sol::state_view lua, const lua_project_info& info);
  /// Id, Name and Playing, or nil when no scene is the active one
  sol::object lua_table_of(sol::state_view lua, const opt<lua_active_scene_info>& info);
  /// a list of Name and Open
  sol::table lua_table_of(sol::state_view lua, std::span<const lua_window_info> windows);

}  // namespace other

#endif  // OTHERLIB_SCRIPTING_LUA_ENVIRONMENT_INFO_HPP
