/**
 * \file scripting/lua_device_bindings.cpp
 * a Lua error is a jump. an optimised build unwinds as it jumps, by where the jump was made
 * from, and takes what the code after it would hold for alive: so the function Lua calls
 * holds nothing at all. the work is done in one that is never made part of it, which hands
 * the error's text to Lua and answers kRaise
 **/
#include "scripting/lua_device_bindings.hpp"

#include <algorithm>
#include <cstring>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "core/fnv.hpp"
#include "core/logger.hpp"
#include "core/profiler.hpp"

#include "driver/driver.hpp"
#include "driver/systems/asset_system.hpp"
#include "driver/systems/vm_system.hpp"
#include "scripting/component_fields.hpp"
#include "scripting/component_reach.hpp"
#include "scripting/lua_bindings/lua_value_types.hpp"
#include "scripting/lua_environment_info.hpp"
#include "scripting/other_abi.hpp"
#include "scripting/script_assets.hpp"
#include "vm/builtin_command_devices.hpp"
#include "vm/command_bus.hpp"
#include "vm/vm_error.hpp"

#ifdef OTHER_ENVIRONMENT_WINDOWS
  #define OTHER_LUA_WORK __declspec(noinline)
#else
  #define OTHER_LUA_WORK __attribute__((noinline))
#endif

namespace other {
  namespace {

    using field_kind = behavior_field_kind;

    /// what a function of work answers when it has pushed an error's text
    constexpr int kRaise = -1;

    template <int (*Work)(lua_State*)>
    int raising(lua_State* lua) {
      const int results = Work(lua);
      return results == kRaise ? lua_error(lua) : results;
    }

    /// what a row's function keeps beside it, in this order
    constexpr int kDeviceUpvalue = 1;
    constexpr int kRowUpvalue = 2;
    constexpr int kHostUpvalue = 3;
    constexpr int kOwnerUpvalue = 4;
    constexpr int kObjectClassUpvalue = 5;

    /// what a function of '__components' and of a view keeps: the driver, and the table
    ///  every object Lua holds has for its functions
    constexpr int kViewHostUpvalue = 1;
    constexpr int kViewObjectClassUpvalue = 2;

    constexpr const char* kViewMetatable = "other.component_view";
    /// the two every object has, by the ids they are described under
    constexpr natural_t kTransformComponent = FNV("transform");
    constexpr natural_t kScriptComponent = FNV("script_component");
    /// a struct in a struct in a component, and so on down: nothing real is this deep
    constexpr size_t kDeepestField = 6;

    /// a component of an object, or a struct inside one: which, and not where. where is
    ///  asked of the scene each time, so one kept past its component reads as nothing
    struct component_view {
      natural_t object = 0;
      uint64_t component = 0;
      uint8_t depth = 0;
      /// which field of the one above, from the component's own fields down
      uint16_t path[kDeepestField] = {};
    };

    struct viewed {
      const component_binding_descriptor* component = nullptr;
      /// null when the object or its component is not there
      void* owner = nullptr;
      const ostd::vector<field_binding_descriptor>* fields = nullptr;
    };

    template <typename... Args>
    void push_text(lua_State* lua, std::format_string<Args...> format, Args&&... args) {
      const std::string text = std::format(format, std::forward<Args>(args)...);
      lua_pushlstring(lua, text.data(), text.size());
    }

    void push_view(lua_State* lua, const component_view& view) {
      auto* made = static_cast<component_view*>(lua_newuserdatauv(lua, sizeof(component_view), 0));
      *made = view;
      luaL_setmetatable(lua, kViewMetatable);
    }

    /// nil for no object. its Transform and Scripts are its own from the first: a view is
    ///  which component and not where, so making one asks the scene nothing
    void push_object(lua_State* lua, const natural_t object, const int class_index) {
      if (object == 0) {
        lua_pushnil(lua);
        return;
      }
      lua_createtable(lua, 0, 3);
      lua_pushinteger(lua, lua_id(object));
      lua_setfield(lua, -2, "native_id");
      push_view(lua, { .object = object, .component = kTransformComponent });
      lua_setfield(lua, -2, "Transform");
      push_view(lua, { .object = object, .component = kScriptComponent });
      lua_setfield(lua, -2, "Scripts");
      lua_pushvalue(lua, class_index);
      lua_setmetatable(lua, -2);
    }

    /// a number that is whole, however Lua holds it: 2 and 2.0, and not "2"
    bool read_whole_number(lua_State* lua, const int index, int64_t& number) {
      if (lua_type(lua, index) != LUA_TNUMBER) {
        return false;
      }
      int whole = 0;
      number = lua_tointegerx(lua, index, &whole);
      return whole != 0;
    }

    /// where a state keeps the text 'native_id': made once, and not for every object read.
    ///  not a constant: the linker may give two constants that are alike one address
    char native_id_key = 0;

