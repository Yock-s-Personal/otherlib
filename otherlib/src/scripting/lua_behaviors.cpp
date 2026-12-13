/**
 * \file scripting/lua_behaviors.cpp
 **/
#include "scripting/lua_behaviors.hpp"

#include <cmath>
#include <cstring>
#include <span>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "core/logger.hpp"
#include "core/profiler.hpp"

#include "script/behavior.hpp"
#include "script/behavior_fields.hpp"
#include "script/scripting_environment.hpp"

#include "object/script_component.hpp"
#include "scene/scene.hpp"

#include "project/project_lua.hpp"
#include "scripting/game_time.hpp"
#include "scripting/lua_environment_info.hpp"
#include "scripting/lua_event_listeners.hpp"
#include "scripting/other_abi.hpp"
#include "scripting/script_values.hpp"

namespace other {
  namespace lua_behaviors {

    namespace {

      /// the state Lua's behaviours run in, and the functions of its glue the engine calls.
      ///  let go before the state is: nothing of a state may be held once it is closed
      struct state_in_use {
        project_lua* lua = nullptr;
        sol::protected_function has;
        sol::protected_function create;
        sol::protected_function destroy;
        sol::protected_function attach;
        sol::protected_function detach;
        sol::protected_function set_enabled;
        sol::protected_function call;
        sol::protected_function failed;
        sol::protected_function message;
        sol::protected_function behavior;
        sol::protected_function described;
        sol::protected_function names;
        sol::protected_function warnings;
        /// Lua's own debug.traceback: what a callback that fails is said with
        sol::function traceback;
      };

      state_in_use& in_use() {
        static state_in_use state;
        return state;
      }

      natural_t states_seen = 0;

      /// Lua's handle to a behaviour is the number its glue knows it by
      int64_t id_of(void* instance) {
        return static_cast<int64_t>(reinterpret_cast<uintptr_t>(instance));
      }

      /// none when there is no state, or the glue itself failed, which is said
      template <typename... Args>
      opt<sol::protected_function_result> ask(sol::protected_function state_in_use::* function, Args&&... args) {
        state_in_use& state = in_use();
        if (state.lua == nullptr || !(state.*function).valid()) {
          return std::nullopt;
        }

        const project_lua::running_call running{ *state.lua };
        sol::protected_function_result result = (state.*function)(std::forward<Args>(args)...);
        if (!result.valid()) {
          const sol::error problem = result;
          CORE_LOG_ERROR("[PROJECT] Lua: a behavior could not be reached: {}", problem.what());
          return std::nullopt;
        }
        return result;
      }

      /// a callback of a behaviour, in the one protected call there is between the engine
      ///  and it: made here with Lua's traceback as its handler, and the glue calls the
      ///  behaviour straight. false when the callback failed, which the glue has then said
      template <typename... Args>
      bool call_callback(const int64_t id, const int32_t callback, Args&&... args) {
        state_in_use& state = in_use();
        /// a state that is gone has nothing to fail
        if (state.lua == nullptr || !state.call.valid()) {
          return true;
        }
        PROFILE_SECTION_VERBOSE("lua_behaviors::call_callback");

        lua_State* const lua = state.call.lua_state();
        const project_lua::running_call running{ *state.lua };
        const int top = lua_gettop(lua);
        const int handler = state.traceback.valid() ? top + 1 : 0;
        if (handler != 0) {
          state.traceback.push(lua);
        }
        state.call.push(lua);
        const int given = sol::stack::multi_push(lua, id, callback, std::forward<Args>(args)...);
        if (lua_pcall(lua, given, 0, handler) == LUA_OK) {
          lua_settop(lua, top);
          return true;
        }

        size_t length = 0;
        const char* const text = luaL_tolstring(lua, -1, &length);
        const std::string problem = text != nullptr ? std::string{ text, length } : std::string{};
        lua_settop(lua, top);
        (void)ask(&state_in_use::failed, id, callback, problem);
        return false;
      }

      scripting_environment* environment() {
        return subsystem<scripting_environment>::inert ? nullptr : subsystem<scripting_environment>::get();
      }

