/**
 * \file tests/scripting/script_view_tests.cpp
 *
 * the camera, the game's picture and the window as a script has them, asked from C#, from
 * Lua and from a program and put beside what the engine holds: the main camera read and
 * moved, a point of the screen as a line and a place as a point of the screen, and the
 * window read, set, refused in the editor, told of when it changes, and the game ended.
 * the picture's size and the window are the tests' own, as there is neither here
 **/
#include <charconv>
#include <cmath>
#include <functional>
#include <limits>

#include <asio/asio.hpp>
#include <glm/glm.hpp>

#include "core/named_values.hpp"
#include "event/event_system.hpp"

#include "renderer/camera.hpp"
#include "renderer/rendering_api.hpp"

#include "object/camera_component.hpp"
#include "scene/object_tags.hpp"

#include "scripting/script_camera.hpp"
#include "scripting/script_window.hpp"

#include "script_api_tests.hpp"

namespace other {
  namespace {

    constexpr glm::vec2 kPicture = { 800.f, 600.f };
    constexpr glm::vec3 kEyeAt = { 0.f, 2.f, 10.f };
    constexpr glm::vec3 kEyeLooksAt = { 0.f, 2.f, 0.f };
    constexpr glm::vec3 kSpareAt = { 5.f, 1.f, -3.f };
    constexpr glm::vec3 kSpareLooksAt = { 0.f, 0.f, 0.f };

    constexpr std::string_view kLuaNames =
      "local c, w, o, T = Other:Camera(), Other:Window(), Other:Object(), Other:Tell()\n"
      "local eye, spare, mark = o:WithTagAt('eye', 0), o:WithTagAt('spare', 0), o:WithTagAt('mark', 0)\n";
    constexpr std::string_view kProgramNames =
      "let eye = object.with_tag_at(\"eye\", 0)\n"
      "let spare = object.with_tag_at(\"spare\", 0)\n"
      "let mark = object.with_tag_at(\"mark\", 0)\n";

    /// where the camera's own matrices draw a place in a picture of that size, from its
    ///  top left: what a script's answer is put beside
    glm::vec2 drawn_by_matrices(camera& seen_through, const glm::vec3& place, const glm::vec2& picture) {
      const glm::mat4 view = seen_through.get_view_matrix();
      const glm::mat4 projection = seen_through.get_projection_matrix(glm::ivec2(picture));
      const glm::vec4 clip = projection * view * glm::vec4(place, 1.f);
      return { (clip.x / clip.w + 1.f) * 0.5f * picture.x, (1.f - clip.y / clip.w) * 0.5f * picture.y };
    }

  }  // namespace

  class script_view_tests : public script_api_test {
   protected:
    void SetUp() override {
      script_api_test::SetUp();
      detail::set_view_size_for_bindings(kPicture);
      window = {};
      script_window::set_stand_in(&window);
    }

    void TearDown() override {
      script_window::set_stand_in(nullptr);
      detail::set_view_size_for_bindings(std::nullopt);
      script_api_test::TearDown();
    }

    /// an "Eye" that is the main camera, a "Spare" with a camera of its own, narrower
    ///  and elsewhere, and a "Mark" with none. each has its name in small letters as a tag
    struct seen_scene : bound_scene {
      natural_t eye = 0;
      natural_t spare = 0;
      natural_t mark = 0;

      seen_scene() {
        eye = add("Eye", "eye", kEyeAt, kEyeLooksAt, 60.f);
        EXPECT_TRUE(s.add_object_tag(eye, object_tags::kMainCamera));
        spare = add("Spare", "spare", kSpareAt, kSpareLooksAt, 40.f);
        mark = s.create_object(std::string{ "Mark" }).id;
        EXPECT_TRUE(s.add_object_tag(mark, "mark"));
      }

      natural_t add(const std::string& name, const std::string_view tag, const glm::vec3& from, const glm::vec3& to, const float fov) {
        scene_object& made = s.create_object(name);
        camera_component held = {};
        held.camera.fov = fov;
        held.camera.look(from, to);
        s.add_component<camera_component>(&made, std::move(held));
        EXPECT_TRUE(s.add_object_tag(made.id, tag));
        return made.id;
      }

      camera& seen_through(const natural_t object) { return s.try_get_component<camera_component>(object)->camera; }
    };

