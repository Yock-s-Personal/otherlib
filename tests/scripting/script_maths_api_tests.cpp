/**
 * \file tests/scripting/script_maths_api_tests.cpp
 *
 * the maths a script has beside its vectors, held against the engine's own and across the
 * three languages: matrices, numbers from a seed, where a ray meets a plane and a box,
 * colours, and each row of the 'math' device beside C#'s Mathf
 **/
#include <array>
#include <cmath>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "math/bounding_box.hpp"
#include "math/euler.hpp"
#include "math/plane.hpp"
#include "math/ray.hpp"
#include "math/seeded_random.hpp"

#include "script_api_tests.hpp"

namespace other {
  namespace {

    constexpr float kNear = 2e-5f;

    /// the two matrices and the point the probe works from, as the engine makes them
    glm::mat4 made_of(const glm::vec3& position, const glm::quat& rotation, const glm::vec3& scale) {
      glm::mat4 made = glm::mat4_cast(rotation);
      made[0] *= scale.x;
      made[1] *= scale.y;
      made[2] *= scale.z;
      made[3] = glm::vec4{ position, 1.f };
      return made;
    }
    const glm::quat kTurnA = glm::angleAxis(glm::radians(40.f), glm::normalize(glm::vec3{ 0.f, 1.f, 1.f }));
    const glm::quat kTurnB = glm::angleAxis(glm::radians(120.f), glm::normalize(glm::vec3{ 1.f, 2.f, -1.f }));
    const glm::mat4 kA = made_of({ 3.f, -2.f, 7.f }, kTurnA, { 2.f, 0.5f, 3.f });
    const glm::mat4 kB = made_of({ -1.f, 4.f, 0.5f }, kTurnB, { 1.f, 2.f, 1.5f });
    constexpr glm::vec3 kP = { 1.5f, -2.f, 0.25f };

    /// the same in Lua
    constexpr std::string_view kLuaMatrices =
      "local T = Other:Tell()\n"
      "local function turn(degrees, axis) local h = math.rad(degrees) * 0.5 local a = axis:normalized() * math.sin(h) return Quat.new(math.cos(h), a.x, a.y, a.z) end\n"
      "local A = Mat4.TRS(Vec3.new(3, -2, 7), turn(40, Vec3.new(0, 1, 1)), Vec3.new(2, 0.5, 3))\n"
      "local B = Mat4.TRS(Vec3.new(-1, 4, 0.5), turn(120, Vec3.new(1, 2, -1)), Vec3.new(1, 2, 1.5))\n"
      "local P = Vec3.new(1.5, -2, 0.25)\n";

    struct line {
      glm::vec3 from;
      glm::vec3 way;
      glm::vec3 on;
      glm::vec3 facing;
      glm::vec3 least;
      glm::vec3 most;
    };
    constexpr line kLines[] = {
      { { 0.f, 5.f, 0.f }, { 0.f, -1.f, 0.f }, { 0.f, 1.f, 0.f }, { 0.f, 1.f, 0.f }, { -1.f, -1.f, -1.f }, { 1.f, 1.f, 1.f } },
      { { 0.f, 5.f, 0.f }, { 0.f, 1.f, 0.f }, { 0.f, 1.f, 0.f }, { 0.f, 1.f, 0.f }, { -1.f, -1.f, -1.f }, { 1.f, 1.f, 1.f } },
      { { 0.5f, 0.5f, 0.5f }, { 1.f, 0.f, 0.f }, { 0.f, 1.f, 0.f }, { 0.f, 1.f, 0.f }, { -1.f, -1.f, -1.f }, { 1.f, 1.f, 1.f } },
      { { -4.f, 2.f, -3.f }, { 4.f, -1.5f, 3.f }, { 0.f, 0.5f, 0.f }, { 1.f, 2.f, 0.f }, { -1.f, -1.f, -1.f }, { 1.f, 1.f, 1.f } },
      { { 5.f, 0.5f, 0.f }, { -1.f, 0.f, 0.f }, { 2.f, 0.f, 0.f }, { 1.f, 0.f, 0.f }, { -1.f, -1.f, -1.f }, { 1.f, 1.f, 1.f } },
      { { 5.f, 3.f, 0.f }, { -1.f, 0.f, 0.f }, { 2.f, 0.f, 0.f }, { -1.f, 0.f, 0.f }, { -1.f, -1.f, -1.f }, { 1.f, 1.f, 1.f } },
    };