      /// the script object of a scene object. -1 when there is none
      integer_t script_object_of(natural_t object_id) {
        scene* in = abi::oe_scene_or_none();
        if (in == nullptr || environment() == nullptr || !in->has_object(object_id)) {
          return -1;
        }
        const script_component* script = in->try_get_component<script_component>(object_id);
        return script != nullptr ? script->script_object_id : -1;
      }

      constexpr std::string_view kKindNames[] = {
        "",
        "bool",
        "int",
        "",
        "",
        "",
        "float",
        "",
        "text",
        "enum",
        "asset",
        "vec2",
        "vec3",
        "vec4",
        "quat",
        "struct",
        "object",
        "list",
      };
      static_assert(std::size(kKindNames) == static_cast<size_t>(behavior_field_kind::NUM_KINDS), "a name, or none, for every kind of field");

      /// the kinds of asset a `fields` entry may ask for, in the order of the engine's own
      ///  numbers for them, which AssetKind in C# has too
      constexpr std::string_view kAssetKinds[] = {
        "texture",
        "model",
        "animation",
        "script-project",
        "script-assembly",
        "script-file",
        "script",
        "audio",
        "scene",
        "input-map",
        "render-pipeline",
        "declaration",
        "material",
        "font",
        "prefab",
      };

      behavior_field_kind kind_of(const sol::table& described) {
        const std::string named = described.get_or<std::string>("kind", "");
        for (size_t i = 0; i < std::size(kKindNames); ++i) {
          if (!named.empty() && kKindNames[i] == named) {
            return static_cast<behavior_field_kind>(i);
          }
        }
        return behavior_field_kind::NONE;
      }

      template <typename T>
      void put(ostd::vector<uint8_t>& into, const T& value) {
        const auto* bytes = reinterpret_cast<const uint8_t*>(&value);
        into.insert(into.end(), bytes, bytes + sizeof(T));
      }

      void put_text(ostd::vector<uint8_t>& into, const std::string_view text) {
        into.insert(into.end(), text.begin(), text.end());
      }

      template <typename V>
      void put_vector(ostd::vector<uint8_t>& into, const sol::object& held, int32_t length) {
        const V value = held.is<V>() ? held.as<V>() : V{};
        for (int32_t i = 0; i < length; ++i) {
          put<float>(into, value[i]);
        }
      }

      ostd::vector<uint8_t> stream_of(const sol::table& fields, const sol::object& held);

