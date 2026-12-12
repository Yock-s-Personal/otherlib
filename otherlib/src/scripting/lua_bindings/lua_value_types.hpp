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

  /// where a state keeps the metatable sol gives a value of T: found by this address and
  ///  not by the type's name, which sol looks up several times to say what a value is.
  ///  not a constant: the linker may give two constants that are alike one address
  template <typename T>
  inline char value_metatable_key = 0;

  /// the T a value of Lua's holds, when it is one sol made by value. null for anything
  ///  else, a T held by pointer too: the caller asks sol about those
  template <typename T>
  const T* held_value(lua_State* lua, const int index) {
    if (lua_type(lua, index) != LUA_TUSERDATA || lua_getmetatable(lua, index) == 0) {
      return nullptr;
    }
    lua_rawgetp(lua, LUA_REGISTRYINDEX, &value_metatable_key<T>);
    const bool is_one = lua_rawequal(lua, -1, -2) != 0;
    lua_pop(lua, 2);
    if (!is_one) {
      return nullptr;
    }
    /// as sol lays a value out: a pointer to it, then the value
    return *static_cast<const T**>(sol::detail::align_usertype_pointer(lua_touserdata(lua, index)));
  }

  /// sol gives every value of a type a finalizer. Lua keeps a value that has one for a
  ///  collection longer and calls into C for each: a destructor that does nothing needs none.
  ///  called after the type is bound; a value made from then on has none. the type's
  ///  metatable is kept for held_value here too
  template <typename T>
    requires std::is_trivially_destructible_v<T>
  void without_finalizer(sol::state& lua_state) {
    lua_State* lua = lua_state.lua_state();
    if (luaL_getmetatable(lua, sol::usertype_traits<T>::metatable().c_str()) == LUA_TTABLE) {
      lua_rawsetp(lua, LUA_REGISTRYINDEX, &value_metatable_key<T>);
    } else {
      lua_pop(lua, 1);
    }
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