    std::string lua_vec3(const glm::vec3& v) {
      return std::format("Vec3.new({}, {}, {})", v.x, v.y, v.z);
    }

  }  // namespace

  class script_maths_api_tests : public script_api_test {
   protected:
    float matrix(const int32_t what, const int32_t index) {
      return csharp<float>("MathsApiProbe", "Matrix", what, index);
    }

    void expect_matrix(const int32_t what, const glm::mat4& wanted, const std::string_view name, const float near_enough = kNear) {
      for (int32_t i = 0; i < 16; ++i) {
        EXPECT_NEAR(matrix(what, i), wanted[i / 4][i % 4], near_enough * std::max(1.f, std::abs(wanted[i / 4][i % 4]))) << name << ", column " << i / 4 << " row " << i % 4;
      }
    }
    void expect_vec3(const int32_t what, const glm::vec3& wanted, const std::string_view name) {
      for (int32_t i = 0; i < 3; ++i) {
        EXPECT_NEAR(matrix(what, i), wanted[i], kNear * std::max(1.f, std::abs(wanted[i]))) << name << ", part " << i;
      }
    }

    static std::string whole_text(const double number) {
      return script_api::as_text(number);
    }
  };

  TEST_F(script_maths_api_tests, a_matrix_does_in_csharp_and_lua_what_the_engines_does) {
    expect_matrix(0, kA, "made of a place, a turn and a size");
    expect_matrix(1, kA * kB, "the product");
    expect_matrix(2, glm::inverse(kA), "the inverse");
    expect_matrix(3, glm::transpose(kA), "the transpose");
    expect_matrix(10, glm::mat4{ 1.f }, "a matrix by its inverse", 1e-4f);
    expect_vec3(4, glm::vec3{ kA * glm::vec4{ kP, 1.f } }, "a point carried");
    expect_vec3(5, glm::vec3{ kA * glm::vec4{ kP, 0.f } }, "a direction carried");
    expect_vec3(11, glm::vec3{ kA * glm::vec4{ kP, 1.f } }, "a matrix by four numbers");
    expect_vec3(6, { 3.f, -2.f, 7.f }, "the place it was made of");
    expect_vec3(8, { 2.f, 0.5f, 3.f }, "the size it was made of");
    const glm::quat read{ matrix(7, 3), matrix(7, 0), matrix(7, 1), matrix(7, 2) };
    EXPECT_GE(std::abs(glm::dot(read, kTurnA)), 1.f - 1e-4f) << "the turn it was made of";
    EXPECT_NEAR(matrix(9, 0), glm::determinant(kA), 1e-4f);

    /// Lua's are the engine's own, by the same names
    const glm::vec3 carried{ kA * glm::vec4{ kP, 1.f } };
    const glm::vec3 turned{ kA * glm::vec4{ kP, 0.f } };
    const glm::vec3 twice{ kA * kB * glm::vec4{ kP, 1.f } };
    const glm::vec3 back{ glm::inverse(kA) * glm::vec4{ kP, 1.f } };
    const std::vector<std::string> wanted = {
      text_of(carried),
      text_of(turned),
      text_of(twice),
      text_of(back),
      text_of(glm::vec3{ 3.f, -2.f, 7.f }),
      text_of(kTurnA * kP),
      text_of(glm::vec3{ 2.f, 0.5f, 3.f }),
      text_of(glm::determinant(kA)),
      text_of(glm::vec3{ 2.f, 4.f, 6.f }),
      text_of(glm::vec3{ 6.f, 7.f, 8.f }),
    };
    const std::vector<std::string> told = lua_tells(std::format("{}{}", kLuaMatrices,
                                                                "T:Vec3(A:TransformPoint(P))\n"
                                                                "T:Vec3(A:TransformDirection(P))\n"
                                                                "T:Vec3((A * B):TransformPoint(P))\n"
                                                                "T:Vec3(A:Inverse():TransformPoint(P))\n"
                                                                "local place, rotation, size = A:Decompose()\n"
                                                                "T:Vec3(place)\nT:Vec3(rotation * P)\nT:Vec3(size)\n"
                                                                "T:Number(A:Determinant())\n"
                                                                "T:Vec3(Mat4.Scale(Vec3.new(2, 2, 2)):TransformPoint(Vec3.new(1, 2, 3)))\n"
                                                                "T:Vec3((Mat4.Translate(Vec3.new(5, 5, 5)) * Mat4.Identity()):TransformPoint(Vec3.new(1, 2, 3)))\n"));
    EXPECT_EQ(told, wanted);
  }