    std::vector<std::string> lua_says(const std::string_view code) {
      return lua_tells(std::format("{}{}", kLuaNames, code));
    }
    std::vector<std::string> program_says(const std::string_view code) {
      return program_tells(std::format("{}{}", kProgramNames, code));
    }
    /// the status the program's last row left. one that is none when it did not build
    uint64_t program_leaves(const std::string_view code) {
      const opt<program_end> end = run_program(std::format("{}{}", kProgramNames, code));
      EXPECT_TRUE(end.has_value()) << "the program did not build: " << said;
      return end.has_value() ? end->flag : std::numeric_limits<uint64_t>::max();
    }

    enum class by { CSHARP,
                    LUA,
                    PROGRAM };
    constexpr static by kEach[] = { by::CSHARP, by::LUA, by::PROGRAM };
    static std::string_view name_of(const by who) {
      return who == by::CSHARP ? "C#" : who == by::LUA ? "Lua" :
                                                         "a program";
    }

    /// one thing done in one of the three. false when it could not be done at all
    ::testing::AssertionResult done(const by who, const std::function<int32_t()>& in_csharp, const std::string_view in_lua, const std::string_view in_program) {
      switch (who) {
        case by::CSHARP: {
          const int32_t answer = in_csharp();
          return answer == 1 ? ::testing::AssertionSuccess() : ::testing::AssertionFailure() << "C# answered " << answer;
        }

        case by::LUA: {
          const std::string error = lua_error(std::format("{}{}", kLuaNames, in_lua));
          return error.empty() ? ::testing::AssertionSuccess() : ::testing::AssertionFailure() << "Lua raised: " << error;
        }

        case by::PROGRAM: {
          const uint64_t left = program_leaves(in_program);
          return left == static_cast<uint64_t>(VM_OK) ? ::testing::AssertionSuccess() : ::testing::AssertionFailure() << "the program's last row left " << left;
        }

        default: return ::testing::AssertionFailure() << "nobody to ask";
      }
    }

    /// what one of the three tells, each thing as the suite writes it
    std::vector<std::string> told_by(const by who, const std::function<std::vector<std::string>()>& in_csharp, const std::string_view in_lua, const std::string_view in_program) {
      return who == by::CSHARP ? in_csharp() : who == by::LUA ? lua_says(in_lua) :
                                                                program_says(in_program);
    }

    /// a line as the suite writes it: where it is from, then the way it goes
    static std::vector<std::string> written(const ray& line) {
      return { text_of(line.origin), text_of(line.direction) };
    }
    std::vector<std::string> probe_line(const int32_t camera, const glm::vec2& point) {
      glm::vec3 from = {};
      glm::vec3 along = {};
      for (int32_t part = 0; part < 3; ++part) {
        from[part] = csharp<float>("ViewProbe", "Line", camera, point.x, point.y, part);
        along[part] = csharp<float>("ViewProbe", "Line", camera, point.x, point.y, part + 3);
      }
      return { text_of(from), text_of(along) };
    }
    std::vector<std::string> probe_drawn(const int32_t camera, const glm::vec3& place) {
      glm::vec3 at = {};
      for (int32_t part = 0; part < 3; ++part) {
        at[part] = csharp<float>("ViewProbe", "Drawn", camera, place.x, place.y, place.z, part);
      }
      return { text_of(at) };
    }
    float probe_window(const int32_t what) { return csharp<float>("ViewProbe", "Window", what); }

    script_window::stand_in window;
  };

  TEST_F(script_view_tests, the_middle_of_the_picture_is_where_a_camera_looks_and_its_corners_are_the_edges_of_what_it_draws) {
    seen_scene at;
    for (const natural_t object : { at.eye, at.spare }) {
      camera& seen_through = at.seen_through(object);
      const ray middle = seen_through.screen_ray(kPicture * 0.5f, kPicture);
      EXPECT_NEAR(glm::distance(middle.origin, seen_through.position), 0.f, 1e-5f);
      EXPECT_NEAR(glm::distance(middle.direction, glm::normalize(seen_through.direction)), 0.f, 1e-5f);

      /// a place along the line under a corner is drawn, by the camera's own matrices, at that corner
      for (const glm::vec2 corner : { glm::vec2{ 0.f, 0.f }, glm::vec2{ kPicture.x, 0.f }, glm::vec2{ 0.f, kPicture.y }, kPicture, glm::vec2{ 200.f, 450.f } }) {
        const ray line = seen_through.screen_ray(corner, kPicture);
        EXPECT_NEAR(glm::length(line.direction), 1.f, 1e-5f);
        const glm::vec2 drawn = drawn_by_matrices(seen_through, line.at(7.f), kPicture);
        EXPECT_NEAR(drawn.x, corner.x, 0.01f) << "corner " << corner.x << " " << corner.y;
        EXPECT_NEAR(drawn.y, corner.y, 0.01f) << "corner " << corner.x << " " << corner.y;
      }

      /// the top and the bottom of the picture are the camera's field of view apart
      const ray top = seen_through.screen_ray({ kPicture.x * 0.5f, 0.f }, kPicture);
      const ray bottom = seen_through.screen_ray({ kPicture.x * 0.5f, kPicture.y }, kPicture);
      EXPECT_NEAR(glm::degrees(std::acos(glm::dot(top.direction, bottom.direction))), seen_through.fov, 0.01f);
    }
  }

