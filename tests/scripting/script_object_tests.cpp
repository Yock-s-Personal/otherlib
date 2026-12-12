/**
 * \file tests/scripting/script_object_tests.cpp
 *
 * an object and its place in the world as a script has them, asked from C#, from Lua and
 * from a program and put side by side: what is read of a transform, a place and a turn set,
 * what is read of an object, each thing done to one, the switch, a prefab laid down at a
 * place its first Awake reads, and the rows as methods of Lua's object
 **/
#include <functional>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "serialization/component_codec.hpp"
#include "serialization/prefab_library.hpp"
#include "serialization/prefab_link.hpp"
#include "serialization/scene_serializer.hpp"

#include "physics_world/physics_body.hpp"

#include "object/grid_component.hpp"
#include "object/physics_component.hpp"
#include "object/script_component.hpp"
#include "object/transform.hpp"
#include "scene/object_transforms.hpp"

#include "scripting/lua_bindings/lua_value_types.hpp"

#include "script_api_tests.hpp"

namespace other {
  namespace {

    constexpr float kNear = 1e-4f;
    constexpr std::string_view kCrate = "prefabs/crate.oprefab";

    /// the four objects by their tags, as each language finds them with no driver
    constexpr std::string_view kLuaNames =
      "local o, t, T = Other:Object(), Other:Transform(), Other:Tell()\n"
      "local base, arm, tip, mark = o:WithTagAt('base', 0), o:WithTagAt('arm', 0), o:WithTagAt('tip', 0), o:WithTagAt('mark', 0)\n";
    constexpr std::string_view kProgramNames =
      "let base = object.with_tag_at(\"base\", 0)\n"
      "let arm = object.with_tag_at(\"arm\", 0)\n"
      "let tip = object.with_tag_at(\"tip\", 0)\n"
      "let mark = object.with_tag_at(\"mark\", 0)\n";

    bool close(const glm::vec3& a, const glm::vec3& b) {
      return glm::length(a - b) <= kNear * std::max(1.f, glm::length(b));
    }
    bool same_turn(const glm::quat& a, const glm::quat& b) {
      return std::abs(glm::dot(a, b)) >= 1.f - kNear;
    }

  }  // namespace

  class script_object_tests : public script_api_test {
   protected:
    void SetUp() override {
      script_api_test::SetUp();
      /// the prefabs of a test are the documents it has made, by the paths it gave them
      held_services = serialization::default_codec_services();
      serialization::default_codec_services().prefab_of = [this](const std::string& path) -> const serialization::scene_document* {
        const auto found = library.find(path);
        return found != library.end() ? &found->second : nullptr;
      };
      make_crate_prefab();
      csharp<int32_t>("BehaviorProbe", "Clear");
    }

    void TearDown() override {
      serialization::default_codec_services() = held_services;
      script_api_test::TearDown();
    }

    /// a crate with a body of its own and a behaviour that says where it woke
    void make_crate_prefab() {
      /// bound: the behaviour asks where it is as soon as it is given
      bound_scene made;
      scene_object& crate = made.s.create_object("Crate", glm::vec3{ 1.f, 1.f, 1.f });
      physics_body::settings settings;
      settings.body_type = physics_body::DYNAMIC;
      made.s.add_component<physics_component>(&crate, settings);
      made.s.get_component<script_component>(&crate)->add_behavior("NamedRecorder");
      library[std::string{ kCrate }] = serialization::make_prefab_document(serialization::capture_object_subtree(made.s, crate.id, serialization::default_codec_services()));
    }

    /// a base with an arm under it and a tip under that, each placed, turned and sized,
    ///  and a mark at the top. each has its name in small letters as a tag
    struct arm_scene : bound_scene {
      natural_t base = 0;
      natural_t arm = 0;
      natural_t tip = 0;
      natural_t mark = 0;

