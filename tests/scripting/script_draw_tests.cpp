/**
 * \file tests/scripting/script_draw_tests.cpp
 *
 * the shapes a script draws for a frame, asked from C#, from Lua and from a program and
 * counted in streams of the tests' own, as there is no renderer here: each of the twelve
 * put beside what the engine's own drawing makes of the same, what is asked of an object
 * that has not what the shape is drawn from, and a view that is not there
 **/
#include <cstring>
#include <limits>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "math/matrix.hpp"

#include "model/model_data.hpp"
#include "model/model_source.hpp"
#include "renderer/camera.hpp"
#include "renderer/debug_draw.hpp"
#include "renderer/render_stream.hpp"

#include "object/camera_component.hpp"
#include "object/grid_component.hpp"
#include "object/render_component.hpp"

#include "scripting/script_camera.hpp"
#include "scripting/script_draw.hpp"

#include "script_api_tests.hpp"

namespace other {
  namespace {

    constexpr glm::vec2 kPicture = { 800.f, 600.f };
    constexpr natural_t kBodyMesh = 7;

    constexpr std::string_view kLuaNames =
      "local d, m, o = Other:Draw(), Other:Math(), Other:Object()\n"
      "local eye, floor, body = o:WithTagAt('eye', 0), o:WithTagAt('floor', 0), o:WithTagAt('body', 0)\n"
      "local bare, loading = o:WithTagAt('bare', 0), o:WithTagAt('loading', 0)\n"
      "local turn = m:AngleAxis(90.0, Vec3.new(0, 1, 0))\n";
    constexpr std::string_view kProgramNames =
      "let eye = object.with_tag_at(\"eye\", 0)\n"
      "let floor = object.with_tag_at(\"floor\", 0)\n"
      "let body = object.with_tag_at(\"body\", 0)\n"
      "let bare = object.with_tag_at(\"bare\", 0)\n"
      "let loading = object.with_tag_at(\"loading\", 0)\n"
      "let turn = math.angle_axis(90.0, [0.0, 1.0, 0.0])\n";

    /// one of the twelve as Lua and a program ask for it, and how many of each stream's
    ///  it is known to be. the grid's lines are however many the engine's own are
    struct shape {
      std::string_view name;
      std::string_view lua;
      std::string_view program;
      opt<size_t> lines;
      size_t tris = 0;
      size_t points = 0;
      size_t meshes = 0;
    };

    // clang-format off
    const shape kShapes[] = {
      { "a line",     "d:Line(Vec3.new(0, 0, 0), Vec3.new(1, 2, 3), Vec4.new(1, 0, 0, 1))",                               "draw line [0.0, 0.0, 0.0] [1.0, 2.0, 3.0] [1.0, 0.0, 0.0, 1.0]\n",                      2 },
      { "a triangle", "d:Triangle(Vec3.new(0, 0, 0), Vec3.new(1, 0, 0), Vec3.new(0, 1, 0), Vec4.new(0, 1, 0, 1))",        "draw triangle [0.0, 0.0, 0.0] [1.0, 0.0, 0.0] [0.0, 1.0, 0.0] [0.0, 1.0, 0.0, 1.0]\n",  0, 3 },
      { "a point",    "d:Point(Vec3.new(1, 2, 3), Vec4.new(0, 0, 1, 1))",                                                 "draw point [1.0, 2.0, 3.0] [0.0, 0.0, 1.0, 1.0]\n",                                     0, 0, 1 },
      { "a ray",      "d:Ray(Vec3.new(0, 1, 0), Vec3.new(0, 0, 2), 3.0, Vec4.new(1, 1, 0, 1))",                           "draw ray [0.0, 1.0, 0.0] [0.0, 0.0, 2.0] 3.0 [1.0, 1.0, 0.0, 1.0]\n",                   2, 12 },
      { "an arrow",   "d:Arrow(Vec3.new(1, 0, 0), Vec3.new(1, 3, 0), Vec4.new(1, 0.5, 0, 1))",                            "draw arrow [1.0, 0.0, 0.0] [1.0, 3.0, 0.0] [1.0, 0.5, 0.0, 1.0]\n",                     2, 12 },
      { "a box",      "d:Box(Vec3.new(0, 0, 0), Vec3.new(1, 2, 3), Vec4.new(0, 1, 1, 1))",                                "draw box [0.0, 0.0, 0.0] [1.0, 2.0, 3.0] [0.0, 1.0, 1.0, 1.0]\n",                       24 },
      { "a turned box", "d:OrientedBox(Vec3.new(1, 2, 3), turn, Vec3.new(2, 1, 4), Vec4.new(1, 0, 1, 1))",                "draw oriented_box [1.0, 2.0, 3.0] turn [2.0, 1.0, 4.0] [1.0, 0.0, 1.0, 1.0]\n",         24 },
      { "a sphere",   "d:Sphere(Vec3.new(0, 1, 0), 2.0, Vec4.new(1, 1, 1, 1))",                                           "draw sphere [0.0, 1.0, 0.0] 2.0 [1.0, 1.0, 1.0, 1.0]\n",                                96 },
      { "what a camera sees", "d:Frustum(eye, Vec4.new(0.5, 0.5, 0.5, 1))",                                               "draw frustum eye [0.5, 0.5, 0.5, 1.0]\n",                                               24 },
      { "axes",       "d:Axes(Vec3.new(1, 2, 3), turn, 2.0)",                                                             "draw axes [1.0, 2.0, 3.0] turn 2.0\n",                                                  6 },
      { "a mesh",     "d:Mesh(body, Vec3.new(1, 0, 0), turn, Vec3.new(2, 2, 2), Vec4.new(1, 1, 0, 0.5), true)",           "draw mesh body [1.0, 0.0, 0.0] turn [2.0, 2.0, 2.0] [1.0, 1.0, 0.0, 0.5] true\n",       0, 0, 0, 1 },
      { "a grid",     "d:Grid(floor)",                                                                                    "draw grid floor\n",                                                                     std::nullopt },
    };
    // clang-format on

