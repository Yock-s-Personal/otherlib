/**
 * \file tests/scripting/script_event_tests.cpp
 *
 * what an event carries and what a message to an object's scripts is sent with, from each
 * of the three languages to each of them: one value of every kind, a struct as values by
 * name, and a message taken by the behaviours that have a method by its name
 **/
#include <array>
#include <initializer_list>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "event/event_system.hpp"

#include "object/script_component.hpp"

#include "scripting/dotnet_bindings/event_bindings.hpp"
#include "vm/callable_program.hpp"
#include "vm/command_files/callable_blocks.hpp"

#include "script_api_tests.hpp"

namespace other {
  namespace {

    /// FNV-1a over the notes joined by commas, as the probe sums the ones it holds
    int32_t notes_hash(const std::vector<std::string>& notes) {
      uint32_t hash = 2166136261u;
      bool first = true;
      for (const std::string& note : notes) {
        if (!first) {
          hash = (hash ^ static_cast<uint8_t>(',')) * 16777619u;
        }
        first = false;
        for (const char c : note) {
          hash = (hash ^ static_cast<uint8_t>(c)) * 16777619u;
        }
      }
      return static_cast<int32_t>(hash);
    }

    constexpr std::string_view kLuaNames =
      "local o, t, T, E = Other:Object(), Other:Transform(), Other:Tell(), Other:Events()\n"
      "local base, mark = o:WithTagAt('base', 0), o:WithTagAt('mark', 0)\n";
    constexpr std::string_view kProgramNames =
      "let base = object.with_tag_at(\"base\", 0)\n"
      "let mark = object.with_tag_at(\"mark\", 0)\n";

    /// a program's handler of each event, which tells what it was handed
    constexpr std::string_view kHandlers =
      "on \"probe.int\" (amount) {\n  tell whole amount\n}\n"
      "on \"probe.float\" (float amount) {\n  tell number amount\n}\n"
      "on \"probe.bool\" (bool lit) {\n  tell flag lit\n}\n"
      "on \"probe.text\" (text name) {\n  tell text name\n}\n"
      "on \"probe.vec2\" (vec2 at) {\n  tell vec2 at\n}\n"
      "on \"probe.vec3\" (vec3 at) {\n  tell vec3 at\n}\n"
      "on \"probe.vec4\" (vec4 at) {\n  tell vec4 at\n}\n"
      "on \"probe.quat\" (quat turn) {\n  tell quat turn\n}\n"
      "on \"probe.object\" (object who) {\n  tell object who\n}\n"
      "on \"probe.hit\" (object who, vec3 where, float damage, text note, count, bool hard) {\n"
      "  tell object who\n  tell vec3 where\n  tell number damage\n  tell text note\n  tell whole count\n  tell flag hard\n}\n"
      "on \"probe.partial\" (object who, vec3 where, float damage, text note, count, bool hard) {\n"
      "  tell object who\n  tell vec3 where\n  tell number damage\n  tell text note\n  tell whole count\n  tell flag hard\n}\n";

    /// Lua's listener of each, which tells the same
    constexpr std::string_view kListeners =
      "local T, E = Other:Tell(), Other:Events()\n"
      "E:On('probe.int', function(v) T:Whole(v) end)\n"
      "E:On('probe.float', function(v) T:Number(v) end)\n"
      "E:On('probe.bool', function(v) T:Flag(v) end)\n"
      "E:On('probe.text', function(v) T:Text(v) end)\n"
      "E:On('probe.vec2', function(v) T:Vec2(v) end)\n"
      "E:On('probe.vec3', function(v) T:Vec3(v) end)\n"
      "E:On('probe.vec4', function(v) T:Vec4(v) end)\n"
      "E:On('probe.quat', function(v) T:Quat(v) end)\n"
      "E:On('probe.object', function(v) T:Object(v) end)\n"
      "E:On('probe.hit', function(h) T:Object(h.who) T:Vec3(h.where) T:Number(h.damage) T:Text(h.note) T:Whole(h.count) T:Flag(h.hard) end)\n"
      "E:On('probe.partial', function(h) T:Flag(h.who == nil) T:Vec3(h.where) T:Text(tostring(h.damage)) T:Flag(h.note == nil) end)\n";

  }  // namespace