  TEST_F(script_view_tests, a_place_goes_to_the_picture_and_back_to_within_a_point) {
    seen_scene at;
    camera& seen_through = at.seen_through(at.eye);
    for (const glm::vec3 place : { glm::vec3{ 0.f, 2.f, 0.f }, glm::vec3{ 3.f, 4.f, 1.f }, glm::vec3{ -6.f, -1.f, -20.f }, glm::vec3{ 0.5f, 2.5f, 9.f } }) {
      const glm::vec3 drawn = seen_through.world_to_screen(place, kPicture);
      const glm::vec2 by_matrices = drawn_by_matrices(seen_through, place, kPicture);
      EXPECT_NEAR(drawn.x, by_matrices.x, 0.01f);
      EXPECT_NEAR(drawn.y, by_matrices.y, 0.01f);
      /// how far in front, along the way the camera looks
      EXPECT_NEAR(drawn.z, glm::dot(place - seen_through.position, glm::normalize(seen_through.direction)), 1e-4f);
      EXPECT_GT(drawn.z, 0.f);

      const ray back = seen_through.screen_ray({ drawn.x, drawn.y }, kPicture);
      EXPECT_NEAR(glm::distance(back.at(glm::distance(place, seen_through.position)), place), 0.f, 1e-3f);
    }
    /// what it looks at is in the picture's middle
    const glm::vec3 looked_at = seen_through.world_to_screen(kEyeLooksAt, kPicture);
    EXPECT_NEAR(looked_at.x, 400.f, 1e-3f);
    EXPECT_NEAR(looked_at.y, 300.f, 1e-3f);
    EXPECT_NEAR(looked_at.z, 10.f, 1e-4f);
    /// what is to its right and above is right of and above the middle
    const glm::vec3 right_and_above = seen_through.world_to_screen({ 1.f, 3.f, 0.f }, kPicture);
    EXPECT_GT(right_and_above.x, 400.f);
    EXPECT_LT(right_and_above.y, 300.f);
  }

  TEST_F(script_view_tests, a_place_behind_a_camera_is_below_zero) {
    seen_scene at;
    const camera& seen_through = at.seen_through(at.eye);
    EXPECT_NEAR(seen_through.world_to_screen({ 0.f, 2.f, 15.f }, kPicture).z, -5.f, 1e-4f);
    EXPECT_LT(seen_through.world_to_screen({ 4.f, -3.f, 10.5f }, kPicture).z, 0.f);
    /// level with it, it is neither, and the numbers are still numbers
    const glm::vec3 level = seen_through.world_to_screen({ 3.f, 2.f, 10.f }, kPicture);
    EXPECT_NEAR(level.z, 0.f, 1e-5f);
    EXPECT_TRUE(std::isfinite(level.x) && std::isfinite(level.y));
  }

  TEST_F(script_view_tests, each_reads_the_main_camera_and_moves_it_to_another_object) {
    for (const by who : kEach) {
      seen_scene at;
      const std::vector<std::string> eye = { std::format("object {}", at.eye) };
      const std::vector<std::string> spare = { std::format("object {}", at.spare) };
      const auto main_in_csharp = [&]() -> std::vector<std::string> {
        const int32_t which = csharp<int32_t>("ViewProbe", "Main");
        return { std::format("object {}", which == 0 ? at.eye : which == 1 ? at.spare :
                               which == 2                                  ? at.mark :
                                                                             0) };
      };
      EXPECT_EQ(told_by(who, main_in_csharp, "T:Object(c:Main())", "tell object camera.main()\n"), eye) << name_of(who);

      ASSERT_TRUE(done(who, [&] { return csharp<int32_t>("ViewProbe", "SetMain", 1); }, "c:SetMain(spare)", "camera set_main spare\n")) << name_of(who);
      EXPECT_EQ(at.s.main_camera(), at.spare) << name_of(who);
      /// the tag went with it: the scene has one main camera
      EXPECT_TRUE(at.s.object_has_tag(at.spare, object_tags::kMainCamera)) << name_of(who);
      EXPECT_FALSE(at.s.object_has_tag(at.eye, object_tags::kMainCamera)) << name_of(who);
      EXPECT_EQ(at.s.get_primary_camera(), &at.seen_through(at.spare)) << name_of(who);
      EXPECT_EQ(told_by(who, main_in_csharp, "T:Object(c:Main())", "tell object camera.main()\n"), spare) << name_of(who);

      /// an object with no camera is not one, and the main camera is who it was
      switch (who) {
        case by::CSHARP: csharp<int32_t>("ViewProbe", "SetMain", 2); break;
        case by::LUA: EXPECT_EQ(lua_says("local done, why = c:SetMain(mark)\nT:Flag(done)\nT:Flag(why ~= nil)"), (std::vector<std::string>{ "false", "true" })); break;
        case by::PROGRAM: EXPECT_EQ(program_leaves("camera set_main mark\n"), static_cast<uint64_t>(VM_BAD_ARGUMENT)); break;
        default: break;
      }
      EXPECT_EQ(at.s.main_camera(), at.spare) << name_of(who);
      EXPECT_FALSE(at.s.object_has_tag(at.mark, object_tags::kMainCamera)) << name_of(who);
    }
  }