    /// the least a model's source takes for a model: one triangle. nothing draws it here
    model_data one_triangle() {
      model_data data;
      data.name = "triangle";
      data.nodes.emplace_back();
      data.submeshes.emplace_back();
      data.vertices.resize(3);
      data.indices.push_back({ 0, 1, 2 });
      return data;
    }

    /// a place is as near as a float worked out twice is, however far out it is
    bool close_to(const float got, const float wanted) {
      return std::abs(got - wanted) <= 1e-4f * std::max(1.f, std::abs(wanted));
    }
    template <glm::length_t Count>
    bool close_to(const glm::vec<Count, float>& got, const glm::vec<Count, float>& wanted) {
      for (glm::length_t i = 0; i < Count; ++i) {
        if (!close_to(got[i], wanted[i])) {
          return false;
        }
      }
      return true;
    }

    ::testing::AssertionResult same(const std::vector<debug_vertex>& got, const std::vector<debug_vertex>& wanted) {
      if (got.size() != wanted.size()) {
        return ::testing::AssertionFailure() << got.size() << " drawn and " << wanted.size() << " wanted";
      }
      for (size_t i = 0; i < got.size(); ++i) {
        if (!close_to(got[i].position, wanted[i].position) || !close_to(got[i].color, wanted[i].color)) {
          return ::testing::AssertionFailure() << "number " << i << " is at " << script_api::as_text(&got[i].position.x, 3) << " coloured " << script_api::as_text(&got[i].color.x, 4)
                                               << ", and is wanted at " << script_api::as_text(&wanted[i].position.x, 3) << " coloured " << script_api::as_text(&wanted[i].color.x, 4);
        }
      }
      return ::testing::AssertionSuccess();
    }

    ::testing::AssertionResult same(const std::vector<debug_mesh_instance>& got, const std::vector<debug_mesh_instance>& wanted) {
      if (got.size() != wanted.size()) {
        return ::testing::AssertionFailure() << got.size() << " drawn and " << wanted.size() << " wanted";
      }
      for (size_t i = 0; i < got.size(); ++i) {
        bool placed = true;
        for (glm::length_t column = 0; column < 4; ++column) {
          placed = placed && close_to(got[i].model[column], wanted[i].model[column]);
        }
        if (!placed || got[i].mesh_handle.id != wanted[i].mesh_handle.id || !close_to(got[i].color, wanted[i].color) || got[i].flags != wanted[i].flags || got[i].bone_count != wanted[i].bone_count) {
          return ::testing::AssertionFailure() << "mesh " << i << " is not the one wanted: it is mesh " << got[i].mesh_handle.id << " with flags " << got[i].flags;
        }
      }
      return ::testing::AssertionSuccess();
    }

  }  // namespace