  TEST_F(script_maths_api_tests, the_same_seed_gives_the_same_numbers_in_the_three) {
    constexpr int32_t kSeed = 42;
    constexpr size_t kDrawn = 10;

    seeded_random floats{ kSeed };
    seeded_random ranged{ kSeed };
    seeded_random wholes{ kSeed };
    std::vector<std::string> wanted_floats;
    std::vector<std::string> wanted_ranged;
    std::vector<std::string> wanted_wholes;
    for (size_t i = 0; i < kDrawn; ++i) {
      const float one = floats.next_float();
      const float between = ranged.range(2.f, 6.f);
      const int64_t whole = wholes.range_int(-5, 20);
      EXPECT_TRUE(one >= 0.f && one < 1.f);
      EXPECT_TRUE(between >= 2.f && between < 6.f);
      EXPECT_TRUE(whole >= -5 && whole < 20);
      /// C#'s is the generator written again: the same to the last bit
      EXPECT_EQ(csharp<float>("MathsApiProbe", "Draw", kSeed, static_cast<int32_t>(i), int32_t{ 0 }), one) << "float " << i;
      EXPECT_EQ(csharp<float>("MathsApiProbe", "Draw", kSeed, static_cast<int32_t>(i), int32_t{ 1 }), between) << "ranged " << i;
      EXPECT_EQ(csharp<float>("MathsApiProbe", "Draw", kSeed, static_cast<int32_t>(i), int32_t{ 2 }), static_cast<float>(whole)) << "whole " << i;
      /// told as whole numbers of the bits a float has, so that nothing is rounded away
      wanted_floats.push_back(whole_text(static_cast<double>(one) * 16777216.0));
      wanted_ranged.push_back(whole_text(static_cast<double>(between) * 1048576.0));
      wanted_wholes.push_back(std::format("{}", whole));
    }
    /// not all the same number, which a broken one would also give the three
    EXPECT_NE(wanted_floats[0], wanted_floats[1]);

    EXPECT_EQ(lua_tells("local T, r = Other:Tell(), Random.new(42)\nfor i = 1, 10 do T:Number(r:Float() * 16777216) end"), wanted_floats);
    EXPECT_EQ(lua_tells("local T, r = Other:Tell(), Random.new(42)\nfor i = 1, 10 do T:Number(r:Range(2, 6) * 1048576) end"), wanted_ranged);
    EXPECT_EQ(lua_tells("local T, r = Other:Tell(), Random.new(42)\nfor i = 1, 10 do T:Whole(r:RangeInt(-5, 20)) end"), wanted_wholes);

    EXPECT_EQ(program_tells("math seed 42\nlet i = 0\nwhile (i < 10) {\n  tell number (math.random() * 16777216.0)\n  i = i + 1\n}\n"), wanted_floats) << said;
    EXPECT_EQ(program_tells("math seed 42\nlet i = 0\nwhile (i < 10) {\n  tell number (math.random_range(2.0, 6.0) * 1048576.0)\n  i = i + 1\n}\n"), wanted_ranged) << said;
    EXPECT_EQ(program_tells("math seed 42\nlet i = 0\nwhile (i < 10) {\n  tell whole math.random_int(0 - 5, 20)\n  i = i + 1\n}\n"), wanted_wholes) << said;

    /// Lua's shared one is the one a program draws from: one goes on where the other stopped
    EXPECT_EQ(lua_tells("local T, r = Other:Tell(), Random.Shared()\nr:Seed(42)\nT:Number(r:Float() * 16777216)\nT:Number(r:Float() * 16777216)"),
              (std::vector<std::string>{ wanted_floats[0], wanted_floats[1] }));
    EXPECT_EQ(program_tells("tell number (math.random() * 16777216.0)\n"), std::vector<std::string>{ wanted_floats[2] }) << said;
  }

