/**
 * \file scripting/lua_bindings/lua_value_types.hpp
 * what makes a small value cheap for Lua to hold: a script makes them by the thousand a frame
 **/
#ifndef OTHERLIB_SCRIPTING_LUA_BINDINGS_LUA_VALUE_TYPES_HPP
#define OTHERLIB_SCRIPTING_LUA_BINDINGS_LUA_VALUE_TYPES_HPP

#include <string>
#include <type_traits>

#include <sol/sol.hpp>

namespace other {

  /// sol gives every value of a type a finalizer. Lua keeps a value that has one for a
  ///  collection longer and calls into C for each: a destructor that does nothing needs none.
  ///  called after the type is bound; a value made from then on has none
  template <typename T>
    requires std::is_trivially_destructible_v<T>
  void without_finalizer(sol::state& lua_state) {
    lua_State* lua = lua_state.lua_state();
    for (const std::string* name : { &sol::usertype_traits<T>::metatable(), &sol::usertype_traits<const T>::metatable() }) {
      if (luaL_getmetatable(lua, name->c_str()) == LUA_TTABLE) {
        lua_pushstring(lua, "__gc");
        lua_pushnil(lua);
        lua_rawset(lua, -3);
      }
      lua_pop(lua, 1);
    }
  }

  /// true when the function was written with a colon: the type's table comes first
  inline bool called_with_colon(lua_State* lua) {
    return lua_istable(lua, 1);
  }

}  // namespace other

#endif  // OTHERLIB_SCRIPTING_LUA_BINDINGS_LUA_VALUE_TYPES_HPP
