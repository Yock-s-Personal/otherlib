/**
 * \file tests/scripting/lua_behavior_tests.cpp
 *
 * behaviours written in Lua: a file of a project's behaviours folder is one, an object has
 * it by name as it has a C# one, and the engine reaches both through the same table
 **/
#include <algorithm>
#include <filesystem>
#include <fstream>

#include "serialization/scene_serializer.hpp"

#include "script/behavior.hpp"
#include "script/behavior_fields.hpp"
#include "script/script_object.hpp"

#include "object/script_component.hpp"

#include "scripting/lua_behaviors.hpp"
#include "scripting/script_waits.hpp"

#include "script_api_tests.hpp"

namespace other {

  using namespace serialization;

  namespace {

    using told = std::vector<std::string>;

    constexpr std::string_view kLife = R"lua(
local Life = Other.Behavior()
local T = Other:Tell()
Life.said = 'life'
function Life:OnAwake() T:Text('awake') end
function Life:OnEnable() T:Text('enable') end
function Life:OnStart() T:Text('start') end
function Life:OnFixedUpdate(step) T:Text('fixed ' .. type(step)) end
function Life:OnUpdate(delta) T:Text('update ' .. type(delta)) end
function Life:OnLateUpdate(delta) T:Text('late') end
function Life:OnDisable() T:Text('disable') end
function Life:OnDestroy() T:Text('destroy') end
return Life
)lua";

    constexpr std::string_view kNamer = R"lua(
local Namer = Other.Behavior()
local T = Other:Tell()
function Namer:OnUpdate(delta)
  T:Text(string.format('%d %s', self.object:GetId(), tostring(self.object:GetBehavior('Namer') == self)))
end
return Namer
)lua";

    constexpr std::string_view kFields = R"lua(
local Fields = Other.Behavior()
Fields.speed = 90
Fields.count = 3
Fields.on = true
Fields.label = 'spin'
Fields.axis = Vec3.new(0, 1, 0)
Fields.target = nil
Fields.mode = 'IDLE'
Fields.skin = ''
Fields.points = { 1, 2, 3 }
Fields.friends = {}
Fields.limits = { low = 1, high = 2 }
Fields.fields = {
  speed = { min = 0, max = 360, label = 'Speed', tooltip = 'degrees a second', group = 'Motion' },
  count = { type = 'int', read_only = true },
  target = { type = 'object' },
  mode = { type = 'enum', values = { 'IDLE', 'RUN' } },
  skin = { type = 'asset', kind = 'texture' },
  friends = { type = 'list', of = 'object' },
}
function Fields:OnUpdate() end
return Fields
)lua";

    constexpr std::string_view kWarned = R"lua(
local Warned = Other.Behavior()
Warned.target = nil
Warned.bag = {}
Warned.items = {}
Warned.speed = 5
Warned.mode = 'A'
Warned.fields = {
  items = { type = 'list' },
  speed = { type = 'text' },
  mode = { type = 'enum' },
  ghost = { type = 'float' },
}
Warned:Field('aim', nil, { type = 'object' })
return Warned
)lua";

    /// a Lua behaviour of the name the tests' C# has one of
    constexpr std::string_view kWalker = R"lua(
local Walker = Other.Behavior('WaitWalker')
Walker.pace = 2
function Walker:OnAwake() Other:Tell():Text('lua walker') end
return Walker
)lua";

    constexpr std::string_view kTaker = R"lua(
local Taker = Other.Behavior()
function Taker:Poke() Other:Tell():Text('lua poked') end
function Taker:Hurt(amount) Other:Tell():Number(amount) end
return Taker
)lua";

    constexpr std::string_view kTimed = R"lua(
local Timed = Other.Behavior()
Timed.said = 'tick'
function Timed:OnEnable()
  self:Every(1, function(me) Other:Tell():Text(me.said) end)
  self:After(0.5, function(me) Other:Tell():Text('once') end)
end
return Timed
)lua";

    constexpr std::string_view kFaulty = R"lua(
local Faulty = Other.Behavior()
function Faulty:OnUpdate()
  Other:Tell():Text('update')
  error('thrown by the test')
end
return Faulty
)lua";

    constexpr std::string_view kStepped = R"lua(