  TEST_F(script_maths_api_tests, a_ray_meets_a_plane_and_a_box_the_same_in_csharp_and_lua) {
    int32_t which = 0;
    size_t met_plane = 0;
    size_t met_box = 0;
    for (const line& asked : kLines) {
      const ray along{ asked.from, asked.way };
      const opt<float> on_plane = ray_plane_distance(along, plane{ asked.on, asked.facing });
      const opt<float> in_box = ray_box_distance(along, bounding_box{ asked.least, asked.most });
      met_plane += on_plane.has_value() ? 1 : 0;
      met_box += in_box.has_value() ? 1 : 0;

      EXPECT_NEAR(csharp<float>("MathsApiProbe", "RayHit", which, int32_t{ 0 }), on_plane.value_or(-1.f), kNear * 10.f) << "line " << which << " and its plane";
      EXPECT_NEAR(csharp<float>("MathsApiProbe", "RayHit", which, int32_t{ 1 }), in_box.value_or(-1.f), kNear * 10.f) << "line " << which << " and its box";

      const std::vector<std::string> told = lua_tells(std::format(
        "local T = Other:Tell()\n"
        "local along = Ray.new({}, {})\n"
        "local on = along:HitPlane(Plane.new({}, {}))\n"
        "local into = along:HitBounds(Bounds.new({}, {}))\n"
        "T:Number(on or -1)\nT:Number(into or -1)\n"
        "if on ~= nil then T:Vec3(along:GetPoint(on)) end\n",
        lua_vec3(asked.from), lua_vec3(asked.way), lua_vec3(asked.on), lua_vec3(asked.facing), lua_vec3(asked.least), lua_vec3(asked.most)));
      std::vector<std::string> wanted = { text_of(on_plane.value_or(-1.f)), text_of(in_box.value_or(-1.f)) };
      if (on_plane.has_value()) {
        wanted.push_back(text_of(along.origin + along.direction * *on_plane));
      }
      EXPECT_EQ(told, wanted) << "line " << which;
      ++which;
    }
    /// the lines are of both kinds, or the test would hold nothing
    EXPECT_TRUE(met_plane > 0 && met_plane < std::size(kLines));
    EXPECT_TRUE(met_box > 0 && met_box < std::size(kLines));
  }