  class script_draw_tests : public script_api_test {
   protected:
    void SetUp() override {
      script_api_test::SetUp();
      streams.emplace();
      add_streams(builtin_scene_streams::kSet);
      ASSERT_TRUE(streams->configure_storage({ .name = std::string{ builtin_debug_streams::kMeshes }, .element_size = sizeof(debug_mesh_instance), .max_per_frame = 4096, .draw_recipe = {} }));
      ASSERT_TRUE(streams->configure_storage({ .name = std::string{ builtin_debug_streams::kMeshBones }, .element_size = sizeof(glm::mat4), .max_per_frame = 4096, .draw_recipe = {} }));
      detail::set_draw_streams_for_bindings(&*streams);
      detail::set_view_size_for_bindings(kPicture);
    }

    void TearDown() override {
      detail::set_view_size_for_bindings(std::nullopt);
      detail::set_draw_streams_for_bindings(nullptr);
      streams.reset();
      script_api_test::TearDown();
    }

    /// the lines, triangles and points of one of the views
    void add_streams(const draw_stream_set& of) {
      for (const std::string_view name : { of.lines, of.tris, of.points }) {
        ASSERT_TRUE(streams->configure_storage({ .name = std::string{ name }, .element_size = sizeof(debug_vertex), .max_per_frame = 1u << 16, .draw_recipe = {} }));
      }
    }

    /// an "Eye" with a camera, a "Floor" with a grid, a "Body" with a model the renderer
    ///  is taken to have, a "Loading" whose model it has not yet, and a "Bare" with
    ///  nothing. each has its name in small letters as a tag
    struct drawn_scene : bound_scene {
      natural_t eye = 0;
      natural_t floor = 0;
      natural_t body = 0;
      natural_t loading = 0;
      natural_t bare = 0;
      ref<model_source> modelled = make_ref<model_source>(one_triangle());

      drawn_scene() {
        scene_object& seeing = made("Eye", "eye", { 0.f, 2.f, 10.f });
        camera_component held = {};
        held.camera.look({ 0.f, 2.f, 10.f }, { 0.f, 1.f, 0.f });
        s.add_component<camera_component>(&seeing, std::move(held));
        eye = seeing.id;

        scene_object& ground = made("Floor", "floor", { 1.f, -1.f, 2.f });
        s.add_component<grid_component>(&ground, grid_component{ .cell_size = 0.5f, .extent = 4, .major_line_every = 2 });
        floor = ground.id;

        modelled->mesh_handle.id = kBodyMesh;
        scene_object& solid = made("Body", "body", { 0.f, 0.f, 0.f });
        render_component shown = {};
        shown.obj_model.source = modelled.raw_ptr();
        s.add_component<render_component>(&solid, std::move(shown));
        body = solid.id;

        scene_object& waiting = made("Loading", "loading", { 0.f, 0.f, 0.f });
        s.add_component<render_component>(&waiting, render_component{});
        loading = waiting.id;

        bare = made("Bare", "bare", { 0.f, 0.f, 0.f }).id;
      }

      /// the model is let go as the renderer would have let it, before its source goes
      ~drawn_scene() {
        s.try_get_component<render_component>(body)->obj_model.source = nullptr;
        modelled->mesh_handle = {};
      }

      scene_object& made(const std::string& name, const std::string_view tag, const glm::vec3& at) {
        scene_object& object = s.create_object(name, at);
        EXPECT_TRUE(s.add_object_tag(object.id, tag));
        return object;
      }
    };

    /// what the streams hold, which they are then emptied of
    struct taken {
      std::vector<debug_vertex> lines;
      std::vector<debug_vertex> tris;
      std::vector<debug_vertex> points;
      std::vector<debug_mesh_instance> meshes;

      size_t all() const { return lines.size() + tris.size() + points.size() + meshes.size(); }
    };

    template <typename T>
    std::vector<T> held_in(const std::string_view stream) {
      const std::span<const uint8_t> bytes = streams->view(stream);
      std::vector<T> read(streams->count(stream));
      EXPECT_EQ(bytes.size(), read.size() * sizeof(T)) << stream;
      if (!read.empty() && bytes.size() == read.size() * sizeof(T)) {
        std::memcpy(static_cast<void*>(read.data()), bytes.data(), bytes.size());
      }
      return read;
    }