    /// the table Lua holds for an object, or the object's id
    bool read_object(lua_State* lua, const int index, natural_t& object) {
      if (lua_isinteger(lua, index) != 0) {
        object = static_cast<natural_t>(lua_tointeger(lua, index));
        return true;
      }
      if (!lua_istable(lua, index)) {
        return false;
      }
      if (lua_rawgetp(lua, LUA_REGISTRYINDEX, &native_id_key) != LUA_TSTRING) {
        lua_pop(lua, 1);
        lua_pushstring(lua, "native_id");
        lua_pushvalue(lua, -1);
        lua_rawsetp(lua, LUA_REGISTRYINDEX, &native_id_key);
      }
      lua_rawget(lua, index);
      const bool held = lua_isinteger(lua, -1) != 0;
      if (held) {
        object = static_cast<natural_t>(lua_tointeger(lua, -1));
      }
      lua_pop(lua, 1);
      return held;
    }

    bool read_argument(lua_State* lua, const int index, const value_descriptor& param, device_value& value) {
      value.kind = param.kind;
      switch (param.kind) {
        case device_value_kind::INTEGER:
        case device_value_kind::ASSET: return read_whole_number(lua, index, value.integer);
        case device_value_kind::DECIMAL:
          if (lua_type(lua, index) != LUA_TNUMBER) {
            return false;
          }
          value.decimal = lua_tonumber(lua, index);
          return true;
        case device_value_kind::BOOLEAN:
          if (!lua_isboolean(lua, index)) {
            return false;
          }
          value.integer = lua_toboolean(lua, index);
          return true;
        case device_value_kind::TEXT: {
          if (lua_type(lua, index) != LUA_TSTRING) {
            return false;
          }
          size_t length = 0;
          const char* text = lua_tolstring(lua, index, &length);
          value.text = std::string_view{ text, length };
          return true;
        }

        case device_value_kind::OBJECT: {
          natural_t object = 0;
          if (!read_object(lua, index, object)) {
            return false;
          }
          value.integer = static_cast<int64_t>(object);
          return true;
        }

        /// a value sol made is read straight; anything else is sol's to say
        case device_value_kind::VEC2: {
          const glm::vec2* const held = held_value<glm::vec2>(lua, index);
          if (held == nullptr && !sol::stack::check<glm::vec2>(lua, index, sol::no_panic)) {
            return false;
          }
          const glm::vec2& vector = held != nullptr ? *held : sol::stack::get<glm::vec2&>(lua, index);
          value.components[0] = vector.x;
          value.components[1] = vector.y;
          return true;
        }

        case device_value_kind::VEC3: {
          const glm::vec3* const held = held_value<glm::vec3>(lua, index);
          if (held == nullptr && !sol::stack::check<glm::vec3>(lua, index, sol::no_panic)) {
            return false;
          }
          const glm::vec3& vector = held != nullptr ? *held : sol::stack::get<glm::vec3&>(lua, index);
          value.components[0] = vector.x;
          value.components[1] = vector.y;
          value.components[2] = vector.z;
          return true;
        }

        case device_value_kind::VEC4: {
          const glm::vec4* const held = held_value<glm::vec4>(lua, index);
          if (held == nullptr && !sol::stack::check<glm::vec4>(lua, index, sol::no_panic)) {
            return false;
          }
          const glm::vec4& vector = held != nullptr ? *held : sol::stack::get<glm::vec4&>(lua, index);
          value.components[0] = vector.x;
          value.components[1] = vector.y;
          value.components[2] = vector.z;
          value.components[3] = vector.w;
          return true;
        }

        case device_value_kind::QUAT: {
          const glm::quat* const held = held_value<glm::quat>(lua, index);
          if (held == nullptr && !sol::stack::check<glm::quat>(lua, index, sol::no_panic)) {
            return false;
          }
          const glm::quat& turn = held != nullptr ? *held : sol::stack::get<glm::quat&>(lua, index);
          value.components[0] = turn.x;
          value.components[1] = turn.y;
          value.components[2] = turn.z;
          value.components[3] = turn.w;
          return true;
        }

        default: return false;
      }
    }

    /// one value of a struct: a plain one, an object or an asset
    void push_plain(lua_State* lua, const device_value_kind kind, const device_value& value, const int class_index) {
      switch (kind) {
        case device_value_kind::INTEGER:
        case device_value_kind::ASSET: lua_pushinteger(lua, value.integer); break;
        case device_value_kind::DECIMAL: lua_pushnumber(lua, value.decimal); break;
        case device_value_kind::BOOLEAN: lua_pushboolean(lua, value.integer != 0 ? 1 : 0); break;
        case device_value_kind::OBJECT: push_object(lua, static_cast<natural_t>(value.integer), class_index); break;
        case device_value_kind::VEC2: sol::stack::push(lua, glm::vec2{ value.components[0], value.components[1] }); break;
        case device_value_kind::VEC3: sol::stack::push(lua, glm::vec3{ value.components[0], value.components[1], value.components[2] }); break;
        case device_value_kind::VEC4: sol::stack::push(lua, glm::vec4{ value.components[0], value.components[1], value.components[2], value.components[3] }); break;
        /// glm's own order is w first
        case device_value_kind::QUAT: sol::stack::push(lua, glm::quat{ value.components[3], value.components[0], value.components[1], value.components[2] }); break;
        default: lua_pushnil(lua); break;
      }
    }