  TEST_F(script_maths_api_tests, a_plane_a_box_and_a_colour_are_the_same_in_csharp_and_lua) {
    const auto part = [this](const std::string_view method, const int32_t what, const int32_t index) -> float {
      return csharp<float>("MathsApiProbe", method, what, index);
    };
    const auto three = [&](const std::string_view method, const int32_t what) -> std::string {
      const std::array<float, 3> parts = { part(method, what, 0), part(method, what, 1), part(method, what, 2) };
      return script_api::as_text(parts.data(), 3);
    };
    const auto four = [&](const std::string_view method, const int32_t what) -> std::string {
      const std::array<float, 4> parts = { part(method, what, 0), part(method, what, 1), part(method, what, 2), part(method, what, 3) };
      return script_api::as_text(parts.data(), 4);
    };

    EXPECT_EQ(text_of(part("Shape", 0, 0)), "3.0000");
    EXPECT_EQ(three("Shape", 1), "[3.0000, 2.0000, -1.0000]");
    EXPECT_EQ(part("Shape", 2, 0), 1.f);
    EXPECT_EQ(three("Shape", 3), "[1.5000, 1.5000, 1.5000]");
    EXPECT_EQ(three("Shape", 4), "[5.0000, 7.0000, 9.0000]");
    EXPECT_EQ(three("Shape", 5), "[5.0000, 5.0000, 6.0000]");
    EXPECT_EQ(part("Shape", 6, 0), 1.f);
    const std::vector<std::string> shapes = lua_tells(
      "local T = Other:Tell()\n"
      "local plane = Plane.new(Vec3.new(0, 2, 0), Vec3.new(0, 2, 0))\n"
      "local box = Bounds.new(Vec3.new(-1, -2, -3), Vec3.new(4, 5, 6))\n"
      "local point, outside = Vec3.new(3, 5, -1), Vec3.new(5, 0, 0)\n"
      "T:Number(plane:DistanceTo(point))\nT:Vec3(plane:ClosestPoint(point))\n"
      "T:Flag(box:Contains(point))\nT:Flag(box:Contains(outside))\n"
      "T:Vec3(box:Center())\nT:Vec3(box:Size())\nT:Vec3(box:Encapsulate(outside).max)\n"
      "T:Flag(box:Intersects(Bounds.new(Vec3.new(3, 3, 3), Vec3.new(9, 9, 9))))\n"
      "T:Flag(box:Intersects(Bounds.new(Vec3.new(5, 6, 7), Vec3.new(9, 9, 9))))\n");
    EXPECT_EQ(shapes, (std::vector<std::string>{ text_of(part("Shape", 0, 0)), three("Shape", 1), "true", "false", three("Shape", 3), three("Shape", 4), three("Shape", 5), "true", "false" }));

    EXPECT_EQ(four("Colour", 0), "[1.0000, 0.0000, 0.0000, 1.0000]");
    EXPECT_EQ(four("Colour", 4), "[0.1000, 0.2000, 0.3000, 1.0000]");
    const std::vector<std::string> colours = lua_tells(
      "local T = Other:Tell()\n"
      "T:Vec4(Color.Red)\nT:Vec4(Color.FromHSV(0.6, 0.8, 0.9))\nT:Vec4(Color.Lerp(Color.Red, Color.Blue, 0.25))\nT:Vec4(Color.FromBytes(255, 128, 0, 64))\n"
      "T:Vec4(Color.new(0.1, 0.2, 0.3))\nT:Vec3(Color.RGB(Color.Yellow))\n"
      "local mine = Color.Red\nmine.x = 0\nT:Vec4(Color.Red)\nT:Flag(Color.NoSuchColour == nil)\n");
    EXPECT_EQ(colours, (std::vector<std::string>{ four("Colour", 0), four("Colour", 1), four("Colour", 2), four("Colour", 3), four("Colour", 4), "[1.0000, 1.0000, 0.0000]", four("Colour", 0), "true" }));
  }

