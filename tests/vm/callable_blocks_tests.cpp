/**
 * \file tests/vm/callable_blocks_tests.cpp
 *
 * the blocks of a linked program that can be called from outside it: the table a link
 * writes of them, and the call that runs one to its return and leaves the device as it was
 **/
#include <bit>
#include <chrono>
#include <thread>

#include <glm/glm.hpp>

#include "event/event_system.hpp"

#include "vm/builtin_command_devices.hpp"
#include "vm/callable_program.hpp"
#include "vm/command_bus.hpp"
#include "vm/command_files/callable_blocks.hpp"
#include "vm/command_files/ocmd_debug_info.hpp"
#include "vm/command_files/ocmd_toolchain.hpp"
#include "vm/diagnostics/diagnostic_engine.hpp"
#include "vm/diagnostics/diagnostic_sink.hpp"
#include "vm/vm.hpp"

#include "other_test.hpp"

namespace other {
  namespace {

    constexpr std::string_view kProgram =
      "let total = 0\n"
      "fn add_two(a, b) {\n"
      "  return a + b\n"
      "}\n"
      "fn bump() {\n"
      "  total = total + 1\n"
      "  return total\n"
      "}\n"
      "fn spin() {\n"
      "  while (true) {\n"
      "    total = total + 1\n"
      "  }\n"
      "}\n"
      "fn gives_up() {\n"
      "  core yield\n"
      "}\n"
      "total = 5\n";

    constexpr std::string_view kHandlers =
      "let total = 0\n"
      "let door = \"Menu\" |> \"Level\"\n"
      "fn read_total() {\n"
      "  return total\n"
      "}\n"
      "fn add_scenes(from, to) {\n"
      "  total = total + from + to\n"
      "}\n"
      "fn gives_up() {\n"
      "  core yield\n"
      "}\n"
      "on \"test.poked\" {\n"
      "  total = total + 1000\n"
      "}\n"
      "on exit \"Menu\" {\n"
      "  total = total + 1\n"
      "}\n"
      "on exit door {\n"
      "  total = total + 10\n"
      "}\n"
      "on enter door {\n"
      "  total = total + 100\n"
      "}\n";

    /// a handler for each kind an event's data can be taken as. each writes what it was
    ///  handed where a function reads it back, and counts that it ran
    constexpr std::string_view kHandedHandlers =
      "let whole_seen = 0\n"
      "let float_seen = 0.0\n"
      "let flag_seen = 0\n"
      "let named = 0\n"
      "let sum_seen = 0.0\n"
      "let who_seen = 0\n"
      "let calls = 0\n"
      "fn read_whole() {\n  return whole_seen\n}\n"
      "fn float read_float() {\n  return float_seen\n}\n"
      "fn read_flag() {\n  return flag_seen\n}\n"
      "fn read_named() {\n  return named\n}\n"
      "fn float read_sum() {\n  return sum_seen\n}\n"
      "fn read_who() {\n  return who_seen\n}\n"
      "fn read_calls() {\n  return calls\n}\n"
      "on \"test.whole\" (amount) {\n  whole_seen = amount\n  calls = calls + 1\n}\n"
      "on \"test.float\" (float amount) {\n  float_seen = amount * 2.0\n  calls = calls + 1\n}\n"
      "on \"test.flag\" (bool lit) {\n  if (lit) {\n    flag_seen = flag_seen + 1\n  }\n  calls = calls + 1\n}\n"
      "on \"test.named\" (text name) {\n  named = 0\n  if (name + \"!\" == \"door!\") {\n    named = 1\n  }\n  calls = calls + 1\n}\n"
      "on \"test.moved\" (vec3 to) {\n  sum_seen = to.x + to.y * 10.0 + to.z * 100.0\n  calls = calls + 1\n}\n"
      "on \"test.who\" (object who) {\n  who_seen = who\n  calls = calls + 1\n}\n"
      "on \"test.plain\" {\n  calls = calls + 1\n}\n"
      "on enter \"Level\" (from, to) {\n  whole_seen = from * 10 + to\n}\n"
      "on exit \"Level\" (from) {\n  whole_seen = from\n}\n";

