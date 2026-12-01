/**
 * \file scripting/lua_event_listeners.cpp
 **/
#include "scripting/lua_event_listeners.hpp"

#include <glm/glm.hpp>

#include "core/logger.hpp"
#include "core/profiler.hpp"
#include "thread/thread_safety.hpp"

#include "scripting/lua_environment_info.hpp"

namespace other {
  namespace {

    /// an integer is a Lua integer, a float a Lua number, a text a string, a vector the Lua
    ///  vector of its size. a kind Lua has nothing for is nil, which still reaches the listener
    sol::object lua_value(lua_State* lua_state, const value& data) {
      if (data.is_empty()) {
        return sol::make_object(lua_state, sol::lua_nil);
      }

      switch (data.type()) {
        case value_type::OEBOOL: return sol::make_object(lua_state, static_cast<const bool&>(data));
        case value_type::INT8: return sol::make_object(lua_state, static_cast<int64_t>(static_cast<const int8_t&>(data)));
        case value_type::INT16: return sol::make_object(lua_state, static_cast<int64_t>(static_cast<const int16_t&>(data)));
        case value_type::INT32: return sol::make_object(lua_state, static_cast<int64_t>(static_cast<const int32_t&>(data)));
        case value_type::INT64: return sol::make_object(lua_state, static_cast<const int64_t&>(data));
        case value_type::UINT8: return sol::make_object(lua_state, static_cast<uint64_t>(static_cast<const uint8_t&>(data)));
        case value_type::UINT16: return sol::make_object(lua_state, static_cast<uint64_t>(static_cast<const uint16_t&>(data)));
        case value_type::UINT32: return sol::make_object(lua_state, static_cast<uint64_t>(static_cast<const uint32_t&>(data)));
        case value_type::UINT64: return sol::make_object(lua_state, lua_id(static_cast<const uint64_t&>(data)));
        case value_type::FLOAT: return sol::make_object(lua_state, static_cast<double>(static_cast<const float&>(data)));
        case value_type::DOUBLE: return sol::make_object(lua_state, static_cast<const double&>(data));
        case value_type::STRING: return sol::make_object(lua_state, data.as_string());
        case value_type::VEC2: return sol::make_object(lua_state, static_cast<const glm::vec2&>(data));
        case value_type::VEC3: return sol::make_object(lua_state, static_cast<const glm::vec3&>(data));
        case value_type::VEC4: return sol::make_object(lua_state, static_cast<const glm::vec4&>(data));
        default: return sol::make_object(lua_state, sol::lua_nil);
      }
    }

  }  // namespace

  lua_event_listeners::~lua_event_listeners() {
    clear();
  }

  void lua_event_listeners::attach(event_system* listened_on) {
    clear();
    events = listened_on;
  }

  natural_t lua_event_listeners::listen(const std::string_view event_name, sol::protected_function handler) {
    if (events == nullptr) {
      CORE_LOG_ERROR("[Lua] The event '{}' is not listened to: there are no events to listen on here.", event_name);
      return 0;
    }
    if (event_name.empty() || !handler.valid()) {
      CORE_LOG_ERROR("[Lua] Listening to an event needs the event's name and a function to call.");
      return 0;
    }

    const natural_t event_id = events->register_event(event_name);
    const natural_t id = ++last_listener;
    const event_system::listener_id on_event = events->add_listener(event_id, [this, id](const value& data) { raised(id, data); });
    if (on_event == 0) {
      CORE_LOG_ERROR("[Lua] The event '{}' could not be listened to.", event_name);
      return 0;
    }

    listeners.emplace(id, listener{ .event_name = std::string{ event_name }, .event_id = event_id, .on_event = on_event, .handler = std::move(handler) });
    return id;
  }

  bool lua_event_listeners::stop(natural_t listener_id) {
    const auto found = listeners.find(listener_id);
    if (found == listeners.end()) {
      return false;
    }
    events->remove_listener(found->second.event_id, found->second.on_event);
    listeners.erase(found);
    return true;
  }

  void lua_event_listeners::clear() {
    for (const auto& [id, entry] : listeners) {
      events->remove_listener(entry.event_id, entry.on_event);
    }
    listeners.clear();

    std::scoped_lock lock(queue_mutex);
    queue.clear();
  }

  /// a Lua state is called from the main thread only. an event raised on another is kept,
  ///  with a copy of its data, until the main thread asks for what is waiting
  void lua_event_listeners::raised(natural_t listener_id, const value& data) {
    if (is_on_main_thread()) {
      deliver(listener_id, data);
      return;
    }
    std::scoped_lock lock(queue_mutex);
    queue.push_back({ .listener = listener_id, .data = data });
  }

  void lua_event_listeners::deliver_queued() {
    ostd::vector<queued_event> waiting;
    {
      std::scoped_lock lock(queue_mutex);
      waiting.swap(queue);
    }
    for (const queued_event& event : waiting) {
      deliver(event.listener, event.data);
    }
  }

  void lua_event_listeners::deliver(natural_t listener_id, const value& data) {
    PROFILE_SECTION("lua_event_listeners::deliver");
    const auto found = listeners.find(listener_id);
    /// stopped while it waited
    if (found == listeners.end()) {
      return;
    }

    /// copies: the function may stop its own listening
    sol::protected_function handler = found->second.handler;
    const std::string event_name = found->second.event_name;
    ++deliveries;
    {
      sol::protected_function_result result = handler(lua_value(handler.lua_state(), data));
      if (!result.valid()) {
        sol::error problem = result;
        CORE_LOG_ERROR("[Lua] A listener of the event '{}' failed: {}", event_name, problem.what());
      }
    }
    --deliveries;
  }

  void bind_lua_event_functions(sol::state& lua_state, lua_event_listeners& listeners) {
    sol::table native = lua_state["__other_native"];
    sol::table events_table = lua_state.create_table();
    events_table.set_function("listen", [&listeners](const std::string& event_name, sol::protected_function handler) -> natural_t {
      return listeners.listen(event_name, std::move(handler));
    });
    events_table.set_function("stop", [&listeners](natural_t listener) -> bool {
      return listeners.stop(listener);
    });
    native["__events"] = events_table;
  }

}  // namespace other
