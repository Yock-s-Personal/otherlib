/**
 * \file scripting/bindings.hpp
 **/
#ifndef OTHERLIB_SCRIPTING_BINDINGS_HPP
#define OTHERLIB_SCRIPTING_BINDINGS_HPP

#include "dotnet/dotnet_host.hpp"
#include "lua/lua_host.hpp"
#include "lua/sol_bridge.hpp"

namespace other {

  class driver;
  class dotnet_object;

  void bind_otherlib_dotnet_functions(dotnet_host& dn_host);
  /// console_host: whether this is the state the console asks for its commands. a state
  ///  that is not hands its commands to the one that is
  void bind_otherlib_lua_functions(lua_host& lua_host, bool console_host = true);

  /// what every script language reaches a component's fields by: each component the engine
  ///  has, described once. it needs no script host and no driver; one already described stays
  void describe_native_components();

  void do_script_interface_bindings(driver* drv);
  void do_script_interface_unbinding();

}  // namespace other

#endif  // OTHERLIB_SCRIPTING_BINDINGS_HPP