    /// a struct is a table with the values under their names
    void push_struct(lua_State* lua, const struct_descriptor& shape, const std::span<const device_value> values, const int class_index) {
      lua_createtable(lua, 0, static_cast<int>(shape.fields.size()));
      for (size_t f = 0; f < shape.fields.size() && f < values.size(); ++f) {
        lua_pushlstring(lua, shape.fields[f].name.data(), shape.fields[f].name.size());
        push_plain(lua, shape.fields[f].kind, values[f], class_index);
        lua_rawset(lua, -3);
      }
    }

    void push_value(lua_State* lua, const function_descriptor& row, const device_call& call, const int class_index) {
      const device_value& value = call.result;
      const struct_descriptor* shape = row.returns.shape;
      if (shape != nullptr && value.kind == device_value_kind::STRUCT && call.fields.has_value()) {
        push_struct(lua, *shape, *call.fields, class_index);
        return;
      }
      if (shape != nullptr && value.kind == device_value_kind::STRUCT_LIST && call.fields.has_value() && !shape->fields.empty()) {
        const size_t each = shape->fields.size();
        const size_t count = call.fields->size() / each;
        lua_createtable(lua, static_cast<int>(count), 0);
        for (size_t i = 0; i < count; ++i) {
          push_struct(lua, *shape, std::span<const device_value>{ *call.fields }.subspan(i * each, each), class_index);
          lua_rawseti(lua, -2, static_cast<lua_Integer>(i + 1));
        }
        return;
      }
      switch (value.kind) {
        case device_value_kind::INTEGER:
        case device_value_kind::ASSET: lua_pushinteger(lua, value.integer); break;
        case device_value_kind::DECIMAL: lua_pushnumber(lua, value.decimal); break;
        case device_value_kind::BOOLEAN: lua_pushboolean(lua, value.integer != 0 ? 1 : 0); break;
        case device_value_kind::TEXT: lua_pushlstring(lua, value.text.data(), value.text.size()); break;
        case device_value_kind::OBJECT: push_object(lua, static_cast<natural_t>(value.integer), class_index); break;
        case device_value_kind::VEC2: sol::stack::push(lua, glm::vec2{ value.components[0], value.components[1] }); break;
        case device_value_kind::VEC3: sol::stack::push(lua, glm::vec3{ value.components[0], value.components[1], value.components[2] }); break;
        case device_value_kind::VEC4: sol::stack::push(lua, glm::vec4{ value.components[0], value.components[1], value.components[2], value.components[3] }); break;
        /// glm's own order is w first
        case device_value_kind::QUAT: sol::stack::push(lua, glm::quat{ value.components[3], value.components[0], value.components[1], value.components[2] }); break;
        case device_value_kind::OBJECT_LIST: {
          const size_t count = call.objects.has_value() ? call.objects->size() : 0;
          lua_createtable(lua, static_cast<int>(count), 0);
          for (size_t i = 0; i < count; ++i) {
            push_object(lua, (*call.objects)[i], class_index);
            lua_rawseti(lua, -2, static_cast<lua_Integer>(i + 1));
          }
        } break;

        default: lua_pushnil(lua); break;
      }
    }

    std::string describe_parameters(const function_descriptor& row) {
      std::string result;
      for (const value_descriptor& param : row.params) {
        result += std::format("{}{} ({})", result.empty() ? "" : ", ", param.name, param.enum_name.empty() ? device_value_kind_name(param.kind) : param.enum_name);
      }
      return std::format("{} argument(s){}{}", row.params.size(), row.params.empty() ? "" : ": ", result);
    }

    std::string lua_spelling(const command_device& device, const function_descriptor& row) {
      return std::format("Other:{}():{}", lua_device_table(device.device_name()), lua_row_name(row.name));
    }

    /// the row is run in a function of its own: what it holds is gone before anything
    ///  after it could raise an error
    int run_row(lua_State* lua, command_device& device, const function_descriptor& row, const std::span<const device_value> arguments) {
      device_call call{
        .host = static_cast<driver*>(lua_touserdata(lua, lua_upvalueindex(kHostUpvalue))),
        .arguments = arguments,
      };
      device.call(row, call);

      /// a row that gives nothing says whether it did what it was asked
      if (row.returns.kind == device_value_kind::NOTHING) {
        lua_pushboolean(lua, call.status == VM_OK ? 1 : 0);
      } else {
        push_value(lua, row, call, lua_upvalueindex(kObjectClassUpvalue));
      }
      if (call.status == VM_OK) {
        return 1;
      }
      /// and one that could not says why after what it gives
      const std::string why = get_vm_error_name(call.status);
      lua_pushlstring(lua, why.data(), why.size());
      return 2;
    }