    /// made when asked for: the arena these live in is not there before main
    ostd::vector<callable_request> functions() {
      return {
        { .kind = callable_kind::FUNCTION, .key = "add_two", .block = "f_add_two" },
        { .kind = callable_kind::FUNCTION, .key = "bump", .block = "f_bump" },
        { .kind = callable_kind::FUNCTION, .key = "spin", .block = "f_spin" },
        { .kind = callable_kind::FUNCTION, .key = "gives_up", .block = "f_gives_up" },
      };
    }

    class telling_sink : public diagnostic_sink {
     public:
      explicit telling_sink(std::string& said) : said(said) {}

      void handle(diagnostic& diag) override {
        said += diag.final_message + "\n";
      }

     private:
      std::string& said;
    };

  }  // namespace

  class callable_blocks_tests : public other_test {
   protected:
    /// text built as the one file of a program, linked with what is asked to be callable
    obin_build_result build(const std::string_view text, ocmd_link_options options) {
      command_bus bus;
      register_builtin_command_devices(bus);
      diagnostic_engine diag;
      telling_sink sink{ said };
      const scoped_diagnostic_sink sink_scope(&diag, "telling-sink", &sink);
      ocmd_toolchain toolchain;

      opt<command_file> file = toolchain.parse_command_source("test.ocmd", text, &diag);
      if (!file.has_value()) {
        return {};
      }
      const command_unit unit = { .name = "test.ocmd", .file = std::move(*file) };
      const ostd::vector<oasm_source> sources = toolchain.lower_command_units(bus, std::span{ &unit, 1 }, &diag);
      if (sources.empty()) {
        return {};
      }
      return toolchain.build_obin(bus, sources, &diag, std::move(options));
    }

    /// the same, with every function and every handler of the text made callable, as the
    ///  build of a project makes them
    obin_build_result build_with_handlers(const std::string_view text) {
      command_bus bus;
      register_builtin_command_devices(bus);
      diagnostic_engine diag;
      telling_sink sink{ said };
      const scoped_diagnostic_sink sink_scope(&diag, "telling-sink", &sink);
      ocmd_toolchain toolchain;

      opt<command_file> file = toolchain.parse_command_source("test.ocmd", text, &diag);
      if (!file.has_value()) {
        return {};
      }
      ostd::vector<callable_request> requests;
      for (const command_function& function : file->functions) {
        requests.push_back({ .kind = callable_kind::FUNCTION, .key = function.name, .block = std::format("f_{}", function.name) });
      }
      const command_unit unit = { .name = "test.ocmd", .file = std::move(*file) };
      ostd::vector<command_hook_record> handlers;
      const ostd::vector<oasm_source> sources = toolchain.lower_command_units(bus, std::span{ &unit, 1 }, &diag, { .has_entry_unit = true }, &handlers);
      if (sources.empty()) {
        return {};
      }
      for (const command_hook_record& handler : handlers) {
        const callable_kind kind = handler.engine_event ? callable_kind::EVENT : (handler.moment == CMD_SCENE_MOMENT_EXIT ? callable_kind::SCENE_EXIT : callable_kind::SCENE_ENTER);
        requests.push_back({ .kind = kind, .key = handler.engine_event ? handler.name : handler.scene, .other = handler.other, .block = handler.block, .takes = handler.takes, .names = handler.take_names });
      }
      return toolchain.build_obin(bus, sources, &diag, { .callables = std::move(requests) });
    }

    /// what the build said went wrong
    std::string said;

    static ostd::vector<callable_block> table_of(const std::span<const uint8_t> bytes) {
      return obin_callables::decode(obin_callable_bytes(bytes)).value_or(ostd::vector<callable_block>{});
    }

    static uint16_t address_of(const std::span<const callable_block> blocks, const std::string_view key) {
      const auto found = std::ranges::find(blocks, key, &callable_block::key);
      return found != blocks.end() ? found->address : 0;
    }

    /// a device with the program loaded and run to the end of its own statements
    struct loaded {
      other_command_device device;
      ostd::vector<callable_block> blocks;