  class script_event_tests : public script_api_test {
   protected:
    enum class by { CSHARP,
                    LUA,
                    PROGRAM };
    constexpr static by kEach[] = { by::CSHARP, by::LUA, by::PROGRAM };
    static std::string_view name_of(const by who) {
      return who == by::CSHARP ? "C#" : who == by::LUA ? "Lua" :
                                                         "a program";
    }

    void SetUp() override {
      script_api_test::SetUp();
      bindings::set_script_event_system(&events);
      project->listeners().attach(&events);
      csharp<int32_t>("BehaviorProbe", "Clear");
    }

    void TearDown() override {
      csharp<int32_t>("EventApiProbe", "Stop");
      handlers.reset();
      project->listeners().attach(nullptr);
      bindings::set_script_event_system(nullptr);
      script_api_test::TearDown();
    }

    /// a mark with the two behaviours that take messages, turned so that its turn is no
    ///  plain one, and a base with none
    struct takers_scene : bound_scene {
      natural_t base = 0;
      natural_t mark = 0;

      explicit takers_scene(const bool played = true) {
        base = s.create_object("Base").id;
        mark = s.create_object("Mark").id;
        s.get_transform(mark) = transform({ 3.f, -2.f, 7.f }, glm::angleAxis(glm::radians(40.f), glm::normalize(glm::vec3(0.f, 1.f, 1.f))));
        EXPECT_TRUE(s.add_object_tag(base, "base"));
        EXPECT_TRUE(s.add_object_tag(mark, "mark"));
        script_component* scripts = s.get_component<script_component>(s.find_object(mark));
        scripts->add_behavior("MessageTaker");
        scripts->add_behavior("SecondTaker");
        if (played) {
          s.play();
        }
      }
      ~takers_scene() {
        if (s.is_playing()) {
          s.stop();
        }
      }
    };

    /// a program with a handler of each event, loaded and listening for as long as the test
    struct listening_program {
      other_command_device device;
      callable_program callable;

      listening_program(const std::span<const uint8_t> bytes, event_system& events) {
        vm::initialize_device(&device);
        fill(*device.bus);
        vm::load_program_from_bytes(&device, bytes);
        for (size_t step = 0; step < 4096 && !vm::has_flag(&device, other_command_device::STOPPED); ++step) {
          vm::step(&device);
        }
        callable.attach(&device, obin_callables::decode(obin_callable_bytes(bytes)).value_or(ostd::vector<callable_block>{}), &events);
      }
      ~listening_program() {
        callable.clear();
        vm::shutdown_device(&device);
      }
      listening_program(const listening_program&) = delete;
      listening_program& operator=(const listening_program&) = delete;
    };

    /// the three listen, in this order: the program's handlers, Lua's listeners, C#'s
    void all_listen() {
      diagnostic_engine diag;
      script_api::telling_sink sink{ said };
      const scoped_diagnostic_sink sink_scope(&diag, "telling-sink", &sink);
      ocmd_toolchain toolchain;
      opt<command_file> file = toolchain.parse_command_source("handlers.ocmd", kHandlers, &diag);
      ASSERT_TRUE(file.has_value()) << said;
      const command_unit unit = { .name = "handlers.ocmd", .file = std::move(*file) };
      ostd::vector<command_hook_record> hooks;
      const ostd::vector<oasm_source> sources = toolchain.lower_command_units(bus(), std::span{ &unit, 1 }, &diag, { .has_entry_unit = true }, &hooks);
      ASSERT_FALSE(sources.empty()) << said;
      ostd::vector<callable_request> requests;
      for (const command_hook_record& hook : hooks) {
        requests.push_back({ .kind = callable_kind::EVENT, .key = hook.name, .block = hook.block, .takes = hook.takes, .names = hook.take_names });
      }
      const obin_build_result built = toolchain.build_obin(bus(), sources, &diag, { .callables = std::move(requests) });
      ASSERT_TRUE(built.success) << said;
      handlers.emplace(built.bytes, events);

      ASSERT_EQ(lua_error(std::string{ kListeners }), "");
      ASSERT_EQ(csharp<int32_t>("EventApiProbe", "Listen"), 11);
    }

