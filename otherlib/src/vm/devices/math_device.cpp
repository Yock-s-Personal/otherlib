/**
 * \file vm/devices/math_device.cpp
 **/
#include "vm/devices/math_device.hpp"

#include <algorithm>
#include <cmath>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "math/euler.hpp"

#include "scripting/script_random.hpp"
#include "vm/vm_error.hpp"

namespace other {
  namespace {

    using dk = device_value_kind;
    using md = math_device;

    /// a number is worked out as a float, which is what C#'s Mathf works in
    float number(const device_call& call, const size_t index) {
      return static_cast<float>(call.decimal(index));
    }
    glm::vec2 vec2_of(const device_call& call, const size_t index) {
      const float* parts = call.arguments[index].components;
      return { parts[0], parts[1] };
    }
    glm::vec3 vec3_of(const device_call& call, const size_t index) {
      const float* parts = call.arguments[index].components;
      return { parts[0], parts[1], parts[2] };
    }
    glm::quat quat_of(const device_call& call, const size_t index) {
      const float* parts = call.arguments[index].components;
      return glm::quat{ parts[3], parts[0], parts[1], parts[2] };
    }

    void give(device_call& call, const float value) {
      call.give_decimal(value);
    }
    void give(device_call& call, const glm::vec2& value) {
      call.result = { .kind = dk::VEC2 };
      call.result.components[0] = value.x;
      call.result.components[1] = value.y;
    }
    void give(device_call& call, const glm::vec3& value) {
      call.result = { .kind = dk::VEC3 };
      call.result.components[0] = value.x;
      call.result.components[1] = value.y;
      call.result.components[2] = value.z;
    }
    void give(device_call& call, const glm::quat& value) {
      call.result = { .kind = dk::QUAT };
      call.result.components[0] = value.x;
      call.result.components[1] = value.y;
      call.result.components[2] = value.z;
      call.result.components[3] = value.w;
    }

    /// a vector of no length has no direction: it is given back as zeros
    template <typename V>
    V unit(const V& value) {
      const float length = glm::length(value);
      return length > 0.f ? value / length : V{ 0.f };
    }

    float held_between(const float value, const float least, const float most) {
      return std::min(std::max(value, least), most);
    }

    void sin_of(command_device&, device_call& call) { give(call, std::sin(number(call, 0))); }
    void cos_of(command_device&, device_call& call) { give(call, std::cos(number(call, 0))); }
    void tan_of(command_device&, device_call& call) { give(call, std::tan(number(call, 0))); }
    void asin_of(command_device&, device_call& call) { give(call, std::asin(number(call, 0))); }
    void acos_of(command_device&, device_call& call) { give(call, std::acos(number(call, 0))); }
    void atan_of(command_device&, device_call& call) { give(call, std::atan(number(call, 0))); }
    void atan2_of(command_device&, device_call& call) { give(call, std::atan2(number(call, 0), number(call, 1))); }
    void radians_of(command_device&, device_call& call) { give(call, glm::radians(number(call, 0))); }
    void degrees_of(command_device&, device_call& call) { give(call, glm::degrees(number(call, 0))); }
    void sqrt_of(command_device&, device_call& call) { give(call, std::sqrt(number(call, 0))); }
    void pow_of(command_device&, device_call& call) { give(call, std::pow(number(call, 0), number(call, 1))); }
    void abs_of(command_device&, device_call& call) { give(call, std::abs(number(call, 0))); }
    void min_of(command_device&, device_call& call) { give(call, std::min(number(call, 0), number(call, 1))); }
    void max_of(command_device&, device_call& call) { give(call, std::max(number(call, 0), number(call, 1))); }
    void clamp_of(command_device&, device_call& call) { give(call, held_between(number(call, 0), number(call, 1), number(call, 2))); }
    void floor_of(command_device&, device_call& call) { give(call, std::floor(number(call, 0))); }
    void ceil_of(command_device&, device_call& call) { give(call, std::ceil(number(call, 0))); }
    void round_of(command_device&, device_call& call) { give(call, std::round(number(call, 0))); }

    void sign_of(command_device&, device_call& call) {
      const float value = number(call, 0);
      give(call, value > 0.f ? 1.f : (value < 0.f ? -1.f : 0.f));
    }

    /// how far from the first to the second is held from 0 to 1, in each blend
    void lerp_of(command_device&, device_call& call) {
      give(call, number(call, 0) + (number(call, 1) - number(call, 0)) * held_between(number(call, 2), 0.f, 1.f));
    }
    void lerp_vec3(command_device&, device_call& call) {
      give(call, vec3_of(call, 0) + (vec3_of(call, 1) - vec3_of(call, 0)) * held_between(number(call, 2), 0.f, 1.f));
    }
    void lerp_vec2(command_device&, device_call& call) {
      give(call, vec2_of(call, 0) + (vec2_of(call, 1) - vec2_of(call, 0)) * held_between(number(call, 2), 0.f, 1.f));
    }