      /// a value's bytes as a field of its kind has them. what Lua holds that the kind is
      ///  not is written as that kind's nothing: 0, false, no text, no object
      ostd::vector<uint8_t> body_of(const sol::table& described, const sol::object& held) {
        ostd::vector<uint8_t> body = {};
        switch (kind_of(described)) {
          case behavior_field_kind::BOOL: put<uint8_t>(body, held.is<bool>() && held.as<bool>() ? 1 : 0); break;
          case behavior_field_kind::INT32: put<int32_t>(body, held.is<double>() ? static_cast<int32_t>(std::llround(held.as<double>())) : 0); break;
          case behavior_field_kind::FLOAT: put<float>(body, held.is<double>() ? static_cast<float>(held.as<double>()) : 0.f); break;
          case behavior_field_kind::TEXT:
          case behavior_field_kind::ASSET: {
            if (held.is<std::string>()) {
              put_text(body, held.as<std::string>());
            }
          } break;

          case behavior_field_kind::ENUM: {
            /// one that names no member is its first
            const sol::optional<sol::table> values = described.get<sol::optional<sol::table>>("values");
            const std::string first = values.has_value() ? values->get_or<std::string>(1, "") : std::string{};
            put_text(body, held.is<std::string>() ? held.as<std::string>() : first);
          } break;

          case behavior_field_kind::VEC2: put_vector<glm::vec2>(body, held, 2); break;
          case behavior_field_kind::VEC3: put_vector<glm::vec3>(body, held, 3); break;
          case behavior_field_kind::VEC4: put_vector<glm::vec4>(body, held, 4); break;
          case behavior_field_kind::QUAT: {
            const glm::quat turn = held.is<glm::quat>() ? held.as<glm::quat>() : glm::quat{ 1.f, 0.f, 0.f, 0.f };
            put<float>(body, turn.x);
            put<float>(body, turn.y);
            put<float>(body, turn.z);
            put<float>(body, turn.w);
          } break;

          case behavior_field_kind::OBJECT: {
            natural_t id = 0;
            if (held.is<sol::table>()) {
              const sol::object native_id = held.as<sol::table>().raw_get<sol::object>("native_id");
              id = native_id.is<int64_t>() ? static_cast<natural_t>(native_id.as<int64_t>()) : 0;
            }
            put<natural_t>(body, id);
          } break;

          case behavior_field_kind::STRUCT: {
            const sol::optional<sol::table> fields = described.get<sol::optional<sol::table>>("fields");
            if (fields.has_value()) {
              body = stream_of(*fields, held);
            }
          } break;

          case behavior_field_kind::LIST: {
            const sol::optional<sol::table> element = described.get<sol::optional<sol::table>>("element");
            const uint32_t count = element.has_value() && held.is<sol::table>() ? static_cast<uint32_t>(held.as<sol::table>().size()) : 0;
            put<uint32_t>(body, count);
            for (uint32_t i = 1; i <= count; ++i) {
              const ostd::vector<uint8_t> one = body_of(*element, held.as<sol::table>().get<sol::object>(i));
              put<uint8_t>(body, static_cast<uint8_t>(kind_of(*element)));
              put<uint32_t>(body, static_cast<uint32_t>(one.size()));
              body.insert(body.end(), one.begin(), one.end());
            }
          } break;

          default: break;
        }
        return body;
      }

      /// the fields of a table as a stream: a behaviour's, or a struct's own
      ostd::vector<uint8_t> stream_of(const sol::table& fields, const sol::object& held) {
        behavior_fields::writer stream = {};
        const size_t count = fields.size();
        for (size_t i = 1; i <= count; ++i) {
          const sol::table described = fields.get<sol::table>(i);
          const std::string name = described.get_or<std::string>("name", "");
          const sol::object value = held.is<sol::table>() ? held.as<sol::table>().get<sol::object>(name) : sol::make_object(fields.lua_state(), sol::lua_nil);
          const ostd::vector<uint8_t> body = body_of(described, value);
          stream.add(name, kind_of(described), body);
        }
        return stream.take();
      }

      ostd::vector<uint8_t> description_of(const sol::table& fields);

      /// what one field is, as the keys a description's reader knows
      ostd::vector<uint8_t> description_of_one(const sol::table& described) {
        behavior_fields::writer about = {};
        about.add_value("kind", behavior_field_kind::UINT32, static_cast<uint32_t>(kind_of(described)));
        for (const std::string_view text : { "label", "tooltip", "group" }) {
          if (const sol::optional<std::string> said = described.get<sol::optional<std::string>>(text); said.has_value() && !said->empty()) {
            about.add_text(text, behavior_field_kind::TEXT, *said);
          }
        }
        for (const std::string_view bound : { "min", "max" }) {
          if (const sol::optional<double> said = described.get<sol::optional<double>>(bound); said.has_value()) {
            about.add_value(bound, behavior_field_kind::FLOAT, static_cast<float>(*said));
          }
        }
        if (described.get_or("read_only", false)) {
          about.add_value("read-only", behavior_field_kind::BOOL, static_cast<uint8_t>(1));
        }

        if (const sol::optional<sol::table> values = described.get<sol::optional<sol::table>>("values"); values.has_value()) {
          std::string members;
          for (size_t i = 1; i <= values->size(); ++i) {
            members += std::format("{}{}", members.empty() ? "" : "\n", values->get_or<std::string>(i, ""));
          }
          about.add_text("members", behavior_field_kind::TEXT, members);
        }
        if (const sol::optional<std::string> asset_kind = described.get<sol::optional<std::string>>("asset_kind"); asset_kind.has_value()) {
          for (size_t i = 0; i < std::size(kAssetKinds); ++i) {
            if (kAssetKinds[i] == *asset_kind) {
              about.add_value("asset-kind", behavior_field_kind::UINT32, static_cast<uint32_t>(i));
            }
          }
        }
        if (const sol::optional<sol::table> fields = described.get<sol::optional<sol::table>>("fields"); fields.has_value()) {
          about.add("fields", behavior_field_kind::STRUCT, description_of(*fields));
        }
        if (const sol::optional<sol::table> element = described.get<sol::optional<sol::table>>("element"); element.has_value()) {
          behavior_fields::writer one = {};
          one.add("element", behavior_field_kind::STRUCT, description_of_one(*element));
          about.add("element", behavior_field_kind::STRUCT, one.take());
        }
        return about.take();
      }