  TEST_F(script_view_tests, a_scene_with_no_main_camera_has_none_to_give) {
    seen_scene at;
    at.s.remove_object_tag(at.eye, object_tags::kMainCamera);
    EXPECT_EQ(script_camera::main_camera(), 0u);
    EXPECT_EQ(csharp<int32_t>("ViewProbe", "Main"), -1);
    EXPECT_EQ(lua_says("T:Flag(c:Main() == nil)"), std::vector<std::string>{ "true" });
    EXPECT_EQ(program_says("tell object camera.main()\n"), std::vector<std::string>{ "object 0" });
    /// and nothing is seen through it
    EXPECT_FALSE(script_camera::screen_ray(0, { 400.f, 300.f }).has_value());
    /// a camera asked by its object still answers
    EXPECT_TRUE(script_camera::screen_ray(at.spare, { 400.f, 300.f }).has_value());
  }

  TEST_F(script_view_tests, each_reads_the_size_of_the_picture) {
    seen_scene at;
    for (const glm::vec2 size : { kPicture, glm::vec2{ 1920.f, 1080.f }, glm::vec2{ 333.f, 777.f } }) {
      detail::set_view_size_for_bindings(size);
      const std::vector<std::string> wanted = { script_api::as_text(&size.x, 2) };
      for (const by who : kEach) {
        const auto in_csharp = [&]() -> std::vector<std::string> {
          const glm::vec2 read = { csharp<float>("ViewProbe", "ViewSize", 0), csharp<float>("ViewProbe", "ViewSize", 1) };
          return { script_api::as_text(&read.x, 2) };
        };
        EXPECT_EQ(told_by(who, in_csharp, "T:Vec2(c:ViewSize())", "tell vec2 camera.view_size()\n"), wanted) << name_of(who);
      }
    }
  }

  TEST_F(script_view_tests, each_makes_a_point_of_the_screen_a_line_and_a_place_a_point_of_the_screen) {
    seen_scene at;
    const glm::vec2 point = { 620.f, 140.f };
    const glm::vec3 place = { 3.f, 4.f, 1.f };

    const opt<ray> main_line = script_camera::screen_ray(0, point);
    const opt<ray> spare_line = script_camera::screen_ray(at.spare, point);
    const opt<glm::vec3> main_drawn = script_camera::world_to_screen(0, place);
    const opt<glm::vec3> spare_drawn = script_camera::world_to_screen(at.spare, place);
    ASSERT_TRUE(main_line.has_value() && spare_line.has_value() && main_drawn.has_value() && spare_drawn.has_value());
    /// they are what the cameras say, in the picture's size
    EXPECT_NEAR(glm::distance(main_line->direction, at.seen_through(at.eye).screen_ray(point, kPicture).direction), 0.f, 1e-6f);
    EXPECT_NEAR(glm::distance(*spare_drawn, at.seen_through(at.spare).world_to_screen(place, kPicture)), 0.f, 1e-6f);
    EXPECT_GT(glm::distance(main_line->direction, spare_line->direction), 0.1f);

    for (const by who : kEach) {
      EXPECT_EQ(told_by(
                  who, [&] { return probe_line(-1, point); }, "local line = c:ScreenRay(Vec2.new(620, 140))\nT:Vec3(line.origin)\nT:Vec3(line.direction)",
                  "let line = camera.screen_ray([620.0, 140.0])\ntell vec3 line.origin\ntell vec3 line.direction\n"),
                written(*main_line))
        << name_of(who);
      EXPECT_EQ(told_by(
                  who, [&] { return probe_line(1, point); }, "local line = c:ScreenRayOf(spare, Vec2.new(620, 140))\nT:Vec3(line.origin)\nT:Vec3(line.direction)",
                  "let line = camera.screen_ray_of(spare, [620.0, 140.0])\ntell vec3 line.origin\ntell vec3 line.direction\n"),
                written(*spare_line))
        << name_of(who);
      EXPECT_EQ(told_by(
                  who, [&] { return probe_drawn(-1, place); }, "T:Vec3(c:WorldToScreen(Vec3.new(3, 4, 1)))", "tell vec3 camera.world_to_screen([3.0, 4.0, 1.0])\n"),
                std::vector<std::string>{ text_of(*main_drawn) })
        << name_of(who);
      EXPECT_EQ(told_by(
                  who, [&] { return probe_drawn(1, place); }, "T:Vec3(c:WorldToScreenOf(spare, Vec3.new(3, 4, 1)))",
                  "tell vec3 camera.world_to_screen_of(spare, [3.0, 4.0, 1.0])\n"),
                std::vector<std::string>{ text_of(*spare_drawn) })
        << name_of(who);
    }

    /// a picture of another size is another line under the same point
    detail::set_view_size_for_bindings(glm::vec2{ 1600.f, 1200.f });
    const opt<ray> in_larger = script_camera::screen_ray(0, point);
    ASSERT_TRUE(in_larger.has_value());
    EXPECT_GT(glm::distance(in_larger->direction, main_line->direction), 0.05f);
    EXPECT_NEAR(glm::distance(script_camera::screen_ray(0, point * 2.f)->direction, main_line->direction), 0.f, 1e-6f);
  }

