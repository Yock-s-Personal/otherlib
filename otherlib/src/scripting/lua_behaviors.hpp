/**
 * \file scripting/lua_behaviors.hpp
 * the engine's runtime for behaviours written in Lua. a behaviour's own code is in the
 * project's Lua state (other-lua-interop/behavior_interface.lua); what is here hands the
 * engine the table of functions it reaches a behaviour through, and turns a behaviour's
 * fields into the stream every other behaviour's are saved, shown and edited as
 **/
#ifndef OTHERLIB_SCRIPTING_LUA_BEHAVIORS_HPP
#define OTHERLIB_SCRIPTING_LUA_BEHAVIORS_HPP

#include <string_view>

#include "core/defines.hpp"
#include "data-structures/std_container.hpp"

namespace other {

  class project_lua;

  namespace lua_behaviors {

    /// what a state's behaviours ask of the engine, bound as the state is made. the state
    ///  takes its behaviours with it when it goes: each keeps what its fields held
    void bind(project_lua& lua);
    /// the state's files have run: it is the one Lua's behaviours run in from now, and
    ///  every behaviour that waits for one is made
    void opened(project_lua& lua);

    /// another number each time the state Lua's behaviours run in comes or goes: what is
    ///  kept about a Lua behaviour is as old as the number it was kept under
    natural_t stamp();
    /// the Lua behaviours the project has, in the order their files ran
    ostd::vector<std::string> names();
    /// what was said of a behaviour's fields as its file was read, a line each. none for
    ///  a name no behaviour has
    ostd::vector<std::string> warnings(const std::string_view name);

  }  // namespace lua_behaviors
}  // namespace other

#endif  // OTHERLIB_SCRIPTING_LUA_BEHAVIORS_HPP