      ostd::vector<uint8_t> description_of(const sol::table& fields) {
        behavior_fields::writer stream = {};
        const size_t count = fields.size();
        for (size_t i = 1; i <= count; ++i) {
          const sol::table described = fields.get<sol::table>(i);
          stream.add(described.get_or<std::string>("name", ""), behavior_field_kind::STRUCT, description_of_one(described));
        }
        return stream.take();
      }

      /// a number of any kind a stream has one as. a scene's text holds every number as a
      ///  whole one or a double, whatever the field is
      opt<double> number_in(const behavior_fields::field& stored) {
        switch (stored.kind) {
          case behavior_field_kind::INT32: {
            int32_t number = 0;
            return stored.value(number) ? opt<double>{ number } : std::nullopt;
          }
          case behavior_field_kind::UINT32: {
            uint32_t number = 0;
            return stored.value(number) ? opt<double>{ number } : std::nullopt;
          }
          case behavior_field_kind::INT64: {
            int64_t number = 0;
            return stored.value(number) ? opt<double>{ static_cast<double>(number) } : std::nullopt;
          }
          case behavior_field_kind::UINT64: {
            uint64_t number = 0;
            return stored.value(number) ? opt<double>{ static_cast<double>(number) } : std::nullopt;
          }
          case behavior_field_kind::FLOAT: {
            float number = 0.f;
            return stored.value(number) ? opt<double>{ number } : std::nullopt;
          }
          case behavior_field_kind::DOUBLE: {
            double number = 0.0;
            return stored.value(number) ? opt<double>{ number } : std::nullopt;
          }
          default: return std::nullopt;
        }
      }

      /// the floats of a vector or a quaternion, when the body is that many
      bool floats_in(const behavior_fields::field& stored, float* out, size_t count) {
        if (stored.body.size() != count * sizeof(float)) {
          return false;
        }
        std::memcpy(out, stored.body.data(), stored.body.size());
        return true;
      }

      void give_fields(lua_State* lua, const sol::table& fields, sol::table into, std::span<const uint8_t> stream);