      explicit loaded(const std::span<const uint8_t> bytes) {
        vm::initialize_device(&device);
        register_builtin_command_devices(*device.bus);
        vm::load_program_from_bytes(&device, bytes);
        for (size_t step = 0; step < 4096 && !vm::has_flag(&device, other_command_device::STOPPED); ++step) {
          vm::step(&device);
        }
        blocks = table_of(bytes);
      }

      ~loaded() { vm::shutdown_device(&device); }

      loaded(const loaded&) = delete;
      loaded& operator=(const loaded&) = delete;
    };
  };

  TEST_F(callable_blocks_tests, the_table_is_written_and_read_back_in_the_order_given) {
    const std::vector<callable_block> blocks = {
      { .kind = callable_kind::FUNCTION, .key = "fade_out", .address = 0x0040 },
      { .kind = callable_kind::EVENT, .key = "scene.activated", .address = 0x0080 },
      { .kind = callable_kind::SCENE_EXIT, .key = "Menu", .other = "", .address = 0x00C0 },
      { .kind = callable_kind::SCENE_EXIT, .key = "Menu", .other = "Level", .address = 0x0100 },
      { .kind = callable_kind::SCENE_ENTER, .key = "Level", .other = "Menu", .address = 0x0140 },
      { .kind = callable_kind::EVENT, .key = "scene.activated", .address = 0x0180 },
      { .kind = callable_kind::MAIN, .address = 0x01C0 },
    };
    const ostd::vector<uint8_t> section = obin_callables::encode(blocks);
    const opt<ostd::vector<callable_block>> back = obin_callables::decode(section);
    ASSERT_TRUE(back.has_value());
    EXPECT_TRUE(std::ranges::equal(*back, blocks));

    /// an empty table is a table
    const opt<ostd::vector<callable_block>> none = obin_callables::decode(obin_callables::encode({}));
    ASSERT_TRUE(none.has_value());
    EXPECT_TRUE(none->empty());
  }

  TEST_F(callable_blocks_tests, a_table_that_was_cut_short_or_changed_is_not_read) {
    const std::vector<callable_block> blocks = { { .kind = callable_kind::FUNCTION, .key = "fade_out", .address = 0x0040 } };
    const ostd::vector<uint8_t> section = obin_callables::encode(blocks);

    EXPECT_FALSE(obin_callables::decode(std::span{ section }.first(section.size() - 1)).has_value());
    EXPECT_FALSE(obin_callables::decode(std::span{ section }.first(8)).has_value());
    EXPECT_FALSE(obin_callables::decode({}).has_value());

    ostd::vector<uint8_t> longer = section;
    longer.push_back(0);
    EXPECT_FALSE(obin_callables::decode(longer).has_value());

    ostd::vector<uint8_t> another_tool = section;
    another_tool[0] = 'X';
    EXPECT_FALSE(obin_callables::decode(another_tool).has_value());

    /// a kind this build has no name for
    ostd::vector<uint8_t> unknown_kind = section;
    unknown_kind[sizeof(callable_section_header)] = 9;
    EXPECT_FALSE(obin_callables::decode(unknown_kind).has_value());
  }

  TEST_F(callable_blocks_tests, a_link_writes_the_blocks_it_was_asked_for_after_everything_else) {
    const obin_build_result plain = build(kProgram, {});
    const obin_build_result with_table = build(kProgram, { .callables = functions() });
    ASSERT_TRUE(plain.success) << said;
    ASSERT_TRUE(with_table.success) << said;

    EXPECT_TRUE(obin_callable_bytes(plain.bytes).empty());
    const ostd::vector<callable_block> blocks = table_of(with_table.bytes);
    ASSERT_EQ(blocks.size(), 4u);
    EXPECT_EQ(blocks[0].key, "add_two");
    EXPECT_EQ(blocks[3].key, "gives_up");
    EXPECT_NE(blocks[0].address, blocks[1].address);

    /// the program and its names are what they were without it
    EXPECT_TRUE(std::ranges::equal(obin_program_bytes(plain.bytes), obin_program_bytes(with_table.bytes)));
    EXPECT_TRUE(std::ranges::equal(obin_debug_bytes(plain.bytes), obin_debug_bytes(with_table.bytes)));
    EXPECT_TRUE(obin_debug_info::decode(obin_debug_bytes(with_table.bytes)).has_value());
    EXPECT_FALSE(ocmd_toolchain{}.check_obin(with_table.bytes).has_value());

    /// and without the names too
    const obin_build_result bare = build(kProgram, { .debug_info = false, .callables = functions() });
    ASSERT_TRUE(bare.success) << said;
    EXPECT_TRUE(obin_debug_bytes(bare.bytes).empty());
    EXPECT_TRUE(std::ranges::equal(table_of(bare.bytes), blocks));

    /// asked for nothing, the table is there and empty: it is how a project's program is known
    const obin_build_result empty = build(kProgram, { .callables = ostd::vector<callable_request>{} });
    ASSERT_TRUE(empty.success) << said;
    EXPECT_FALSE(obin_callable_bytes(empty.bytes).empty());
    EXPECT_TRUE(table_of(empty.bytes).empty());
  }