    void dot_of(command_device&, device_call& call) { give(call, glm::dot(vec3_of(call, 0), vec3_of(call, 1))); }
    void cross_of(command_device&, device_call& call) { give(call, glm::cross(vec3_of(call, 0), vec3_of(call, 1))); }
    void length_of(command_device&, device_call& call) { give(call, glm::length(vec3_of(call, 0))); }
    void distance_of(command_device&, device_call& call) { give(call, glm::distance(vec3_of(call, 0), vec3_of(call, 1))); }
    void normalize_of(command_device&, device_call& call) { give(call, unit(vec3_of(call, 0))); }
    void dot_vec2(command_device&, device_call& call) { give(call, glm::dot(vec2_of(call, 0), vec2_of(call, 1))); }
    void length_vec2(command_device&, device_call& call) { give(call, glm::length(vec2_of(call, 0))); }
    void distance_vec2(command_device&, device_call& call) { give(call, glm::distance(vec2_of(call, 0), vec2_of(call, 1))); }
    void normalize_vec2(command_device&, device_call& call) { give(call, unit(vec2_of(call, 0))); }

    void quat_of_euler(command_device&, device_call& call) { give(call, quat_from_euler(vec3_of(call, 0))); }
    void euler_of_quat(command_device&, device_call& call) { give(call, euler_from_quat(quat_of(call, 0))); }
    void rotate_by(command_device&, device_call& call) { give(call, quat_of(call, 0) * vec3_of(call, 1)); }

    void angle_axis(command_device&, device_call& call) {
      const glm::vec3 axis = unit(vec3_of(call, 1));
      give(call, axis == glm::vec3{ 0.f } ? glm::quat{ 1.f, 0.f, 0.f, 0.f } : glm::angleAxis(glm::radians(number(call, 0)), axis));
    }

    void seed(command_device&, device_call& call) { script_random::shared().seed(static_cast<uint64_t>(call.integer(0))); }
    void random(command_device&, device_call& call) { give(call, script_random::shared().next_float()); }
    void random_range(command_device&, device_call& call) { give(call, script_random::shared().range(number(call, 0), number(call, 1))); }
    void random_int(command_device&, device_call& call) { call.give_integer(script_random::shared().range_int(call.integer(0), call.integer(1))); }

    constexpr value_descriptor kNothing = { dk::NOTHING, "nothing" };
    constexpr value_descriptor kNumber = { dk::DECIMAL, "number" };
    constexpr value_descriptor kWhole = { dk::INTEGER, "whole" };
    constexpr value_descriptor kVec2 = { dk::VEC2, "vector" };
    constexpr value_descriptor kVec3 = { dk::VEC3, "vector" };
    constexpr value_descriptor kQuat = { dk::QUAT, "turn" };

    constexpr value_descriptor kValue[] = { { dk::DECIMAL, "value" } };
    constexpr value_descriptor kUpAcross[] = { { dk::DECIMAL, "y" }, { dk::DECIMAL, "x" } };
    constexpr value_descriptor kValuePower[] = { { dk::DECIMAL, "value" }, { dk::DECIMAL, "power" } };
    constexpr value_descriptor kTwo[] = { { dk::DECIMAL, "a" }, { dk::DECIMAL, "b" } };
    constexpr value_descriptor kHeld[] = { { dk::DECIMAL, "value" }, { dk::DECIMAL, "min" }, { dk::DECIMAL, "max" } };
    constexpr value_descriptor kBlend[] = { { dk::DECIMAL, "a" }, { dk::DECIMAL, "b" }, { dk::DECIMAL, "t" } };
    constexpr value_descriptor kOneVec3[] = { { dk::VEC3, "a" } };
    constexpr value_descriptor kTwoVec3[] = { { dk::VEC3, "a" }, { dk::VEC3, "b" } };
    constexpr value_descriptor kBlendVec3[] = { { dk::VEC3, "a" }, { dk::VEC3, "b" }, { dk::DECIMAL, "t" } };
    constexpr value_descriptor kOneVec2[] = { { dk::VEC2, "a" } };
    constexpr value_descriptor kTwoVec2[] = { { dk::VEC2, "a" }, { dk::VEC2, "b" } };
    constexpr value_descriptor kBlendVec2[] = { { dk::VEC2, "a" }, { dk::VEC2, "b" }, { dk::DECIMAL, "t" } };
    constexpr value_descriptor kDegrees[] = { { dk::VEC3, "degrees" } };
    constexpr value_descriptor kTurn[] = { { dk::QUAT, "turn" } };
    constexpr value_descriptor kAngleAxis[] = { { dk::DECIMAL, "degrees" }, { dk::VEC3, "axis" } };
    constexpr value_descriptor kTurnVector[] = { { dk::QUAT, "turn" }, { dk::VEC3, "vector" } };
    constexpr value_descriptor kSeed[] = { { dk::INTEGER, "seed" } };
    constexpr value_descriptor kRange[] = { { dk::DECIMAL, "min" }, { dk::DECIMAL, "max" } };
    constexpr value_descriptor kWholeRange[] = { { dk::INTEGER, "min" }, { dk::INTEGER, "max" } };

