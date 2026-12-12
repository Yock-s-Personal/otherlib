/**
 * \file scripting/lua_bindings/bind_glm_vectors.cpp
 **/
#include "scripting/lua_bindings/bind_glm_vectors.hpp"

#include <glm/glm.hpp>

#include "core/profiler.hpp"
#include "math/definitions.hpp"

#include "scripting/lua_bindings/lua_value_types.hpp"

#include "glm/fwd.hpp"

namespace other {
  namespace {

    /// 'new' of a vector: nothing, one number for every part, or a number a part. written
    ///  by hand, since sol's matching of three constructors costs more than the vector does
    template <typename V>
    int new_vector(lua_State* lua) {
      constexpr int parts = static_cast<int>(V::length());
      const int first = called_with_colon(lua) ? 2 : 1;
      const int given = lua_gettop(lua) - first + 1;
      bool right = given == 0 || given == 1 || given == parts;
      for (int i = 0; right && i < given; ++i) {
        right = lua_type(lua, first + i) == LUA_TNUMBER;
      }
      if (!right) {
        return luaL_error(lua, "Vec%d.new takes nothing, one number or %d numbers", parts, parts);
      }

      V made(0.f);
      if (given == 1) {
        made = V(static_cast<float>(lua_tonumber(lua, first)));
      }
      for (int i = 0; given == parts && i < parts; ++i) {
        made[i] = static_cast<float>(lua_tonumber(lua, first + i));
      }
      return sol::stack::push(lua, made);
    }

  }  // namespace

  void bind_glm_vector_types(sol::state& lua_state) {
    PROFILE_SECTION("bind_glm_vector_types");
    auto vec2_type = lua_state.new_usertype<glm::vec2>(
      "__native_vector2",
      sol::no_constructor,
      "new", static_cast<lua_CFunction>(&new_vector<glm::vec2>),
      sol::meta_function::addition, [](const glm::vec2& a, const glm::vec2& b) { return a + b; },
      sol::meta_function::subtraction, [](const glm::vec2& a, const glm::vec2& b) { return a - b; },
      sol::meta_function::unary_minus, [](const glm::vec2& a) { return -a; },
      sol::meta_function::equal_to, [](const glm::vec2& a, const glm::vec2& b) { return a == b; },
      sol::meta_function::multiplication,
      sol::overload(
        [](const glm::vec2& a, const glm::vec2& b) { return a * b; },
        [](const glm::vec2& a, float s) { return a * s; },
        [](float s, const glm::vec2& a) { return s * a; }),
      sol::meta_function::division,
      sol::overload(
        [](const glm::vec2& a, const glm::vec2& b) { return a / b; },
        [](const glm::vec2& a, float s) { return a / s; }),
      "x", &glm::vec2::x,
      "y", &glm::vec2::y,
      "dot", [](const glm::vec2& self, const glm::vec2& other) { return glm::dot(self, other); },
      "length", [](const glm::vec2& self) { return glm::length(self); },
      "length_squared", [](const glm::vec2& self) { return glm::dot(self, self); },
      "distance", [](const glm::vec2& self, const glm::vec2& other) { return glm::distance(self, other); },
      "normalized", [](const glm::vec2& self) { return glm::normalize(self); });

    auto vec3_type = lua_state.new_usertype<glm::vec3>(
      "__native_vector3",
      sol::no_constructor,
      "new", static_cast<lua_CFunction>(&new_vector<glm::vec3>),
      sol::meta_function::addition, [](const glm::vec3& a, const glm::vec3& b) { return a + b; },
      sol::meta_function::subtraction, [](const glm::vec3& a, const glm::vec3& b) { return a - b; },
      sol::meta_function::unary_minus, [](const glm::vec3& a) { return -a; },
      sol::meta_function::equal_to, [](const glm::vec3& a, const glm::vec3& b) { return a == b; },
      sol::meta_function::multiplication,
      sol::overload(
        [](const glm::vec3& a, const glm::vec3& b) { return a * b; },
        [](const glm::vec3& a, float s) { return a * s; },
        [](float s, const glm::vec3& a) { return s * a; }),
      sol::meta_function::division,
      sol::overload(
        [](const glm::vec3& a, const glm::vec3& b) { return a / b; },
        [](const glm::vec3& a, float s) { return a / s; }),
      "x", &glm::vec3::x,
      "y", &glm::vec3::y,
      "z", &glm::vec3::z,
      "dot", [](const glm::vec3& self, const glm::vec3& other) { return glm::dot(self, other); },
      "cross", [](const glm::vec3& self, const glm::vec3& other) { return glm::cross(self, other); },
      "length", [](const glm::vec3& self) { return glm::length(self); },
      "length_squared", [](const glm::vec3& self) { return glm::dot(self, self); },
      "distance", [](const glm::vec3& self, const glm::vec3& other) { return glm::distance(self, other); },
      "normalized", [](const glm::vec3& self) { return glm::normalize(self); });

    auto vec4_type = lua_state.new_usertype<glm::vec4>(
      "__native_vector4",
      sol::no_constructor,
      "new", static_cast<lua_CFunction>(&new_vector<glm::vec4>),
      sol::meta_function::addition, [](const glm::vec4& a, const glm::vec4& b) { return a + b; },
      sol::meta_function::subtraction, [](const glm::vec4& a, const glm::vec4& b) { return a - b; },
      sol::meta_function::unary_minus, [](const glm::vec4& a) { return -a; },
      sol::meta_function::equal_to, [](const glm::vec4& a, const glm::vec4& b) { return a == b; },
      sol::meta_function::multiplication,
      sol::overload(
        [](const glm::vec4& a, const glm::vec4& b) { return a * b; },
        [](const glm::vec4& a, float s) { return a * s; },
        [](float s, const glm::vec4& a) { return s * a; }),
      sol::meta_function::division,
      sol::overload(
        [](const glm::vec4& a, const glm::vec4& b) { return a / b; },
        [](const glm::vec4& a, float s) { return a / s; }),
      "x", &glm::vec4::x,
      "y", &glm::vec4::y,
      "z", &glm::vec4::z,
      "w", &glm::vec4::w,
      "dot", [](const glm::vec4& self, const glm::vec4& other) { return glm::dot(self, other); },
      "length", [](const glm::vec4& self) { return glm::length(self); },
      "length_squared", [](const glm::vec4& self) { return glm::dot(self, self); },
      "distance", [](const glm::vec4& self, const glm::vec4& other) { return glm::distance(self, other); },
      "normalized", [](const glm::vec4& self) { return glm::normalize(self); });

    without_finalizer<glm::vec2>(lua_state);
    without_finalizer<glm::vec3>(lua_state);
    without_finalizer<glm::vec4>(lua_state);

    auto* type_db = subsystem<type_database>::get();
    OTHER_ASSERT(type_db != nullptr, "Type database subsystem is not initialized.");

    type_db->get_reflection_data<glm::vec2>(glm::vec2{});
    type_db->get_reflection_data<glm::vec3>(glm::vec3{});
    type_db->get_reflection_data<glm::vec4>(glm::vec4{});
  }

}  // namespace other