  TEST_F(callable_blocks_tests, a_block_that_is_not_there_fails_the_link) {
    const ostd::vector<callable_request> missing = { { .kind = callable_kind::FUNCTION, .key = "fade_out", .block = "f_fade_out" } };
    EXPECT_FALSE(build(kProgram, { .callables = missing }).success);
  }

  TEST_F(callable_blocks_tests, a_table_that_points_outside_the_code_is_refused_when_the_file_is_checked) {
    obin_build_result built = build(kProgram, { .callables = functions() });
    ASSERT_TRUE(built.success) << said;
    /// the first row's address, after the section's header and the row's kind
    const size_t table_at = built.bytes.size() - obin_callable_bytes(built.bytes).size();
    built.bytes[table_at + sizeof(callable_section_header) + 1] = 0xF0;
    built.bytes[table_at + sizeof(callable_section_header) + 2] = 0xFF;
    const opt<std::string> refused = ocmd_toolchain{}.check_obin(built.bytes);
    ASSERT_TRUE(refused.has_value());
    EXPECT_TRUE(refused->contains("callable")) << *refused;
  }

  TEST_F(callable_blocks_tests, a_block_is_called_with_values_and_gives_one_back) {
    const obin_build_result built = build(kProgram, { .callables = functions() });
    ASSERT_TRUE(built.success) << said;
    loaded program{ built.bytes };
    ASSERT_TRUE(vm::has_flag(&program.device, other_command_device::STOPPED));

    const uint64_t arguments[] = { 40, 2 };
    const vm::call_result sum = vm::call(&program.device, address_of(program.blocks, "add_two"), arguments);
    EXPECT_TRUE(sum.returned) << sum.stopped_by;
    EXPECT_EQ(sum.value, 42u);
    EXPECT_GT(sum.executed, 0u);

    /// what the program's own statements set is what a called block works on, and keeps
    EXPECT_EQ(vm::call(&program.device, address_of(program.blocks, "bump")).value, 6u);
    EXPECT_EQ(vm::call(&program.device, address_of(program.blocks, "bump")).value, 7u);
  }

  TEST_F(callable_blocks_tests, a_call_leaves_the_device_as_it_was) {
    const obin_build_result built = build(kProgram, { .callables = functions() });
    ASSERT_TRUE(built.success) << said;
    loaded program{ built.bytes };
    other_command_device& device = program.device;

    device.write_register_from_u64(vm_register_idx::VM_R0, 1111);
    device.write_register_from_u64(vm_register_idx::VM_R1, 2222);
    device.write_return_register(3333);
    const uint16_t pc = device.pc;
    const uint8_t sp = device.sp;
    const other_command_device::state state = device.current_state;
    const bool stopped = device.stopped;

    const uint64_t arguments[] = { 1, 2 };
    ASSERT_TRUE(vm::call(&device, address_of(program.blocks, "add_two"), arguments).returned);
    EXPECT_EQ(device.read_register_as_u64(vm_register_idx::VM_R0), 1111u);
    EXPECT_EQ(device.read_register_as_u64(vm_register_idx::VM_R1), 2222u);
    EXPECT_EQ(device.read_return_register(), 3333u);
    EXPECT_EQ(device.pc, pc);
    EXPECT_EQ(device.sp, sp);
    EXPECT_EQ(device.current_state, state);
    EXPECT_EQ(device.stopped, stopped);
  }