  TEST_F(script_view_tests, with_no_picture_or_no_camera_there_is_no_line) {
    seen_scene at;
    const std::vector<std::string> none = { text_of(glm::vec3{ 0.f }), text_of(glm::vec3{ 0.f }) };

    /// an object with no camera
    EXPECT_FALSE(script_camera::screen_ray(at.mark, { 400.f, 300.f }).has_value());
    EXPECT_FALSE(script_camera::world_to_screen(987654, { 0.f, 0.f, 0.f }).has_value());
    EXPECT_EQ(lua_says("local line, why = c:ScreenRayOf(mark, Vec2.new(400, 300))\nT:Vec3(line.direction)\nT:Flag(why ~= nil)"), (std::vector<std::string>{ none[1], "true" }));
    EXPECT_EQ(program_leaves("let line = camera.screen_ray_of(mark, [400.0, 300.0])\n"), static_cast<uint64_t>(VM_BAD_ARGUMENT));
    EXPECT_EQ(program_leaves("let at = camera.world_to_screen_of(mark, [0.0, 0.0, 0.0])\n"), static_cast<uint64_t>(VM_BAD_ARGUMENT));

    /// no picture to have points in
    detail::set_view_size_for_bindings(glm::vec2{ 0.f, 0.f });
    EXPECT_FALSE(script_camera::screen_ray(0, { 400.f, 300.f }).has_value());
    EXPECT_EQ(probe_line(-1, { 400.f, 300.f }), none);
    EXPECT_EQ(probe_drawn(-1, { 0.f, 2.f, 0.f }), std::vector<std::string>{ text_of(glm::vec3{ 0.f, 0.f, -1.f }) });
    EXPECT_EQ(lua_says("local line, why = c:ScreenRay(Vec2.new(400, 300))\nT:Vec3(line.origin)\nT:Vec3(line.direction)\nT:Flag(why ~= nil)"),
              (std::vector<std::string>{ none[0], none[1], "true" }));
    EXPECT_EQ(program_says("let line = camera.screen_ray([400.0, 300.0])\ntell vec3 line.direction\n"), std::vector<std::string>{ none[1] });
    EXPECT_EQ(program_leaves("let line = camera.screen_ray([400.0, 300.0])\n"), static_cast<uint64_t>(VM_BAD_ARGUMENT));
  }

  TEST_F(script_view_tests, with_no_scene_the_camera_says_so) {
    EXPECT_EQ(script_camera::main_camera(), 0u);
    EXPECT_FALSE(script_camera::set_main_camera(1));
    EXPECT_EQ(program_says("tell object camera.main()\n"), std::vector<std::string>{ "object 0" });
    const opt<program_end> line = run_program("let line = camera.screen_ray([400.0, 300.0])\n");
    ASSERT_TRUE(line.has_value()) << said;
    EXPECT_EQ(line->flag, static_cast<uint64_t>(VM_NO_ACTIVE_SCENE));
  }