    taken take(const draw_stream_set& of = builtin_scene_streams::kSet) {
      taken read = {
        .lines = held_in<debug_vertex>(of.lines),
        .tris = held_in<debug_vertex>(of.tris),
        .points = held_in<debug_vertex>(of.points),
        .meshes = held_in<debug_mesh_instance>(of.meshes),
      };
      streams->clear();
      return read;
    }

    /// one of the twelve as the engine's own drawing makes it, from what the three are
    ///  given to draw it from
    void engines_own(const size_t which, drawn_scene& in) {
      debug_draw draw{ &*streams, builtin_scene_streams::kSet };
      const glm::quat turn = glm::angleAxis(glm::radians(90.f), glm::vec3{ 0.f, 1.f, 0.f });
      switch (which) {
        case 0: draw.line({ 0.f, 0.f, 0.f }, { 1.f, 2.f, 3.f }, { 1.f, 0.f, 0.f, 1.f }); break;
        case 1: draw.triangle({ 0.f, 0.f, 0.f }, { 1.f, 0.f, 0.f }, { 0.f, 1.f, 0.f }, { 0.f, 1.f, 0.f, 1.f }); break;
        case 2: draw.point({ 1.f, 2.f, 3.f }, { 0.f, 0.f, 1.f, 1.f }); break;
        case 3: draw.ray({ 0.f, 1.f, 0.f }, { 0.f, 0.f, 2.f }, 3.f, { 1.f, 1.f, 0.f, 1.f }); break;
        case 4: draw.arrow({ 1.f, 0.f, 0.f }, { 1.f, 3.f, 0.f }, { 1.f, 0.5f, 0.f, 1.f }); break;
        case 5: draw.aabb(glm::vec3{ 0.f, 0.f, 0.f }, glm::vec3{ 1.f, 2.f, 3.f }, { 0.f, 1.f, 1.f, 1.f }); break;
        case 6: draw.obb(compose_mat4({ 1.f, 2.f, 3.f }, turn, { 2.f, 1.f, 4.f }), { 1.f, 0.f, 1.f, 1.f }); break;
        case 7: draw.sphere({ 0.f, 1.f, 0.f }, 2.f, { 1.f, 1.f, 1.f, 1.f }); break;

        case 8: {
          camera seen_through = in.s.try_get_component<camera_component>(in.eye)->camera;
          const glm::mat4 projection = seen_through.get_projection_matrix(glm::ivec2(kPicture));
          draw.frustum(glm::inverse(projection * seen_through.get_view_matrix()), { 0.5f, 0.5f, 0.5f, 1.f });
        } break;

        case 9: draw.transform(compose_mat4({ 1.f, 2.f, 3.f }, turn, glm::vec3{ 1.f }), 2.f); break;

        case 10: {
          resource_handle of_body = {};
          of_body.id = kBodyMesh;
          draw.mesh(of_body, compose_mat4({ 1.f, 0.f, 0.f }, turn, glm::vec3{ 2.f }), { 1.f, 1.f, 0.f, 0.5f }, true);
        } break;

        case 11: emit_grid_lines(draw, *in.s.try_get_component<grid_component>(in.floor), in.s.get_world_transform(in.floor)); break;
        default: FAIL() << "there are twelve";
      }
    }

    enum class by { CSHARP,
                    LUA,
                    PROGRAM };
    constexpr static by kEach[] = { by::CSHARP, by::LUA, by::PROGRAM };
    static std::string_view name_of(const by who) {
      return who == by::CSHARP ? "C#" : who == by::LUA ? "Lua" :
                                                         "a program";
    }

    /// the status the program's last row left. one that is none when it did not build
    uint64_t program_leaves(const std::string_view code) {
      const opt<program_end> end = run_program(std::format("{}{}", kProgramNames, code));
      EXPECT_TRUE(end.has_value()) << "the program did not build: " << said;
      return end.has_value() ? end->flag : std::numeric_limits<uint64_t>::max();
    }
    std::vector<std::string> lua_says(const std::string_view code) {
      return lua_tells(std::format("{}local T = Other:Tell()\n{}", kLuaNames, code));
    }