  TEST_F(callable_blocks_tests, a_block_that_does_not_come_back_is_stopped_and_the_device_put_back) {
    const obin_build_result built = build(kProgram, { .callables = functions() });
    ASSERT_TRUE(built.success) << said;
    loaded program{ built.bytes };
    other_command_device& device = program.device;
    const other_command_device::state state = device.current_state;
    const uint8_t sp = device.sp;

    const vm::call_result spun = vm::call(&device, address_of(program.blocks, "spin"), {}, 500);
    EXPECT_FALSE(spun.returned);
    EXPECT_EQ(spun.executed, 500u);
    EXPECT_TRUE(spun.stopped_by.contains("limit")) << spun.stopped_by;

    /// a block that gives up the frame has nowhere to be picked up from
    const vm::call_result yielded = vm::call(&device, address_of(program.blocks, "gives_up"));
    EXPECT_FALSE(yielded.returned);
    EXPECT_TRUE(yielded.stopped_by.contains("gave up the frame")) << yielded.stopped_by;

    const vm::call_result nowhere = vm::call(&device, 0xFFF0);
    EXPECT_FALSE(nowhere.returned);
    EXPECT_EQ(nowhere.executed, 0u);

    EXPECT_EQ(device.current_state, state);
    EXPECT_EQ(device.sp, sp);
    /// and what could be called before still can
    const uint64_t arguments[] = { 20, 22 };
    const vm::call_result after = vm::call(&device, address_of(program.blocks, "add_two"), arguments);
    EXPECT_TRUE(after.returned) << after.stopped_by;
    EXPECT_EQ(after.value, 42u);
  }

  TEST_F(callable_blocks_tests, a_device_with_no_program_has_nothing_to_call) {
    other_command_device device;
    vm::initialize_device(&device);
    const vm::call_result nothing = vm::call(&device, 0x0020);
    EXPECT_FALSE(nothing.returned);
    EXPECT_TRUE(nothing.stopped_by.contains("no program")) << nothing.stopped_by;
    vm::shutdown_device(&device);
  }

  TEST_F(callable_blocks_tests, a_program_runs_what_it_has_for_a_thing_in_the_order_of_its_table) {
    const obin_build_result built = build_with_handlers(kHandlers);
    ASSERT_TRUE(built.success) << said;
    loaded program{ built.bytes };
    const auto total = [&program]() -> uint64_t {
      return vm::call(&program.device, address_of(program.blocks, "read_total")).value;
    };

    callable_program callable;
    EXPECT_FALSE(callable.attached());
    EXPECT_EQ(callable.call_all(callable_kind::FUNCTION, "read_total"), 0u);
    callable.attach(&program.device, program.blocks, nullptr);
    ASSERT_TRUE(callable.attached());

    EXPECT_TRUE(callable.has(callable_kind::FUNCTION, "read_total"));
    EXPECT_TRUE(callable.has(callable_kind::SCENE_EXIT, "Menu"));
    EXPECT_TRUE(callable.has(callable_kind::SCENE_EXIT, "Menu", "Level"));
    EXPECT_TRUE(callable.has(callable_kind::SCENE_ENTER, "Level", "Menu"));
    /// a handler of one edge is not one of every way into the scene, nor the other way about
    EXPECT_FALSE(callable.has(callable_kind::SCENE_ENTER, "Level"));
    EXPECT_FALSE(callable.has(callable_kind::SCENE_EXIT, "Level", "Menu"));
    EXPECT_FALSE(callable.has(callable_kind::EVENT, "read_total"));

    EXPECT_EQ(callable.call_all(callable_kind::SCENE_EXIT, "Menu"), 1u);
    EXPECT_EQ(total(), 1u);
    EXPECT_EQ(callable.call_all(callable_kind::SCENE_EXIT, "Menu", "Level"), 1u);
    EXPECT_EQ(callable.call_all(callable_kind::SCENE_ENTER, "Level", "Menu"), 1u);
    EXPECT_EQ(callable.call_all(callable_kind::SCENE_ENTER, "Nowhere"), 0u);
    EXPECT_EQ(total(), 111u);

    /// a function is handed numbers, in the order it names them
    const uint64_t scenes[] = { 5, 7 };
    EXPECT_EQ(callable.call_all(callable_kind::FUNCTION, "add_scenes", {}, scenes), 1u);
    EXPECT_EQ(total(), 123u);
    /// one that does not come back is not counted, and the program can still be called
    EXPECT_EQ(callable.call_all(callable_kind::FUNCTION, "gives_up"), 0u);
    EXPECT_EQ(total(), 123u);

    callable.clear();
    EXPECT_FALSE(callable.attached());
    EXPECT_EQ(callable.call_all(callable_kind::SCENE_EXIT, "Menu"), 0u);
    EXPECT_EQ(total(), 123u);
  }