  TEST_F(script_view_tests, each_reads_and_sets_the_window_of_a_game) {
    for (const by who : kEach) {
      window = { .size = { 1024, 768 }, .fullscreen = false, .title = "Game", .keyboard = true };
      script_window::set_stand_in(&window);

      const auto size_in_csharp = [&]() -> std::vector<std::string> {
        const glm::vec2 read = { probe_window(0), probe_window(1) };
        return { script_api::as_text(&read.x, 2) };
      };
      const auto size_as_written = [&]() -> std::vector<std::string> {
        const glm::vec2 size = glm::vec2(window.size);
        return { script_api::as_text(&size.x, 2) };
      };
      const auto flag_in_csharp = [&](const int32_t what) -> std::function<std::vector<std::string>()> {
        return [this, what]() -> std::vector<std::string> {
          return { probe_window(what) != 0.f ? "true" : "false" };
        };
      };
      const std::vector<std::string> yes = { "true" };
      const std::vector<std::string> no = { "false" };

      EXPECT_EQ(told_by(who, size_in_csharp, "T:Vec2(w:Size())", "tell vec2 window.size()\n"), size_as_written()) << name_of(who);
      EXPECT_EQ(told_by(who, flag_in_csharp(2), "T:Flag(w:Fullscreen())", "tell flag window.fullscreen()\n"), no) << name_of(who);
      EXPECT_EQ(told_by(who, flag_in_csharp(3), "T:Flag(w:HasKeyboard())", "tell flag window.has_keyboard()\n"), yes) << name_of(who);
      const auto title_is = [&](const std::string_view wanted, const int32_t probe) -> bool {
        return who == by::CSHARP ? probe_window(probe) != 0.f : told_by(who, {}, "T:Text(w:Title())", "tell text window.title()\n") == std::vector<std::string>{ std::string{ wanted } };
      };
      EXPECT_TRUE(title_is("Game", 4)) << name_of(who);

      ASSERT_TRUE(done(who, [&] { return csharp<int32_t>("ViewProbe", "SetWindow", 0, 0); }, "w:SetSize(Vec2.new(640, 480))", "window set_size [640.0, 480.0]\n")) << name_of(who);
      EXPECT_EQ(window.size, (glm::ivec2{ 640, 480 })) << name_of(who);
      EXPECT_EQ(told_by(who, size_in_csharp, "T:Vec2(w:Size())", "tell vec2 window.size()\n"), size_as_written()) << name_of(who);

      ASSERT_TRUE(done(who, [&] { return csharp<int32_t>("ViewProbe", "SetWindow", 1, 1); }, "w:SetFullscreen(true)", "window set_fullscreen true\n")) << name_of(who);
      EXPECT_TRUE(window.fullscreen) << name_of(who);
      EXPECT_EQ(told_by(who, flag_in_csharp(2), "T:Flag(w:Fullscreen())", "tell flag window.fullscreen()\n"), yes) << name_of(who);
      ASSERT_TRUE(done(who, [&] { return csharp<int32_t>("ViewProbe", "SetWindow", 1, 0); }, "w:SetFullscreen(false)", "window set_fullscreen false\n")) << name_of(who);
      EXPECT_FALSE(window.fullscreen) << name_of(who);

      ASSERT_TRUE(done(who, [&] { return csharp<int32_t>("ViewProbe", "SetWindow", 2, 0); }, "w:SetTitle('Mine')", "window set_title \"Mine\"\n")) << name_of(who);
      EXPECT_EQ(window.title, "Mine") << name_of(who);
      EXPECT_TRUE(title_is("Mine", 5)) << name_of(who);

      window.keyboard = false;
      EXPECT_EQ(told_by(who, flag_in_csharp(3), "T:Flag(w:HasKeyboard())", "tell flag window.has_keyboard()\n"), no) << name_of(who);
    }
    /// a size that is none is not taken
    EXPECT_FALSE(script_window::set_size({ 0, 480 }));
    EXPECT_EQ(program_leaves("window set_size [0.0, 480.0]\n"), static_cast<uint64_t>(VM_BAD_ARGUMENT));
  }