      arm_scene() {
        base = s.create_object("Base").id;
        arm = s.create_object("Arm", s.find_object(base)).id;
        tip = s.create_object("Tip", s.find_object(arm)).id;
        mark = s.create_object("Mark").id;
        s.get_transform(base) = transform({ 10.f, 0.f, -4.f }, glm::angleAxis(glm::radians(90.f), glm::vec3(0.f, 1.f, 0.f)), glm::vec3(2.f));
        s.get_transform(arm) = transform({ 0.f, 3.f, 1.f }, glm::angleAxis(glm::radians(-35.f), glm::normalize(glm::vec3(1.f, 0.f, 1.f))), glm::vec3(0.5f));
        s.get_transform(tip) = transform({ -2.f, 1.f, 5.f }, glm::angleAxis(glm::radians(120.f), glm::normalize(glm::vec3(1.f, 2.f, -1.f))), { 1.f, 2.f, 3.f });
        s.get_transform(mark) = transform({ 3.f, -2.f, 7.f }, glm::angleAxis(glm::radians(40.f), glm::normalize(glm::vec3(0.f, 1.f, 1.f))));
        EXPECT_TRUE(s.add_object_tag(base, "base"));
        EXPECT_TRUE(s.add_object_tag(arm, "arm"));
        EXPECT_TRUE(s.add_object_tag(tip, "tip"));
        EXPECT_TRUE(s.add_object_tag(mark, "mark"));
      }
    };

    std::vector<std::string> lua_says(const std::string_view code) {
      return lua_tells(std::format("{}{}", kLuaNames, code));
    }
    std::vector<std::string> program_says(const std::string_view code) {
      return program_tells(std::format("{}{}", kProgramNames, code));
    }

    static std::string one(const std::vector<std::string>& said) {
      return said.size() == 1 ? said[0] : std::format("{} things told{}{}", said.size(), said.empty() ? "" : ", the first: ", said.empty() ? "" : said[0]);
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

    serialization::codec_services held_services = {};
    ostd::map<std::string, serialization::scene_document> library = {};
  };

  TEST_F(script_object_tests, the_three_languages_read_the_same_place_axes_and_carried_points) {
    struct row {
      int32_t what;
      std::string_view lua;
      std::string_view program;
      bool carries;
      glm::vec3 (*engine)(const scene&, natural_t, const glm::vec3&);
    };
    // clang-format off
    const row rows[] = {
      { 0, "WorldPosition",    "world_position",     false, [](const scene& s, natural_t id, const glm::vec3&) { return object_transforms::world_position(s, id); } },
      { 1, "WorldScale",       "world_scale",        false, [](const scene& s, natural_t id, const glm::vec3&) { return object_transforms::world_scale(s, id); } },
      { 2, "Forward",          "forward",            false, [](const scene& s, natural_t id, const glm::vec3&) { return object_transforms::forward(s, id); } },
      { 3, "Right",            "right",              false, [](const scene& s, natural_t id, const glm::vec3&) { return object_transforms::right(s, id); } },
      { 4, "Up",               "up",                 false, [](const scene& s, natural_t id, const glm::vec3&) { return object_transforms::up(s, id); } },
      { 5, "PointToWorld",     "point_to_world",     true,  [](const scene& s, natural_t id, const glm::vec3& v) { return object_transforms::point_to_world(s, id, v); } },
      { 6, "PointToLocal",     "point_to_local",     true,  [](const scene& s, natural_t id, const glm::vec3& v) { return object_transforms::point_to_local(s, id, v); } },
      { 7, "DirectionToWorld", "direction_to_world", true,  [](const scene& s, natural_t id, const glm::vec3& v) { return object_transforms::direction_to_world(s, id, v); } },
      { 8, "DirectionToLocal", "direction_to_local", true,  [](const scene& s, natural_t id, const glm::vec3& v) { return object_transforms::direction_to_local(s, id, v); } },
    };
    // clang-format on

    arm_scene at;
    const glm::vec3 given = { 0.5f, -2.f, 4.f };
    for (const row& asked : rows) {
      const std::string wanted = text_of(asked.engine(at.s, at.tip, given));
      float parts[3] = {};
      for (int32_t part = 0; part < 3; ++part) {
        parts[part] = csharp<float>("ObjectApiProbe", "Read", asked.what, part, given.x, given.y, given.z);
      }
      EXPECT_EQ(script_api::as_text(parts, 3), wanted) << asked.program << " from C#";
      EXPECT_EQ(one(lua_says(std::format("T:Vec3(t:{}(tip{}))", asked.lua, asked.carries ? ", Vec3.new(0.5, -2, 4)" : ""))), wanted) << asked.program << " from Lua";
      EXPECT_EQ(one(program_says(std::format("tell vec3 transform.{}(tip{})\n", asked.program, asked.carries ? ", [0.5, -2.0, 4.0]" : ""))), wanted) << asked.program << " from a program";
    }

    /// and its turn, which a program can only be handed and hand on
    const glm::quat turn = object_transforms::world_rotation(at.s, at.tip);
    const float turn_parts[4] = { turn.x, turn.y, turn.z, turn.w };
    const std::string wanted = script_api::as_text(turn_parts, 4);
    float parts[4] = {};
    for (int32_t part = 0; part < 4; ++part) {
      parts[part] = csharp<float>("ObjectApiProbe", "ReadTurn", part);
    }
    EXPECT_EQ(script_api::as_text(parts, 4), wanted) << "the turn from C#";
    EXPECT_EQ(one(lua_says("T:Quat(t:WorldRotation(tip))")), wanted) << "the turn from Lua";
    EXPECT_EQ(one(program_says("tell quat transform.world_rotation(tip)\n")), wanted) << "the turn from a program";
  }

