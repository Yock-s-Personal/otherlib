/**
 * \file scripting/lua_bindings/bind_script_maths_lua.hpp
 **/
#ifndef OTHERLIB_SCRIPTING_LUA_BINDINGS_BIND_SCRIPT_MATHS_LUA_HPP
#define OTHERLIB_SCRIPTING_LUA_BINDINGS_BIND_SCRIPT_MATHS_LUA_HPP

#include <sol/sol.hpp>

namespace other {

  /// the maths a C# script has beside its vectors, by the same names: Ray, Plane and
  ///  Bounds over the engine's own, what Mat4 does, Random, Color and Mathf. after the
  ///  vectors and the matrices are bound
  void bind_script_maths(sol::state& lua_state);

}  // namespace other

#endif  // OTHERLIB_SCRIPTING_LUA_BINDINGS_BIND_SCRIPT_MATHS_LUA_HPP
