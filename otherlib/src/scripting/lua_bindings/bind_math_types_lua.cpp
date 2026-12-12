/**
 * \file scripting/lua_bindings/bind_math_types_lua.cpp
 **/
#include "scripting/lua_bindings/bind_math_types_lua.hpp"

#include <glm/glm.hpp>
#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtx/quaternion.hpp>

#include "core/profiler.hpp"
#include "math/definitions.hpp"
#include "math/euler.hpp"

#include "scripting/lua_bindings/bind_glm_matrices.hpp"
#include "scripting/lua_bindings/bind_glm_vectors.hpp"
#include "scripting/lua_bindings/bind_script_maths_lua.hpp"
#include "scripting/lua_bindings/lua_value_types.hpp"

namespace other {
  namespace {

    /// 'new' of a rotation, by hand as a vector's is. glm's own, but for the one given
    ///  three angles: degrees in the engine's order, as everything else that takes angles
    ///  from a script
    int new_quat(lua_State* lua) {
      const int first = called_with_colon(lua) ? 2 : 1;
      const int given = lua_gettop(lua) - first + 1;
      const auto number = [lua, first](const int i) -> bool {
        return lua_type(lua, first + i) == LUA_TNUMBER;
      };
      const auto number_at = [lua, first](const int i) -> float {
        return static_cast<float>(lua_tonumber(lua, first + i));
      };
      const auto vector = [lua, first](const int i) -> bool {
        return sol::stack::check<glm::vec3>(lua, first + i, sol::no_panic);
      };
      const auto vector_at = [lua, first](const int i) -> const glm::vec3& {
        return sol::stack::get<glm::vec3&>(lua, first + i);
      };

      if (given == 0) {
        return sol::stack::push(lua, glm::quat());
      }
      if (given == 4 && number(0) && number(1) && number(2) && number(3)) {
        return sol::stack::push(lua, glm::quat(number_at(0), number_at(1), number_at(2), number_at(3)));
      }
      if (given == 2 && number(0) && vector(1)) {
        return sol::stack::push(lua, glm::quat(number_at(0), vector_at(1)));
      }
      if (given == 1 && vector(0)) {
        return sol::stack::push(lua, quat_from_euler(vector_at(0)));
      }
      if (given == 2 && vector(0) && vector(1)) {
        return sol::stack::push(lua, glm::quat(vector_at(0), vector_at(1)));
      }
      return luaL_error(lua, "Quat.new takes nothing, four numbers (w, x, y, z), a number and a Vec3, a Vec3 of degrees, or two Vec3");
    }

  }  // namespace

  void bind_linear_algebra_types(sol::state& lua_state) {
    PROFILE_SECTION("bind_linear_algebra_types");
    bind_glm_vector_types(lua_state);
    bind_glm_matrix_types(lua_state);

    auto quat_type = lua_state.new_usertype<glm::quat>(
      "__native_quaternion",
      sol::no_constructor,
      "new", static_cast<lua_CFunction>(&new_quat),
      sol::meta_function::addition, [](const glm::quat& self, const glm::quat& other) { return self + other; },
      sol::meta_function::subtraction, [](const glm::quat& self, const glm::quat& other) { return self - other; },
      sol::meta_function::unary_minus, [](const glm::quat& self) { return -self; },
      sol::meta_function::equal_to, [](const glm::quat& self, const glm::quat& other) { return self == other; },
      sol::meta_function::multiplication,
      sol::overload(
        [](const glm::quat& a, const glm::quat& b) { return a * b; },
        [](const glm::quat& q, const glm::vec3& v) { return glm::rotate(q, v); },
        [](const glm::quat& q, float s) { return q * s; },
        [](float s, const glm::quat& q) { return s * q; }),
      sol::meta_function::division, [](const glm::quat& q, float s) { return q / s; },
      "x", &glm::quat::x,
      "y", &glm::quat::y,
      "z", &glm::quat::z,
      "w", &glm::quat::w,
      "dot", [](const glm::quat& self, const glm::quat& other) { return glm::dot(self, other); },
      "length", [](const glm::quat& self) { return glm::length(self); },
      "length_squared", [](const glm::quat& self) { return glm::dot(self, self); },
      "normalized", [](const glm::quat& self) { return glm::normalize(self); },
      "conjugate", [](const glm::quat& self) { return glm::conjugate(self); },
      "inverse", [](const glm::quat& self) { return glm::inverse(self); },
      "slerp", [](const glm::quat& self, const glm::quat& other, float t) { return glm::slerp(self, other, t); },
      "rotate", [](const glm::quat& self, const glm::vec3& v) { return glm::rotate(self, v); });

    without_finalizer<glm::quat>(lua_state);

    auto* type_db = subsystem<type_database>::get();
    OTHER_ASSERT(type_db != nullptr, "Type database subsystem is not initialized.");

    type_db->get_reflection_data<glm::quat>(glm::quat{});

    bind_script_maths(lua_state);
  }

}  // namespace other