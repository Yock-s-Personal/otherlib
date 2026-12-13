/**
 * \file scripting/lua_bindings/bind_script_maths_lua.cpp
 **/
#include "scripting/lua_bindings/bind_script_maths_lua.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <tuple>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "core/profiler.hpp"
#include "math/bounding_box.hpp"
#include "math/plane.hpp"
#include "math/ray.hpp"
#include "math/seeded_random.hpp"

#include "scripting/lua_bindings/lua_value_types.hpp"
#include "scripting/script_random.hpp"

namespace other {
  namespace {

    /// each as C#'s Mathf has it, in floats as it does
    namespace mathf {

      float clamp(const float value, const float min, const float max) {
        return value < min ? min : (value > max ? max : value);
      }
      float clamp01(const float value) {
        return clamp(value, 0.f, 1.f);
      }
      float sign(const float value) {
        return value > 0.f ? 1.f : (value < 0.f ? -1.f : 0.f);
      }
      float lerp_unclamped(const float a, const float b, const float t) {
        return a + (b - a) * t;
      }
      float lerp(const float a, const float b, const float t) {
        return a + (b - a) * clamp01(t);
      }
      float inverse_lerp(const float a, const float b, const float value) {
        return a == b ? 0.f : clamp01((value - a) / (b - a));
      }
      float remap(const float value, const float from_min, const float from_max, const float to_min, const float to_max) {
        return from_min == from_max ? to_min : to_min + (value - from_min) / (from_max - from_min) * (to_max - to_min);
      }
      float smooth_step(const float a, const float b, const float t) {
        const float held = clamp01(t);
        return lerp_unclamped(a, b, held * held * (3.f - 2.f * held));
      }
      float move_towards(const float current, const float target, const float max_delta) {
        return std::abs(target - current) <= max_delta ? target : current + sign(target - current) * max_delta;
      }
      float repeat(const float t, const float length) {
        return length == 0.f ? 0.f : clamp(t - std::floor(t / length) * length, 0.f, length);
      }
      float ping_pong(const float t, const float length) {
        return length - std::abs(repeat(t, length * 2.f) - length);
      }
      float delta_angle(const float current, const float target) {
        const float delta = repeat(target - current, 360.f);
        return delta > 180.f ? delta - 360.f : delta;
      }
      float lerp_angle(const float a, const float b, const float t) {
        return a + delta_angle(a, b) * clamp01(t);
      }
      bool approximately(const float a, const float b) {
        return std::abs(a - b) <= 1e-6f * std::max(1.f, std::max(std::abs(a), std::abs(b)));
      }

    }  // namespace mathf

    glm::vec4 from_hsv(const float hue, const float saturation, const float value) {
      const float sixth = mathf::repeat(hue, 1.f) * 6.f;
      const float part = sixth - std::floor(sixth);
      const float p = value * (1.f - saturation);
      const float q = value * (1.f - saturation * part);
      const float t = value * (1.f - saturation * (1.f - part));
      switch (static_cast<int32_t>(std::floor(sixth)) % 6) {
        case 0: return { value, t, p, 1.f };
        case 1: return { q, value, p, 1.f };
        case 2: return { p, value, t, 1.f };
        case 3: return { p, q, value, 1.f };
        case 4: return { t, p, value, 1.f };
        default: return { value, p, q, 1.f };
      }
    }

    /// a colour by its name, made new each time it is asked for: what a script changes
    ///  of one is not changed for the next that asks
    sol::object named_color(sol::this_state lua, const sol::table&, const std::string& name) {
      struct named {
        std::string_view name;
        glm::vec4 color;
      };
      constexpr static named kColors[] = {
        { "White", { 1.f, 1.f, 1.f, 1.f } },
        { "Black", { 0.f, 0.f, 0.f, 1.f } },
        { "Red", { 1.f, 0.f, 0.f, 1.f } },
        { "Green", { 0.f, 1.f, 0.f, 1.f } },
        { "Blue", { 0.f, 0.f, 1.f, 1.f } },
        { "Yellow", { 1.f, 1.f, 0.f, 1.f } },
        { "Cyan", { 0.f, 1.f, 1.f, 1.f } },
        { "Magenta", { 1.f, 0.f, 1.f, 1.f } },
        { "Gray", { 0.5f, 0.5f, 0.5f, 1.f } },
        { "Clear", { 0.f, 0.f, 0.f, 0.f } },
      };
      const auto found = std::ranges::find(kColors, std::string_view{ name }, &named::name);
      return found != std::end(kColors) ? sol::make_object(lua, found->color) : sol::make_object(lua, sol::lua_nil);
    }