  TEST_F(script_maths_api_tests, every_number_row_of_math_gives_what_mathf_does_in_csharp_and_lua) {
    struct row {
      std::string_view program;
      std::string_view lua;
    };
    constexpr row kRows[] = {
      { "math.sin(0.7)", "Mathf.Sin(0.7)" },
      { "math.cos(0.7)", "Mathf.Cos(0.7)" },
      { "math.tan(0.7)", "Mathf.Tan(0.7)" },
      { "math.asin(0.4)", "Mathf.Asin(0.4)" },
      { "math.acos(0.4)", "Mathf.Acos(0.4)" },
      { "math.atan(1.7)", "Mathf.Atan(1.7)" },
      { "math.atan2(1.2, 0.7)", "Mathf.Atan2(1.2, 0.7)" },
      { "math.radians(75.0)", "Mathf.Radians(75)" },
      { "math.degrees(1.2)", "Mathf.Degrees(1.2)" },
      { "math.sqrt(7.0)", "Mathf.Sqrt(7)" },
      { "math.pow(2.5, 3.0)", "Mathf.Pow(2.5, 3)" },
      { "math.abs(0.0 - 3.25)", "Mathf.Abs(-3.25)" },
      { "math.sign(0.0 - 2.0)", "Mathf.Sign(-2)" },
      { "math.min(2.0, 0.0 - 3.0)", "Mathf.Min(2, -3)" },
      { "math.max(2.0, 0.0 - 3.0)", "Mathf.Max(2, -3)" },
      { "math.clamp(5.0, 0.0 - 1.0, 2.0)", "Mathf.Clamp(5, -1, 2)" },
      { "math.floor(0.0 - 2.5)", "Mathf.Floor(-2.5)" },
      { "math.ceil(0.0 - 2.5)", "Mathf.Ceil(-2.5)" },
      { "math.round(2.5)", "Mathf.Round(2.5)" },
      { "math.lerp(2.0, 6.0, 0.25)", "Mathf.Lerp(2, 6, 0.25)" },
      { "math.lerp(2.0, 6.0, 1.5)", "Mathf.Lerp(2, 6, 1.5)" },
    };
    ASSERT_EQ(csharp<int32_t>("MathsApiProbe", "Numbers"), static_cast<int32_t>(std::size(kRows)));

    std::string program;
    std::string lua = "local T = Other:Tell()\n";
    std::vector<std::string> wanted;
    int32_t number = 0;
    for (const row& asked : kRows) {
      program += std::format("tell number {}\n", asked.program);
      lua += std::format("T:Number({})\n", asked.lua);
      wanted.push_back(text_of(csharp<float>("MathsApiProbe", "Number", number++)));
    }
    EXPECT_EQ(program_tells(program), wanted) << said;
    EXPECT_EQ(lua_tells(lua), wanted);

    /// the rest of Lua's Mathf, each beside the answer worked out by hand
    EXPECT_EQ(lua_tells("local T = Other:Tell()\n"
                        "T:Number(Mathf.Clamp01(1.5))\nT:Number(Mathf.LerpUnclamped(2, 6, 1.5))\nT:Number(Mathf.InverseLerp(2, 6, 3))\nT:Number(Mathf.Remap(5, 0, 10, 100, 200))\n"
                        "T:Number(Mathf.SmoothStep(0, 10, 0.5))\nT:Number(Mathf.MoveTowards(1, 5, 1.5))\nT:Number(Mathf.Repeat(7.5, 2))\nT:Number(Mathf.PingPong(3.5, 2))\n"
                        "T:Number(Mathf.DeltaAngle(350, 10))\nT:Number(Mathf.LerpAngle(350, 10, 0.5))\nT:Flag(Mathf.Approximately(0.1 + 0.2, 0.3))\nT:Number(Mathf.kPi)\n"),
              (std::vector<std::string>{ "1.0000", "8.0000", "0.2500", "150.0000", "5.0000", "2.5000", "1.5000", "0.5000", "20.0000", "360.0000", "true", "3.1416" }));
  }