    OTHER_LUA_WORK int call_row(lua_State* lua) {
      auto* device = static_cast<command_device*>(lua_touserdata(lua, lua_upvalueindex(kDeviceUpvalue)));
      const auto* row = static_cast<const function_descriptor*>(lua_touserdata(lua, lua_upvalueindex(kRowUpvalue)));

      /// written with a colon, the table it was reached through comes first and is no argument
      const int top = lua_gettop(lua);
      const int first = top >= 1 && lua_rawequal(lua, 1, lua_upvalueindex(kOwnerUpvalue)) != 0 ? 2 : 1;
      const size_t given = static_cast<size_t>(top - first + 1);
      if (given != row->params.size()) {
        push_text(lua, "'{}' takes {} and was given {}", lua_spelling(*device, *row), describe_parameters(*row), given);
        return kRaise;
      }

      device_value values[command_device::kMaxArguments];
      for (size_t p = 0; p < row->params.size(); ++p) {
        const int index = first + static_cast<int>(p);
        if (!read_argument(lua, index, row->params[p], values[p])) {
          push_text(lua, "'{}' takes a {} as its {} and was given a {}", lua_spelling(*device, *row), device_value_kind_name(row->params[p].kind), row->params[p].name,
                    luaL_typename(lua, index));
          return kRaise;
        }
      }
      return run_row(lua, *device, *row, std::span<const device_value>{ values, row->params.size() });
    }

    int give_table(lua_State* lua) {
      lua_pushvalue(lua, lua_upvalueindex(1));
      return 1;
    }

    bool is_lua_function(lua_State* lua, const sol::object& held) {
      if (held.get_type() != sol::type::function) {
        return false;
      }
      held.push(lua);
      const bool native = lua_iscfunction(lua, -1) != 0;
      lua_pop(lua, 1);
      return !native;
    }

    /// the table an accessor of Other gives: Other:Scene(). one is made, with its accessor,
    ///  for a name Other has none for
    sol::table table_of(sol::state& lua_state, sol::table& other, const std::string& name) {
      lua_State* lua = lua_state.lua_state();
      const sol::object accessor = other[name];
      if (accessor.get_type() == sol::type::function) {
        const sol::protected_function_result given = accessor.as<sol::protected_function>()(other);
        if (given.valid() && given.get_type() == sol::type::table) {
          return given.get<sol::table>();
        }
        CORE_LOG_ERROR("[Lua] Other:{}() gave no table, so nothing was added to it.", name);
        return sol::table{};
      }

      sol::table made = lua_state.create_table();
      other.push(lua);
      made.push(lua);
      lua_pushcclosure(lua, &give_table, 1);
      lua_setfield(lua, -2, name.c_str());
      lua_pop(lua, 1);
      return made;
    }

    sol::table enums_of(sol::state& lua_state, sol::table& other) {
      const sol::object held = other["Enums"];
      if (held.get_type() == sol::type::table) {
        return held.as<sol::table>();
      }
      sol::table made = lua_state.create_table();
      other["Enums"] = made;
      return made;
    }

    /// 'grid_plane' with GRID_PLANE_XZ is Other.Enums.GridPlane.XZ: what every value begins
    ///  with is left off, as it is where an inspector shows them. a count is no value
    void add_enum(sol::state& lua_state, sol::table& enums, const enum_description& described) {
      const component_reach::script_enum named = component_reach::enum_for_scripts(described);
      sol::table values = lua_state.create_table();
      for (const component_reach::script_enum_value& value : named.values) {
        values[value.name] = value.number;
      }
      enums[named.name] = values;
    }

    void add_enums_of(sol::state& lua_state, sol::table& enums, const ostd::vector<field_binding_descriptor>& fields) {
      for (const field_binding_descriptor& field : fields) {
        if (field.enumeration != nullptr) {
          add_enum(lua_state, enums, *field.enumeration);
        }
        add_enums_of(lua_state, enums, field.fields);
        add_enums_of(lua_state, enums, field.element);
      }
    }

    const component_binding_descriptor* find_described(const std::string_view name) {
      return component_reach::find_component(name);
    }

    viewed resolve(const component_view& view) {
      viewed at;
      at.component = abi::oe_get_registry().find_component(view.component);
      if (at.component == nullptr) {
        return at;
      }
      at.fields = &at.component->fields;
      for (size_t level = 0; level < view.depth; ++level) {
        if (view.path[level] >= at.fields->size()) {
          return {};
        }
        at.fields = &(*at.fields)[view.path[level]].fields;
      }

      scene* active = abi::oe_scene_or_none();
      if (active == nullptr || !active->has_object(view.object) || at.component->try_get_fn == nullptr) {
        return at;
      }
      at.owner = at.component->try_get_fn(active, view.object);
      const ostd::vector<field_binding_descriptor>* fields = &at.component->fields;
      for (size_t level = 0; level < view.depth && at.owner != nullptr; ++level) {
        const field_binding_descriptor& inside = (*fields)[view.path[level]];
        at.owner = inside.address_in(at.owner);
        fields = &inside.fields;
      }
      return at;
    }