  TEST_F(script_object_tests, a_place_or_a_turn_set_in_each_language_leaves_the_object_the_same) {
    struct row {
      std::string_view what;
      int32_t number;
      glm::vec3 given;
      float degrees;
      std::string_view lua;
      std::string_view program;
      void (*engine)(scene&, natural_t tip, natural_t mark, const glm::vec3&, float);
    };
    // clang-format off
    const row rows[] = {
      { "placed in the world", 0, { 4.f, 5.f, 6.f }, 0.f, "t:SetWorldPosition(tip, Vec3.new(4, 5, 6))", "transform set_world_position tip [4.0, 5.0, 6.0]\n",
        [](scene& s, natural_t tip, natural_t, const glm::vec3& v, float) { object_transforms::set_world_position(s, tip, v); } },
      { "given another's turn", 1, {}, 0.f, "t:SetWorldRotation(tip, t:WorldRotation(mark))", "let turn = transform.world_rotation(mark)\ntransform set_world_rotation tip turn\n",
        [](scene& s, natural_t tip, natural_t mark, const glm::vec3&, float) { object_transforms::set_world_rotation(s, tip, object_transforms::world_rotation(s, mark)); } },
      { "turned to look at a point", 2, { 3.f, 9.f, -7.f }, 0.f, "t:LookAt(tip, Vec3.new(3, 9, -7))", "transform look_at tip [3.0, 9.0, -7.0]\n",
        [](scene& s, natural_t tip, natural_t, const glm::vec3& v, float) { object_transforms::look_at(s, tip, v, { 0.f, 1.f, 0.f }); } },
      { "turned to look at a point with an up", 3, { 3.f, 9.f, -7.f }, 0.f, "t:LookAtWithUp(tip, Vec3.new(3, 9, -7), Vec3.new(1, 0, 0))", "transform look_at_with_up tip [3.0, 9.0, -7.0] [1.0, 0.0, 0.0]\n",
        [](scene& s, natural_t tip, natural_t, const glm::vec3& v, float) { object_transforms::look_at(s, tip, v, { 1.f, 0.f, 0.f }); } },
      { "moved by", 4, { 1.f, -2.f, 3.f }, 0.f, "t:Move(tip, Vec3.new(1, -2, 3))", "transform move tip [1.0, -2.0, 3.0]\n",
        [](scene& s, natural_t tip, natural_t, const glm::vec3& v, float) { object_transforms::move_by(s, tip, v); } },
      { "turned by", 5, { 1.f, 1.f, 0.f }, 30.f, "t:Turn(tip, Vec3.new(1, 1, 0), 30)", "transform turn tip [1.0, 1.0, 0.0] 30.0\n",
        [](scene& s, natural_t tip, natural_t, const glm::vec3& v, float degrees) { object_transforms::turn_by(s, tip, v, degrees); } },
    };
    // clang-format on

    for (const row& asked : rows) {
      transform wanted;
      transform before;
      {
        arm_scene at;
        before = at.s.get_transform(at.tip);
        asked.engine(at.s, at.tip, at.mark, asked.given, asked.degrees);
        wanted = at.s.get_transform(at.tip);
      }
      ASSERT_FALSE(close(wanted.local_position, before.local_position) && same_turn(wanted.local_rotation_quat, before.local_rotation_quat)) << asked.what << " changes nothing, and proves nothing";

      for (const by who : kEach) {
        arm_scene at;
        const auto in_csharp = [&]() -> int32_t {
          return csharp<int32_t>("ObjectApiProbe", "Write", asked.number, asked.given.x, asked.given.y, asked.given.z, asked.degrees);
        };
        ASSERT_TRUE(done(who, in_csharp, asked.lua, asked.program)) << asked.what << " from " << name_of(who);
        const transform& got = at.s.get_transform(at.tip);
        EXPECT_TRUE(close(got.local_position, wanted.local_position)) << asked.what << " from " << name_of(who) << ": its place";
        EXPECT_TRUE(same_turn(got.local_rotation_quat, wanted.local_rotation_quat)) << asked.what << " from " << name_of(who) << ": its turn";
        EXPECT_TRUE(close(got.local_scale, { 1.f, 2.f, 3.f })) << asked.what << " from " << name_of(who) << ": its size";
      }
    }
  }