      /// what Lua holds for a stored field of the kind its behaviour says. none for what
      ///  the field cannot take, which is then left as it is
      opt<sol::object> value_of(lua_State* lua, const sol::table& described, const behavior_fields::field& stored, const sol::object& held) {
        const bool is_text = stored.kind == behavior_field_kind::TEXT || stored.kind == behavior_field_kind::ENUM || stored.kind == behavior_field_kind::ASSET;
        switch (kind_of(described)) {
          case behavior_field_kind::BOOL: {
            uint8_t flag = 0;
            return stored.kind == behavior_field_kind::BOOL && stored.value(flag) ? opt<sol::object>{ sol::make_object(lua, flag != 0) } : std::nullopt;
          }
          case behavior_field_kind::INT32: {
            const opt<double> number = number_in(stored);
            return number.has_value() ? opt<sol::object>{ sol::make_object(lua, static_cast<int64_t>(std::llround(*number))) } : std::nullopt;
          }
          case behavior_field_kind::FLOAT: {
            const opt<double> number = number_in(stored);
            return number.has_value() ? opt<sol::object>{ sol::make_object(lua, *number) } : std::nullopt;
          }
          case behavior_field_kind::TEXT:
          case behavior_field_kind::ENUM:
          case behavior_field_kind::ASSET: return is_text ? opt<sol::object>{ sol::make_object(lua, std::string{ stored.text() }) } : std::nullopt;

          case behavior_field_kind::VEC2: {
            float v[2] = {};
            return floats_in(stored, v, 2) ? opt<sol::object>{ sol::make_object(lua, glm::vec2{ v[0], v[1] }) } : std::nullopt;
          }
          case behavior_field_kind::VEC3: {
            float v[3] = {};
            return floats_in(stored, v, 3) ? opt<sol::object>{ sol::make_object(lua, glm::vec3{ v[0], v[1], v[2] }) } : std::nullopt;
          }
          case behavior_field_kind::VEC4: {
            float v[4] = {};
            return floats_in(stored, v, 4) ? opt<sol::object>{ sol::make_object(lua, glm::vec4{ v[0], v[1], v[2], v[3] }) } : std::nullopt;
          }
          case behavior_field_kind::QUAT: {
            /// x y z w in the stream, as a scene's text writes its four numbers
            float v[4] = {};
            return floats_in(stored, v, 4) ? opt<sol::object>{ sol::make_object(lua, glm::quat{ v[3], v[0], v[1], v[2] }) } : std::nullopt;
          }

          case behavior_field_kind::OBJECT: {
            natural_t id = 0;
            if (stored.kind != behavior_field_kind::OBJECT || !stored.value(id)) {
              return std::nullopt;
            }
            if (id == 0) {
              return sol::make_object(lua, sol::lua_nil);
            }
            const sol::protected_function object = sol::state_view{ lua }["__other_native"]["__components"]["object"];
            if (!object.valid()) {
              return std::nullopt;
            }
            sol::protected_function_result made = object(lua_id(id));
            return made.valid() ? opt<sol::object>{ made.get<sol::object>() } : std::nullopt;
          }

          case behavior_field_kind::STRUCT: {
            const sol::optional<sol::table> fields = described.get<sol::optional<sol::table>>("fields");
            if (stored.kind != behavior_field_kind::STRUCT || !fields.has_value()) {
              return std::nullopt;
            }
            /// into the table it has: a field the stream does not name keeps its value
            sol::table into = held.is<sol::table>() ? held.as<sol::table>() : sol::state_view{ lua }.create_table();
            give_fields(lua, *fields, into, stored.body);
            return sol::make_object(lua, into);
          }

          case behavior_field_kind::LIST: {
            const sol::optional<sol::table> element = described.get<sol::optional<sol::table>>("element");
            ostd::vector<behavior_fields::field> held_in = {};
            if (stored.kind != behavior_field_kind::LIST || !element.has_value() || !behavior_fields::read_list(stored.body, held_in)) {
              return std::nullopt;
            }
            sol::table list = sol::state_view{ lua }.create_table();
            for (const behavior_fields::field& one : held_in) {
              const opt<sol::object> value = value_of(lua, *element, one, sol::make_object(lua, sol::lua_nil));
              list.add(value.value_or(sol::make_object(lua, false)));
            }
            return sol::make_object(lua, list);
          }

          default: return std::nullopt;
        }
      }

      void give_fields(lua_State* lua, const sol::table& fields, sol::table into, std::span<const uint8_t> stream) {
        ostd::vector<behavior_fields::field> stored = {};
        if (!behavior_fields::read(stream, stored)) {
          CORE_LOG_ERROR("[PROJECT] Lua: a behavior's saved fields are cut short and were not given to it.");
          return;
        }

        const size_t count = fields.size();
        for (size_t i = 1; i <= count; ++i) {
          const sol::table described = fields.get<sol::table>(i);
          const std::string name = described.get_or<std::string>("name", "");
          const auto found = std::ranges::find(stored, std::string_view{ name }, &behavior_fields::field::name);
          if (found == stored.end()) {
            continue;
          }
          if (const opt<sol::object> value = value_of(lua, described, *found, into.get<sol::object>(name)); value.has_value()) {
            into.raw_set(name, *value);
          }
        }
      }