local Stepped = Other.Behavior()
local T = Other:Tell()
function Stepped:OnUpdate(delta) T:Text(string.format('update %.3f', delta)) end
function Stepped:OnLateUpdate(delta) T:Text(string.format('late %.3f', delta)) end
return Stepped
)lua";

  }  // namespace

  class lua_behavior_tests : public script_api_test {
   protected:
    void SetUp() override {
      script_api_test::SetUp();
      env = subsystem<scripting_environment>::get();
      script_waits::clear();
      behaviors = folder / "behaviors";
      std::filesystem::create_directories(behaviors);
      project->set_behavior_folders(std::span{ &behaviors, 1 });
    }

    void TearDown() override {
      script_waits::clear();
      env->expect_behavior_runtime(behavior_language::LUA, false);
      script_api_test::TearDown();
    }

    void write(const std::string_view file, const std::string_view text) {
      std::ofstream{ behaviors / file, std::ios::binary | std::ios::trunc } << text;
    }

    /// the project's Lua run again, with whatever its behaviours folder holds now
    ::testing::AssertionResult opens() {
      script_api::told().clear();
      if (!project->open()) {
        return ::testing::AssertionFailure() << project->error();
      }
      return ::testing::AssertionSuccess();
    }

    /// an object of the scene with a behaviour, by the name a scene's file would have
    integer_t put(scene& s, const std::string& object, const std::string_view behavior) {
      scene_object* made = s.find_object(std::string_view{ object });
      if (made == nullptr) {
        made = &s.create_object(object);
      }
      script_component* scripts = s.get_component<script_component>(made);
      scripts->add_behavior(behavior);
      return scripts->script_object_id;
    }

    const script_object::behavior_handle& handle(const integer_t scripts, const size_t index = 0) {
      return env->get_object(scripts)->behavior_handles[index];
    }

    void frame(const integer_t scripts) {
      env->call_behaviors(scripts, behavior_callback::FIXED_UPDATE);
      env->call_behaviors(scripts, behavior_callback::UPDATE);
      env->call_behaviors(scripts, behavior_callback::LATE_UPDATE);
      env->call_behaviors(scripts, behavior_callback::RENDER);
    }

    /// what Lua's behaviours told since the last time this was asked
    static told tells() {
      told kept = script_api::told();
      script_api::told().clear();
      return kept;
    }

    /// the Lua that has `o`, the scene's object of that name, and T to tell with
    static std::string with_object(const scene& s, const std::string_view name, const std::string_view code) {
      return std::format("local T = Other:Tell()\nlocal o = __other_native.__components.object({})\n{}", s.find_object(name)->id, code);
    }

    static const behavior_field_description* described(const ostd::vector<behavior_field_description>& all, const std::string_view name) {
      const auto found = std::ranges::find(all, name, &behavior_field_description::name);
      return found != all.end() ? &*found : nullptr;
    }

    static bool has_line(const ostd::vector<std::string>& lines, const std::string_view part) {
      return std::ranges::any_of(lines, [&](const std::string& line) -> bool { return line.find(part) != std::string::npos; });
    }

    scripting_environment* env = nullptr;
    filepath behaviors;
  };

  TEST_F(lua_behavior_tests, a_lua_behavior_is_told_its_life_in_order) {
    write("Life.lua", kLife);
    ASSERT_TRUE(opens());
    bound_scene at;
    const integer_t scripts = put(at.s, "Liver", "Life");
    ASSERT_NE(handle(scripts).instance, nullptr);
    EXPECT_EQ(handle(scripts).language, behavior_language::LUA);
    EXPECT_EQ(tells(), told({ "awake" }));

    /// not playing: nothing but render would reach it, and it wrote none
    frame(scripts);
    EXPECT_EQ(tells(), told{});

    env->set_object_playing(scripts, true);
    EXPECT_EQ(tells(), told({ "enable" }));
    frame(scripts);
    EXPECT_EQ(tells(), told({ "start", "fixed number", "update number", "late" }));
    frame(scripts);
    EXPECT_EQ(tells(), told({ "fixed number", "update number", "late" }));

    ASSERT_TRUE(env->set_behavior_enabled(scripts, "Life", false));
    EXPECT_EQ(tells(), told({ "disable" }));
    frame(scripts);
    EXPECT_EQ(tells(), told{});

    /// switched on by its own code, it starts again
    ASSERT_EQ(lua_error(with_object(at.s, "Liver", "o:GetBehavior('Life'):SetEnabled(true)")), "");
    frame(scripts);
    EXPECT_EQ(tells(), told({ "enable", "start", "fixed number", "update number", "late" }));

    env->detach_dotnet_behavior(scripts, "Life");
    EXPECT_EQ(tells(), told({ "disable", "destroy" }));
    EXPECT_TRUE(env->get_object(scripts)->behavior_handles.empty());
  }

  TEST_F(lua_behavior_tests, a_behaviors_object_is_its_scenes_again_when_a_stopped_scene_is_played_again) {
    write("Namer.lua", kNamer);
    ASSERT_TRUE(opens());
    bound_scene at;
    /// others beside it, so that what is put back is not given the places it had
    for (int i = 0; i < 8; ++i) {
      at.s.create_object(std::format("Other{}", i));
    }
    const integer_t scripts = put(at.s, "Named", "Namer");
    const natural_t first = at.s.find_object(std::string_view{ "Named" })->id;

    /// the object it holds is its scene's, and asked for its behaviour gives the behaviour
    at.s.play();
    env->call_behaviors(scripts, behavior_callback::UPDATE);
    EXPECT_EQ(tells(), told({ std::format("{} true", first) }));
    at.s.stop();
    tells();

    /// the scene is put back: the object is made again, and its script object is the one it had
    scene_object* again = at.s.find_object(std::string_view{ "Named" });
    ASSERT_NE(again, nullptr);
    ASSERT_EQ(at.s.get_component<script_component>(again)->script_object_id, scripts);
    EXPECT_NE(again->id, first);

    at.s.play();
    env->call_behaviors(scripts, behavior_callback::UPDATE);
    EXPECT_EQ(tells(), told({ std::format("{} true", again->id) }));
    at.s.stop();
  }

  TEST_F(lua_behavior_tests, a_callback_that_fails_switches_its_behavior_off) {
    write("Faulty.lua", kFaulty);
    ASSERT_TRUE(opens());
    bound_scene at;
    const integer_t scripts = put(at.s, "Faller", "Faulty");
    env->set_object_playing(scripts, true);

    frame(scripts);
    EXPECT_EQ(tells(), told({ "update" }));
    EXPECT_FALSE(handle(scripts).enabled);
    frame(scripts);
    EXPECT_EQ(tells(), told{}) << "it is said once, and not once a frame";
  }

  TEST_F(lua_behavior_tests, a_callback_that_fails_leaves_the_state_and_the_other_behaviors_as_they_were) {
    write("Faulty.lua", kFaulty);
    write("Life.lua", kLife);
    ASSERT_TRUE(opens());
    bound_scene at;
    const integer_t scripts = put(at.s, "Faller", "Faulty");
    put(at.s, "Faller", "Life");
    env->set_object_playing(scripts, true);
    tells();

    /// the engine's own call into Lua leaves nothing on Lua's stack, failed or not
    const int held = lua_gettop(project->state().lua_state());
    frame(scripts);
    EXPECT_EQ(tells(), told({ "start", "fixed number", "update", "update number", "late" }));
    EXPECT_EQ(lua_gettop(project->state().lua_state()), held);
    EXPECT_FALSE(handle(scripts, 0).enabled);
    EXPECT_TRUE(handle(scripts, 1).enabled);
    frame(scripts);
    EXPECT_EQ(tells(), told({ "fixed number", "update number", "late" }));
    EXPECT_EQ(lua_gettop(project->state().lua_state()), held);
  }

  TEST_F(lua_behavior_tests, an_update_is_told_the_delta_its_caller_gives) {
    write("Stepped.lua", kStepped);
    ASSERT_TRUE(opens());
    bound_scene at;
    const integer_t scripts = put(at.s, "Stepper", "Stepped");
    env->set_object_playing(scripts, true);
    tells();

    /// the scene gives a stage's delta once for all it calls
    const double delta = 0.125;
    env->call_behaviors(scripts, behavior_callback::UPDATE, &delta);
    env->call_behaviors(scripts, behavior_callback::LATE_UPDATE, &delta);
    EXPECT_EQ(tells(), told({ "update 0.125", "late 0.125" }));
    /// and a caller that gives none leaves it to be asked for: no frame has gone by here
    env->call_behaviors(scripts, behavior_callback::UPDATE);
    EXPECT_EQ(tells(), told({ "update 0.000" }));
  }

  TEST_F(lua_behavior_tests, a_field_is_what_its_value_or_the_fields_table_says) {
    write("Fields.lua", kFields);
    ASSERT_TRUE(opens());
    EXPECT_TRUE(lua_behaviors::warnings("Fields").empty()) << lua_behaviors::warnings("Fields").front();
    bound_scene at;
    const integer_t scripts = put(at.s, "Holder", "Fields");

    const ostd::vector<behavior_field_description>& all = env->describe_behavior(scripts, "Fields");
    /// in the order the file wrote them
    const std::vector<std::string_view> order = { "speed", "count", "on", "label", "axis", "target", "mode", "skin", "points", "friends", "limits" };
    ASSERT_EQ(all.size(), order.size());
    for (size_t i = 0; i < order.size(); ++i) {
      EXPECT_EQ(all[i].name, order[i]);
    }

    const std::vector<std::pair<std::string_view, behavior_field_kind>> kinds = {
      { "speed", behavior_field_kind::FLOAT },
      { "count", behavior_field_kind::INT32 },
      { "on", behavior_field_kind::BOOL },
      { "label", behavior_field_kind::TEXT },
      { "axis", behavior_field_kind::VEC3 },
      { "target", behavior_field_kind::OBJECT },
      { "mode", behavior_field_kind::ENUM },
      { "skin", behavior_field_kind::ASSET },
      { "points", behavior_field_kind::LIST },
      { "friends", behavior_field_kind::LIST },
      { "limits", behavior_field_kind::STRUCT },
    };
    for (const auto& [name, kind] : kinds) {
      const behavior_field_description* one = described(all, name);
      ASSERT_NE(one, nullptr) << name;
      EXPECT_EQ(one->kind, kind) << name;
    }

    const behavior_field_description* speed = described(all, "speed");
    EXPECT_EQ(speed->label, "Speed");
    EXPECT_EQ(speed->tooltip, "degrees a second");
    EXPECT_EQ(speed->group, "Motion");
    EXPECT_TRUE(speed->has_range);
    EXPECT_FLOAT_EQ(speed->range_max, 360.f);
    EXPECT_TRUE(described(all, "count")->read_only);
    EXPECT_EQ(described(all, "mode")->members.size(), 2u);

    ASSERT_EQ(described(all, "points")->element.size(), 1u);
    EXPECT_EQ(described(all, "points")->element[0].kind, behavior_field_kind::FLOAT);
    ASSERT_EQ(described(all, "friends")->element.size(), 1u);
    EXPECT_EQ(described(all, "friends")->element[0].kind, behavior_field_kind::OBJECT);
    /// a struct's own fields are in the order of the alphabet
    ASSERT_EQ(described(all, "limits")->fields.size(), 2u);
    EXPECT_EQ(described(all, "limits")->fields[0].name, "high");
    EXPECT_EQ(described(all, "limits")->fields[1].name, "low");
  }

  TEST_F(lua_behavior_tests, a_field_that_cannot_be_told_is_said_with_the_line_to_write) {
    write("Warned.lua", kWarned);
    ASSERT_TRUE(opens());
    const ostd::vector<std::string> said_of = lua_behaviors::warnings("Warned");
    EXPECT_EQ(said_of.size(), 6u);
    for (const std::string_view part : {
           "Warned.lua: 'target' begins as nil and `fields` does not say what it is. Add `target = { type = \"object\" }`.",
           "Warned.lua: 'bag' begins as an empty table and `fields` does not say what it holds. Add `bag = { type = \"list\", of = \"float\" }`.",
           "Warned.lua: 'items' is a list and `fields` does not say of what. Add `of = \"object\"` to its entry.",
           "Warned.lua: 'speed' begins as a float and `fields` says it is a 'text'.",
           "Warned.lua: 'mode' is an enum and `fields` does not say its values.",
           "Warned.lua: `fields` has an entry for 'ghost' and the behaviour has no field of that name.",
         }) {
      EXPECT_TRUE(has_line(said_of, part)) << "not said: " << part;
    }
    EXPECT_TRUE(lua_behaviors::warnings("NoSuchBehavior").empty());

    /// what could be told is a field all the same, and Field says one in a line
    bound_scene at;
    const integer_t scripts = put(at.s, "Holder", "Warned");
    const ostd::vector<behavior_field_description>& all = env->describe_behavior(scripts, "Warned");
    ASSERT_NE(described(all, "aim"), nullptr);
    EXPECT_EQ(described(all, "aim")->kind, behavior_field_kind::OBJECT);
    EXPECT_NE(described(all, "speed"), nullptr);
    EXPECT_EQ(described(all, "target"), nullptr);
    EXPECT_EQ(described(all, "bag"), nullptr);
  }

  TEST_F(lua_behavior_tests, its_fields_go_through_a_scenes_text_and_back) {
    write("Fields.lua", kFields);
    ASSERT_TRUE(opens());
    std::string text;
    {
      bound_scene at;
      at.s.create_object("Held");
      put(at.s, "Holder", "Fields");
      const std::string set = std::format(
        "local b = o:GetBehavior('Fields')\n"
        "local held = __other_native.__components.object({})\n"
        "b.speed = 45\nb.count = 7\nb.on = false\nb.label = 'turned'\nb.axis = Vec3.new(1, 0, 0)\n"
        "b.target = held\nb.mode = 'RUN'\nb.skin = 'textures/floor.png'\n"
        "b.points = {{ 4, 5 }}\nb.friends = {{ held }}\nb.limits.low = 9\n",
        at.s.find_object(std::string_view{ "Held" })->id);
      ASSERT_EQ(lua_error(with_object(at.s, "Holder", set)), "");

      text = write_scene_toml(capture_scene(at.s, default_codec_services()));
      for (const std::string_view expected : {
             "[objects.components.script.fields.Fields]",
             "speed = 45",
             "count = 7",
             "on = false",
             "label = \"turned\"",
             "axis = [ 1.0, 0.0, 0.0 ]",
             "target = { object = ",
             "mode = \"RUN\"",
             "skin = { asset = \"textures/floor.png\" }",
             "[objects.components.script.fields.Fields.limits]",
           }) {
        EXPECT_NE(text.find(expected), std::string::npos) << "the text scene lacks: " << expected << "\n"
                                                          << text;
      }
    }

    const scene_parse_result from_text = parse_scene_toml(text);
    ASSERT_TRUE(from_text.success()) << from_text.error;
    scene loaded("From Text");
    instantiate_scene(loaded, *from_text.document, default_codec_services());
    other::detail::set_scene_for_bindings(&loaded);
    const std::string read = std::format(
      "local b = o:GetBehavior('Fields')\n"
      "T:Number(b.speed) T:Number(b.count) T:Flag(b.on) T:Text(b.label) T:Vec3(b.axis)\n"
      "T:Flag(b.target ~= nil and b.target.native_id == {0}) T:Text(b.mode) T:Text(b.skin)\n"
      "T:Whole(#b.points) T:Number(b.points[2]) T:Whole(#b.friends) T:Flag(b.friends[1] ~= nil and b.friends[1].native_id == {0})\n"
      "T:Number(b.limits.low) T:Number(b.limits.high)\n",
      loaded.find_object(std::string_view{ "Held" })->id);
    EXPECT_EQ(lua_tells(with_object(loaded, "Holder", read)),
              told({ "45.0000", "7.0000", "false", "turned", "[1.0000, 0.0000, 0.0000]", "true", "RUN", "textures/floor.png", "2", "5.0000", "1", "true", "9.0000", "2.0000" }));
    other::detail::set_scene_for_bindings(nullptr);
  }

  TEST_F(lua_behavior_tests, a_plain_name_is_csharps_where_both_languages_have_it) {
    write("Walker.lua", kWalker);
    write("Life.lua", kLife);
    ASSERT_TRUE(opens());
    bound_scene at;

    /// only Lua has it: the plain name is Lua's
    EXPECT_EQ(handle(put(at.s, "Only", "Life")).language, behavior_language::LUA);

    const integer_t plain = put(at.s, "Plain", "WaitWalker");
    ASSERT_NE(handle(plain).instance, nullptr);
    EXPECT_EQ(handle(plain).language, behavior_language::DOTNET);

    tells();
    const integer_t lua_one = put(at.s, "Lua", "lua:WaitWalker");
    ASSERT_NE(handle(lua_one).instance, nullptr);
    EXPECT_EQ(handle(lua_one).language, behavior_language::LUA);
    EXPECT_EQ(handle(lua_one).type_name, "lua:WaitWalker") << "the name is kept as the scene's file wrote it";
    EXPECT_EQ(tells(), told({ "lua walker" }));

    const integer_t csharp_one = put(at.s, "Cs", "C#:WaitWalker");
    ASSERT_NE(handle(csharp_one).instance, nullptr);
    EXPECT_EQ(handle(csharp_one).language, behavior_language::DOTNET);
    EXPECT_EQ(tells(), told{});

    /// a language named for a behaviour only the other has is no behaviour
    const integer_t neither = put(at.s, "Neither", "C#:Life");
    EXPECT_TRUE(env->get_object(neither)->behavior_handles.empty() || handle(neither).instance == nullptr);
  }

  TEST_F(lua_behavior_tests, a_behavior_named_before_the_projects_lua_runs_is_made_when_it_does) {
    write("Life.lua", kLife);
    project->close();
    env->expect_behavior_runtime(behavior_language::LUA, true);
    bound_scene at;
    const integer_t scripts = put(at.s, "Early", "Life");
    ASSERT_EQ(env->get_object(scripts)->behavior_handles.size(), 1u);
    EXPECT_EQ(handle(scripts).instance, nullptr);

    ASSERT_TRUE(opens());
    ASSERT_NE(handle(scripts).instance, nullptr);
    EXPECT_EQ(handle(scripts).language, behavior_language::LUA);
    EXPECT_EQ(tells(), told({ "awake" }));
  }

  TEST_F(lua_behavior_tests, a_state_made_again_keeps_what_its_behaviors_held) {
    write("Life.lua", kLife);
    ASSERT_TRUE(opens());
    const natural_t first_stamp = lua_behaviors::stamp();
    bound_scene at;
    const integer_t scripts = put(at.s, "Liver", "Life");
    env->set_object_playing(scripts, true);
    ASSERT_EQ(lua_error(with_object(at.s, "Liver", "o:GetBehavior('Life').said = 'changed'")), "");

    /// a file is put in the folder, and the project's Lua is run again
    write("Taker.lua", kTaker);
    ASSERT_TRUE(opens());
    EXPECT_NE(lua_behaviors::stamp(), first_stamp);
    const ostd::vector<std::string> names = lua_behaviors::names();
    EXPECT_EQ(names.size(), 2u);
    EXPECT_NE(std::ranges::find(names, "Taker"), names.end());

    ASSERT_NE(handle(scripts).instance, nullptr);
    EXPECT_EQ(lua_tells(with_object(at.s, "Liver", "T:Text(o:GetBehavior('Life').said)")), told({ "changed" }));
    tells();
    frame(scripts);
    EXPECT_EQ(tells(), told({ "start", "fixed number", "update number", "late" })) << "it goes on playing";
  }

  TEST_F(lua_behavior_tests, a_script_gets_adds_and_removes_a_behavior_by_name) {
    write("Life.lua", kLife);
    write("Walker.lua", kWalker);
    ASSERT_TRUE(opens());
    bound_scene at;
    at.s.create_object("Bare");
    const integer_t scripts = at.s.get_component<script_component>(at.s.find_object(std::string_view{ "Bare" }))->script_object_id;

    EXPECT_EQ(lua_tells(with_object(at.s, "Bare", "T:Flag(o:GetBehavior('Life') == nil)\nT:Flag(o:AddBehavior('Life'))\nT:Text(o:GetBehavior('Life').said)")),
              told({ "true", "awake", "true", "life" }));
    ASSERT_EQ(env->get_object(scripts)->behavior_handles.size(), 1u);

    /// a C# one is added the same way, and is not Lua's to get
    EXPECT_EQ(lua_tells(with_object(at.s, "Bare", "T:Flag(o:AddBehavior('C#:WaitWalker'))\nT:Flag(o:GetBehavior('WaitWalker') == nil)")), told({ "true", "true" }));
    ASSERT_EQ(env->get_object(scripts)->behavior_handles.size(), 2u);
    EXPECT_EQ(handle(scripts, 1).language, behavior_language::DOTNET);

    EXPECT_EQ(lua_tells(with_object(at.s, "Bare", "T:Flag(o:RemoveBehavior('Life'))\nT:Flag(o:RemoveBehavior('Life'))\nT:Flag(o:GetBehavior('Life') == nil)")),
              told({ "destroy", "true", "false", "true" }));
    EXPECT_EQ(env->get_object(scripts)->behavior_handles.size(), 1u);
  }

  TEST_F(lua_behavior_tests, a_message_reaches_the_behaviors_of_both_languages) {
    write("Taker.lua", kTaker);
    ASSERT_TRUE(opens());
    bound_scene at;
    at.s.create_object("Base");
    put(at.s, "Mark", "MessageTaker");
    put(at.s, "Mark", "Taker");
    /// a message is taken by what is playing
    at.s.play();
    csharp<int32_t>("BehaviorProbe", "Clear");
    tells();

    /// sent from C#
    EXPECT_EQ(csharp<int32_t>("EventApiProbe", "Send", int32_t{ 0 }), 2);
    EXPECT_EQ(tells(), told({ "lua poked" }));
    EXPECT_EQ(csharp<int32_t>("BehaviorProbe", "Count"), 1);
    EXPECT_EQ(csharp<int32_t>("EventApiProbe", "Send", int32_t{ 1 }), 2);
    EXPECT_EQ(tells(), told({ "2.5000" }));
    EXPECT_EQ(csharp<int32_t>("EventApiProbe", "Send", int32_t{ 6 }), 0) << "a message nobody wrote a function for";
    csharp<int32_t>("BehaviorProbe", "Clear");

    /// and from Lua
    const natural_t mark = at.s.find_object(std::string_view{ "Mark" })->id;
    EXPECT_EQ(lua_tells(std::format("Other:Tell():Whole(Other:Object():SendMessage({}, 'Poke'))", mark)), told({ "lua poked", "2" }));
    EXPECT_EQ(csharp<int32_t>("BehaviorProbe", "Count"), 1);
    csharp<int32_t>("BehaviorProbe", "Clear");

    /// a callback and a field are no message's to reach
    EXPECT_EQ(lua_tells(std::format("Other:Tell():Whole(Other:Object():SendMessage({}, 'Field'))", mark)), told({ "0" }));
    at.s.stop();
  }

  TEST_F(lua_behavior_tests, a_behaviors_own_timer_ends_when_it_is_switched_off) {
    write("Timed.lua", kTimed);
    ASSERT_TRUE(opens());
    bound_scene at;
    const integer_t scripts = put(at.s, "Timer", "Timed");
    env->set_object_playing(scripts, true);

    script_waits::pump(0.5, 0.5, true);
    EXPECT_EQ(tells(), told({ "once" }));
    script_waits::pump(0.5, 0.5, true);
    EXPECT_EQ(tells(), told({ "tick" }));
    script_waits::pump(1.0, 1.0, true);
    EXPECT_EQ(tells(), told({ "tick" }));

    ASSERT_TRUE(env->set_behavior_enabled(scripts, "Timed", false));
    script_waits::pump(1.0, 1.0, true);
    script_waits::pump(1.0, 1.0, true);
    EXPECT_EQ(tells(), told{});
  }

  TEST_F(lua_behavior_tests, the_editors_list_names_the_behaviors_of_both_languages) {
    write("Life.lua", kLife);
    write("Walker.lua", kWalker);
    write("Warned.lua", kWarned);
    ASSERT_TRUE(opens());
    /// Life is Lua's, WaitWalker is in both, and each is listed under its own language
    EXPECT_EQ(csharp<int32_t>("BehaviorNamesProbe", "Listed"), 1 | 2 | 4 | 8);
    EXPECT_EQ(csharp<int32_t>("BehaviorNamesProbe", "Notes"), 6);

    bound_scene at;
    at.s.create_object("Mark");
    const integer_t scripts = at.s.get_component<script_component>(at.s.find_object(std::string_view{ "Mark" }))->script_object_id;
    tells();
    ASSERT_EQ(csharp<int32_t>("BehaviorNamesProbe", "Add"), 1);
    ASSERT_EQ(env->get_object(scripts)->behavior_handles.size(), 2u);
    EXPECT_EQ(handle(scripts, 0).type_name, "Life");
    EXPECT_EQ(handle(scripts, 1).type_name, "lua:WaitWalker");
    EXPECT_EQ(tells(), told({ "awake", "lua walker" }));
    EXPECT_EQ(csharp<int32_t>("BehaviorNamesProbe", "LuaAt", int32_t{ 0 }), 1);
    EXPECT_EQ(csharp<int32_t>("BehaviorNamesProbe", "LuaAt", int32_t{ 1 }), 1);

    EXPECT_EQ(csharp<int32_t>("BehaviorNamesProbe", "Remove"), 1);
    ASSERT_EQ(env->get_object(scripts)->behavior_handles.size(), 1u);
    EXPECT_EQ(handle(scripts, 0).type_name, "lua:WaitWalker");
    EXPECT_EQ(csharp<int32_t>("BehaviorNamesProbe", "Remove"), 0);
  }

  TEST_F(lua_behavior_tests, a_plain_name_is_written_with_its_language_in_a_file_and_in_a_scene) {
    write("Walker.lua", kWalker);
    ASSERT_TRUE(opens());
    bound_scene at;
    const integer_t scripts = put(at.s, "Plain", "WaitWalker");
    put(at.s, "Said", "C#:WaitWalker");
    ASSERT_EQ(handle(scripts).language, behavior_language::DOTNET);

    /// a file's
    scene_document doc = capture_scene(at.s, default_codec_services());
    EXPECT_EQ(count_behavior_uses(doc, "WaitWalker"), 1u) << "one that says its language is not counted";
    EXPECT_EQ(rename_behavior(doc, "WaitWalker", "lua:WaitWalker"), 1u);
    EXPECT_EQ(count_behavior_uses(doc, "WaitWalker"), 0u);
    const std::string text = write_scene_toml(doc);
    EXPECT_NE(text.find("\"lua:WaitWalker\""), std::string::npos) << text;
    EXPECT_NE(text.find("\"C#:WaitWalker\""), std::string::npos) << text;

    /// and a loaded scene's, where the behaviour becomes the other language's. what its
    ///  file gave it was Lua's, which C#'s knew nothing of: it is Lua's again
    behavior_fields::writer saved = {};
    saved.add_value<float>("pace", behavior_field_kind::FLOAT, 7.f);
    env->apply_behavior_fields(scripts, "WaitWalker", saved.take(), nullptr);
    tells();
    EXPECT_EQ(env->rename_behaviors("WaitWalker", "lua:WaitWalker"), 1u);
    ASSERT_EQ(env->get_object(scripts)->behavior_handles.size(), 1u);
    EXPECT_EQ(handle(scripts).type_name, "lua:WaitWalker");
    EXPECT_EQ(handle(scripts).language, behavior_language::LUA);
    ASSERT_NE(handle(scripts).instance, nullptr);
    EXPECT_EQ(tells(), told({ "lua walker" }));
    EXPECT_EQ(lua_tells(with_object(at.s, "Plain", "T:Number(o:GetBehavior('WaitWalker').pace)")), told({ "7.0000" }));
  }

  TEST_F(lua_behavior_tests, a_file_of_the_folder_that_gives_back_no_behavior_fails_the_load) {
    write("Nothing.lua", "local nothing = 1\n");
    EXPECT_FALSE(project->open());
    EXPECT_NE(project->error().find("gave back no behaviour"), std::string::npos) << project->error();

    /// two files of one name
    std::filesystem::remove(behaviors / "Nothing.lua");
    write("Life.lua", kLife);
    write("Other.lua", "return Other.Behavior('Life')\n");
    EXPECT_FALSE(project->open());
    EXPECT_NE(project->error().find("are both the behaviour 'Life'"), std::string::npos) << project->error();
  }

}  // namespace other