  TEST_F(script_maths_api_tests, a_vector_and_a_rotation_are_made_in_lua_from_what_they_always_took) {
    const glm::quat degrees = quat_from_euler({ 30.f, 40.f, 50.f });
    const glm::quat between = glm::quat(glm::vec3{ 1.f, 0.f, 0.f }, glm::vec3{ 0.f, 1.f, 0.f });
    const std::array<float, 4> degrees_parts = { degrees.x, degrees.y, degrees.z, degrees.w };
    const std::array<float, 4> between_parts = { between.x, between.y, between.z, between.w };
    const std::array<float, 4> none = { 0.f, 0.f, 0.f, 0.f };
    const std::array<float, 4> written = { 2.f, 3.f, 4.f, 1.f };

    const std::vector<std::string> wanted = {
      script_api::as_text(none.data(), 2),
      script_api::as_text(std::array<float, 2>{ 2.f, 2.f }.data(), 2),
      script_api::as_text(std::array<float, 2>{ 1.f, 2.f }.data(), 2),
      text_of(glm::vec3{ 0.f }),
      text_of(glm::vec3{ 2.f }),
      text_of(glm::vec3{ 1.f, 2.f, 3.f }),
      text_of(glm::vec3{ 1.f, 2.f, 3.f }),
      script_api::as_text(none.data(), 4),
      script_api::as_text(std::array<float, 4>{ 2.f, 2.f, 2.f, 2.f }.data(), 4),
      script_api::as_text(std::array<float, 4>{ 1.f, 2.f, 3.f, 4.f }.data(), 4),
      script_api::as_text(none.data(), 4),
      script_api::as_text(written.data(), 4),
      script_api::as_text(written.data(), 4),
      script_api::as_text(degrees_parts.data(), 4),
      script_api::as_text(between_parts.data(), 4),
      script_api::as_text(written.data(), 4),
    };
    EXPECT_EQ(lua_tells("local T = Other:Tell()\n"
                        "T:Vec2(Vec2.new()) T:Vec2(Vec2.new(2)) T:Vec2(Vec2.new(1, 2))\n"
                        "T:Vec3(Vec3.new()) T:Vec3(Vec3.new(2)) T:Vec3(Vec3.new(1, 2, 3)) T:Vec3(Vec3:new(1, 2, 3))\n"
                        "T:Vec4(Vec4.new()) T:Vec4(Vec4.new(2)) T:Vec4(Vec4.new(1, 2, 3, 4))\n"
                        "T:Quat(Quat.new()) T:Quat(Quat.new(1, 2, 3, 4)) T:Quat(Quat.new(1, Vec3.new(2, 3, 4)))\n"
                        "T:Quat(Quat.new(Vec3.new(30, 40, 50))) T:Quat(Quat.new(Vec3.new(1, 0, 0), Vec3.new(0, 1, 0))) T:Quat(Quat:new(1, 2, 3, 4))\n"),
              wanted);

    /// what they never took is said, and not made into something
    EXPECT_NE(lua_error("local v = Vec3.new(1, 2)").find("Vec3.new takes nothing, one number or 3 numbers"), std::string::npos);
    EXPECT_NE(lua_error("local v = Vec3.new('1')").find("Vec3.new takes"), std::string::npos);
    EXPECT_NE(lua_error("local v = Vec2.new(Vec2.new())").find("Vec2.new takes"), std::string::npos);
    EXPECT_NE(lua_error("local v = Vec4.new(1, 2, 3)").find("Vec4.new takes"), std::string::npos);
    EXPECT_NE(lua_error("local q = Quat.new(1, 2, 3)").find("Quat.new takes"), std::string::npos);
    EXPECT_NE(lua_error("local q = Quat.new(Vec3.new(), 1)").find("Quat.new takes"), std::string::npos);
  }