  TEST_F(callable_blocks_tests, a_handler_of_an_engine_event_runs_when_the_event_is_raised) {
    const obin_build_result built = build_with_handlers(kHandlers);
    ASSERT_TRUE(built.success) << said;
    loaded program{ built.bytes };
    const auto total = [&program]() -> uint64_t {
      return vm::call(&program.device, address_of(program.blocks, "read_total")).value;
    };

    asio::io_context io;
    event_system events{ io };
    callable_program callable;
    callable.attach(&program.device, program.blocks, &events);
    /// raised from wherever the events are run: what was raised off the main thread waits
    ///  to be asked for
    const auto raise_and_wait = [&](const uint64_t until) {
      events.trigger_event("test.poked");
      for (size_t i = 0; i < 2000 && total() != until; ++i) {
        io.poll();
        if (io.stopped()) {
          io.restart();
        }
        callable.deliver_queued();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
      }
    };
    raise_and_wait(1000);
    EXPECT_EQ(total(), 1000u);
    raise_and_wait(2000);
    EXPECT_EQ(total(), 2000u);

    /// let go of, it listens no more
    callable.clear();
    events.trigger_event("test.poked");
    for (size_t i = 0; i < 50; ++i) {
      io.poll();
      if (io.stopped()) {
        io.restart();
      }
      callable.deliver_queued();
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    EXPECT_EQ(total(), 2000u);
  }

  TEST_F(callable_blocks_tests, a_row_keeps_the_kinds_its_block_takes_and_the_name_of_each) {
    const std::vector<callable_block> blocks = {
      { .kind = callable_kind::EVENT, .key = "score.changed", .address = 0x0040, .takes = { device_value_kind::DECIMAL }, .names = { "amount" } },
      { .kind = callable_kind::EVENT, .key = "door.named", .address = 0x0080, .takes = { device_value_kind::TEXT }, .names = { "name" } },
      { .kind = callable_kind::FUNCTION, .key = "fade_out", .address = 0x00C0 },
      { .kind = callable_kind::EVENT, .key = "hit", .address = 0x0100, .takes = { device_value_kind::OBJECT, device_value_kind::VEC3 }, .names = { "who", "at" } },
    };
    const ostd::vector<uint8_t> section = obin_callables::encode(blocks);
    const opt<ostd::vector<callable_block>> back = obin_callables::decode(section);
    ASSERT_TRUE(back.has_value());
    EXPECT_TRUE(std::ranges::equal(*back, blocks));
    ASSERT_EQ((*back)[0].takes.size(), 1u);
    EXPECT_EQ((*back)[0].takes.front(), device_value_kind::DECIMAL);
    EXPECT_TRUE((*back)[2].takes.empty());
    EXPECT_TRUE((*back)[2].names.empty());
    ASSERT_EQ((*back)[3].names.size(), 2u);
    EXPECT_EQ((*back)[3].names[0], "who");
    EXPECT_EQ((*back)[3].names[1], "at");

    /// the last row ends with how many it takes, their kinds, and each one's name with
    ///  its length before it: 2, OBJECT, VEC3, 3 0 "who", 2 0 "at"
    const size_t last_kind = section.size() - 10;
    ASSERT_EQ(section[last_kind], static_cast<uint8_t>(device_value_kind::VEC3));
    ostd::vector<uint8_t> unknown_kind = section;
    unknown_kind[last_kind] = 0xEE;
    EXPECT_FALSE(obin_callables::decode(unknown_kind).has_value());
    ostd::vector<uint8_t> too_many = section;
    too_many[last_kind - 2] = 200;
    EXPECT_FALSE(obin_callables::decode(too_many).has_value());
    /// a name cut short is no table
    ostd::vector<uint8_t> cut = section;
    cut.pop_back();
    EXPECT_FALSE(obin_callables::decode(cut).has_value());
    /// a table written before a row had them is one of other tools
    for (const uint8_t version : { uint8_t{ 1 }, uint8_t{ 2 } }) {
      ostd::vector<uint8_t> older = section;
      older[4] = version;
      EXPECT_FALSE(obin_callables::decode(older).has_value());
    }
  }

  TEST_F(callable_blocks_tests, a_handler_is_handed_the_events_data_as_the_kind_it_says) {
    const obin_build_result built = build_with_handlers(kHandedHandlers);
    ASSERT_TRUE(built.success) << said;
    loaded program{ built.bytes };
    const auto read = [&program](const std::string_view name) -> uint64_t {
      return vm::call(&program.device, address_of(program.blocks, name)).value;
    };
    const auto read_decimal = [&read](const std::string_view name) -> double {
      return std::bit_cast<double>(read(name));
    };

    /// the table says what each takes
    const auto takes = [&program](const std::string_view event) -> ostd::vector<device_value_kind> {
      const auto found = std::ranges::find(program.blocks, event, &callable_block::key);
      return found != program.blocks.end() ? found->takes : ostd::vector<device_value_kind>{};
    };
    EXPECT_EQ(takes("test.whole"), (ostd::vector<device_value_kind>{ device_value_kind::INTEGER }));
    EXPECT_EQ(takes("test.float"), (ostd::vector<device_value_kind>{ device_value_kind::DECIMAL }));
    EXPECT_EQ(takes("test.flag"), (ostd::vector<device_value_kind>{ device_value_kind::BOOLEAN }));
    EXPECT_EQ(takes("test.named"), (ostd::vector<device_value_kind>{ device_value_kind::TEXT }));
    EXPECT_EQ(takes("test.moved"), (ostd::vector<device_value_kind>{ device_value_kind::VEC3 }));
    EXPECT_EQ(takes("test.who"), (ostd::vector<device_value_kind>{ device_value_kind::OBJECT }));
    EXPECT_TRUE(takes("test.plain").empty());

    asio::io_context io;
    event_system events{ io };
    callable_program callable;
    callable.attach(&program.device, program.blocks, &events);
    const uint16_t room_taken = program.device.scratch_used;
    /// raised with its data, and waited for until the handler has run
    const auto raise = [&](const std::string_view name, const auto& data) {
      const uint64_t before = read("read_calls");
      events.trigger_event(name, data);
      for (size_t i = 0; i < 2000 && read("read_calls") == before; ++i) {
        io.poll();
        if (io.stopped()) {
          io.restart();
        }
        callable.deliver_queued();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
      }
      EXPECT_EQ(read("read_calls"), before + 1) << name;
    };

    /// a whole number of any width, with its sign. another kind is nothing
    raise("test.whole", int32_t{ -7 });
    EXPECT_EQ(static_cast<int64_t>(read("read_whole")), -7);
    raise("test.whole", uint64_t{ 5000000000 });
    EXPECT_EQ(read("read_whole"), 5000000000u);
    raise("test.whole", 2.5f);
    EXPECT_EQ(read("read_whole"), 0u);
    raise("test.whole", std::string{ "seven" });
    EXPECT_EQ(read("read_whole"), 0u);

    /// a float from a float of either width, and from a whole number
    raise("test.float", 2.25f);
    EXPECT_EQ(read_decimal("read_float"), 4.5);
    raise("test.float", 1.5);
    EXPECT_EQ(read_decimal("read_float"), 3.0);
    raise("test.float", int32_t{ 3 });
    EXPECT_EQ(read_decimal("read_float"), 6.0);
    raise("test.float", std::string{ "three" });
    EXPECT_EQ(read_decimal("read_float"), 0.0);

    raise("test.flag", true);
    EXPECT_EQ(read("read_flag"), 1u);
    raise("test.flag", false);
    EXPECT_EQ(read("read_flag"), 1u);
    raise("test.flag", int32_t{ 4 });
    EXPECT_EQ(read("read_flag"), 2u);

    /// a text the handler joins to and compares; what is no text is an empty one
    raise("test.named", std::string{ "door" });
    EXPECT_EQ(read("read_named"), 1u);
    raise("test.named", std::string{ "window" });
    EXPECT_EQ(read("read_named"), 0u);
    raise("test.named", std::string{ "door" });
    EXPECT_EQ(read("read_named"), 1u);
    raise("test.named", int32_t{ 3 });
    EXPECT_EQ(read("read_named"), 0u);

    /// a vector's numbers by their names; one of another size is zeros
    raise("test.moved", glm::vec3{ 1.f, 2.f, 3.f });
    EXPECT_EQ(read_decimal("read_sum"), 321.0);
    raise("test.moved", glm::vec2{ 1.f, 2.f });
    EXPECT_EQ(read_decimal("read_sum"), 0.0);

    raise("test.who", uint32_t{ 77 });
    EXPECT_EQ(read("read_who"), 77u);
    raise("test.plain", int32_t{ 1 });

    /// what was kept for the handlers was given back when each came back
    EXPECT_EQ(program.device.scratch_used, room_taken);

    /// a change of scene hands the scene left and the scene entered
    const uint64_t scenes[] = { 5, 7 };
    EXPECT_EQ(callable.call_all(callable_kind::SCENE_ENTER, "Level", {}, scenes), 1u);
    EXPECT_EQ(read("read_whole"), 57u);
    EXPECT_EQ(callable.call_all(callable_kind::SCENE_EXIT, "Level", {}, scenes), 1u);
    EXPECT_EQ(read("read_whole"), 5u);
  }

  TEST_F(callable_blocks_tests, a_handler_names_no_more_than_it_is_handed) {
    const auto refused = [this](const std::string_view text, const std::string_view part) -> bool {
      said.clear();
      return !build_with_handlers(text).success && said.contains(part);
    };
    EXPECT_TRUE(refused("on \"a.b\" (a, b, c, d, e, f, g, h, i) {\n  let n = 1\n}\n", "a handler of an event is handed 8 values at most, each by its name in the event: 'on \"hit\" (object who, vec3 where)'")) << said;
    /// an event's values are asked for by name, so it may name as many as a row takes
    EXPECT_TRUE(build_with_handlers("on \"a.b\" (first, second) {\n  let n = 1\n}\n").success) << said;
    EXPECT_TRUE(refused("on enter \"Level\" (from, to, more) {\n  let n = 1\n}\n", "a handler of a change of scene is handed two values, the scene left and the scene entered")) << said;
    EXPECT_TRUE(refused("on exit \"Level\" (float from) {\n  let n = 1\n}\n", "a handler of a change of scene is handed the two scenes as whole numbers, so 'from' cannot be a float")) << said;
    EXPECT_TRUE(refused("on post_load (when) {\n  let n = 1\n}\n", "'post_load' is a hook of the load, and is handed nothing")) << said;
    EXPECT_TRUE(refused("on \"a.b\" (colour amount) {\n  let n = 1\n}\n", "'colour' is not a kind, so it cannot be the kind of 'amount', which this handler is handed")) << said;
    EXPECT_TRUE(refused("on enter \"Level\" (from, from) {\n  let n = 1\n}\n", "this handler has two parameters named 'from'")) << said;
    /// what it names is its own, and is of the kind it said
    EXPECT_TRUE(refused("on \"a.b\" (amount) {\n  let n = amount\n}\nfn other() {\n  return amount\n}\n", "'amount'")) << said;
    EXPECT_TRUE(refused("let kept = 0\non \"a.b\" (float amount) {\n  kept = amount\n}\n", "'kept' is a whole number, and was given a float")) << said;
    EXPECT_TRUE(refused("let kept = 0\non \"a.b\" (text name) {\n  kept = name\n}\n", "'kept' is outside every block, and this text is made while the program runs")) << said;
    /// with nothing between the brackets it is as it was
    EXPECT_TRUE(build_with_handlers("let n = 0\non \"a.b\" () {\n  n = 1\n}\non enter \"Level\" () {\n  n = 2\n}\n").success) << said;
  }

}  // namespace other
