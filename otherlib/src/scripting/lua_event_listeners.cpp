/**
 * \file scripting/lua_event_listeners.cpp
 **/
#include "scripting/lua_event_listeners.hpp"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "core/logger.hpp"
#include "core/named_values.hpp"
#include "core/profiler.hpp"
#include "thread/thread_safety.hpp"

#include "scripting/lua_environment_info.hpp"

namespace other {
  namespace {

    /// one of a list's values as Lua has it. an object and an asset are their ids
    sol::object lua_named(lua_State* lua_state, const named_value& one) {
      switch (one.kind) {
        case value_type::OEBOOL: return sol::make_object(lua_state, one.integer != 0);
        case value_type::INT64: return sol::make_object(lua_state, one.integer);
        case value_type::DOUBLE: return sol::make_object(lua_state, one.decimal);
        case value_type::STRING: return sol::make_object(lua_state, one.text);
        case value_type::VEC2: return sol::make_object(lua_state, glm::vec2{ one.parts[0], one.parts[1] });
        case value_type::VEC3: return sol::make_object(lua_state, glm::vec3{ one.parts[0], one.parts[1], one.parts[2] });
        case value_type::VEC4: return sol::make_object(lua_state, glm::vec4{ one.parts[0], one.parts[1], one.parts[2], one.parts[3] });
        case value_type::QUATERNION: return sol::make_object(lua_state, glm::quat{ one.parts[3], one.parts[0], one.parts[1], one.parts[2] });
        case value_type::ENTITY:
        case value_type::ASSET: return sol::make_object(lua_state, lua_id(static_cast<natural_t>(one.integer)));
        default: return sol::make_object(lua_state, sol::lua_nil);
      }
    }

    /// a number Lua holds as a whole one, or as a float with nothing after the point. asked
    ///  of Lua itself: sol answers for any number where its numeric checks are off (Release)
    opt<int64_t> whole_number(const sol::object& given) {
      if (given.get_type() != sol::type::number) {
        return std::nullopt;
      }
      lua_State* lua_state = given.lua_state();
      given.push(lua_state);
      int whole = 0;
      const lua_Integer number = lua_tointegerx(lua_state, -1, &whole);
      lua_pop(lua_state, 1);
      if (whole == 0) {
        return std::nullopt;
      }
      return static_cast<int64_t>(number);
    }

    /// the object a table is, when it is the table Lua holds an object as
    opt<natural_t> object_held(const sol::object& given) {
      if (given.get_type() != sol::type::table) {
        return std::nullopt;
      }
      const opt<int64_t> id = whole_number(given.as<sol::table>().raw_get<sol::object>("native_id"));
      if (!id.has_value()) {
        return std::nullopt;
      }
      return static_cast<natural_t>(*id);
    }

    /// what one value of a table Lua raises an event with is, under its name. false for
    ///  what a list has no kind for
    bool put_named(named_values& into, const std::string_view name, const sol::object& given) {
      switch (given.get_type()) {
        case sol::type::boolean: into.boolean(name, given.as<bool>()); return true;

        case sol::type::number:
          if (const opt<int64_t> whole = whole_number(given); whole.has_value()) {
            into.integer(name, *whole);
          } else {
            into.decimal(name, given.as<double>());
          }
          return true;

        case sol::type::string: into.text(name, given.as<std::string>()); return true;

        case sol::type::userdata:
          if (given.is<glm::vec2>()) {
            into.vec2(name, given.as<glm::vec2>());
          } else if (given.is<glm::vec3>()) {
            into.vec3(name, given.as<glm::vec3>());
          } else if (given.is<glm::vec4>()) {
            into.vec4(name, given.as<glm::vec4>());
          } else if (given.is<glm::quat>()) {
            into.quat(name, given.as<glm::quat>());
          } else {
            return false;
          }
          return true;

        case sol::type::table: {
          const opt<natural_t> object = object_held(given);
          if (object.has_value()) {
            into.object(name, *object);
          }
          return object.has_value();
        }

        default: return false;
      }
    }

    /// an integer is a Lua integer, a float a Lua number, a text a string, a vector the Lua
    ///  vector of its size, a quaternion Lua's, and a list of named values a table of them
    ///  by their names. a kind Lua has nothing for is nil, which still reaches the listener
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
        case value_type::QUATERNION: return sol::make_object(lua_state, static_cast<const glm::quat&>(data));

        case value_type::NAMED_VALUES: {
          const named_values& values = data;
          sol::table made = sol::state_view{ lua_state }.create_table();
          for (const named_value& one : values.all()) {
            made[one.name] = lua_named(lua_state, one);
          }
          return made;
        }

        default: return sol::make_object(lua_state, sol::lua_nil);
      }
    }

  }  // namespace

  sol::object lua_value_of(lua_State* lua_state, const value& data) {
    return lua_value(lua_state, data);
  }

  value lua_event_value(const std::string_view event_name, const sol::object& data) {
    switch (data.get_type()) {
      case sol::type::none:
      case sol::type::lua_nil: return {};
      case sol::type::boolean: return value{ data.as<bool>() };
      /// a whole number stays one: a listener that takes a float is given it as a float
      case sol::type::number: {
        const opt<int64_t> whole = whole_number(data);
        return whole.has_value() ? value{ *whole } : value{ data.as<double>() };
      }

      case sol::type::string: return value{ data.as<std::string>() };

      case sol::type::userdata:
        if (data.is<glm::vec2>()) {
          return value{ data.as<glm::vec2>() };
        }
        if (data.is<glm::vec3>()) {
          return value{ data.as<glm::vec3>() };
        }
        if (data.is<glm::vec4>()) {
          return value{ data.as<glm::vec4>() };
        }
        if (data.is<glm::quat>()) {
          return value{ data.as<glm::quat>() };
        }
        break;

      case sol::type::table: {
        /// an object alone goes as its id, as it does from the other languages
        if (const opt<natural_t> object = object_held(data); object.has_value()) {
          return value{ static_cast<uint64_t>(*object) };
        }
        named_values values;
        for (const auto& [key, given] : data.as<sol::table>()) {
          if (key.get_type() != sol::type::string) {
            CORE_LOG_WARN("[Lua] The event '{}' was raised with a table that has a value under no name: it was left out.", event_name);
            continue;
          }
          const std::string name = key.as<std::string>();
          if (!put_named(values, name, given)) {
            CORE_LOG_WARN("[Lua] The event '{}' was raised with '{}' as something an event does not carry: it was left out. A named value is a yes or no, a number, a text, a vector, a quaternion or an object.", event_name, name);
          }
        }
        return value{ values };
      }

      default: break;
    }
    CORE_LOG_WARN("[Lua] The event '{}' was raised with something an event does not carry, and is raised with nothing.", event_name);
    return {};
  }

  bool lua_event_listeners::trigger(const std::string_view event_name, const sol::object& data) {
    if (events == nullptr) {
      CORE_LOG_ERROR("[Lua] The event '{}' was not raised: there are no events here.", event_name);
      return false;
    }
    if (event_name.empty()) {
      CORE_LOG_ERROR("[Lua] An event is raised by its name.");
      return false;
    }
    /// an event nobody has listened to has nobody to carry the value to
    if (events->has_event(event_name)) {
      events->trigger_event(event_name, lua_event_value(event_name, data));
    }
    return true;
  }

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
    events_table.set_function("trigger", [&listeners](const std::string& event_name, sol::object data) -> bool {
      return listeners.trigger(event_name, data);
    });
    native["__events"] = events_table;
  }

}  // namespace other