    const field_binding_descriptor* find_field(const ostd::vector<field_binding_descriptor>& fields, const std::string_view name) {
      for (const field_binding_descriptor& field : fields) {
        if (field.name == name) {
          return &field;
        }
      }
      return nullptr;
    }

    std::string list_fields(const ostd::vector<field_binding_descriptor>& fields) {
      std::string result;
      for (const field_binding_descriptor& field : fields) {
        result += std::format("{}{}", result.empty() ? "" : ", ", field.name);
      }
      return result;
    }

    void push_asset_path(lua_State* lua, const natural_t asset) {
      const std::string path = asset != 0 ? script_assets::path(asset) : std::string{};
      lua_pushlstring(lua, path.data(), path.size());
    }

    void push_field(lua_State* lua, const component_view& view, const viewed& at, const field_binding_descriptor& field) {
      const void* where = field.address_in(static_cast<const void*>(at.owner));
      switch (component_fields::kind_of(field)) {
        case field_kind::BOOL: lua_pushboolean(lua, *static_cast<const bool*>(where) ? 1 : 0); break;
        case field_kind::INT32:
        case field_kind::UINT32:
        case field_kind::INT64:
        case field_kind::UINT64:
        /// an enum is its number: its names are in Other.Enums
        case field_kind::ENUM: lua_pushinteger(lua, component_fields::read_whole(field, where)); break;
        case field_kind::FLOAT: lua_pushnumber(lua, *static_cast<const float*>(where)); break;
        case field_kind::DOUBLE: lua_pushnumber(lua, *static_cast<const double*>(where)); break;
        case field_kind::TEXT: {
          const std::string& text = *static_cast<const std::string*>(where);
          lua_pushlstring(lua, text.data(), text.size());
        } break;

        case field_kind::ASSET: push_asset_path(lua, *static_cast<const natural_t*>(where)); break;
        case field_kind::VEC2: sol::stack::push(lua, *static_cast<const glm::vec2*>(where)); break;
        case field_kind::VEC3: sol::stack::push(lua, *static_cast<const glm::vec3*>(where)); break;
        case field_kind::VEC4: sol::stack::push(lua, *static_cast<const glm::vec4*>(where)); break;
        case field_kind::QUAT: sol::stack::push(lua, *static_cast<const glm::quat*>(where)); break;
        case field_kind::OBJECT: push_object(lua, *static_cast<const natural_t*>(where), lua_upvalueindex(kViewObjectClassUpvalue)); break;
        case field_kind::STRUCT: {
          if (view.depth >= kDeepestField) {
            lua_pushnil(lua);
            break;
          }
          component_view inside = view;
          inside.path[inside.depth++] = static_cast<uint16_t>(&field - at.fields->data());
          push_view(lua, inside);
        } break;

        /// a list, and what Lua has no value for
        default: lua_pushnil(lua); break;
      }
    }

    /// false when what Lua gave is not what the field holds. why is filled where there is
    ///  more to say than the two kinds
    bool store_field(lua_State* lua, const int index, void* owner, const field_binding_descriptor& field, std::string& why) {
      void* where = field.address_in(owner);
      switch (component_fields::kind_of(field)) {
        case field_kind::BOOL:
          if (!lua_isboolean(lua, index)) {
            return false;
          }
          *static_cast<bool*>(where) = lua_toboolean(lua, index) != 0;
          return true;
        case field_kind::INT32:
        case field_kind::UINT32:
        case field_kind::INT64:
        case field_kind::UINT64:
        case field_kind::ENUM: {
          int64_t number = 0;
          if (!read_whole_number(lua, index, number)) {
            return false;
          }
          component_fields::store_whole(field, where, number);
          return true;
        }

        case field_kind::FLOAT:
          if (lua_type(lua, index) != LUA_TNUMBER) {
            return false;
          }
          *static_cast<float*>(where) = static_cast<float>(lua_tonumber(lua, index));
          return true;
        case field_kind::DOUBLE:
          if (lua_type(lua, index) != LUA_TNUMBER) {
            return false;
          }
          *static_cast<double*>(where) = lua_tonumber(lua, index);
          return true;
        case field_kind::TEXT: {
          if (lua_type(lua, index) != LUA_TSTRING) {
            return false;
          }
          size_t length = 0;
          const char* text = lua_tolstring(lua, index, &length);
          static_cast<std::string*>(where)->assign(text, length);
          return true;
        }

        /// an asset a script holds, a path, or nothing for no asset
        case field_kind::ASSET: {
          if (lua_isnil(lua, index)) {
            *static_cast<natural_t*>(where) = 0;
            return true;
          }
          if (lua_isinteger(lua, index) != 0) {
            const natural_t held = static_cast<natural_t>(lua_tointeger(lua, index));
            if (!script_assets::fits(held, field.asset_kind, &why)) {
              return false;
            }
            *static_cast<natural_t*>(where) = held;
            return true;
          }
          if (lua_type(lua, index) != LUA_TSTRING) {
            return false;
          }
          /// read as every script's path is, and of the field's kind before it is loaded
          const natural_t named = script_assets::of_path(lua_tostring(lua, index), field.asset_kind, &why);
          if (!why.empty()) {
            return false;
          }
          *static_cast<natural_t*>(where) = named;
          return true;
        }

        case field_kind::VEC2:
          if (!sol::stack::check<glm::vec2>(lua, index, sol::no_panic)) {
            return false;
          }
          *static_cast<glm::vec2*>(where) = sol::stack::get<glm::vec2&>(lua, index);
          return true;
        case field_kind::VEC3:
          if (!sol::stack::check<glm::vec3>(lua, index, sol::no_panic)) {
            return false;
          }
          *static_cast<glm::vec3*>(where) = sol::stack::get<glm::vec3&>(lua, index);
          return true;
        case field_kind::VEC4:
          if (!sol::stack::check<glm::vec4>(lua, index, sol::no_panic)) {
            return false;
          }
          *static_cast<glm::vec4*>(where) = sol::stack::get<glm::vec4&>(lua, index);
          return true;
        case field_kind::QUAT:
          if (!sol::stack::check<glm::quat>(lua, index, sol::no_panic)) {
            return false;
          }
          *static_cast<glm::quat*>(where) = sol::stack::get<glm::quat&>(lua, index);
          return true;
        case field_kind::OBJECT: {
          natural_t object = 0;
          if (!lua_isnil(lua, index) && !read_object(lua, index, object)) {
            return false;
          }
          *static_cast<natural_t*>(where) = object;
          return true;
        }

        default: return false;
      }
    }

