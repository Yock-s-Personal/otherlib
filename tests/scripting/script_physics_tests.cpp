/**
 * \file tests/scripting/script_physics_tests.cpp
 *
 * the scene's physics as a script has it, asked from C#, from Lua and from a program and
 * put beside what the engine answers: what a line and a shape meet, every one of them, what
 * a shape is in, a mask of layers by name, gravity, a body pushed, put somewhere and
 * swept, its settings one at a time, and a weld
 **/
#include <functional>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "math/euler.hpp"

#include "physics/physics_environment.hpp"
#include "physics/physics_layers.hpp"
#include "physics_world/physics_body.hpp"
#include "physics_world/physics_world.hpp"

#include "object/physics_component.hpp"
#include "object/physics_joint_component.hpp"
#include "scene/object_transforms.hpp"

#include "scripting/script_physics.hpp"

#include "script_api_tests.hpp"

namespace other {
  namespace {

    constexpr uint32_t kRed = 1u << 1;
    constexpr glm::vec3 kFrom = { 0.f, 0.f, 0.f };
    constexpr glm::vec3 kAlong = { 1.f, 0.f, 0.f };

    constexpr std::string_view kLuaNames =
      "local p, t, o, T = Other:Physics(), Other:Transform(), Other:Object(), Other:Tell()\n"
      "local ALL = Other.Enums.Layers.ALL\n"
      "local from, along = Vec3.new(0, 0, 0), Vec3.new(1, 0, 0)\n"
      "local crate, lift, mark = o:WithTagAt('crate', 0), o:WithTagAt('lift', 0), o:WithTagAt('mark', 0)\n";
    constexpr std::string_view kProgramNames =
      "let from = [0.0, 0.0, 0.0]\n"
      "let along = [1.0, 0.0, 0.0]\n"
      "let crate = object.with_tag_at(\"crate\", 0)\n"
      "let lift = object.with_tag_at(\"lift\", 0)\n"
      "let mark = object.with_tag_at(\"mark\", 0)\n";

    constexpr std::string_view kLuaTellsHit = "T:Flag(hit.found)\nT:Object(hit.object)\nT:Vec3(hit.point)\nT:Vec3(hit.normal)\nT:Number(hit.distance)\n";
    constexpr std::string_view kProgramTellsHit = "tell flag hit.found\ntell object hit.object\ntell vec3 hit.point\ntell vec3 hit.normal\ntell number hit.distance\n";

    bool close(const glm::vec3& a, const glm::vec3& b, const float within = 1e-3f) {
      return glm::length(a - b) <= within * std::max(1.f, glm::length(b));
    }

  }  // namespace

  class script_physics_tests : public script_api_test {
   protected:
    void SetUp() override {
      script_api_test::SetUp();
      physics_layers layers;
      layers.add("red");
      subsystem<physics_environment>::get()->set_layers(layers);
    }

    void TearDown() override {
      subsystem<physics_environment>::get()->set_layers({});
      script_api_test::TearDown();
    }

    static void tick(scene& s, int n = 1) {
      scope<asset_handler> assets = nullptr;
      const double step = subsystem<physics_environment>::get()->get_fixed_step();
      for (int i = 0; i < n; ++i) {
        s.update(step, assets);
      }
    }

    /// unit boxes along +x that nothing moves: a trigger at 2, one at 4, one at 7 in red.
    ///  a crate that floats over them, a kinematic lift over that, and a mark with no body.
    ///  each has its name in small letters as a tag
    struct boxes_scene : bound_scene {
      natural_t gate = 0;
      natural_t middle = 0;
      natural_t far_one = 0;
      natural_t crate = 0;
      natural_t lift = 0;
      natural_t mark = 0;

      boxes_scene() {
        physics_body::settings still;
        still.body_type = physics_body::STATIC;
        physics_body::settings sensor = still;
        sensor.is_trigger = true;
        physics_body::settings red = still;
        red.layers = kRed;
        physics_body::settings floating;
        floating.body_type = physics_body::DYNAMIC;
        floating.gravity_factor = 0.f;
        floating.linear_damping = 0.f;
        floating.angular_damping = 0.f;
        physics_body::settings swept;
        swept.body_type = physics_body::KINEMATIC;

        gate = add("Gate", { 2.f, 0.f, 0.f }, &sensor);
        middle = add("Middle", { 4.f, 0.f, 0.f }, &still);
        far_one = add("Far", { 7.f, 0.f, 0.f }, &red);
        crate = add("Crate", { 0.f, 5.f, 0.f }, &floating);
        lift = add("Lift", { 0.f, 10.f, 0.f }, &swept);
        mark = add("Mark", { 0.f, 20.f, 0.f }, nullptr);
        s.play();
        tick(s);
      }
      ~boxes_scene() { s.stop(); }

      natural_t add(const std::string& name, const glm::vec3& at, const physics_body::settings* body) {
        scene_object& made = s.create_object(name, at);
        if (body != nullptr) {
          s.add_component<physics_component>(&made, *body);
        }
        std::string tag = name;
        std::ranges::transform(tag, tag.begin(), [](const unsigned char c) -> char { return static_cast<char>(std::tolower(c)); });
        EXPECT_TRUE(s.add_object_tag(made.id, tag));
        return made.id;
      }