      int32_t give(std::span<const uint8_t> stream, uint8_t* out_bytes, int32_t capacity) {
        const int32_t size = static_cast<int32_t>(stream.size());
        if (size > 0 && size <= capacity && out_bytes != nullptr) {
          std::memcpy(out_bytes, stream.data(), stream.size());
        }
        return size;
      }

      /// the table of functions the engine reaches a Lua behaviour through

      nbool32 has(const char* type_name) {
        opt<sol::protected_function_result> result = ask(&state_in_use::has, type_name);
        return result.has_value() && result->get<bool>();
      }

      void* create(const char* type_name) {
        PROFILE_SECTION("lua_behaviors::create");
        opt<sol::protected_function_result> result = ask(&state_in_use::create, type_name);
        const int64_t id = result.has_value() ? result->get<int64_t>() : 0;
        return reinterpret_cast<void*>(static_cast<uintptr_t>(id));
      }

      void destroy(void* instance) {
        (void)ask(&state_in_use::destroy, id_of(instance));
      }

      /// Lua has no object of its own for a scene object: it knows one by its id
      void bind_object(void*, int64_t) {}

      nbool32 attach(void* object, void* instance, const char* type_name, uint32_t* out_callbacks) {
        opt<sol::protected_function_result> result = ask(&state_in_use::attach, id_of(instance), id_of(object), type_name);
        const int64_t written = result.has_value() ? result->get<int64_t>() : -1;
        if (written < 0) {
          return false;
        }
        *out_callbacks = static_cast<uint32_t>(written);
        return true;
      }

      void detach(void*, void* instance) {
        (void)ask(&state_in_use::detach, id_of(instance));
      }

      nbool32 call(void* instance, int32_t callback, const void* data) {
        switch (static_cast<behavior_callback>(callback)) {
          case behavior_callback::UPDATE:
          case behavior_callback::LATE_UPDATE: {
            /// the scene tells the stage's delta, worked out once for all it calls
            const double delta = data != nullptr ? *static_cast<const double*>(data) : game_time::delta(abi::oe_get_registry().get_driver(), abi::oe_scene_or_none());
            return call_callback(id_of(instance), callback, delta);
          }

          case behavior_callback::FIXED_UPDATE: return call_callback(id_of(instance), callback, game_time::fixed_step());
          case behavior_callback::COLLISION_ENTER:
          case behavior_callback::COLLISION_EXIT:
          case behavior_callback::TRIGGER_ENTER:
          case behavior_callback::TRIGGER_EXIT: {
            if (data == nullptr) {
              return call_callback(id_of(instance), callback);
            }
            const auto* contact = static_cast<const behavior_contact*>(data);
            return call_callback(id_of(instance), callback, lua_id(contact->other_object_id), glm::vec3{ contact->point[0], contact->point[1], contact->point[2] }, glm::vec3{ contact->normal[0], contact->normal[1], contact->normal[2] });
          }

          case behavior_callback::JOINT_BREAK: return call_callback(id_of(instance), callback, data != nullptr ? static_cast<double>(*static_cast<const float*>(data)) : 0.0);
          default: return call_callback(id_of(instance), callback);
        }
      }

      void set_enabled(void* instance, nbool32 enabled) {
        (void)ask(&state_in_use::set_enabled, id_of(instance), enabled != 0);
      }

      opt<sol::table> table_of(sol::protected_function state_in_use::* function, void* instance) {
        opt<sol::protected_function_result> result = ask(function, id_of(instance));
        if (!result.has_value() || result->get_type() != sol::type::table) {
          return std::nullopt;
        }
        return result->get<sol::table>();
      }

      int32_t capture(void* instance, uint8_t* out_bytes, int32_t capacity) {
        PROFILE_SECTION("lua_behaviors::capture");
        const opt<sol::table> fields = table_of(&state_in_use::described, instance);
        const opt<sol::table> behavior = table_of(&state_in_use::behavior, instance);
        if (!fields.has_value() || !behavior.has_value()) {
          return 0;
        }
        return give(stream_of(*fields, *behavior), out_bytes, capacity);
      }