    /// one thing done in one of the three, with what the handlers and the listeners told
    ///  of it. an error is the one thing told
    std::vector<std::string> told_when(const by who, const std::function<int32_t()>& in_csharp, const std::string_view in_lua, const std::string_view in_program) {
      script_api::told().clear();
      switch (who) {
        case by::CSHARP: {
          const int32_t answer = in_csharp();
          return answer == 1 ? script_api::told() : std::vector<std::string>{ std::format("C# answered {}", answer) };
        }

        case by::LUA: return lua_tells(std::format("{}{}", kLuaNames, in_lua));
        case by::PROGRAM: return program_tells(std::format("{}{}", kProgramNames, in_program));
        default: return {};
      }
    }

    /// what C#'s listeners and behaviours noted, in order, since the last time this was asked
    ::testing::AssertionResult noted(const std::vector<std::string>& notes) {
      const int32_t count = csharp<int32_t>("BehaviorProbe", "Count");
      const int32_t hash = csharp<int32_t>("BehaviorProbe", "Hash");
      const bool same = count == static_cast<int32_t>(notes.size()) && hash == notes_hash(notes);
      if (!same) {
        csharp<int32_t>("BehaviorProbe", "Say");
      }
      csharp<int32_t>("BehaviorProbe", "Clear");
      return same ? ::testing::AssertionSuccess() : ::testing::AssertionFailure() << "C# noted " << count << " things where " << notes.size() << " were expected, or others: its notes are in this test's log";
    }

    static std::vector<std::string> twice(const std::vector<std::string>& once) {
      std::vector<std::string> both = once;
      both.insert(both.end(), once.begin(), once.end());
      return both;
    }

    asio::io_context io;
    event_system events{ io };
    opt<listening_program> handlers;
  };

  TEST_F(script_event_tests, a_value_of_each_kind_raised_in_one_language_is_heard_in_the_three) {
    takers_scene at;
    all_listen();
    const glm::quat turn = at.s.get_transform(at.mark).local_rotation_quat;
    const std::array<float, 4> turn_parts = { turn.x, turn.y, turn.z, turn.w };

    struct row {
      std::string_view what;
      std::string lua;
      std::string program;
      std::string heard;
    };
    const row rows[] = {
      { "a whole number", "E:Trigger('probe.int', 7)", "event trigger_int \"probe.int\" 7\n", "7" },
      { "a float", "E:Trigger('probe.float', 2.5)", "event trigger_float \"probe.float\" 2.5\n", "2.5000" },
      { "a yes", "E:Trigger('probe.bool', true)", "event trigger_bool \"probe.bool\" true\n", "true" },
      { "a text", "E:Trigger('probe.text', 'door')", "event trigger_text \"probe.text\" \"door\"\n", "door" },
      { "two numbers", "E:Trigger('probe.vec2', Vec2.new(1, 2))", "event trigger_vec2 \"probe.vec2\" [1.0, 2.0]\n", "[1.0000, 2.0000]" },
      { "three numbers", "E:Trigger('probe.vec3', Vec3.new(1, 2, 3))", "event trigger_vec3 \"probe.vec3\" [1.0, 2.0, 3.0]\n", "[1.0000, 2.0000, 3.0000]" },
      { "four numbers", "E:Trigger('probe.vec4', Vec4.new(1, 2, 3, 4))", "event trigger_vec4 \"probe.vec4\" [1.0, 2.0, 3.0, 4.0]\n", "[1.0000, 2.0000, 3.0000, 4.0000]" },
      { "a turn", "E:Trigger('probe.quat', t:WorldRotation(mark))", "let turn = transform.world_rotation(mark)\nevent.trigger_quat(\"probe.quat\", turn)\n", script_api::as_text(turn_parts.data(), 4) },
      { "an object", "E:Trigger('probe.object', mark)", "event.trigger_object(\"probe.object\", mark)\n", std::format("object {}", at.mark) },
    };

    int32_t number = 0;
    for (const row& asked : rows) {
      for (const by who : kEach) {
        const std::string when = std::format("{} raised from {}", asked.what, name_of(who));
        const auto in_csharp = [&]() -> int32_t {
          return csharp<int32_t>("EventApiProbe", "Raise", number);
        };
        /// the program's handler and Lua's listener told the same, and C# noted it
        EXPECT_EQ(told_when(who, in_csharp, asked.lua, asked.program), twice({ asked.heard })) << when << (said.empty() ? "" : "\n") << said;
        EXPECT_TRUE(noted({ asked.heard })) << when;
      }
      ++number;
    }
  }