  TEST_F(script_view_tests, in_the_editor_the_window_is_read_and_nothing_of_it_is_set) {
    for (const by who : kEach) {
      /// the stand-in is the Game View here: its size is the view's, and full screen is the editor's own
      window = { .size = { 900, 500 }, .fullscreen = true, .title = "My Project", .keyboard = false, .editor = true };
      script_window::set_stand_in(&window);
      EXPECT_TRUE(script_window::in_editor());
      EXPECT_EQ(probe_window(6), 1.f);

      switch (who) {
        case by::CSHARP:
          /// C# sets a property, which answers nothing: what is seen is that nothing changed
          csharp<int32_t>("ViewProbe", "SetWindow", 0, 0);
          csharp<int32_t>("ViewProbe", "SetWindow", 1, 0);
          csharp<int32_t>("ViewProbe", "SetWindow", 2, 0);
          EXPECT_EQ(probe_window(0), 900.f);
          EXPECT_EQ(probe_window(1), 500.f);
          EXPECT_EQ(probe_window(2), 0.f);
          EXPECT_EQ(probe_window(3), 0.f);
          break;

        case by::LUA:
          EXPECT_EQ(lua_says("local done, why = w:SetSize(Vec2.new(640, 480))\nT:Flag(done)\nT:Flag(why ~= nil)"), (std::vector<std::string>{ "false", "true" }));
          EXPECT_EQ(lua_says("local done, why = w:SetFullscreen(false)\nT:Flag(done)\nT:Flag(why ~= nil)"), (std::vector<std::string>{ "false", "true" }));
          EXPECT_EQ(lua_says("local done, why = w:SetTitle('Mine')\nT:Flag(done)\nT:Flag(why ~= nil)"), (std::vector<std::string>{ "false", "true" }));
          EXPECT_EQ(lua_says("T:Vec2(w:Size())\nT:Flag(w:Fullscreen())\nT:Flag(w:HasKeyboard())\nT:Text(w:Title())"),
                    (std::vector<std::string>{ "[900.0000, 500.0000]", "false", "false", "My Project" }));
          break;

        case by::PROGRAM:
          EXPECT_EQ(program_leaves("window set_size [640.0, 480.0]\n"), static_cast<uint64_t>(VM_DEVICE_UNAVAILABLE));
          EXPECT_EQ(program_leaves("window set_fullscreen false\n"), static_cast<uint64_t>(VM_DEVICE_UNAVAILABLE));
          EXPECT_EQ(program_leaves("window set_title \"Mine\"\n"), static_cast<uint64_t>(VM_DEVICE_UNAVAILABLE));
          EXPECT_EQ(program_says("tell vec2 window.size()\ntell flag window.fullscreen()\ntell flag window.has_keyboard()\ntell text window.title()\n"),
                    (std::vector<std::string>{ "[900.0000, 500.0000]", "false", "false", "My Project" }));
          break;

        default: break;
      }
      EXPECT_EQ(window.size, (glm::ivec2{ 900, 500 })) << name_of(who);
      EXPECT_TRUE(window.fullscreen) << name_of(who);
      EXPECT_EQ(window.title, "My Project") << name_of(who);
    }
  }

  TEST_F(script_view_tests, the_frame_and_the_displays_of_a_game_are_read_and_set) {
    const script_window::display_mode lesser{ .size = { 1280, 720 }, .refresh_rate = 60.f };
    const script_window::display_mode greater{ .size = { 2560, 1440 }, .refresh_rate = 144.f };
    window = { .displays = 2 };
    window.modes = { lesser, greater };
    script_window::set_stand_in(&window);

    EXPECT_EQ(script_window::vsync(), vsync_mode::OFF);
    ASSERT_TRUE(script_window::set_vsync(vsync_mode::ADAPTIVE));
    EXPECT_EQ(script_window::vsync(), vsync_mode::ADAPTIVE);

    EXPECT_EQ(script_window::frame_limit(), 120u);
    ASSERT_TRUE(script_window::set_frame_limit(0));
    EXPECT_EQ(script_window::frame_limit(), 0u);

    EXPECT_EQ(script_window::render_scale(), 1.f);
    ASSERT_TRUE(script_window::set_render_scale(0.5f));
    EXPECT_EQ(script_window::render_scale(), 0.5f);
    /// brought inside what a scale can be, and a number that is none is not taken
    ASSERT_TRUE(script_window::set_render_scale(0.f));
    EXPECT_EQ(script_window::render_scale(), 0.25f);
    ASSERT_TRUE(script_window::set_render_scale(3.f));
    EXPECT_EQ(script_window::render_scale(), 1.f);
    EXPECT_FALSE(script_window::set_render_scale(std::numeric_limits<float>::quiet_NaN()));

    EXPECT_EQ(script_window::display_count(), 2u);
    EXPECT_EQ(script_window::display(), 0u);
    ASSERT_TRUE(script_window::set_display(1));
    EXPECT_EQ(script_window::display(), 1u);
    EXPECT_FALSE(script_window::set_display(2));
    EXPECT_FALSE(script_window::display_name(1).empty());
    EXPECT_TRUE(script_window::display_name(2).empty());
    EXPECT_EQ(script_window::display_modes(1).size(), 2u);
    EXPECT_TRUE(script_window::display_modes(2).empty());

    /// a mode the display has, the desktop's own, and one it has not
    ASSERT_TRUE(script_window::set_fullscreen_mode(greater));
    EXPECT_TRUE(window.fullscreen);
    EXPECT_EQ(window.fullscreen_mode, greater);
    ASSERT_TRUE(script_window::set_fullscreen_mode({}));
    EXPECT_EQ(window.fullscreen_mode, script_window::display_mode{});
    EXPECT_FALSE(script_window::set_fullscreen_mode({ .size = { 1, 1 }, .refresh_rate = 1.f }));
  }