    // clang-format off
    constexpr function_descriptor kFunctions[] = {
      { md::SIN,             "sin",             kValue,      kNumber,  &sin_of,         VM_SE_PURE },
      { md::COS,             "cos",             kValue,      kNumber,  &cos_of,         VM_SE_PURE },
      { md::TAN,             "tan",             kValue,      kNumber,  &tan_of,         VM_SE_PURE },
      { md::ASIN,            "asin",            kValue,      kNumber,  &asin_of,        VM_SE_PURE },
      { md::ACOS,            "acos",            kValue,      kNumber,  &acos_of,        VM_SE_PURE },
      { md::ATAN,            "atan",            kValue,      kNumber,  &atan_of,        VM_SE_PURE },
      { md::ATAN2,           "atan2",           kUpAcross,   kNumber,  &atan2_of,       VM_SE_PURE },
      { md::RADIANS,         "radians",         kValue,      kNumber,  &radians_of,     VM_SE_PURE },
      { md::DEGREES,         "degrees",         kValue,      kNumber,  &degrees_of,     VM_SE_PURE },
      { md::SQRT,            "sqrt",            kValue,      kNumber,  &sqrt_of,        VM_SE_PURE },
      { md::POW,             "pow",             kValuePower, kNumber,  &pow_of,         VM_SE_PURE },
      { md::ABS,             "abs",             kValue,      kNumber,  &abs_of,         VM_SE_PURE },
      { md::SIGN,            "sign",            kValue,      kNumber,  &sign_of,        VM_SE_PURE },
      { md::MIN,             "min",             kTwo,        kNumber,  &min_of,         VM_SE_PURE },
      { md::MAX,             "max",             kTwo,        kNumber,  &max_of,         VM_SE_PURE },
      { md::CLAMP,           "clamp",           kHeld,       kNumber,  &clamp_of,       VM_SE_PURE },
      { md::FLOOR,           "floor",           kValue,      kNumber,  &floor_of,       VM_SE_PURE },
      { md::CEIL,            "ceil",            kValue,      kNumber,  &ceil_of,        VM_SE_PURE },
      { md::ROUND,           "round",           kValue,      kNumber,  &round_of,       VM_SE_PURE },
      { md::LERP,            "lerp",            kBlend,      kNumber,  &lerp_of,        VM_SE_PURE },
      { md::DOT,             "dot",             kTwoVec3,    kNumber,  &dot_of,         VM_SE_PURE },
      { md::CROSS,           "cross",           kTwoVec3,    kVec3,    &cross_of,       VM_SE_PURE },
      { md::LENGTH,          "length",          kOneVec3,    kNumber,  &length_of,      VM_SE_PURE },
      { md::DISTANCE,        "distance",        kTwoVec3,    kNumber,  &distance_of,    VM_SE_PURE },
      { md::NORMALIZE,       "normalize",       kOneVec3,    kVec3,    &normalize_of,   VM_SE_PURE },
      { md::LERP_VEC3,       "lerp_vec3",       kBlendVec3,  kVec3,    &lerp_vec3,      VM_SE_PURE },
      { md::DOT_VEC2,        "dot_vec2",        kTwoVec2,    kNumber,  &dot_vec2,       VM_SE_PURE },
      { md::LENGTH_VEC2,     "length_vec2",     kOneVec2,    kNumber,  &length_vec2,    VM_SE_PURE },
      { md::DISTANCE_VEC2,   "distance_vec2",   kTwoVec2,    kNumber,  &distance_vec2,  VM_SE_PURE },
      { md::NORMALIZE_VEC2,  "normalize_vec2",  kOneVec2,    kVec2,    &normalize_vec2, VM_SE_PURE },
      { md::LERP_VEC2,       "lerp_vec2",       kBlendVec2,  kVec2,    &lerp_vec2,      VM_SE_PURE },
      { md::QUAT_FROM_EULER, "quat_from_euler", kDegrees,    kQuat,    &quat_of_euler,  VM_SE_PURE },
      { md::EULER_FROM_QUAT, "euler_from_quat", kTurn,       kVec3,    &euler_of_quat,  VM_SE_PURE },
      { md::ANGLE_AXIS,      "angle_axis",      kAngleAxis,  kQuat,    &angle_axis,     VM_SE_PURE },
      { md::ROTATE,          "rotate",          kTurnVector, kVec3,    &rotate_by,      VM_SE_PURE },
      { md::SEED,            "seed",            kSeed,       kNothing, &seed,           VM_SE_WRITES_HOST },
      { md::RANDOM,          "random",          {},          kNumber,  &random,         VM_SE_WRITES_HOST },
      { md::RANDOM_RANGE,    "random_range",    kRange,      kNumber,  &random_range,   VM_SE_WRITES_HOST },
      { md::RANDOM_INT,      "random_int",      kWholeRange, kWhole,   &random_int,     VM_SE_WRITES_HOST },
    };
    // clang-format on

  }  // namespace

  std::span<const function_descriptor> math_device::functions() const {
    return kFunctions;
  }

}  // namespace other