  TEST_F(script_object_tests, the_three_languages_read_the_same_of_an_object) {
    arm_scene at;
    EXPECT_EQ(csharp<int32_t>("ObjectApiProbe", "Reads"), 1);

    const std::vector<std::string> wanted = {
      "true",
      "Tip",
      "true",
      "false",
      std::format("object {}", at.arm),
      "1",
      std::format("object {}", at.tip),
      "1",
      std::format("object {}", at.mark),
      "true",
      "true",
      "true",
      "true",
      "false",
    };
    EXPECT_EQ(lua_says("T:Flag(o:Exists(tip))\n"
                       "T:Text(o:Name(tip))\n"
                       "T:Flag(o:HasTag(tip, 'tip'))\n"
                       "T:Flag(o:HasTag(tip, 'arm'))\n"
                       "T:Object(o:Parent(tip))\n"
                       "T:Whole(o:ChildCount(arm))\n"
                       "T:Object(o:Child(arm, 0))\n"
                       "T:Whole(o:WithTagCount('tip'))\n"
                       "T:Object(o:WithTagAt('mark', 0))\n"
                       "T:Flag(o:Active(tip))\n"
                       "T:Flag(o:ActiveInScene(tip))\n"
                       "T:Flag(o:Visible(tip))\n"
                       "T:Flag(o:HasComponent(tip, 'transform'))\n"
                       "T:Flag(o:HasComponent(tip, 'grid'))\n"),
              wanted);
    EXPECT_EQ(program_says("tell flag object.exists(tip)\n"
                           "tell text object.name(tip)\n"
                           "tell flag object.has_tag(tip, \"tip\")\n"
                           "tell flag object.has_tag(tip, \"arm\")\n"
                           "tell object object.parent(tip)\n"
                           "tell whole object.child_count(arm)\n"
                           "tell object object.child(arm, 0)\n"
                           "tell whole object.with_tag_count(\"tip\")\n"
                           "tell object object.with_tag_at(\"mark\", 0)\n"
                           "tell flag object.active(tip)\n"
                           "tell flag object.active_in_scene(tip)\n"
                           "tell flag object.visible(tip)\n"
                           "tell flag object.has_component(tip, \"transform\")\n"
                           "tell flag object.has_component(tip, \"grid\")\n"),
              wanted);

    /// a list is Lua's whole; a program asks how many and for each
    EXPECT_EQ(lua_says("local under = o:Children(arm)\nT:Whole(#under)\nT:Object(under[1])\nT:Whole(#o:WithTag('no-such-tag'))\nT:Object(o:WithTag('mark')[1])"),
              (std::vector<std::string>{ "1", std::format("object {}", at.tip), "0", std::format("object {}", at.mark) }));

    /// where there is none: one at the top has no parent, and a number past the last no object
    EXPECT_EQ(lua_says("T:Flag(o:Parent(base) == nil)\nT:Flag(o:Child(arm, 5) == nil)\nT:Flag(o:WithTagAt('no-such-tag', 0) == nil)"), (std::vector<std::string>{ "true", "true", "true" }));
    EXPECT_EQ(program_says("tell object object.parent(base)\ntell object object.child(arm, 5)\nlet none = object.with_tag_at(\"no-such-tag\", 0)\ntell flag object.exists(none)\n"),
              (std::vector<std::string>{ "object 0", "object 0", "false" }));
  }

