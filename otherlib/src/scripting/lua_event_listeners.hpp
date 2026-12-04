/**
 * \file scripting/lua_event_listeners.hpp
 * the engine's events as one Lua state listens to them: each listener is a Lua function,
 * called on the main thread with the event's data as a Lua value
 **/
#ifndef OTHERLIB_SCRIPTING_LUA_EVENT_LISTENERS_HPP
#define OTHERLIB_SCRIPTING_LUA_EVENT_LISTENERS_HPP

#include <mutex>
#include <string_view>
#include <vector>

#include <sol/sol.hpp>

#include "core/defines.hpp"
#include "core/value.hpp"
#include "data-structures/std_container.hpp"
#include "event/event_system.hpp"

namespace other {

  class lua_event_listeners {
   public:
    lua_event_listeners() = default;
    ~lua_event_listeners();

    lua_event_listeners(const lua_event_listeners&) = delete;
    lua_event_listeners& operator=(const lua_event_listeners&) = delete;

    /// the events that are listened on. every listener is taken off first. null: nothing
    ///  can be listened to
    void attach(event_system* events);

    /// registers the event if nobody has. 0 when there is nothing to listen on
    natural_t listen(const std::string_view event_name, sol::protected_function handler);
    bool stop(natural_t listener);
    /// raises the event with what Lua gave: nothing, a yes or no, a number, a text, a
    ///  vector, a quaternion, or a table of such values by name. false when there is
    ///  nothing to raise it on
    bool trigger(const std::string_view event_name, const sol::object& data);
    /// every listener is taken off and its function let go: before the Lua state goes
    void clear();

    /// hands the listeners the events that were raised on other threads since the last call
    void deliver_queued();

    natural_t count() const { return listeners.size(); }
    /// a listener is being called now: its Lua state must not be closed under it
    bool delivering() const { return deliveries > 0; }

   private:
    struct listener {
      std::string event_name;
      natural_t event_id = 0;
      event_system::listener_id on_event = 0;
      sol::protected_function handler;
    };
    struct queued_event {
      natural_t listener = 0;
      value data;
    };

    event_system* events = nullptr;
    natural_t last_listener = 0;
    int32_t deliveries = 0;
    ostd::unordered_map<natural_t, listener> listeners;

    std::mutex queue_mutex;
    ostd::vector<queued_event> queue;

    void raised(natural_t listener_id, const value& data);
    void deliver(natural_t listener_id, const value& data);
  };

  /// what Lua gave as an event's data, as an event carries it. a table is a list of named
  ///  values, and what in it an event does not carry is left out and said
  value lua_event_value(const std::string_view event_name, const sol::object& data);
  /// a value as Lua holds one: what a listener is handed, for whoever else hands Lua one
  sol::object lua_value_of(lua_State* lua_state, const value& data);

  /// what a Lua state calls: __other_native.__events.listen, .stop and .trigger
  void bind_lua_event_functions(sol::state& lua_state, lua_event_listeners& listeners);

}  // namespace other

#endif  // OTHERLIB_SCRIPTING_LUA_EVENT_LISTENERS_HPP