    ::testing::AssertionResult asked(const by who, const size_t which) {
      switch (who) {
        case by::CSHARP: {
          const int32_t answer = csharp<int32_t>("DrawApiProbe", "Shape", static_cast<int32_t>(which));
          return answer == 1 ? ::testing::AssertionSuccess() : ::testing::AssertionFailure() << "C# answered " << answer;
        }

        case by::LUA: {
          const std::string error = lua_error(std::format("{}local done, why = {}\nif why ~= nil then error(why) end\n", kLuaNames, kShapes[which].lua));
          return error.empty() ? ::testing::AssertionSuccess() : ::testing::AssertionFailure() << "Lua raised: " << error;
        }

        case by::PROGRAM: {
          const uint64_t left = program_leaves(kShapes[which].program);
          return left == static_cast<uint64_t>(VM_OK) ? ::testing::AssertionSuccess() : ::testing::AssertionFailure() << "the program's last row left " << left;
        }

        default: return ::testing::AssertionFailure() << "nobody to ask";
      }
    }

    opt<render_stream> streams;
  };

  TEST_F(script_draw_tests, each_of_the_twelve_shapes_is_drawn_from_the_three_as_the_engine_draws_it) {
    drawn_scene in;
    ASSERT_EQ(std::size(kShapes), 12u);

    for (size_t which = 0; which < std::size(kShapes); ++which) {
      const shape& one = kShapes[which];
      engines_own(which, in);
      const taken wanted = take();
      if (one.lines.has_value()) {
        EXPECT_EQ(wanted.lines.size(), *one.lines) << one.name;
      } else {
        EXPECT_GT(wanted.lines.size(), 0u) << one.name;
      }
      EXPECT_EQ(wanted.tris.size(), one.tris) << one.name;
      EXPECT_EQ(wanted.points.size(), one.points) << one.name;
      EXPECT_EQ(wanted.meshes.size(), one.meshes) << one.name;

      for (const by who : kEach) {
        ASSERT_TRUE(asked(who, which)) << one.name << " from " << name_of(who);
        const taken drawn = take();
        EXPECT_TRUE(same(drawn.lines, wanted.lines)) << "the lines of " << one.name << " from " << name_of(who);
        EXPECT_TRUE(same(drawn.tris, wanted.tris)) << "the triangles of " << one.name << " from " << name_of(who);
        EXPECT_TRUE(same(drawn.points, wanted.points)) << "the points of " << one.name << " from " << name_of(who);
        EXPECT_TRUE(same(drawn.meshes, wanted.meshes)) << "the meshes of " << one.name << " from " << name_of(who);
      }
    }
  }