  TEST_F(script_object_tests, each_thing_done_to_an_object_is_done_the_same_from_each_language) {
    struct row {
      std::string_view what;
      int32_t number;
      std::string_view lua;
      std::string_view program;
      std::function<void(arm_scene&)> before;
      std::function<void(arm_scene&, std::string_view)> check;
    };
    const auto nothing = [](arm_scene&) {
    };
    const row rows[] = {
      { "named", 0, "o:SetName(tip, 'Point')", "object set_name tip \"Point\"\n", nothing,
        [](arm_scene& at, const std::string_view who) {
          EXPECT_EQ(at.s.find_object(at.tip)->name, "Point") << who;
        } },
      { "tagged", 1, "o:AddTag(tip, 'sharp')", "object add_tag tip \"sharp\"\n", nothing,
        [](arm_scene& at, const std::string_view who) {
          EXPECT_TRUE(at.s.object_has_tag(at.tip, "sharp")) << who;
        } },
      { "a tag taken off", 2, "o:RemoveTag(tip, 'tip')", "object remove_tag tip \"tip\"\n", nothing,
        [](arm_scene& at, const std::string_view who) {
          EXPECT_FALSE(at.s.object_has_tag(at.tip, "tip")) << who;
        } },
      { "put under another", 3, "o:SetParent(tip, mark)", "object set_parent tip mark\n", nothing,
        [](arm_scene& at, const std::string_view who) {
          ASSERT_NE(at.s.get_parent(at.tip), nullptr) << who;
          EXPECT_EQ(at.s.get_parent(at.tip)->id, at.mark) << who;
          /// and left where it was in the world
          arm_scene* same = &at;
          EXPECT_GT(glm::length(object_transforms::world_position(same->s, at.tip) - object_transforms::world_position(same->s, at.mark)), 1.f) << who;
        } },
      { "taken out to the top", 4, "o:Unparent(tip)", "object unparent tip\n", nothing,
        [](arm_scene& at, const std::string_view who) {
          const scene_object* above = at.s.get_parent(at.tip);
          EXPECT_TRUE(above == nullptr || above == &at.s.root_object()) << who;
        } },
      { "switched off", 5, "o:SetActive(arm, false)", "object set_active arm false\n", nothing,
        [](arm_scene& at, const std::string_view who) {
          EXPECT_FALSE(at.s.is_active(at.arm)) << who;
          EXPECT_TRUE(at.s.is_active(at.tip)) << who;
          EXPECT_FALSE(at.s.is_active_in_scene(at.tip)) << who;
          EXPECT_TRUE(at.s.is_active_in_scene(at.base)) << who;
        } },
      { "hidden", 6, "o:SetVisible(arm, false)", "object set_visible arm false\n", nothing,
        [](arm_scene& at, const std::string_view who) {
          EXPECT_FALSE(at.s.find_object(at.arm)->visible) << who;
          EXPECT_FALSE(at.s.find_object(at.tip)->visible_in_scene) << who;
        } },
      { "given a component", 7, "o:AddComponent(tip, 'grid')", "object add_component tip \"grid\"\n", nothing,
        [](arm_scene& at, const std::string_view who) {
          EXPECT_TRUE(at.s.has_component<grid_component>(at.s.find_object(at.tip))) << who;
        } },
      { "a component taken away", 8, "o:RemoveComponent(tip, 'grid')", "object remove_component tip \"grid\"\n",
        [](arm_scene& at) {
          at.s.add_component<grid_component>(at.s.find_object(at.tip));
        },
        [](arm_scene& at, const std::string_view who) {
          EXPECT_FALSE(at.s.has_component<grid_component>(at.s.find_object(at.tip))) << who;
        } },
      { "copied", 9, "assert(o:Duplicate(tip) ~= nil)", "let copy = object.duplicate(tip)\nif (!object.exists(copy)) { tell text \"no copy\" }\n", nothing,
        [](arm_scene& at, const std::string_view who) {
          EXPECT_EQ(at.s.get_children_ids(at.arm).size(), 2u) << who;
        } },
      { "destroyed", 10, "o:Destroy(arm)", "object destroy arm\n", nothing,
        [](arm_scene& at, const std::string_view who) {
          EXPECT_EQ(at.s.find_object(std::string_view{ "Arm" }), nullptr) << who;
          EXPECT_EQ(at.s.find_object(std::string_view{ "Tip" }), nullptr) << who;
          EXPECT_NE(at.s.find_object(std::string_view{ "Base" }), nullptr) << who;
        } },
    };

    for (const row& asked : rows) {
      for (const by who : kEach) {
        arm_scene at;
        asked.before(at);
        const auto in_csharp = [&]() -> int32_t {
          return csharp<int32_t>("ObjectApiProbe", "Do", asked.number);
        };
        ASSERT_TRUE(done(who, in_csharp, asked.lua, asked.program)) << asked.what << " from " << name_of(who);
        EXPECT_TRUE(script_api::told().empty()) << asked.what << " from " << name_of(who) << ": " << (script_api::told().empty() ? "" : script_api::told()[0]);
        asked.check(at, std::format("{} from {}", asked.what, name_of(who)));
      }
    }
  }