  TEST_F(script_maths_api_tests, a_small_value_held_by_lua_has_no_finalizer) {
    /// one made by 'new', one an operator gave and one the engine gave: none is kept a
    ///  collection longer for a destructor that does nothing
    EXPECT_EQ(lua_tells("local T = Other:Tell()\n"
                        "local made = { Vec2.new(), Vec3.new(), Vec4.new(), Quat.new(), Vec3.new(1) + Vec3.new(2), Vec3.new(1) * 2, Quat.new() * Quat.new(),\n"
                        "  Mat4.TRS(Vec3.new(), Quat.new(1, 0, 0, 0), Vec3.new(1)), Plane.new(), Bounds.new(Vec3.new(), Vec3.new(1)), Ray.new(Vec3.new(), Vec3.new(1)) }\n"
                        "local with = 0\n"
                        "for _, value in ipairs(made) do if getmetatable(value).__gc ~= nil then with = with + 1 end end\n"
                        "T:Whole(#made) T:Whole(with)\n"),
              std::vector<std::string>({ "11", "0" }));
  }

  TEST_F(script_maths_api_tests, the_vector_and_turn_rows_of_math_give_what_the_engines_maths_does) {
    constexpr glm::vec3 a = { 1.f, 2.f, 3.f };
    constexpr glm::vec3 b = { 4.f, 0.5f, 6.f };
    constexpr glm::vec2 c = { 3.f, 4.f };
    constexpr glm::vec2 d = { 1.f, 0.5f };
    const glm::quat turn = quat_from_euler({ 30.f, 40.f, 50.f });
    const glm::quat about = glm::angleAxis(glm::radians(40.f), glm::normalize(glm::vec3{ 0.f, 1.f, 1.f }));
    const std::array<float, 4> turn_parts = { turn.x, turn.y, turn.z, turn.w };
    const std::array<float, 4> about_parts = { about.x, about.y, about.z, about.w };
    const glm::vec2 unit2 = glm::normalize(c);
    const glm::vec2 blend2 = glm::mix(c, d, 0.25f);

    const std::vector<std::string> wanted = {
      text_of(glm::dot(a, b)),
      text_of(glm::cross(a, b)),
      text_of(glm::length(a)),
      text_of(glm::distance(a, b)),
      text_of(glm::normalize(a)),
      text_of(glm::mix(a, b, 0.25f)),
      text_of(b),
      text_of(glm::dot(c, d)),
      text_of(glm::length(c)),
      text_of(glm::distance(c, d)),
      script_api::as_text(&unit2.x, 2),
      script_api::as_text(&blend2.x, 2),
      script_api::as_text(turn_parts.data(), 4),
      text_of(euler_from_quat(turn)),
      script_api::as_text(about_parts.data(), 4),
      text_of(turn * a),
      text_of(glm::vec3{ 0.f }),
    };
    EXPECT_EQ(program_tells("let a = [1.0, 2.0, 3.0]\nlet b = [4.0, 0.5, 6.0]\nlet c = [3.0, 4.0]\nlet d = [1.0, 0.5]\n"
                            "tell number math.dot(a, b)\ntell vec3 math.cross(a, b)\ntell number math.length(a)\ntell number math.distance(a, b)\n"
                            "tell vec3 math.normalize(a)\ntell vec3 math.lerp_vec3(a, b, 0.25)\ntell vec3 math.lerp_vec3(a, b, 4.0)\n"
                            "tell number math.dot_vec2(c, d)\ntell number math.length_vec2(c)\ntell number math.distance_vec2(c, d)\n"
                            "tell vec2 math.normalize_vec2(c)\ntell vec2 math.lerp_vec2(c, d, 0.25)\n"
                            "let turn = math.quat_from_euler([30.0, 40.0, 50.0])\ntell quat turn\ntell vec3 math.euler_from_quat(turn)\n"
                            "tell quat math.angle_axis(40.0, [0.0, 1.0, 1.0])\ntell vec3 math.rotate(turn, a)\n"
                            "tell vec3 math.normalize([0.0, 0.0, 0.0])\n"),
              wanted)
      << said;
  }

}  // namespace other