  TEST_F(script_event_tests, a_struct_is_carried_as_its_values_by_name_and_taken_by_the_three) {
    takers_scene at;
    all_listen();

    /// the same hit from C#, as a struct, and from Lua, as a table. a program has no way
    ///  to write one, and takes it
    const std::vector<std::string> told_once = { std::format("object {}", at.base), "[1.0000, 2.0000, 3.0000]", "2.5000", "door", "3", "true" };
    const std::string noted_once = "Base [1.0000, 2.0000, 3.0000] 2.5000 door 3 true";
    const auto in_csharp = [&]() -> int32_t {
      return csharp<int32_t>("EventApiProbe", "Raise", int32_t{ 9 });
    };
    EXPECT_EQ(told_when(by::CSHARP, in_csharp, "", ""), twice(told_once));
    EXPECT_TRUE(noted({ noted_once }));
    EXPECT_EQ(told_when(by::LUA, in_csharp, "E:Trigger('probe.hit', { who = base, where = Vec3.new(1, 2, 3), damage = 2.5, note = 'door', count = 3, hard = true })", ""), twice(told_once));
    EXPECT_TRUE(noted({ noted_once }));

    /// a value the event has not got is that kind's nothing, and so is one of another
    ///  kind than was asked for: a program is handed zeros and an empty text, C#'s struct
    ///  keeps what a new one has, and Lua's table has what was sent and no more
    const std::vector<std::string> partial = {
      "object 0",
      "[4.0000, 5.0000, 6.0000]",
      "0.0000",
      "",
      "0",
      "false",
      "true",
      "[4.0000, 5.0000, 6.0000]",
      "much",
      "true",
    };
    EXPECT_EQ(told_when(by::LUA, in_csharp, "E:Trigger('probe.partial', { where = Vec3.new(4, 5, 6), damage = 'much' })", ""), partial);
    EXPECT_TRUE(noted({ "nobody [4.0000, 5.0000, 6.0000] 0.0000 none 0 false" }));

    /// one value alone, raised where a struct is listened for, is the first a program's
    ///  handler names and nothing for the rest; C# and Lua take what was sent as it is
    script_api::told().clear();
    events.trigger_event("probe.hit", uint64_t{ at.mark });
    ASSERT_GE(script_api::told().size(), 6u);
    EXPECT_EQ(script_api::told()[0], std::format("object {}", at.mark));
    EXPECT_EQ(script_api::told()[2], "0.0000");
    EXPECT_TRUE(noted({}));

    EXPECT_EQ(csharp<int32_t>("EventApiProbe", "WrappedIsRefused"), 1);
  }

  TEST_F(script_event_tests, an_event_nothing_listens_to_is_raised_with_a_value_and_nothing_fails) {
    takers_scene at;
    EXPECT_EQ(csharp<int32_t>("EventApiProbe", "Raise", int32_t{ 5 }), 1);
    EXPECT_EQ(lua_error("Other:Events():Trigger('probe.unheard', { a = 1 })"), "");
    const opt<program_end> end = run_program("event trigger_float \"probe.unheard\" 2.5\n");
    ASSERT_TRUE(end.has_value()) << said;
    EXPECT_EQ(end->flag, static_cast<uint64_t>(VM_OK));
  }