  TEST_F(script_object_tests, the_switch_set_in_one_language_is_read_in_the_others) {
    arm_scene at;
    const auto read_by_all = [&](const bool own, const bool in_scene, const std::string_view when) {
      const std::vector<std::string> wanted = { own ? "true" : "false", in_scene ? "true" : "false" };
      EXPECT_EQ(csharp<int32_t>("ObjectApiProbe", "Switch"), (own ? 1 : 0) | (in_scene ? 2 : 0)) << when;
      EXPECT_EQ(lua_says("T:Flag(o:Active(tip))\nT:Flag(o:ActiveInScene(tip))"), wanted) << when;
      EXPECT_EQ(program_says("tell flag object.active(tip)\ntell flag object.active_in_scene(tip)\n"), wanted) << when;
    };

    read_by_all(true, true, "at first");
    EXPECT_EQ(csharp<int32_t>("ObjectApiProbe", "Do", 5), 1);
    read_by_all(true, false, "with the arm switched off by C#");
    EXPECT_TRUE(lua_error(std::format("{}o:SetActive(arm, true)\no:SetActive(tip, false)", kLuaNames)).empty());
    read_by_all(false, false, "with the arm switched on and the tip off by Lua");
    ASSERT_TRUE(run_program(std::format("{}object set_active tip true\n", kProgramNames)).has_value()) << said;
    read_by_all(true, true, "with the tip switched on by a program");
  }