      physics_world& world() { return *s.physics(); }
      physics_body* body_of(const natural_t object) { return s.try_get_component<physics_component>(object)->body; }

      /// the object C#'s probe names by a number
      natural_t by_number(const int number) const {
        const natural_t ids[] = { 0, gate, middle, far_one, crate, lift };
        return number >= 0 && number < 6 ? ids[number] : 0;
      }
    };

    std::vector<std::string> lua_says(const std::string_view code) {
      return lua_tells(std::format("{}{}", kLuaNames, code));
    }
    std::vector<std::string> program_says(const std::string_view code) {
      return program_tells(std::format("{}{}", kProgramNames, code));
    }

    static std::vector<std::string> told_of(const raycast_hit& hit) {
      return { hit.hit ? "true" : "false", std::format("object {}", hit.hit ? hit.owner_object_id : 0), text_of(hit.point), text_of(hit.normal), text_of(static_cast<double>(hit.distance)) };
    }

    /// what C#'s probe says a query met, as the other two tell it
    std::vector<std::string> csharp_hit(const boxes_scene& at, const int32_t what) {
      float parts[9] = {};
      for (int32_t part = 0; part < 9; ++part) {
        parts[part] = csharp<float>("PhysicsProbe", "Cast", what, part);
      }
      return { parts[0] != 0.f ? "true" : "false", std::format("object {}", at.by_number(static_cast<int>(parts[1]))), script_api::as_text(parts + 2, 3), script_api::as_text(parts + 5, 3),
               text_of(static_cast<double>(parts[8])) };
    }

    /// objects as the digits C#'s probe gives them, each its number among the names
    static std::vector<std::string> told_of_digits(const boxes_scene& at, int32_t digits) {
      std::vector<std::string> told;
      for (; digits > 0; digits /= 10) {
        told.insert(told.begin(), std::format("object {}", at.by_number(digits % 10)));
      }
      told.insert(told.begin(), std::format("{}", told.size()));
      return told;
    }

    static std::vector<std::string> told_of_objects(const std::span<const natural_t> objects) {
      std::vector<std::string> told = { std::format("{}", objects.size()) };
      for (const natural_t object : objects) {
        told.push_back(std::format("object {}", object));
      }
      return told;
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
          const opt<program_end> end = run_program(std::format("{}{}", kProgramNames, in_program));
          if (!end.has_value()) {
            return ::testing::AssertionFailure() << "the program did not build: " << said;
          }
          return end->stopped ? ::testing::AssertionSuccess() : ::testing::AssertionFailure() << "the program did not come to its end";
        }