  TEST_F(script_event_tests, a_message_is_taken_by_each_behaviour_that_has_a_method_by_its_name) {
    takers_scene at;

    struct row {
      std::string_view what;
      int32_t number;
      std::string_view lua;
      std::string_view program;
      int32_t took;
      std::vector<std::string> notes;
    };
    const row rows[] = {
      { "with nothing", 0, "T:Whole(o:SendMessage(mark, 'Poke'))", "tell whole object.send_message(mark, \"Poke\")\n", 2, { "first poked", "second poked" } },
      { "with a float, which one of them takes", 1, "T:Whole(o:SendMessageFloat(mark, 'Hurt', 2.5))", "tell whole object.send_message_float(mark, \"Hurt\", 2.5)\n", 1, { "first hurt 2.5000" } },
      { "with a whole number, which both take", 2, "T:Whole(o:SendMessageInt(mark, 'Hurt', 3))", "tell whole object.send_message_int(mark, \"Hurt\", 3)\n", 2, { "first hurt 3.0000", "second hurt 3" } },
      { "with a text", 3, "T:Whole(o:SendMessageText(mark, 'Named', 'door'))", "tell whole object.send_message_text(mark, \"Named\", \"door\")\n", 1, { "first named door" } },
      { "with three numbers", 4, "T:Whole(o:SendMessageVec3(mark, 'Moved', Vec3.new(1, 2, 3)))", "tell whole object.send_message_vec3(mark, \"Moved\", [1.0, 2.0, 3.0])\n", 1, { "first moved [1.0000, 2.0000, 3.0000]" } },
      { "with an object", 5, "T:Whole(o:SendMessageObject(mark, 'Meet', base))", "tell whole object.send_message_object(mark, \"Meet\", base)\n", 1, { "first met Base" } },
      { "by a name none has", 6, "T:Whole(o:SendMessage(mark, 'Nothing'))", "tell whole object.send_message(mark, \"Nothing\")\n", 0, {} },
      { "to an object with no scripts", 7, "T:Whole(o:SendMessage(base, 'Poke'))", "tell whole object.send_message(base, \"Poke\")\n", 0, {} },
    };

    for (const row& asked : rows) {
      for (const by who : kEach) {
        const std::string when = std::format("a message {} from {}", asked.what, name_of(who));
        if (who == by::CSHARP) {
          EXPECT_EQ(csharp<int32_t>("EventApiProbe", "Send", asked.number), asked.took) << when;
        } else {
          EXPECT_EQ(told_when(who, nullptr, asked.lua, asked.program), std::vector<std::string>{ std::format("{}", asked.took) }) << when << (said.empty() ? "" : "\n") << said;
        }
        EXPECT_TRUE(noted(asked.notes)) << when;
      }
    }

    /// a struct with a message is C#'s, and is taken as its values by name
    EXPECT_EQ(csharp<int32_t>("EventApiProbe", "Send", int32_t{ 8 }), 1);
    EXPECT_TRUE(noted({ "first struck Base [1.0000, 2.0000, 3.0000] 2.5000 door 3 true" }));

    /// one that throws did not take it, and the next is still asked
    EXPECT_EQ(csharp<int32_t>("EventApiProbe", "Send", int32_t{ 9 }), 1);
    EXPECT_TRUE(noted({ "second asked after the first threw" }));
  }

  TEST_F(script_event_tests, a_message_reaches_nothing_that_is_not_running_and_no_object_that_is_not_there) {
    {
      /// not played: a behaviour that is not running is not asked
      takers_scene at{ false };
      EXPECT_EQ(csharp<int32_t>("EventApiProbe", "Send", int32_t{ 0 }), 0);
      EXPECT_EQ(lua_tells(std::format("{}T:Whole(o:SendMessage(mark, 'Poke'))", kLuaNames)), std::vector<std::string>{ "0" });
      EXPECT_TRUE(noted({}));
    }

    takers_scene at;
    /// an object the scene has not got: Lua is told why, and a program's flag is left with it
    EXPECT_EQ(lua_tells("local took, why = Other:Object():SendMessage(12345, 'Poke')\nOther:Tell():Whole(took)\nOther:Tell():Flag(why ~= nil)"), (std::vector<std::string>{ "0", "true" }));
    const opt<program_end> end = run_program("let took = object.send_message(12345, \"Poke\")\n");
    ASSERT_TRUE(end.has_value()) << said;
    EXPECT_EQ(end->flag, static_cast<uint64_t>(VM_STALE_HANDLE));
    EXPECT_TRUE(noted({}));

    /// a message with no name is no message
    script_api::told().clear();
    EXPECT_EQ(lua_tells(std::format("{}local took, why = o:SendMessage(mark, '')\nT:Whole(took)\nT:Flag(why ~= nil)", kLuaNames)), (std::vector<std::string>{ "0", "true" }));
  }

}  // namespace other