  TEST_F(script_object_tests, a_prefab_is_laid_down_at_a_place_its_first_awake_reads) {
    struct row {
      std::string_view what;
      int32_t number;
      std::string_view lua;
      std::string_view program;
      bool under;
    };
    const row rows[] = {
      { "at the top", 11, "assert(o:Instantiate('prefabs/crate.oprefab', Vec3.new(4, 5, 6), t:WorldRotation(mark)) ~= nil)",
        "let turn = transform.world_rotation(mark)\nlet made = object.instantiate(\"prefabs/crate.oprefab\", [4.0, 5.0, 6.0], turn)\ntell flag object.exists(made)\n", false },
      { "under another", 12, "assert(o:InstantiateUnder('prefabs/crate.oprefab', Vec3.new(4, 5, 6), t:WorldRotation(mark), base) ~= nil)",
        "let turn = transform.world_rotation(mark)\nlet made = object.instantiate_under(\"prefabs/crate.oprefab\", [4.0, 5.0, 6.0], turn, base)\ntell flag object.exists(made)\n", true },
    };

    for (const row& asked : rows) {
      for (const by who : kEach) {
        arm_scene at;
        csharp<int32_t>("BehaviorProbe", "Clear");
        const std::string when = std::format("laid down {} from {}", asked.what, name_of(who));
        const auto in_csharp = [&]() -> int32_t {
          return csharp<int32_t>("ObjectApiProbe", "Do", asked.number);
        };
        ASSERT_TRUE(done(who, in_csharp, asked.lua, asked.program)) << when;

        const scene_object* crate = at.s.find_object(std::string_view{ "Crate" });
        ASSERT_NE(crate, nullptr) << when;
        EXPECT_EQ(crate->prefab, kCrate) << when;
        /// in the world it is where it was asked for and turned as asked, whatever it is under
        EXPECT_TRUE(close(object_transforms::world_position(at.s, crate->id), { 4.f, 5.f, 6.f })) << when;
        EXPECT_TRUE(same_turn(object_transforms::world_rotation(at.s, crate->id), object_transforms::world_rotation(at.s, at.mark))) << when;
        const scene_object* above = at.s.get_parent(crate->id);
        if (asked.under) {
          ASSERT_NE(above, nullptr) << when;
          EXPECT_EQ(above->id, at.base) << when;
        } else {
          EXPECT_TRUE(above == nullptr || above == &at.s.root_object()) << when;
        }
        /// its body is there too, and would not pull it back to where the prefab has it
        const physics_component* body = at.s.try_get_component<physics_component>(crate->id);
        ASSERT_TRUE(body != nullptr && body->body != nullptr) << when;
        EXPECT_TRUE(close(body->body->get_current_position(), { 4.f, 5.f, 6.f })) << when;
        /// and its behaviour woke there, once, and not where the prefab has it
        EXPECT_EQ(csharp<int32_t>("ObjectApiProbe", "CrateAwokeWhereItWasPut"), 1) << when;
        EXPECT_EQ(csharp<int32_t>("BehaviorProbe", "Count"), 1) << when;
        if (::testing::Test::HasFailure()) {
          csharp<int32_t>("BehaviorProbe", "Say");
        }
      }
    }

    /// a prefab there is none of gives no object, in each
    arm_scene at;
    EXPECT_EQ(lua_says("T:Flag(o:Instantiate('prefabs/no-such.oprefab', Vec3.new(0, 0, 0), t:WorldRotation(mark)) == nil)"), std::vector<std::string>{ "true" });
    EXPECT_EQ(program_says("let turn = transform.world_rotation(mark)\nlet made = object.instantiate(\"prefabs/no-such.oprefab\", [0.0, 0.0, 0.0], turn)\ntell flag object.exists(made)\n"),
              std::vector<std::string>{ "false" });
  }

  TEST_F(script_object_tests, luas_object_has_the_rows_as_its_own) {
    arm_scene at;
    const std::string forward = text_of(object_transforms::forward(at.s, at.tip));
    EXPECT_EQ(lua_says("T:Vec3(tip:Forward())\nT:Vec3(tip:PointToWorld(Vec3.new(0, 0, 0)))\nT:Whole(#arm:Children())\nT:Object(tip:Parent())\nT:Flag(tip:ActiveInScene())"),
              (std::vector<std::string>{ forward, text_of(object_transforms::world_position(at.s, at.tip)), "1", std::format("object {}", at.arm), "true" }));

    ASSERT_TRUE(lua_error(std::format("{}arm:SetActive(false)\ntip:LookAt(Vec3.new(3, 9, -7))\ntip:Move(Vec3.new(0, 1, 0))", kLuaNames)).empty());
    EXPECT_FALSE(at.s.is_active(at.arm));
    EXPECT_EQ(lua_says("T:Flag(tip:ActiveInScene())\nT:Flag(tip:Active())"), (std::vector<std::string>{ "false", "true" }));

    /// what Lua's own files give an object under a row's name stays theirs
    EXPECT_EQ(lua_says("T:Text(debug.getinfo(tip.Name, 'S').what)\nT:Text(debug.getinfo(tip.AddComponent, 'S').what)\nT:Text(debug.getinfo(tip.Forward, 'S').what)"),
              (std::vector<std::string>{ "Lua", "Lua", "C" }));
  }