        default: return ::testing::AssertionFailure() << "nobody to ask";
      }
    }
  };

  TEST_F(script_physics_tests, the_three_languages_are_given_the_same_closest_hit) {
    const query_shape ball = { .shape_kind = query_shape::SPHERE, .radius = 0.25f };
    const query_shape turned_box = { .shape_kind = query_shape::BOX, .half_extents = glm::vec3(0.25f), .rotation = quat_from_euler({ 0.f, 45.f, 0.f }) };
    const query_shape pill = { .shape_kind = query_shape::CAPSULE, .radius = 0.25f, .half_height = 0.5f };

    struct row {
      std::string_view what;
      std::string_view lua;
      std::string_view program;
      std::function<raycast_hit()> engine;
    };
    const row rows[] = {
      { "a ray", "p:Ray(from, along, 20, ALL, false)", "physics.ray(from, along, 20.0, Layers.ALL, false)", [] { return script_physics::ray(kFrom, kAlong, 20.f, {}); } },
      { "a ray that sees triggers", "p:Ray(from, along, 20, ALL, true)", "physics.ray(from, along, 20.0, Layers.ALL, true)",
        [] { return script_physics::ray(kFrom, kAlong, 20.f, { .triggers = true }); } },
      { "a ray that sees red alone", "p:Ray(from, along, 20, p:Mask('red'), false)", "physics.ray(from, along, 20.0, physics.mask(\"red\"), false)",
        [] { return script_physics::ray(kFrom, kAlong, 20.f, { .layers = kRed }); } },
      { "a sphere", "p:SphereCast(from, along, 20, 0.25, ALL, false)", "physics.sphere_cast(from, along, 20.0, 0.25, Layers.ALL, false)",
        [&] { return script_physics::cast(ball, kFrom, kAlong, 20.f, {}); } },
      { "a box turned an eighth", "p:BoxCast(from, along, 20, Vec3.new(0.25, 0.25, 0.25), Vec3.new(0, 45, 0), ALL, false)",
        "physics.box_cast(from, along, 20.0, [0.25, 0.25, 0.25], [0.0, 45.0, 0.0], Layers.ALL, false)", [&] { return script_physics::cast(turned_box, kFrom, kAlong, 20.f, {}); } },
      { "a capsule", "p:CapsuleCast(from, along, 20, 0.25, 0.5, ALL, false)", "physics.capsule_cast(from, along, 20.0, 0.25, 0.5, Layers.ALL, false)",
        [&] { return script_physics::cast(pill, kFrom, kAlong, 20.f, {}); } },
    };

    boxes_scene at;
    for (int32_t number = 0; number < static_cast<int32_t>(std::size(rows)); ++number) {
      const row& asked = rows[number];
      const raycast_hit hit = asked.engine();
      ASSERT_TRUE(hit.hit) << asked.what << " meets nothing, and proves nothing";
      const std::vector<std::string> wanted = told_of(hit);
      EXPECT_EQ(csharp_hit(at, number), wanted) << asked.what << " from C#";
      EXPECT_EQ(lua_says(std::format("local hit = {}\n{}", asked.lua, kLuaTellsHit)), wanted) << asked.what << " from Lua";
      EXPECT_EQ(program_says(std::format("let hit = {}\n{}", asked.program, kProgramTellsHit)), wanted) << asked.what << " from a program";
    }

    /// and the three know which box each of the first three met
    EXPECT_EQ(script_physics::ray(kFrom, kAlong, 20.f, {}).owner_object_id, at.middle);
    EXPECT_EQ(script_physics::ray(kFrom, kAlong, 20.f, { .triggers = true }).owner_object_id, at.gate);
    EXPECT_EQ(script_physics::ray(kFrom, kAlong, 20.f, { .layers = kRed }).owner_object_id, at.far_one);

    /// a line that meets nothing gives a hit that says so, with no object
    const std::vector<std::string> nothing = told_of(raycast_hit{});
    /// Lua has no object as nil, as every row that gives one does
    EXPECT_EQ(lua_says("local hit = p:Ray(from, Vec3.new(-1, 0, 0), 20, ALL, false)\nT:Flag(hit.found)\nT:Flag(hit.object == nil)\nT:Vec3(hit.point)\nT:Vec3(hit.normal)\nT:Number(hit.distance)"),
              (std::vector<std::string>{ "false", "true", nothing[2], nothing[3], nothing[4] }));
    EXPECT_EQ(program_says(std::format("let hit = physics.ray(from, [-1.0, 0.0, 0.0], 20.0, Layers.ALL, false)\n{}", kProgramTellsHit)), nothing);
  }

  TEST_F(script_physics_tests, a_program_reads_a_hit_by_its_parts_and_is_given_another_in_its_place) {
    boxes_scene at;
    /// a part of a part, a hit used in a sum and a test, and the variable given a new hit
    EXPECT_EQ(program_says("let hit = physics.ray(from, along, 20.0, Layers.ALL, false)\n"
                           "tell number hit.point.x\n"
                           "tell number hit.distance + 1.0\n"
                           "if (hit.found) {\n  tell text \"met\"\n}\n"
                           "hit = physics.ray(from, along, 20.0, Layers.ALL, true)\n"
                           "tell number hit.distance\n"
                           "hit = physics.ray(from, [-1.0, 0.0, 0.0], 20.0, Layers.ALL, false)\n"
                           "tell flag hit.found\n"),
              (std::vector<std::string>{ text_of(3.5), text_of(4.5), "met", text_of(1.5), "false" }));

    EXPECT_TRUE(refused(std::format("{}let hit = physics.ray(from, along, 20.0, Layers.ALL, false)\ntell number hit\n", kProgramNames), "was given a struct"));
    EXPECT_TRUE(refused(std::format("{}let hit = physics.ray(from, along, 20.0, Layers.ALL, false)\ntell number hit.nowhere\n", kProgramNames), "nowhere"));
    EXPECT_TRUE(refused(std::format("{}let hit = physics.ray(from, along, 20.0, Layers.ALL, false)\nhit.distance = 2.0\n", kProgramNames), "'hit' holds a Hit, whose values are read and not changed one at a time"));
  }

  TEST_F(script_physics_tests, the_three_languages_are_given_the_same_list_of_hits) {
    const query_shape ball = { .shape_kind = query_shape::SPHERE, .radius = 0.25f };
    const query_shape box = { .shape_kind = query_shape::BOX, .half_extents = glm::vec3(0.25f) };
    const query_shape pill = { .shape_kind = query_shape::CAPSULE, .radius = 0.25f, .half_height = 0.5f };

    struct row {
      std::string_view what;
      std::string_view lua;
      /// the row's name and its values, without the nth
      std::string_view program_row;
      std::string_view program_values;
      std::function<ostd::vector<raycast_hit>()> engine;
    };
    const row rows[] = {
      { "a ray", "p:RayAll(from, along, 20, ALL, true)", "ray_all", "from, along, 20.0, Layers.ALL, true", [] { return script_physics::ray_all(kFrom, kAlong, 20.f, { .triggers = true }); } },
      { "a sphere", "p:SphereCastAll(from, along, 20, 0.25, ALL, true)", "sphere_cast_all", "from, along, 20.0, 0.25, Layers.ALL, true",
        [&] { return script_physics::cast_all(ball, kFrom, kAlong, 20.f, { .triggers = true }); } },
      { "a box", "p:BoxCastAll(from, along, 20, Vec3.new(0.25, 0.25, 0.25), Vec3.new(0, 0, 0), ALL, true)", "box_cast_all",
        "from, along, 20.0, [0.25, 0.25, 0.25], [0.0, 0.0, 0.0], Layers.ALL, true", [&] { return script_physics::cast_all(box, kFrom, kAlong, 20.f, { .triggers = true }); } },
      { "a capsule", "p:CapsuleCastAll(from, along, 20, 0.25, 0.5, ALL, true)", "capsule_cast_all", "from, along, 20.0, 0.25, 0.5, Layers.ALL, true",
        [&] { return script_physics::cast_all(pill, kFrom, kAlong, 20.f, { .triggers = true }); } },
    };

    boxes_scene at;
    for (int32_t number = 0; number < static_cast<int32_t>(std::size(rows)); ++number) {
      const row& asked = rows[number];
      const ostd::vector<raycast_hit> hits = asked.engine();
      ostd::vector<natural_t> objects;
      for (const raycast_hit& hit : hits) {
        objects.push_back(hit.owner_object_id);
      }
      ASSERT_EQ(objects, (ostd::vector<natural_t>{ at.gate, at.middle, at.far_one })) << asked.what;
      const std::vector<std::string> wanted = told_of_objects(objects);

      EXPECT_EQ(told_of_digits(at, csharp<int32_t>("PhysicsProbe", "CastAll", number)), wanted) << asked.what << " from C#";
      EXPECT_EQ(lua_says(std::format("local hits = {}\nT:Whole(#hits)\nfor _, hit in ipairs(hits) do\n  T:Object(hit.object)\nend\n", asked.lua)), wanted) << asked.what << " from Lua";
      /// a program is given a list as how many and the nth, and one past the end is no hit
      std::string program = std::format("tell whole physics.{}_count({})\n", asked.program_row, asked.program_values);
      for (size_t nth = 0; nth < hits.size(); ++nth) {
        program += std::format("let hit{0} = physics.{1}_at({2}, {0})\ntell object hit{0}.object\n", nth, asked.program_row, asked.program_values);
      }
      EXPECT_EQ(program_says(program), wanted) << asked.what << " from a program";
      EXPECT_EQ(program_says(std::format("let past = physics.{}_at({}, {})\ntell flag past.found\ntell object past.object\n", asked.program_row, asked.program_values, hits.size())),
                (std::vector<std::string>{ "false", "object 0" }))
        << asked.what;
      /// the nth of them is the whole hit, as the list's own is
      EXPECT_EQ(program_says(std::format("let hit = physics.{}_at({}, 1)\n{}", asked.program_row, asked.program_values, kProgramTellsHit)), told_of(hits[1])) << asked.what;
      EXPECT_EQ(lua_says(std::format("local hit = ({})[2]\n{}", asked.lua, kLuaTellsHit)), told_of(hits[1])) << asked.what;
    }

    EXPECT_TRUE(refused(std::format("{}let hits = physics.ray_all(from, along, 20.0, Layers.ALL, true)\n", kProgramNames), "ray_all"));
  }

  TEST_F(script_physics_tests, the_three_languages_are_given_the_same_objects_a_shape_is_in) {
    const glm::vec3 between = { 5.5f, 0.f, 0.f };
    struct row {
      std::string_view what;
      std::string_view lua;
      std::string_view program_row;
      std::string_view program_values;
      query_shape shape;
      glm::vec3 where;
      query_filter filter;
    };
    const row rows[] = {
      { "a sphere over two", "p:OverlapSphere(Vec3.new(5.5, 0, 0), 1.2, ALL, false)", "overlap_sphere", "[5.5, 0.0, 0.0], 1.2, Layers.ALL, false", { .shape_kind = query_shape::SPHERE, .radius = 1.2f }, between, {} },
      { "a sphere that sees red alone", "p:OverlapSphere(Vec3.new(5.5, 0, 0), 1.2, p:Mask('red'), false)", "overlap_sphere", "[5.5, 0.0, 0.0], 1.2, physics.mask(\"red\"), false", { .shape_kind = query_shape::SPHERE, .radius = 1.2f }, between, { .layers = kRed } },
      { "a plank over two", "p:OverlapBox(Vec3.new(5.5, 0, 0), Vec3.new(1.2, 0.1, 0.1), Vec3.new(0, 0, 0), ALL, false)", "overlap_box", "[5.5, 0.0, 0.0], [1.2, 0.1, 0.1], [0.0, 0.0, 0.0], Layers.ALL, false", { .shape_kind = query_shape::BOX, .half_extents = { 1.2f, 0.1f, 0.1f } }, between, {} },
      { "a capsule standing in one", "p:OverlapCapsule(Vec3.new(4, 1, 0), 0.2, 0.5, ALL, false)", "overlap_capsule", "[4.0, 1.0, 0.0], 0.2, 0.5, Layers.ALL, false", { .shape_kind = query_shape::CAPSULE, .radius = 0.2f, .half_height = 0.5f }, { 4.f, 1.f, 0.f }, {} },
      { "a point in one", "p:OverlapPoint(Vec3.new(4.2, 0.3, -0.1), ALL, false)", "overlap_point", "[4.2, 0.3, -0.1], Layers.ALL, false", { .shape_kind = query_shape::POINT }, { 4.2f, 0.3f, -0.1f }, {} },
      { "a point in the trigger", "p:OverlapPoint(Vec3.new(2, 0, 0), ALL, true)", "overlap_point", "[2.0, 0.0, 0.0], Layers.ALL, true", { .shape_kind = query_shape::POINT }, { 2.f, 0.f, 0.f }, { .triggers = true } },
    };

    boxes_scene at;
    const size_t how_many[] = { 2, 1, 2, 1, 1, 1 };
    for (int32_t number = 0; number < static_cast<int32_t>(std::size(rows)); ++number) {
      const row& asked = rows[number];
      const ostd::vector<natural_t> found = script_physics::overlap(asked.shape, asked.where, asked.filter);
      ASSERT_EQ(found.size(), how_many[number]) << asked.what;
      const std::vector<std::string> wanted = told_of_objects(found);

      EXPECT_EQ(told_of_digits(at, csharp<int32_t>("PhysicsProbe", "Overlap", number)), wanted) << asked.what << " from C#";
      EXPECT_EQ(lua_says(std::format("local found = {}\nT:Whole(#found)\nfor _, one in ipairs(found) do\n  T:Object(one)\nend\n", asked.lua)), wanted) << asked.what << " from Lua";
      std::string program = std::format("tell whole physics.{}_count({})\n", asked.program_row, asked.program_values);
      for (size_t nth = 0; nth < found.size(); ++nth) {
        program += std::format("tell object physics.{}_at({}, {})\n", asked.program_row, asked.program_values, nth);
      }
      EXPECT_EQ(program_says(program), wanted) << asked.what << " from a program";
      EXPECT_EQ(program_says(std::format("tell object physics.{}_at({}, {})\n", asked.program_row, asked.program_values, found.size())), std::vector<std::string>{ "object 0" }) << asked.what;
    }

    /// in the trigger with nobody asking for triggers there is nothing
    EXPECT_EQ(lua_says("T:Whole(#p:OverlapPoint(Vec3.new(2, 0, 0), ALL, false))"), std::vector<std::string>{ "0" });
    EXPECT_EQ(program_says("tell whole physics.overlap_point_count([2.0, 0.0, 0.0], Layers.ALL, false)\n"), std::vector<std::string>{ "0" });
  }

  TEST_F(script_physics_tests, a_mask_is_the_bits_of_the_layers_named) {
    boxes_scene at;
    EXPECT_EQ(csharp<int32_t>("PhysicsProbe", "Mask", 0), 2);
    EXPECT_EQ(csharp<int32_t>("PhysicsProbe", "Mask", 1), 3);
    EXPECT_EQ(csharp<int32_t>("PhysicsProbe", "Mask", 2), 0) << "a layer there is none of is no bit";
    EXPECT_EQ(csharp<int32_t>("PhysicsProbe", "Mask", 3), 2) << "the project's layers by name";

    EXPECT_EQ(lua_says("T:Whole(p:Mask('red'))\nT:Whole(p:Mask('default, red'))\nT:Whole(p:Mask(''))\nT:Flag(ALL == 0xFFFFFFFF)\nT:Whole(Other.Enums.Layers.NONE)"),
              (std::vector<std::string>{ "2", "3", "0", "true", "0" }));
    EXPECT_EQ(lua_says("local bits, why = p:Mask('red, nowhere')\nT:Whole(bits)\nT:Flag(why ~= nil)"), (std::vector<std::string>{ "2", "true" }));
    EXPECT_EQ(program_says("tell whole physics.mask(\"red\")\ntell whole physics.mask(\"default, red\")\ntell whole physics.mask(\"\")\ntell whole Layers.NONE\n"),
              (std::vector<std::string>{ "2", "3", "0", "0" }));
    const opt<program_end> end = run_program("let bits = physics.mask(\"nowhere\")\n");
    ASSERT_TRUE(end.has_value()) << said;
    EXPECT_EQ(end->flag, static_cast<uint64_t>(VM_BAD_ARGUMENT));
  }

  TEST_F(script_physics_tests, gravity_is_read_and_set_by_each) {
    const glm::vec3 given = { 1.f, -2.f, 3.f };
    for (const by who : kEach) {
      boxes_scene at;
      const glm::vec3 as_made = at.world().get_gravity();
      float parts[3] = {};
      for (int32_t part = 0; part < 3; ++part) {
        parts[part] = csharp<float>("PhysicsProbe", "Gravity", part);
      }
      const std::vector<std::string> read = who == by::CSHARP ? std::vector<std::string>{ script_api::as_text(parts, 3) } :
        who == by::LUA                                        ? lua_says("T:Vec3(p:Gravity())") :
                                                                program_says("tell vec3 physics.gravity()\n");
      EXPECT_EQ(read, std::vector<std::string>{ text_of(as_made) }) << name_of(who);

      const auto in_csharp = [&]() -> int32_t {
        return csharp<int32_t>("PhysicsProbe", "Do", 0, given.x, given.y, given.z);
      };
      ASSERT_TRUE(done(who, in_csharp, "p:SetGravity(Vec3.new(1, -2, 3))", "physics set_gravity [1.0, -2.0, 3.0]\n")) << name_of(who);
      EXPECT_TRUE(close(at.world().get_gravity(), given)) << name_of(who);
    }
  }

  TEST_F(script_physics_tests, a_body_is_pushed_put_somewhere_and_swept_the_same_by_each) {
    struct row {
      std::string_view what;
      int32_t number;
      glm::vec3 given;
      std::string_view lua;
      std::string_view program;
      /// what is read of the scene once it is done and two steps have passed
      std::function<glm::vec3(boxes_scene&)> read;
      glm::vec3 wanted;
      float within;
    };
    const auto speed = [](boxes_scene& at) -> glm::vec3 {
      return at.world().get_linear_velocity(at.body_of(at.crate));
    };
    const auto spin = [](boxes_scene& at) -> glm::vec3 {
      return at.world().get_angular_velocity(at.body_of(at.crate));
    };
    const auto lift_place = [](boxes_scene& at) -> glm::vec3 {
      return at.body_of(at.lift)->get_current_position();
    };
    const float step = static_cast<float>(subsystem<physics_environment>::get()->get_fixed_step());
    // clang-format off
    const row rows[] = {
      { "its speed set", 1, { 1.f, 2.f, -3.f }, "p:SetLinearVelocity(crate, Vec3.new(1, 2, -3))", "physics set_linear_velocity crate [1.0, 2.0, -3.0]\n", speed, { 1.f, 2.f, -3.f }, 1e-3f },
      { "its spin set", 2, { 0.5f, 0.f, 1.f }, "p:SetAngularVelocity(crate, Vec3.new(0.5, 0, 1))", "physics set_angular_velocity crate [0.5, 0.0, 1.0]\n", spin, { 0.5f, 0.f, 1.f }, 1e-2f },
      { "pushed", 3, { 0.f, 0.f, 2.f }, "p:AddImpulse(crate, Vec3.new(0, 0, 2))", "physics add_impulse crate [0.0, 0.0, 2.0]\n", speed, { 0.f, 0.f, 2.f }, 1e-2f },
      { "given a force for a step", 4, { 60.f, 0.f, 0.f }, "p:AddForce(crate, Vec3.new(60, 0, 0))", "physics add_force crate [60.0, 0.0, 0.0]\n", speed, { 60.f * step, 0.f, 0.f }, 5e-2f },
      { "the lift sent up", 8, { 0.f, 12.f, 0.f }, "p:MoveKinematic(lift, Vec3.new(0, 12, 0), t:WorldRotation(lift))", "physics move_kinematic lift [0.0, 12.0, 0.0] transform.world_rotation(lift)\n",
        lift_place, { 0.f, 12.f, 0.f }, 1e-2f },
    };
    // clang-format on

    for (const row& asked : rows) {
      for (const by who : kEach) {
        boxes_scene at;
        const auto in_csharp = [&]() -> int32_t {
          return csharp<int32_t>("PhysicsProbe", "Do", asked.number, asked.given.x, asked.given.y, asked.given.z);
        };
        ASSERT_TRUE(done(who, in_csharp, asked.lua, asked.program)) << asked.what << " from " << name_of(who);
        tick(at.s, 2);
        const glm::vec3 got = asked.read(at);
        EXPECT_TRUE(close(got, asked.wanted, asked.within)) << asked.what << " from " << name_of(who) << ": " << text_of(got) << ", wanted " << text_of(asked.wanted);
      }
    }

    /// a twist turns it, the same from each
    glm::vec3 first = {};
    for (const by who : kEach) {
      boxes_scene at;
      const auto in_csharp = [&]() -> int32_t {
        return csharp<int32_t>("PhysicsProbe", "Do", 5, 0.f, 30.f, 0.f);
      };
      ASSERT_TRUE(done(who, in_csharp, "p:AddTorque(crate, Vec3.new(0, 30, 0))", "physics add_torque crate [0.0, 30.0, 0.0]\n")) << name_of(who);
      tick(at.s, 2);
      const glm::vec3 got = spin(at);
      EXPECT_GT(got.y, 0.1f) << name_of(who);
      if (who == by::CSHARP) {
        first = got;
      }
      EXPECT_TRUE(close(got, first)) << name_of(who);
    }

    /// what each reads of its speed and its spin is what the body has
    {
      boxes_scene at;
      at.world().set_linear_velocity(at.body_of(at.crate), { 1.f, 2.f, 3.f });
      at.world().set_angular_velocity(at.body_of(at.crate), { 0.f, 0.5f, 0.f });
      const std::vector<std::string> wanted = { text_of(at.world().get_linear_velocity(at.body_of(at.crate))), text_of(at.world().get_angular_velocity(at.body_of(at.crate))) };
      float parts[6] = {};
      for (int32_t part = 0; part < 6; ++part) {
        parts[part] = csharp<float>("PhysicsProbe", "Speed", part / 3, part % 3);
      }
      EXPECT_EQ((std::vector<std::string>{ script_api::as_text(parts, 3), script_api::as_text(parts + 3, 3) }), wanted);
      EXPECT_EQ(lua_says("T:Vec3(p:LinearVelocity(crate))\nT:Vec3(p:AngularVelocity(crate))"), wanted);
      EXPECT_EQ(program_says("tell vec3 physics.linear_velocity(crate)\ntell vec3 physics.angular_velocity(crate)\n"), wanted);
    }

    /// put somewhere: stopped as it stands, and with its speed when it is to keep it
    for (const bool keeps : { false, true }) {
      for (const by who : kEach) {
        boxes_scene at;
        at.world().set_linear_velocity(at.body_of(at.crate), { 2.f, 0.f, 0.f });
        const auto in_csharp = [&]() -> int32_t {
          return csharp<int32_t>("PhysicsProbe", "Do", keeps ? 7 : 6, 3.f, 4.f, 5.f);
        };
        ASSERT_TRUE(done(who, in_csharp, std::format("p:Teleport(crate, Vec3.new(3, 4, 5), t:WorldRotation(crate), {})", keeps),
                         std::format("physics teleport crate [3.0, 4.0, 5.0] transform.world_rotation(crate) {}\n", keeps)))
          << name_of(who);
        EXPECT_TRUE(close(at.body_of(at.crate)->get_current_position(), { 3.f, 4.f, 5.f })) << name_of(who);
        EXPECT_TRUE(close(object_transforms::world_position(at.s, at.crate), { 3.f, 4.f, 5.f })) << name_of(who) << ": the object is where its body is";
        EXPECT_TRUE(close(at.world().get_linear_velocity(at.body_of(at.crate)), keeps ? glm::vec3{ 2.f, 0.f, 0.f } : glm::vec3{ 0.f })) << name_of(who) << (keeps ? ": kept" : ": stopped");
        tick(at.s, 2);
        if (!keeps) {
          EXPECT_TRUE(close(object_transforms::world_position(at.s, at.crate), { 3.f, 4.f, 5.f }, 1e-2f)) << name_of(who) << ": and it stays there";
        }
      }
    }
  }

  TEST_F(script_physics_tests, what_cannot_be_done_to_a_body_says_so_in_each) {
    boxes_scene at;
    /// the mark has no body, and the crate's is not kinematic
    EXPECT_EQ(lua_says("local done, why = p:Teleport(mark, from, t:WorldRotation(mark), false)\nT:Flag(done)\nT:Flag(why ~= nil)"), (std::vector<std::string>{ "false", "true" }));
    EXPECT_EQ(lua_says("local done, why = p:MoveKinematic(crate, from, t:WorldRotation(crate))\nT:Flag(done)\nT:Flag(why ~= nil)"), (std::vector<std::string>{ "false", "true" }));
    EXPECT_EQ(lua_says("local done, why = p:AddImpulse(987654, along)\nT:Flag(done)\nT:Flag(why ~= nil)"), (std::vector<std::string>{ "false", "true" }));

    opt<program_end> end = run_program(std::format("{}physics teleport mark from transform.world_rotation(mark) false\n", kProgramNames));
    ASSERT_TRUE(end.has_value()) << said;
    EXPECT_EQ(end->flag, static_cast<uint64_t>(VM_BAD_ARGUMENT));
    end = run_program(std::format("{}let turn = transform.world_rotation(crate)\nphysics move_kinematic crate from turn\n", kProgramNames));
    ASSERT_TRUE(end.has_value()) << said;
    EXPECT_EQ(end->flag, static_cast<uint64_t>(VM_BAD_ARGUMENT));
    EXPECT_TRUE(close(object_transforms::world_position(at.s, at.crate), { 0.f, 5.f, 0.f })) << "what was refused moved nothing";

    EXPECT_EQ(csharp<int32_t>("PhysicsProbe", "Do", 8, 0.f, 12.f, 0.f), 1) << "the lift is kinematic";
  }

  TEST_F(script_physics_tests, a_bodys_settings_are_set_one_at_a_time_from_each_and_it_keeps_its_speed) {
    struct row {
      int32_t number;
      std::string_view field;
      float value;
      std::string_view lua_value;
      std::string_view program_value;
      std::function<float(const physics_body::settings&)> read;
    };
    // clang-format off
    const row rows[] = {
      { 0, "friction",          0.9f, "0.9",  "0.9",  [](const physics_body::settings& s) { return s.friction; } },
      { 1, "restitution",       0.4f, "0.4",  "0.4",  [](const physics_body::settings& s) { return s.restitution; } },
      { 2, "linear_damping",    0.f,  "0",    "0.0",  [](const physics_body::settings& s) { return s.linear_damping; } },
      { 3, "angular_damping",   0.3f, "0.3",  "0.3",  [](const physics_body::settings& s) { return s.angular_damping; } },
      { 4, "gravity_factor",    0.f,  "0",    "0.0",  [](const physics_body::settings& s) { return s.gravity_factor; } },
      { 5, "continuous_cd",     1.f,  "true", "true", [](const physics_body::settings& s) { return s.continuous_cd ? 1.f : 0.f; } },
      { 6, "layers",            3.f,  "3",    "3",    [](const physics_body::settings& s) { return static_cast<float>(s.layers); } },
      { 7, "own_collides_with", 1.f,  "true", "true", [](const physics_body::settings& s) { return s.own_collides_with ? 1.f : 0.f; } },
      { 8, "collides_with",     2.f,  "2",    "2",    [](const physics_body::settings& s) { return static_cast<float>(s.collides_with); } },
    };
    // clang-format on

    for (const row& asked : rows) {
      for (const by who : kEach) {
        boxes_scene at;
        physics_component& crate = *at.s.try_get_component<physics_component>(at.crate);
        at.world().set_linear_velocity(crate.body, { 3.f, 0.f, 0.f });
        const integer_t same_body = crate.body->id;

        const auto in_csharp = [&]() -> int32_t {
          return csharp<float>("PhysicsProbe", "Setting", asked.number, asked.value) == asked.value ? 1 : 0;
        };
        ASSERT_TRUE(done(who, in_csharp, std::format("crate:Get('physics').settings.{} = {}", asked.field, asked.lua_value),
                         std::format("crate.physics.settings.{} = {}\n", asked.field, asked.program_value)))
          << asked.field << " from " << name_of(who);
        EXPECT_FLOAT_EQ(asked.read(crate.settings), asked.value) << asked.field << " from " << name_of(who);
        tick(at.s, 2);
        EXPECT_FLOAT_EQ(asked.read(crate.body->applied_settings), asked.value) << asked.field << " from " << name_of(who) << ": the live body has it";
        EXPECT_EQ(crate.body->id, same_body) << asked.field << " from " << name_of(who) << ": the body is not made again";
        EXPECT_NEAR(at.world().get_linear_velocity(crate.body).x, 3.f, 1e-2f) << asked.field << " from " << name_of(who) << ": it keeps its speed";
      }
    }
  }

  TEST_F(script_physics_tests, a_bodys_collider_is_set_from_csharp_and_its_shape_is_made_again) {
    boxes_scene at;
    physics_component& crate = *at.s.try_get_component<physics_component>(at.crate);
    tick(at.s, 2);
    ASSERT_NE(crate.shape, nullptr);

    EXPECT_EQ(csharp<float>("PhysicsProbe", "Collider", int32_t{ 0 }, static_cast<float>(PHYSICS_SHAPE_SPHERE)), static_cast<float>(PHYSICS_SHAPE_SPHERE));
    EXPECT_FLOAT_EQ(csharp<float>("PhysicsProbe", "Collider", int32_t{ 1 }, 0.75f), 0.75f);
    EXPECT_FLOAT_EQ(csharp<float>("PhysicsProbe", "Collider", int32_t{ 2 }, 0.25f), 0.25f);
    EXPECT_FLOAT_EQ(csharp<float>("PhysicsProbe", "Collider", int32_t{ 4 }, 0.25f), 0.5f);
    EXPECT_EQ(csharp<float>("PhysicsProbe", "Collider", int32_t{ 3 }, 1.f), 1.f);
    EXPECT_TRUE(crate.settings.shape.fit_render_bounds);
    /// the crate has no model for a box to be fitted to
    EXPECT_EQ(csharp<float>("PhysicsProbe", "Collider", int32_t{ 3 }, 0.f), 0.f);

    const physics_shape_desc wanted = {
      .shape_kind = PHYSICS_SHAPE_SPHERE,
      .half_extents = { 0.25f, 0.5f, 0.75f },
      .radius = 0.75f,
      .half_height = 0.25f,
      .fit_render_bounds = false,
    };
    EXPECT_TRUE(crate.settings.shape == wanted);
    EXPECT_FALSE(crate.shape->applied == wanted);
    tick(at.s, 2);
    ASSERT_NE(crate.shape, nullptr);
    EXPECT_TRUE(crate.shape->applied == wanted) << "the scene made the shape again";
    EXPECT_NEAR(crate.shape->get_bounding_box().max.x, 0.75f * crate.shape->applied_scale.x, 1e-4f);
  }

  TEST_F(script_physics_tests, a_weld_is_read_from_csharp) {
    bound_scene made;
    scene& s = made.s;
    physics_body::settings still;
    scene_object& anchor = s.create_object("Anchor", glm::vec3(0.f, 10.f, 0.f));
    s.add_component<physics_component>(&anchor, still);
    physics_body::settings heavy;
    heavy.body_type = physics_body::DYNAMIC;
    heavy.mass = 5.f;
    scene_object& load = s.create_object("Load", glm::vec3(0.f, 8.5f, 0.f));
    s.add_component<physics_component>(&load, heavy);
    physics_joint_component& weld = s.add_component<physics_joint_component>(&load);
    weld.target_object_name = "Anchor";
    weld.break_force = 500.f;

    s.play();
    tick(s, 120);
    EXPECT_FLOAT_EQ(csharp<float>("PhysicsProbe", "Joint", 0), weld.force);
    EXPECT_NEAR(weld.force, 5.f * 9.81f, 5.f);
    EXPECT_EQ(csharp<float>("PhysicsProbe", "Joint", 1), 0.f);
    EXPECT_FLOAT_EQ(csharp<float>("PhysicsProbe", "Joint", 2), 500.f);
    EXPECT_EQ(csharp<float>("PhysicsProbe", "Joint", 3), 1.f);

    weld.break_force = 10.f;
    tick(s, 5);
    EXPECT_TRUE(weld.broken);
    EXPECT_EQ(csharp<float>("PhysicsProbe", "Joint", 1), 1.f);
    EXPECT_EQ(csharp<float>("PhysicsProbe", "Joint", 0), 0.f) << "a weld that broke holds nothing";
    s.stop();
  }

}  // namespace other