      void apply(void* instance, const uint8_t* bytes, int32_t size, void* (*)(void*, uint64_t), void*) {
        PROFILE_SECTION("lua_behaviors::apply");
        const opt<sol::table> fields = table_of(&state_in_use::described, instance);
        const opt<sol::table> behavior = table_of(&state_in_use::behavior, instance);
        if (!fields.has_value() || !behavior.has_value() || bytes == nullptr || size <= 0) {
          return;
        }
        const project_lua::running_call running{ *in_use().lua };
        give_fields(behavior->lua_state(), *fields, *behavior, std::span<const uint8_t>{ bytes, static_cast<size_t>(size) });
      }

      int32_t describe(void* instance, uint8_t* out_bytes, int32_t capacity) {
        PROFILE_SECTION("lua_behaviors::describe");
        const opt<sol::table> fields = table_of(&state_in_use::described, instance);
        return fields.has_value() ? give(description_of(*fields), out_bytes, capacity) : 0;
      }

      nbool32 message(void* instance, const behavior_message* sent) {
        state_in_use& state = in_use();
        if (state.lua == nullptr || sent == nullptr || sent->name == nullptr) {
          return false;
        }
        const value data = script_values::take(static_cast<script_values::kind>(sent->kind), sent->data, sent->count);
        opt<sol::protected_function_result> result = ask(&state_in_use::message, id_of(instance), sent->name, lua_value_of(state.lua->state().lua_state(), data));
        return result.has_value() && result->get<bool>();
      }

      /// the state goes: its behaviours go first, while there is a state to tell them in
      void closing(project_lua& lua) {
        state_in_use& state = in_use();
        if (state.lua != &lua) {
          return;
        }
        PROFILE_SECTION("lua_behaviors::closing");
        if (scripting_environment* env = environment(); env != nullptr) {
          env->retire_behaviors_of(behavior_language::LUA);
        }
        set_behavior_runtime(behavior_language::LUA, nullptr);
        state = state_in_use{};
        ++states_seen;
      }

      /// the handle's own name for a behaviour a script asks for by any of its names
      opt<std::string> written_name(integer_t script_object_id, const std::string_view asked) {
        const script_object* scripts = environment()->get_object(script_object_id);
        if (scripts == nullptr) {
          return std::nullopt;
        }
        if (const auto exact = std::ranges::find(scripts->behavior_handles, asked, &script_object::behavior_handle::type_name); exact != scripts->behavior_handles.end()) {
          return exact->type_name;
        }
        const behavior_name named = split_behavior_name(asked);
        for (const script_object::behavior_handle& handle : scripts->behavior_handles) {
          if (split_behavior_name(handle.type_name).name == named.name && (!named.language.has_value() || *named.language == handle.language)) {
            return handle.type_name;
          }
        }
        return std::nullopt;
      }

    }  // namespace