  TEST_F(script_object_tests, a_row_reads_a_vector_and_an_object_however_lua_holds_them) {
    arm_scene at;
    const glm::vec3 began = object_transforms::world_position(at.s, at.tip);
    /// a vector made, one an operator gave, and one that is a part of another value, which
    ///  Lua holds by pointer. the object by its table and by its number
    ASSERT_EQ(lua_error(std::format("{}tip:Move(Vec3.new(1, 0, 0))\n"
                                    "t:Move(tip, Vec3.new(0, 1, 0) * 2)\n"
                                    "local along = Ray.new(Vec3.new(0, 0, 3), Vec3.new(0, 0, 1))\n"
                                    "t:Move({}, along.origin)",
                                    kLuaNames, at.tip)),
              "");
    const glm::vec3 moved = object_transforms::world_position(at.s, at.tip);
    EXPECT_NEAR(glm::distance(moved, began + glm::vec3(1.f, 2.f, 3.f)), 0.f, 1e-4f) << text_of(moved);

    /// what is no vector is refused in the row's own words, another kind of value too
    for (const std::string_view given : { "Quat.new(1, 0, 0, 0)", "Vec2.new(1, 2)", "{ 1, 2, 3 }", "3", "nil" }) {
      const std::string error = lua_error(std::format("{}tip:Move({})", kLuaNames, given));
      EXPECT_NE(error.find("takes a vec3 as its by"), std::string::npos) << given << ": " << error;
    }
    EXPECT_NE(lua_error(std::format("{}t:Move('tip', Vec3.new(1, 0, 0))", kLuaNames)).find("takes a object as its object"), std::string::npos);
    EXPECT_NEAR(glm::distance(object_transforms::world_position(at.s, at.tip), moved), 0.f, 1e-6f);

    /// a vector Lua made is read without asking sol what it is; one held by pointer is sol's
    lua_State* const state = project->state().lua_state();
    ASSERT_EQ(lua_error("__made = Vec3.new(1, 2, 3)\n__held = Ray.new(Vec3.new(4, 5, 6), Vec3.new(0, 0, 1))\n__part = __held.origin"), "");
    lua_getglobal(state, "__made");
    const glm::vec3* const made = held_value<glm::vec3>(state, -1);
    ASSERT_NE(made, nullptr);
    EXPECT_EQ(*made, glm::vec3(1.f, 2.f, 3.f));
    EXPECT_EQ(held_value<glm::quat>(state, -1), nullptr);
    lua_getglobal(state, "__part");
    EXPECT_EQ(held_value<glm::vec3>(state, -1), nullptr);
    lua_pop(state, 2);
  }

  TEST_F(script_object_tests, an_object_that_is_not_there_is_refused_and_said_why) {
    arm_scene at;
    /// a row that gives nothing tells Lua whether it did what it was asked, and why not
    EXPECT_EQ(lua_says("local done, why = o:SetName(987654, 'nobody')\nT:Flag(done)\nT:Flag(why ~= nil)"), (std::vector<std::string>{ "false", "true" }));
    EXPECT_EQ(lua_says("local done, why = t:Move(987654, Vec3.new(1, 0, 0))\nT:Flag(done)\nT:Flag(why ~= nil)"), (std::vector<std::string>{ "false", "true" }));
    /// the scene's root is not destroyed, switched off or put under anything
    const natural_t root = at.s.root_object().id;
    EXPECT_EQ(lua_says(std::format("T:Flag((o:Destroy({0})))\nT:Flag((o:SetParent({0}, tip)))", root)), (std::vector<std::string>{ "false", "false" }));
    EXPECT_NE(at.s.find_object(at.tip), nullptr);
    /// nor is an object put under itself or under what is under it
    EXPECT_EQ(lua_says("T:Flag((o:SetParent(arm, tip)))\nT:Flag((o:SetParent(arm, arm)))"), (std::vector<std::string>{ "false", "false" }));
    EXPECT_EQ(at.s.get_parent(at.arm)->id, at.base);
  }

  TEST_F(script_object_tests, csharp_reads_and_sets_what_the_scene_is_cleared_to_and_reads_whether_it_plays) {
    arm_scene at;
    const glm::vec4 began = at.s.get_storage().clear_color;
    for (int32_t part = 0; part < 4; ++part) {
      EXPECT_FLOAT_EQ(csharp<float>("ObjectApiProbe", "ClearColour", part), began[part]) << part;
    }
    EXPECT_EQ(csharp<int32_t>("ObjectApiProbe", "SetClearColour", 0.1f, 0.2f, 0.3f, 0.4f), 1);
    EXPECT_EQ(at.s.get_storage().clear_color, glm::vec4(0.1f, 0.2f, 0.3f, 0.4f));

    EXPECT_EQ(csharp<int32_t>("ObjectApiProbe", "Playing"), 0);
    at.s.play();
    EXPECT_EQ(csharp<int32_t>("ObjectApiProbe", "Playing"), 1);
    at.s.stop();
    EXPECT_EQ(csharp<int32_t>("ObjectApiProbe", "Playing"), 0);
  }

}  // namespace other