    std::string_view field_kind_name(const field_binding_descriptor& field) {
      switch (component_fields::kind_of(field)) {
        case field_kind::BOOL: return "yes or no";
        case field_kind::INT32:
        case field_kind::UINT32:
        case field_kind::INT64:
        case field_kind::UINT64: return "whole number";
        case field_kind::ENUM: return "value of an enum, as its number";
        case field_kind::FLOAT:
        case field_kind::DOUBLE: return "number";
        case field_kind::TEXT: return "text";
        case field_kind::ASSET: return "path of an asset, or an asset that is held";
        case field_kind::VEC2: return "Vec2";
        case field_kind::VEC3: return "Vec3";
        case field_kind::VEC4: return "Vec4";
        case field_kind::QUAT: return "Quat";
        case field_kind::OBJECT: return "object";
        case field_kind::STRUCT: return "struct, whose fields are given one at a time";
        case field_kind::LIST: return "list, which cannot be given yet";
        default: return "value Lua has none for";
      }
    }

    std::string_view key_of(lua_State* lua, const int index) {
      if (lua_type(lua, index) != LUA_TSTRING) {
        return {};
      }
      size_t length = 0;
      const char* key = lua_tolstring(lua, index, &length);
      return std::string_view{ key, length };
    }

    /// none, with the error's text pushed, for what is no view
    const component_view* view_asked(lua_State* lua) {
      const auto* view = static_cast<const component_view*>(luaL_testudata(lua, 1, kViewMetatable));
      if (view == nullptr) {
        push_text(lua, "a field is asked of a component, and was asked of a {}", luaL_typename(lua, 1));
      }
      return view;
    }

    OTHER_LUA_WORK int view_index(lua_State* lua) {
      const component_view* view = view_asked(lua);
      if (view == nullptr) {
        return kRaise;
      }
      const std::string_view key = key_of(lua, 2);
      const viewed at = resolve(*view);
      /// a component that has gone answers nothing, whatever is asked of it
      if (at.owner == nullptr || at.fields == nullptr) {
        lua_pushnil(lua);
        return 1;
      }

      const field_binding_descriptor* field = find_field(*at.fields, key);
      if (field == nullptr) {
        push_text(lua, "'{}' has no field '{}'; it has: {}", at.component->name, key, list_fields(*at.fields));
        return kRaise;
      }
      push_field(lua, *view, at, *field);
      return 1;
    }

    OTHER_LUA_WORK int view_newindex(lua_State* lua) {
      const component_view* view = view_asked(lua);
      if (view == nullptr) {
        return kRaise;
      }
      const std::string_view key = key_of(lua, 2);
      const viewed at = resolve(*view);
      if (at.component == nullptr || at.fields == nullptr) {
        push_text(lua, "'{}' was given to a component the engine no longer describes", key);
        return kRaise;
      }
      if (at.owner == nullptr) {
        push_text(lua, "'{}' was given to a '{}' its object no longer has", key, at.component->name);
        return kRaise;
      }

      const field_binding_descriptor* field = find_field(*at.fields, key);
      if (field == nullptr) {
        push_text(lua, "'{}' has no field '{}'; it has: {}", at.component->name, key, list_fields(*at.fields));
        return kRaise;
      }
      std::string why;
      if (!store_field(lua, 3, at.owner, *field, why)) {
        if (why.empty()) {
          push_text(lua, "'{}' of '{}' is a {} and was given a {}", key, at.component->name, field_kind_name(*field), luaL_typename(lua, 3));
        } else {
          push_text(lua, "'{}' of '{}' was not set: {}", key, at.component->name, why);
        }
        return kRaise;
      }
      return 0;
    }