  TEST_F(script_view_tests, in_the_editor_the_frame_and_the_displays_are_read_and_not_set) {
    const script_window::display_mode lesser{ .size = { 1280, 720 }, .refresh_rate = 60.f };
    window = { .editor = true, .render_scale = 0.5f, .displays = 2 };
    window.modes = { lesser };
    script_window::set_stand_in(&window);

    EXPECT_FALSE(script_window::set_vsync(vsync_mode::ON));
    EXPECT_FALSE(script_window::set_frame_limit(30));
    EXPECT_FALSE(script_window::set_render_scale(0.75f));
    EXPECT_FALSE(script_window::set_display(1));
    EXPECT_FALSE(script_window::set_fullscreen_mode(lesser));

    EXPECT_EQ(script_window::vsync(), vsync_mode::OFF);
    EXPECT_EQ(script_window::frame_limit(), 120u);
    /// the Game View is drawn at the window's size whatever a game would be
    EXPECT_EQ(script_window::render_scale(), 1.f);
    EXPECT_EQ(script_window::display(), 0u);
    EXPECT_FALSE(window.fullscreen);
    EXPECT_EQ(script_window::display_modes(0).size(), 1u);
  }

  TEST_F(script_view_tests, a_change_of_size_and_of_the_keyboard_is_told_once) {
    asio::io_context io;
    event_system events{ io };
    script_window::register_events(events);
    std::vector<glm::ivec2> sizes;
    std::vector<bool> focuses;
    events.add_listener(script_window::kResizedEvent, [&sizes](const value& data) {
      const named_values& values = data;
      const named_value* width = values.find("width");
      const named_value* height = values.find("height");
      ASSERT_TRUE(width != nullptr && height != nullptr);
      EXPECT_EQ(width->kind, value_type::INT64);
      sizes.emplace_back(static_cast<int32_t>(width->integer), static_cast<int32_t>(height->integer));
    });
    events.add_listener(script_window::kFocusChangedEvent, [&focuses](const value& data) {
      const named_values& values = data;
      const named_value* focused = values.find("focused");
      ASSERT_TRUE(focused != nullptr);
      EXPECT_EQ(focused->kind, value_type::OEBOOL);
      focuses.push_back(focused->integer != 0);
    });

    /// how it stands when first looked at is no change
    script_window::raise_changes(events);
    script_window::raise_changes(events);
    EXPECT_TRUE(sizes.empty());
    EXPECT_TRUE(focuses.empty());

    window.size = { 640, 480 };
    script_window::raise_changes(events);
    script_window::raise_changes(events);
    EXPECT_EQ(sizes, std::vector<glm::ivec2>{ glm::ivec2(640, 480) });
    EXPECT_TRUE(focuses.empty());

    window.keyboard = false;
    script_window::raise_changes(events);
    script_window::raise_changes(events);
    EXPECT_EQ(focuses, std::vector<bool>{ false });
    window.keyboard = true;
    /// a script that sets the size is told of it as of any other change
    ASSERT_TRUE(script_window::set_size({ 800, 600 }));
    script_window::raise_changes(events);
    EXPECT_EQ(focuses, (std::vector<bool>{ false, true }));
    EXPECT_EQ(sizes, (std::vector<glm::ivec2>{ glm::ivec2(640, 480), glm::ivec2(800, 600) }));
  }

  TEST_F(script_view_tests, each_tells_the_game_to_end_and_it_is_kept_for_the_frame) {
    for (const by who : kEach) {
      script_window::set_stand_in(&window);
      EXPECT_FALSE(script_window::quit_asked()) << name_of(who);
      ASSERT_TRUE(done(who, [&] { return csharp<int32_t>("ViewProbe", "SetWindow", 3, 0); }, "w:Quit()", "window quit\n")) << name_of(who);
      EXPECT_TRUE(script_window::quit_asked()) << name_of(who);
    }
  }

}  // namespace other