  TEST_F(script_draw_tests, a_shape_asked_of_what_it_is_not_drawn_from_draws_nothing_and_says_why) {
    {
      drawn_scene in;

      /// a camera, a model and a grid the object has not
      EXPECT_EQ(program_leaves("draw frustum bare [1.0, 1.0, 1.0, 1.0]\n"), static_cast<uint64_t>(VM_BAD_ARGUMENT));
      EXPECT_EQ(program_leaves("draw mesh bare [0.0, 0.0, 0.0] turn [1.0, 1.0, 1.0] [1.0, 1.0, 1.0, 1.0] false\n"), static_cast<uint64_t>(VM_BAD_ARGUMENT));
      EXPECT_EQ(program_leaves("draw grid bare\n"), static_cast<uint64_t>(VM_BAD_ARGUMENT));
      EXPECT_EQ(lua_says("local _, why = d:Frustum(bare, Vec4.new(1, 1, 1, 1))\nT:Flag(why ~= nil)\n"
                         "_, why = d:Mesh(bare, Vec3.new(0, 0, 0), turn, Vec3.new(1, 1, 1), Vec4.new(1, 1, 1, 1), false)\nT:Flag(why ~= nil)\n"
                         "_, why = d:Grid(bare)\nT:Flag(why ~= nil)\n"),
                (std::vector<std::string>{ "true", "true", "true" }));

      /// an object the scene has not
      EXPECT_EQ(program_leaves("draw frustum 12345 [1.0, 1.0, 1.0, 1.0]\n"), static_cast<uint64_t>(VM_STALE_HANDLE));
      EXPECT_EQ(program_leaves("draw grid 12345\n"), static_cast<uint64_t>(VM_STALE_HANDLE));
      EXPECT_EQ(program_leaves("draw mesh 12345 [0.0, 0.0, 0.0] turn [1.0, 1.0, 1.0] [1.0, 1.0, 1.0, 1.0] false\n"), static_cast<uint64_t>(VM_STALE_HANDLE));
      EXPECT_EQ(lua_says("local _, why = d:Grid(12345)\nT:Flag(why ~= nil)\n"), (std::vector<std::string>{ "true" }));

      /// a ray that points nowhere
      EXPECT_EQ(program_leaves("draw ray [0.0, 1.0, 0.0] [0.0, 0.0, 0.0] 3.0 [1.0, 1.0, 0.0, 1.0]\n"), static_cast<uint64_t>(VM_BAD_ARGUMENT));
      EXPECT_EQ(lua_says("local _, why = d:Ray(Vec3.new(0, 1, 0), Vec3.new(0, 0, 0), 3.0, Vec4.new(1, 1, 0, 1))\nT:Flag(why ~= nil)\n"), (std::vector<std::string>{ "true" }));

      /// a model that has not loaded yet is drawn when it has, and is nothing wrong until then
      EXPECT_EQ(program_leaves("draw mesh loading [0.0, 0.0, 0.0] turn [1.0, 1.0, 1.0] [1.0, 1.0, 1.0, 1.0] false\n"), static_cast<uint64_t>(VM_OK));
      EXPECT_EQ(lua_says("local _, why = d:Mesh(loading, Vec3.new(0, 0, 0), turn, Vec3.new(1, 1, 1), Vec4.new(1, 1, 1, 1), false)\nT:Flag(why == nil)\n"), (std::vector<std::string>{ "true" }));

      EXPECT_EQ(csharp<int32_t>("DrawApiProbe", "OfBare"), 1);
      EXPECT_EQ(take().all(), 0u);
    }

    /// with no scene there is no object to ask, and a shape that needs none is drawn
    EXPECT_EQ(program_leaves("draw frustum eye [1.0, 1.0, 1.0, 1.0]\n"), static_cast<uint64_t>(VM_NO_ACTIVE_SCENE));
    EXPECT_EQ(program_leaves("draw grid floor\n"), static_cast<uint64_t>(VM_NO_ACTIVE_SCENE));
    EXPECT_EQ(take().all(), 0u);
    EXPECT_EQ(program_leaves("draw line [0.0, 0.0, 0.0] [1.0, 2.0, 3.0] [1.0, 0.0, 0.0, 1.0]\n"), static_cast<uint64_t>(VM_OK));
    EXPECT_EQ(take().lines.size(), 2u);
  }

  TEST_F(script_draw_tests, a_view_that_is_not_here_draws_nothing_and_one_that_is_holds_its_own) {
    /// a game has no debug view: what is asked of one is dropped
    EXPECT_EQ(csharp<int32_t>("DrawApiProbe", "DebugLine", 0), 1);
    EXPECT_EQ(csharp<int32_t>("DrawApiProbe", "DebugLine", 1), 1);
    EXPECT_EQ(take().all(), 0u);

    add_streams(builtin_debug_streams::kSet);
    add_streams(builtin_debug_occluded_streams::kSet);

    EXPECT_EQ(csharp<int32_t>("DrawApiProbe", "DebugLine", 0), 1);
    EXPECT_EQ(streams->count(builtin_debug_streams::kLines), 2u);
    EXPECT_EQ(streams->count(builtin_debug_occluded_streams::kLines), 0u);
    EXPECT_EQ(streams->count(builtin_scene_streams::kLines), 0u);
    streams->clear();

    EXPECT_EQ(csharp<int32_t>("DrawApiProbe", "DebugLine", 1), 1);
    EXPECT_EQ(streams->count(builtin_debug_occluded_streams::kLines), 2u);
    EXPECT_EQ(streams->count(builtin_debug_streams::kLines), 0u);
    streams->clear();

    /// a row of the device draws in the scene
    EXPECT_EQ(program_leaves("draw line [0.0, 0.0, 0.0] [1.0, 2.0, 3.0] [1.0, 0.0, 0.0, 1.0]\n"), static_cast<uint64_t>(VM_OK));
    EXPECT_EQ(streams->count(builtin_scene_streams::kLines), 2u);
    EXPECT_EQ(streams->count(builtin_debug_streams::kLines), 0u);
  }

}  // namespace other