    void bind_ray_plane_bounds(sol::state& lua_state) {
      lua_state.new_usertype<plane>(
        "Plane", sol::constructors<plane(), plane(const glm::vec3&, const glm::vec3&)>(),
        "normal", &plane::normal,
        "distance", &plane::distance,
        "DistanceTo", &plane::distance_to_point,
        "ClosestPoint", [](const plane& self, const glm::vec3& point) -> glm::vec3 { return point - self.normal * self.distance_to_point(point); });

      lua_state.new_usertype<bounding_box>(
        "Bounds", sol::constructors<bounding_box(const glm::vec3&, const glm::vec3&)>(),
        "min", &bounding_box::min,
        "max", &bounding_box::max,
        "Center", [](const bounding_box& self) -> glm::vec3 { return (self.min + self.max) * 0.5f; },
        "Size", [](const bounding_box& self) -> glm::vec3 { return self.max - self.min; },
        "Contains", &bounding_box::contains,
        "Intersects", [](const bounding_box& self, const bounding_box& other) -> bool { return self.intersects(other); },
        "Encapsulate", [](const bounding_box& self, const glm::vec3& point) -> bounding_box { return { glm::min(self.min, point), glm::max(self.max, point) }; });

      /// the engine's ray is of length one: a direction given longer is cut to that
      lua_state.new_usertype<ray>(
        "Ray", sol::constructors<ray(const glm::vec3&, const glm::vec3&)>(),
        "origin", &ray::origin,
        "direction", &ray::direction,
        "GetPoint", [](const ray& self, const float distance) -> glm::vec3 { return self.origin + self.direction * distance; },
        "HitPlane", [](const ray& self, const plane& met) -> opt<float> { return ray_plane_distance(self, met); },
        "HitBounds", [](const ray& self, const bounding_box& met) -> opt<float> { return ray_box_distance(self, met); });

      without_finalizer<plane>(lua_state);
      without_finalizer<bounding_box>(lua_state);
      without_finalizer<ray>(lua_state);
    }

    void bind_mat4(sol::state& lua_state) {
      sol::usertype<glm::mat4> mat4_type = lua_state["mat4"];
      mat4_type.set_function("Transpose", [](const glm::mat4& self) -> glm::mat4 { return glm::transpose(self); });
      mat4_type.set_function("Inverse", [](const glm::mat4& self) -> glm::mat4 { return glm::inverse(self); });
      mat4_type.set_function("Determinant", [](const glm::mat4& self) -> float { return glm::determinant(self); });
      mat4_type.set_function("TransformPoint", [](const glm::mat4& self, const glm::vec3& point) -> glm::vec3 { return glm::vec3{ self * glm::vec4{ point, 1.f } }; });
      mat4_type.set_function("TransformDirection", [](const glm::mat4& self, const glm::vec3& direction) -> glm::vec3 { return glm::vec3{ self * glm::vec4{ direction, 0.f } }; });
      /// a place, a turn and a size, for a matrix that was made of the three
      mat4_type.set_function("Decompose", [](const glm::mat4& self) -> std::tuple<glm::vec3, glm::quat, glm::vec3> {
        const glm::vec3 scale{ glm::length(glm::vec3{ self[0] }), glm::length(glm::vec3{ self[1] }), glm::length(glm::vec3{ self[2] }) };
        const glm::mat3 turn{ scale.x > 0.f ? glm::vec3{ self[0] } / scale.x : glm::vec3{ 1.f, 0.f, 0.f }, scale.y > 0.f ? glm::vec3{ self[1] } / scale.y : glm::vec3{ 0.f, 1.f, 0.f },
                              scale.z > 0.f ? glm::vec3{ self[2] } / scale.z : glm::vec3{ 0.f, 0.f, 1.f } };
        return { glm::vec3{ self[3] }, glm::quat_cast(turn), scale };
      });
      mat4_type.set_function("Identity", []() -> glm::mat4 { return glm::mat4{ 1.f }; });
      mat4_type.set_function("Translate", [](const glm::vec3& by) -> glm::mat4 {
        glm::mat4 made{ 1.f };
        made[3] = glm::vec4{ by, 1.f };
        return made;
      });
      mat4_type.set_function("Rotate", [](const glm::quat& by) -> glm::mat4 { return glm::mat4_cast(by); });
      mat4_type.set_function("Scale", [](const glm::vec3& by) -> glm::mat4 {
        glm::mat4 made{ 1.f };
        made[0][0] = by.x;
        made[1][1] = by.y;
        made[2][2] = by.z;
        return made;
      });
      mat4_type.set_function("TRS", [](const glm::vec3& position, const glm::quat& rotation, const glm::vec3& scale) -> glm::mat4 {
        glm::mat4 made = glm::mat4_cast(rotation);
        made[0] *= scale.x;
        made[1] *= scale.y;
        made[2] *= scale.z;
        made[3] = glm::vec4{ position, 1.f };
        return made;
      });
      lua_state["Mat4"] = lua_state["mat4"];
    }