    OTHER_LUA_WORK int view_tostring(lua_State* lua) {
      const component_view* view = view_asked(lua);
      if (view == nullptr) {
        return kRaise;
      }
      const component_binding_descriptor* described = abi::oe_get_registry().find_component(view->component);
      push_text(lua, "{} of object {}", described != nullptr ? std::string_view{ described->name } : std::string_view{ "a component" }, view->object);
      return 1;
    }

    /// the object and the component the first two arguments name, for each of the four
    ///  functions of '__components'. none, with the error's text pushed, for what names neither
    const component_binding_descriptor* named_component(lua_State* lua, natural_t& object) {
      if (!read_object(lua, 1, object)) {
        push_text(lua, "a component is asked of an object, and was asked of a {}", luaL_typename(lua, 1));
        return nullptr;
      }
      const std::string_view name = key_of(lua, 2);
      const component_binding_descriptor* described = find_described(name);
      if (described == nullptr) {
        push_text(lua, "there is no component '{}'", name);
      }
      return described;
    }

    bool has_now(const component_binding_descriptor& described, const natural_t object) {
      scene* active = abi::oe_scene_or_none();
      return active != nullptr && active->has_object(object) && described.has_fn != nullptr && described.has_fn(active, object);
    }

    OTHER_LUA_WORK int component_get(lua_State* lua) {
      natural_t object = 0;
      const component_binding_descriptor* described = named_component(lua, object);
      if (described == nullptr) {
        return kRaise;
      }
      if (!has_now(*described, object)) {
        lua_pushnil(lua);
        return 1;
      }
      push_view(lua, { .object = object, .component = described->component_id });
      return 1;
    }

    OTHER_LUA_WORK int component_has(lua_State* lua) {
      natural_t object = 0;
      const component_binding_descriptor* described = named_component(lua, object);
      if (described == nullptr) {
        return kRaise;
      }
      lua_pushboolean(lua, has_now(*described, object) ? 1 : 0);
      return 1;
    }

    /// the two below go by the road a C# script's AddComponent and RemoveComponent do:
    ///  what a component needs comes with it, and one that is needed stays
    OTHER_LUA_WORK int component_add(lua_State* lua) {
      natural_t object = 0;
      const component_binding_descriptor* described = named_component(lua, object);
      if (described == nullptr) {
        return kRaise;
      }
      const bool added = abi::oe_scene_or_none() != nullptr && abi::oe_add_component(object, described->component_id);
      if (!added) {
        lua_pushnil(lua);
        return 1;
      }
      push_view(lua, { .object = object, .component = described->component_id });
      return 1;
    }

    OTHER_LUA_WORK int component_remove(lua_State* lua) {
      natural_t object = 0;
      const component_binding_descriptor* described = named_component(lua, object);
      if (described == nullptr) {
        return kRaise;
      }
      lua_pushboolean(lua, abi::oe_scene_or_none() != nullptr && abi::oe_remove_component(object, described->component_id) ? 1 : 0);
      return 1;
    }

    /// the table Lua holds for the object of an id: what a row gives back for one
    OTHER_LUA_WORK int component_object(lua_State* lua) {
      natural_t object = 0;
      if (!read_object(lua, 1, object)) {
        push_text(lua, "an object is made of its id, and was asked of a {}", luaL_typename(lua, 1));
        return kRaise;
      }
      push_object(lua, object, lua_upvalueindex(kViewObjectClassUpvalue));
      return 1;
    }

    /// leaves the table on the stack, with host and the objects' table kept by fn
    void set_native(lua_State* lua, const char* name, const lua_CFunction fn, driver* host, const sol::table& object_class) {
      lua_pushlightuserdata(lua, host);
      object_class.push(lua);
      lua_pushcclosure(lua, fn, 2);
      lua_setfield(lua, -2, name);
    }

  }  // namespace

  std::string lua_row_name(const std::string_view row_name) {
    return component_reach::type_name(row_name);
  }

  std::string lua_device_table(const std::string_view device_name) {
    /// the tables Lua had before the devices were bound to it, by the names they have
    if (device_name == "event") {
      return "Events";
    }
    if (device_name == "asset") {
      return "Assets";
    }
    return lua_row_name(device_name);
  }

  const command_bus& lua_command_bus_of(driver& host) {
    if (host.get_kernel().has_core_system<vm_system>()) {
      if (const command_bus* bus = host.get_kernel().get_core_system<vm_system>().get_device().bus; bus != nullptr) {
        return *bus;
      }
    }

    /// made the first time a driver with no VM asks
    static command_bus engine_devices;
    static bool registered = false;
    if (!registered) {
      register_builtin_command_devices(engine_devices);
      registered = true;
    }
    return engine_devices;
  }