    void bind(project_lua& lua) {
      PROFILE_SECTION("lua_behaviors::bind");
      sol::state& lua_state = lua.state();
      sol::table native = lua_state["__other_native"];

      sol::table behaviors = lua_state.create_table();
      behaviors.set_function("kind_of", [](const sol::object& held) -> sol::optional<std::string> {
        if (held.is<glm::vec2>()) {
          return std::string{ "vec2" };
        }
        if (held.is<glm::vec3>()) {
          return std::string{ "vec3" };
        }
        if (held.is<glm::vec4>()) {
          return std::string{ "vec4" };
        }
        if (held.is<glm::quat>()) {
          return std::string{ "quat" };
        }
        return sol::nullopt;
      });
      behaviors.set_function("find", [](const int64_t object_id, const std::string& name) -> int64_t {
        const integer_t scripts = script_object_of(static_cast<natural_t>(object_id));
        return scripts < 0 ? 0 : id_of(environment()->find_behavior_instance(scripts, behavior_language::LUA, split_behavior_name(name).name));
      });
      behaviors.set_function("add", [](const int64_t object_id, const std::string& name) -> bool {
        if (script_object_of(static_cast<natural_t>(object_id)) < 0 || name.empty()) {
          return false;
        }
        abi::oe_scene_or_none()->try_get_component<script_component>(static_cast<natural_t>(object_id))->add_behavior(name);
        return true;
      });
      behaviors.set_function("remove", [](const int64_t object_id, const std::string& name) -> bool {
        const integer_t scripts = script_object_of(static_cast<natural_t>(object_id));
        const opt<std::string> written = scripts < 0 ? std::nullopt : written_name(scripts, name);
        if (!written.has_value()) {
          return false;
        }
        environment()->detach_dotnet_behavior(scripts, *written);
        return true;
      });
      behaviors.set_function("set_enabled", [](const int64_t object_id, const std::string& engine_name, const bool enabled) -> bool {
        const integer_t scripts = script_object_of(static_cast<natural_t>(object_id));
        return scripts >= 0 && environment()->set_behavior_enabled(scripts, engine_name, enabled);
      });
      native["__behaviors"] = behaviors;

      lua.own([&lua]() { closing(lua); });
    }

    void opened(project_lua& lua) {
      PROFILE_SECTION("lua_behaviors::opened");
      const sol::optional<sol::table> glue = lua.state()["Other"]["_behaviors"];
      if (!glue.has_value()) {
        CORE_LOG_ERROR("[PROJECT] Lua: the engine's Lua has no behaviors of its own to run a project's with.");
        return;
      }

      state_in_use& state = in_use();
      state.lua = &lua;
      state.has = (*glue)["has"];
      state.create = (*glue)["create"];
      state.destroy = (*glue)["destroy"];
      state.attach = (*glue)["attach"];
      state.detach = (*glue)["detach"];
      state.set_enabled = (*glue)["set_enabled"];
      state.call = (*glue)["call"];
      state.failed = (*glue)["failed"];
      state.traceback = lua.state()["debug"]["traceback"];
      state.message = (*glue)["message"];
      state.behavior = (*glue)["behavior"];
      state.described = (*glue)["described"];
      state.names = (*glue)["names"];
      state.warnings = (*glue)["warnings"];

      const behavior_runtime runtime = {
        .bind_object = &bind_object,
        .attach = &attach,
        .detach = &detach,
        .call = &call,
        .set_enabled = &set_enabled,
        .capture = &capture,
        .apply = &apply,
        .describe = &describe,
        .message = &message,
      };
      const behavior_maker maker = { .has = &has, .create = &create, .destroy = &destroy };
      set_behavior_runtime(behavior_language::LUA, &runtime, &maker);
      ++states_seen;

      /// the ones a scene named before this state was there, and the ones the last state took
      if (scripting_environment* env = environment(); env != nullptr) {
        env->reattach_invalidated_dotnet_behaviors();
        env->say_names_in_both();
      }
    }

    natural_t stamp() {
      return states_seen;
    }

    ostd::vector<std::string> names() {
      ostd::vector<std::string> found = {};
      opt<sol::protected_function_result> result = ask(&state_in_use::names);
      if (!result.has_value() || result->get_type() != sol::type::table) {
        return found;
      }
      const sol::table listed = result->get<sol::table>();
      for (size_t i = 1; i <= listed.size(); ++i) {
        found.push_back(listed.get_or<std::string>(i, ""));
      }
      return found;
    }

    ostd::vector<std::string> warnings(const std::string_view name) {
      ostd::vector<std::string> found = {};
      opt<sol::protected_function_result> result = ask(&state_in_use::warnings, std::string{ split_behavior_name(name).name });
      if (!result.has_value() || result->get_type() != sol::type::table) {
        return found;
      }
      const sol::table listed = result->get<sol::table>();
      for (size_t i = 1; i <= listed.size(); ++i) {
        found.push_back(listed.get_or<std::string>(i, ""));
      }
      return found;
    }

  }  // namespace lua_behaviors
}  // namespace other
