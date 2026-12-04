/**
 * \file scripting/lua_device_bindings.hpp
 * the device tables as Lua's API, and a component's fields by their names. both are
 * read off a description, so a row or a field added there is in Lua with nothing written
 **/
#ifndef OTHERLIB_SCRIPTING_LUA_DEVICE_BINDINGS_HPP
#define OTHERLIB_SCRIPTING_LUA_DEVICE_BINDINGS_HPP

#include <string>
#include <string_view>

#include <sol/sol.hpp>

namespace other {

  class driver;
  class command_bus;

  /// what a row is called in Lua: 'find_object' is FindObject
  std::string lua_row_name(std::string_view row_name);
  /// the table of Other a device's rows are in: 'scene' is Other:Scene(), 'event' is
  ///  Other:Events(). a device Lua has no table for is given one, named as the device is
  std::string lua_device_table(std::string_view device_name);

  /// every row of every device of the bus as a function of its table, called with a
  ///  colon or a dot, and the devices' enums under Other.Enums. a function Lua's own files
  ///  have under a row's name stays, and the row is not put over it. bound again when
  ///  another driver starts: what was bound before held the last one
  void bind_command_devices_lua(sol::state& lua_state, const command_bus& bus, driver* host);

  /// the bus a driver's rows are bound from: its VM's, or the engine's own devices when
  ///  the driver has no VM
  const command_bus& lua_command_bus_of(driver& host);

  /// '__other_native.__components': get, has, add and remove, each given an object (the
  ///  table Lua holds for one, or its id) and a component's name; object, which gives the
  ///  table for an id; and the components' enums under Other.Enums. get gives a view of
  ///  the component where it is: reading a field of it reads the scene, giving one writes
  ///  it, and nothing is copied
  void bind_component_fields_lua(sol::state& lua_state, driver* host);

}  // namespace other

#endif  // OTHERLIB_SCRIPTING_LUA_DEVICE_BINDINGS_HPP