  void bind_command_devices_lua(sol::state& lua_state, const command_bus& bus, driver* host) {
    PROFILE_SECTION("bind_command_devices_lua");
    lua_State* lua = lua_state.lua_state();
    const sol::object bridge = lua_state["Other"];
    if (bridge.get_type() != sol::type::table) {
      CORE_LOG_ERROR("[Lua] The devices were not bound: there is no 'Other' to bind them to.");
      return;
    }
    sol::table other = bridge.as<sol::table>();
    const sol::table object_class = table_of(lua_state, other, "SceneObject");
    sol::table enums = enums_of(lua_state, other);
    if (!object_class.valid()) {
      return;
    }

    for (uint16_t id = 0; id < command_bus::kMaxDevices; ++id) {
      command_device* device = bus.find_device(static_cast<uint8_t>(id));
      if (device == nullptr) {
        continue;
      }
      sol::table owner = table_of(lua_state, other, lua_device_table(device->device_name()));
      if (!owner.valid()) {
        continue;
      }
      const bool methods_of_objects = device->device_name() == "object" || device->device_name() == "transform";

      for (const function_descriptor& row : device->functions()) {
        if (row.program_only || row.run == nullptr) {
          continue;
        }
        const std::string name = lua_row_name(row.name);
        /// what Lua's own files wrote under the name does more than the row, and stays.
        ///  the row is kept beside it in 'Rows', for that function to call
        const sol::object held = owner[name];
        sol::table into = owner;
        if (is_lua_function(lua, held)) {
          const sol::object rows = owner["Rows"];
          into = rows.get_type() == sol::type::table ? rows.as<sol::table>() : lua_state.create_table();
          owner["Rows"] = into;
        }

        into.push(lua);
        lua_pushlightuserdata(lua, device);
        lua_pushlightuserdata(lua, const_cast<function_descriptor*>(&row));
        lua_pushlightuserdata(lua, host);
        owner.push(lua);
        object_class.push(lua);
        lua_pushcclosure(lua, &raising<&call_row>, 5);
        lua_setfield(lua, -2, name.c_str());
        lua_pop(lua, 1);

        /// a row about an object is the object's own as well: door:Forward(). the object
        ///  is the row's first value, so nothing is left off before it. a function Lua's
        ///  own files gave an object under the name stays
        if (!methods_of_objects || row.params.empty() || row.params.front().kind != device_value_kind::OBJECT || is_lua_function(lua, object_class[name])) {
          continue;
        }
        object_class.push(lua);
        lua_pushlightuserdata(lua, device);
        lua_pushlightuserdata(lua, const_cast<function_descriptor*>(&row));
        lua_pushlightuserdata(lua, host);
        lua_pushnil(lua);
        object_class.push(lua);
        lua_pushcclosure(lua, &raising<&call_row>, 5);
        lua_setfield(lua, -2, name.c_str());
        lua_pop(lua, 1);
      }

      for (const enum_descriptor& described : device->enums()) {
        sol::table values = lua_state.create_table();
        for (const enum_value_descriptor& value : described.values) {
          values[value.name] = lua_id(value.value);
        }
        enums[described.name] = values;
      }
    }
  }

  void bind_component_fields_lua(sol::state& lua_state, driver* host) {
    PROFILE_SECTION("bind_component_fields_lua");
    lua_State* lua = lua_state.lua_state();
    const sol::object bridge = lua_state["Other"];
    const sol::object natives = lua_state["__other_native"];
    if (bridge.get_type() != sol::type::table || natives.get_type() != sol::type::table) {
      CORE_LOG_ERROR("[Lua] The components were not bound: there is no 'Other' to bind them to.");
      return;
    }
    sol::table other = bridge.as<sol::table>();
    const sol::table object_class = table_of(lua_state, other, "SceneObject");
    if (!object_class.valid()) {
      return;
    }

    /// the one a view was made with keeps the last driver: it is given this one's
    luaL_newmetatable(lua, kViewMetatable);
    set_native(lua, "__index", &raising<&view_index>, host, object_class);
    set_native(lua, "__newindex", &raising<&view_newindex>, host, object_class);
    set_native(lua, "__tostring", &raising<&view_tostring>, host, object_class);
    lua_pop(lua, 1);

    lua_createtable(lua, 0, 5);
    set_native(lua, "object", &raising<&component_object>, host, object_class);
    set_native(lua, "get", &raising<&component_get>, host, object_class);
    set_native(lua, "has", &raising<&component_has>, host, object_class);
    set_native(lua, "add", &raising<&component_add>, host, object_class);
    set_native(lua, "remove", &raising<&component_remove>, host, object_class);
    natives.push(lua);
    lua_insert(lua, -2);
    lua_setfield(lua, -2, "__components");
    lua_pop(lua, 1);

    sol::table enums = enums_of(lua_state, other);
    const binding_registry& registry = abi::oe_get_registry();
    for (const uint64_t id : registry.get_component_order()) {
      if (const component_binding_descriptor* described = registry.find_component(id); described != nullptr) {
        add_enums_of(lua_state, enums, described->fields);
      }
    }
  }

}  // namespace other