    void bind_random(sol::state& lua_state) {
      lua_state.new_usertype<seeded_random>(
        "Random",
        sol::factories([]() -> seeded_random { return seeded_random{ 0 }; }, [](const int64_t seed) -> seeded_random { return seeded_random{ static_cast<uint64_t>(seed) }; }),
        "Seed", [](seeded_random& self, const int64_t seed) { self.seed(static_cast<uint64_t>(seed)); },
        "Float", &seeded_random::next_float,
        "Range", &seeded_random::range,
        "RangeInt", &seeded_random::range_int,
        /// the one a program's 'math' rows draw from too
        "Shared", []() -> seeded_random* { return &script_random::shared(); });
    }

    /// a colour is the four numbers a Vec4 is, so it goes wherever one does
    void bind_color(sol::state& lua_state) {
      sol::table color = lua_state.create_named_table("Color");
      color.set_function("new", sol::overload([](const float r, const float g, const float b) -> glm::vec4 { return { r, g, b, 1.f }; }, [](const float r, const float g, const float b, const float a) -> glm::vec4 { return { r, g, b, a }; }));
      color.set_function("FromBytes", sol::overload([](const int32_t r, const int32_t g, const int32_t b) -> glm::vec4 { return { r / 255.f, g / 255.f, b / 255.f, 1.f }; }, [](const int32_t r, const int32_t g, const int32_t b, const int32_t a) -> glm::vec4 { return { r / 255.f, g / 255.f, b / 255.f, a / 255.f }; }));
      color.set_function("FromHSV", &from_hsv);
      color.set_function("Lerp", [](const glm::vec4& a, const glm::vec4& b, const float t) -> glm::vec4 { return a + (b - a) * mathf::clamp01(t); });
      color.set_function("WithAlpha", [](const glm::vec4& of, const float alpha) -> glm::vec4 { return { of.x, of.y, of.z, alpha }; });
      color.set_function("RGB", [](const glm::vec4& of) -> glm::vec3 { return glm::vec3{ of }; });
      sol::table named = lua_state.create_table();
      named.set_function(sol::meta_function::index, &named_color);
      color[sol::metatable_key] = named;
    }

    void bind_mathf(sol::state& lua_state) {
      sol::table table = lua_state.create_named_table("Mathf");
      table["kPi"] = glm::pi<float>();
      table["kTau"] = glm::two_pi<float>();
      table["kDegToRad"] = glm::pi<float>() / 180.f;
      table["kRadToDeg"] = 180.f / glm::pi<float>();
      table.set_function("Abs", [](const float value) -> float { return std::abs(value); });
      table.set_function("Sign", &mathf::sign);
      table.set_function("Min", [](const float a, const float b) -> float { return a < b ? a : b; });
      table.set_function("Max", [](const float a, const float b) -> float { return a > b ? a : b; });
      table.set_function("Clamp", &mathf::clamp);
      table.set_function("Clamp01", &mathf::clamp01);
      table.set_function("Floor", [](const float value) -> float { return std::floor(value); });
      table.set_function("Ceil", [](const float value) -> float { return std::ceil(value); });
      table.set_function("Round", [](const float value) -> float { return std::round(value); });
      table.set_function("Sqrt", [](const float value) -> float { return std::sqrt(value); });
      table.set_function("Pow", [](const float value, const float power) -> float { return std::pow(value, power); });
      table.set_function("Sin", [](const float radians) -> float { return std::sin(radians); });
      table.set_function("Cos", [](const float radians) -> float { return std::cos(radians); });
      table.set_function("Tan", [](const float radians) -> float { return std::tan(radians); });
      table.set_function("Asin", [](const float value) -> float { return std::asin(value); });
      table.set_function("Acos", [](const float value) -> float { return std::acos(value); });
      table.set_function("Atan", [](const float value) -> float { return std::atan(value); });
      table.set_function("Atan2", [](const float y, const float x) -> float { return std::atan2(y, x); });
      table.set_function("Radians", [](const float degrees) -> float { return glm::radians(degrees); });
      table.set_function("Degrees", [](const float radians) -> float { return glm::degrees(radians); });
      table.set_function("Lerp", &mathf::lerp);
      table.set_function("LerpUnclamped", &mathf::lerp_unclamped);
      table.set_function("InverseLerp", &mathf::inverse_lerp);
      table.set_function("Remap", &mathf::remap);
      table.set_function("SmoothStep", &mathf::smooth_step);
      table.set_function("MoveTowards", &mathf::move_towards);
      table.set_function("Repeat", &mathf::repeat);
      table.set_function("PingPong", &mathf::ping_pong);
      table.set_function("DeltaAngle", &mathf::delta_angle);
      table.set_function("LerpAngle", &mathf::lerp_angle);
      table.set_function("Approximately", &mathf::approximately);
    }

  }  // namespace

  void bind_script_maths(sol::state& lua_state) {
    PROFILE_SECTION("bind_script_maths");
    bind_ray_plane_bounds(lua_state);
    bind_mat4(lua_state);
    bind_random(lua_state);
    bind_color(lua_state);
    bind_mathf(lua_state);
  }

}  // namespace other
