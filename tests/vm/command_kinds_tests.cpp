/**
 * \file tests/vm/command_kinds_tests.cpp
 *
 * what the command language knows a value to be: whole numbers with a sign, floats, vectors,
 * objects and assets, the kinds written on a function, and what each mistake is told
 **/
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <vector>

#include "vm/builtin_command_devices.hpp"
#include "vm/command_bus.hpp"
#include "vm/command_device.hpp"
#include "vm/command_files/ocmd_toolchain.hpp"
#include "vm/command_language/command_lowering.hpp"
#include "vm/diagnostics/diagnostic_engine.hpp"
#include "vm/diagnostics/diagnostic_sink.hpp"
#include "vm/other_device.hpp"
#include "vm/vm.hpp"
#include "vm/vm_error.hpp"

#include "other_test.hpp"

namespace other {
  namespace {

    /// a run test ends in out(...) or outf(...): rf still holds the argument when the program stops
    constexpr std::string_view kPrelude = "fn out(value) { return value }\nfn float outf(float value) { return value }\n";

    /// what the probe's rows were last told
    struct probe_record {
      std::vector<double> noted;
      std::vector<std::array<float, 4>> seen;
      int64_t marked = 0;
    };

    probe_record& record() {
      static probe_record kept;
      return kept;
    }

    constexpr value_descriptor kNothing = { device_value_kind::NOTHING, "nothing" };
    constexpr value_descriptor kNumber[] = { { device_value_kind::INTEGER, "value" } };
    constexpr value_descriptor kDecimal[] = { { device_value_kind::DECIMAL, "value" } };
    constexpr value_descriptor kFlag[] = { { device_value_kind::BOOLEAN, "flag" } };
    constexpr value_descriptor kText[] = { { device_value_kind::TEXT, "text" } };
    constexpr value_descriptor kVec2[] = { { device_value_kind::VEC2, "value" } };
    constexpr value_descriptor kVec3[] = { { device_value_kind::VEC3, "value" } };
    constexpr value_descriptor kVec4[] = { { device_value_kind::VEC4, "value" } };
    constexpr value_descriptor kQuat[] = { { device_value_kind::QUAT, "value" } };
    constexpr value_descriptor kObject[] = { { device_value_kind::OBJECT, "object" } };
    constexpr value_descriptor kObjects[] = { { device_value_kind::OBJECT_LIST, "objects" } };
    constexpr value_descriptor kMix[] = { { device_value_kind::VEC3, "from" }, { device_value_kind::DECIMAL, "by" }, { device_value_kind::VEC3, "to" } };

    /// a device nothing but these tests has: rows that take and give each kind a program holds
    class probe_device : public command_device {
     public:
      enum function : uint8_t {
        HALF,
        FLIP,
        TWICE2,
        TWICE3,
        TWICE4,
        SUM,
        AXIS,
        MIX,
        TURN,
        SAME_TURN,
        SEE,
        OBJECT,
        OBJECT_ID,
        ASSET,
        LENGTH,
        ECHO,
        COUNT,
        NOTE,
        MARK,
        NUM_FUNCTIONS
      };

      std::string_view device_name() const override { return "probe"; }
      uint8_t device_id() const override { return builtin_command_device_id::OTHER_DEVICE_USER_RANGE_START; }

      std::span<const function_descriptor> functions() const override {
        constexpr static function_descriptor kFunctions[] = {
          { HALF, "half", kDecimal, { device_value_kind::DECIMAL, "half" }, &half },
          { FLIP, "flip", kFlag, { device_value_kind::BOOLEAN, "flipped" }, &flip },
          { TWICE2, "twice2", kVec2, { device_value_kind::VEC2, "twice" }, &twice<device_value_kind::VEC2> },
          { TWICE3, "twice3", kVec3, { device_value_kind::VEC3, "twice" }, &twice<device_value_kind::VEC3> },
          { TWICE4, "twice4", kVec4, { device_value_kind::VEC4, "twice" }, &twice<device_value_kind::VEC4> },
          { SUM, "sum", kVec3, { device_value_kind::DECIMAL, "sum" }, &sum },
          { AXIS, "axis", kNumber, { device_value_kind::VEC3, "axis" }, &axis },
          { MIX, "mix", kMix, { device_value_kind::VEC3, "mixed" }, &mix },
          { TURN, "turn", {}, { device_value_kind::QUAT, "turn" }, &turn },
          { SAME_TURN, "same_turn", kQuat, { device_value_kind::QUAT, "turn" }, &same_turn },
          { SEE, "see", kVec3, kNothing, &see },
          { OBJECT, "object", kNumber, { device_value_kind::OBJECT, "object" }, &object },
          { OBJECT_ID, "object_id", kObject, { device_value_kind::INTEGER, "id" }, &object_id },
          { ASSET, "asset", kNumber, { device_value_kind::ASSET, "asset" }, &asset },
          { LENGTH, "length", kText, { device_value_kind::INTEGER, "length" }, &length },
          { ECHO, "echo", kText, { device_value_kind::TEXT, "said" }, &echo },
          { COUNT, "count", kObjects, { device_value_kind::INTEGER, "count" }, &count },
          { NOTE, "note", kDecimal, kNothing, &note },
          { MARK, "mark", kNumber, kNothing, &mark },
        };
        return kFunctions;
      }

     private:
      static void half(command_device&, device_call& call) { call.give_decimal(call.decimal(0) / 2.0); }
      static void flip(command_device&, device_call& call) { call.give_boolean(!call.boolean(0)); }
      static void object(command_device&, device_call& call) { call.give_object(static_cast<natural_t>(call.integer(0))); }
      static void object_id(command_device&, device_call& call) { call.give_integer(static_cast<int64_t>(call.id(0))); }
      static void asset(command_device&, device_call& call) { call.give_asset(static_cast<natural_t>(call.integer(0))); }
      static void length(command_device&, device_call& call) { call.give_integer(static_cast<int64_t>(call.text(0).size())); }
      static void echo(command_device&, device_call& call) { call.give_text(std::string{ call.text(0) }); }
      static void count(command_device&, device_call& call) { call.give_integer(0); }
      static void note(command_device&, device_call& call) { record().noted.push_back(call.decimal(0)); }
      static void mark(command_device&, device_call& call) { record().marked = call.integer(0); }

      template <device_value_kind Kind>
      static void twice(command_device&, device_call& call) {
        call.result = { .kind = Kind };
        for (size_t i = 0; i < 4; ++i) {
          call.result.components[i] = call.arguments[0].components[i] * 2.f;
        }
      }

      static void sum(command_device&, device_call& call) {
        const auto& parts = call.arguments[0].components;
        call.give_decimal(static_cast<double>(parts[0]) + parts[1] + parts[2]);
      }

      static void axis(command_device&, device_call& call) {
        call.result = { .kind = device_value_kind::VEC3 };
        call.result.components[static_cast<size_t>(call.integer(0)) % 3] = 1.f;
      }

      static void mix(command_device&, device_call& call) {
        call.result = { .kind = device_value_kind::VEC3 };
        const float by = static_cast<float>(call.decimal(1));
        for (size_t i = 0; i < 3; ++i) {
          const float from = call.arguments[0].components[i];
          call.result.components[i] = from + (call.arguments[2].components[i] - from) * by;
        }
      }

      /// numbers a float holds whole, so they come back as they went
      static void turn(command_device&, device_call& call) {
        call.result = { .kind = device_value_kind::QUAT };
        call.result.components[0] = 0.5f;
        call.result.components[1] = -0.5f;
        call.result.components[2] = 0.25f;
        call.result.components[3] = 1.f;
      }

      static void same_turn(command_device& device, device_call& call) {
        see(device, call);
        call.result = call.arguments[0];
      }

      static void see(command_device&, device_call& call) {
        const auto& parts = call.arguments[0].components;
        record().seen.push_back({ parts[0], parts[1], parts[2], parts[3] });
      }
    };

    class telling_sink : public diagnostic_sink {
     public:
      explicit telling_sink(std::string& said) : said(said) {}

      void handle(diagnostic& diag) override {
        said += diag.final_message + "\n";
      }

     private:
      std::string& said;
    };

    struct program_end {
      uint64_t rf = 0;
      uint64_t flag = 0;
    };

  }  // namespace

  class command_kinds_tests : public other_test {
   protected:
    void SetUp() override {
      other_test::SetUp();
      record() = {};
      said.clear();
    }

    static void fill(command_bus& bus) {
      register_builtin_command_devices(bus);
      bus.register_device(make_scope<probe_device>());
    }

    /// the OASM for text as the only file of a build; empty when it has errors
    std::string lower(const std::string_view text, const command_lowering_options options = {}) {
      command_bus bus;
      fill(bus);
      diagnostic_engine diag;
      telling_sink sink{ said };
      const scoped_diagnostic_sink sink_scope(&diag, "telling-sink", &sink);
      const opt<command_file> file = ocmd_toolchain{}.parse_command_source("test.ocmd", text, &diag);
      if (!file.has_value()) {
        return {};
      }
      return command_lowering{ bus, "test.ocmd", {}, options }.lower(*file, &diag).oasm;
    }

    /// the files of one build, the first its entry, linked. what went wrong is in said
    obin_build_result build(const std::span<const std::pair<std::string_view, std::string_view>> files) {
      command_bus bus;
      fill(bus);
      diagnostic_engine diag;
      telling_sink sink{ said };
      const scoped_diagnostic_sink sink_scope(&diag, "telling-sink", &sink);
      ocmd_toolchain toolchain;

      ostd::vector<command_unit> units;
      for (const auto& [name, text] : files) {
        opt<command_file> file = toolchain.parse_command_source(name, text, &diag);
        if (!file.has_value()) {
          return {};
        }
        units.push_back({ .name = std::string{ name }, .file = std::move(*file) });
      }
      const ostd::vector<oasm_source> sources = toolchain.lower_command_units(bus, units, &diag);
      if (sources.empty()) {
        return {};
      }
      return toolchain.build_obin(bus, sources, &diag);
    }

    static opt<program_end> run_bytes(const std::span<const uint8_t> bytes) {
      other_command_device device;
      vm::initialize_device(&device);
      fill(*device.bus);
      vm::load_program_from_bytes(&device, bytes);
      for (size_t step = 0; step < 8192 && !vm::has_flag(&device, other_command_device::STOPPED); ++step) {
        vm::step(&device);
      }
      const bool stopped = vm::has_flag(&device, other_command_device::STOPPED);
      const program_end end = { .rf = device.read_register_as_u64(vm_register_idx::VM_RF), .flag = device.read_flag_register() };
      vm::shutdown_device(&device);
      return stopped ? opt<program_end>{ end } : std::nullopt;
    }

    /// builds text with kPrelude in front, runs it, and gives back the last value handed to
    ///  out or outf
    opt<uint64_t> run(const std::string_view text) {
      const std::string whole = std::format("{}{}", kPrelude, text);
      const std::pair<std::string_view, std::string_view> file = { "test.ocmd", whole };
      const obin_build_result built = build(std::span{ &file, 1 });
      if (!built.success) {
        ADD_FAILURE() << "did not build:\n"
                      << text << "\n"
                      << said;
        return std::nullopt;
      }
      const opt<program_end> end = run_bytes(built.bytes);
      return end.has_value() ? opt<uint64_t>{ end->rf } : std::nullopt;
    }

    opt<int64_t> whole(const std::string_view text) {
      const opt<uint64_t> result = run(text);
      return result.has_value() ? opt<int64_t>{ static_cast<int64_t>(*result) } : std::nullopt;
    }

    opt<double> decimal(const std::string_view text) {
      const opt<uint64_t> result = run(text);
      return result.has_value() ? opt<double>{ std::bit_cast<double>(*result) } : std::nullopt;
    }

    /// the text does not build, and what it is told has the part
    ::testing::AssertionResult refused(const std::string_view text, const std::string_view part) {
      said.clear();
      const std::string whole = std::format("{}{}", kPrelude, text);
      const std::pair<std::string_view, std::string_view> file = { "test.ocmd", whole };
      if (build(std::span{ &file, 1 }).success) {
        return ::testing::AssertionFailure() << "built, and should not have:\n"
                                             << text;
      }
      if (said.find(part) == std::string::npos) {
        return ::testing::AssertionFailure() << "was not told \"" << part << "\" for:\n"
                                             << text << "\nit was told:\n"
                                             << said;
      }
      return ::testing::AssertionSuccess();
    }

    /// what the builds of a test said went wrong
    std::string said;
  };

  TEST_F(command_kinds_tests, a_whole_number_below_zero_is_less_than_zero) {
    EXPECT_EQ(whole("out(-1 < 0)\n"), 1);
    EXPECT_EQ(whole("out(0 - 5 > 3)\n"), 0);
    EXPECT_EQ(whole("let n = 0 - 4\nout(n <= -4)\n"), 1);
    EXPECT_EQ(whole("let n = 0 - 4\nout(n >= -3)\n"), 0);
    EXPECT_EQ(whole("let n = 0 - 4\nout(n >= -4 && n < 0)\n"), 1);
  }

  TEST_F(command_kinds_tests, a_division_of_whole_numbers_keeps_its_sign) {
    EXPECT_EQ(whole("out(-7 / 2)\n"), -3);
    EXPECT_EQ(whole("out(7 / -2)\n"), -3);
    EXPECT_EQ(whole("out(-7 % 2)\n"), -1);
    EXPECT_EQ(whole("out(7 / 2)\n"), 3);
    EXPECT_EQ(whole("let n = 9\nout(-n)\n"), -9);
    EXPECT_EQ(whole("out(-3 * -3 - 10)\n"), -1);
  }

  TEST_F(command_kinds_tests, a_number_below_zero_is_written_out_whole) {
    EXPECT_EQ(whole("out(-1)\n"), -1);
    EXPECT_EQ(whole("out(-70000)\n"), -70000);
    /// one more below zero than above it fits
    EXPECT_EQ(whole("out(-9223372036854775808)\n"), std::numeric_limits<int64_t>::min());
    EXPECT_TRUE(refused("out(9223372036854775808)\n", "is too large"));
  }

  TEST_F(command_kinds_tests, float_arithmetic) {
    EXPECT_EQ(decimal("outf(1.5 + 2.25)\n"), 3.75);
    EXPECT_EQ(decimal("outf(10.0 / 4.0)\n"), 2.5);
    EXPECT_EQ(decimal("outf(2.0 * 3.5 - 1.0)\n"), 6.0);
    EXPECT_EQ(decimal("outf(-0.5)\n"), -0.5);
    EXPECT_EQ(decimal("let x = 1.5\noutf(-x)\n"), -1.5);
    EXPECT_EQ(decimal("let x = 1.5\nlet y = x * 2.0\noutf(y - x)\n"), 1.5);
    /// a division by zero is no error for floats: it has no end
    const opt<double> endless = decimal("let zero = 0.0\noutf(1.0 / zero)\n");
    ASSERT_TRUE(endless.has_value());
    EXPECT_TRUE(std::isinf(*endless));
  }

  TEST_F(command_kinds_tests, a_whole_number_beside_a_float_is_made_a_float) {
    EXPECT_EQ(decimal("outf(1 + 0.5)\n"), 1.5);
    EXPECT_EQ(decimal("outf(0.5 * 4)\n"), 2.0);
    EXPECT_EQ(decimal("let n = 3\noutf(n / 2.0)\n"), 1.5);
    EXPECT_EQ(decimal("let n = -3\nlet x = 0.5\noutf(x - n)\n"), 3.5);
    /// two whole numbers stay whole, whatever they are given to after
    EXPECT_EQ(decimal("outf(7 / 2)\n"), 3.0);

    /// one that is written out is written as a float, and nothing is run to make it one
    const std::string oasm = lower("let x = 1.5\nlet y = x + 2\n");
    ASSERT_FALSE(oasm.empty()) << said;
    EXPECT_FALSE(oasm.contains("itof"));
    EXPECT_TRUE(oasm.contains(std::format(" : = {}\n", std::bit_cast<uint64_t>(2.0))));
    EXPECT_TRUE(oasm.contains("fadd r8, r9"));
  }

  TEST_F(command_kinds_tests, floats_are_compared_as_floats) {
    EXPECT_EQ(whole("out(1.5 < 2)\n"), 1);
    EXPECT_EQ(whole("out(-1.5 < -2.5)\n"), 0);
    EXPECT_EQ(whole("out(2.5 <= 2.5)\n"), 1);
    EXPECT_EQ(whole("out(2.5 >= 2.75)\n"), 0);
    EXPECT_EQ(whole("out(2.75 > 2.5)\n"), 1);
    EXPECT_EQ(whole("out(1.0 == 1)\n"), 1);
    EXPECT_EQ(whole("out(1.0 != 2.0)\n"), 1);
    /// as every float does
    EXPECT_EQ(whole("out(0.1 + 0.2 == 0.3)\n"), 0);
  }

  TEST_F(command_kinds_tests, what_is_no_number_is_not_less_not_more_and_not_the_same) {
    constexpr std::string_view kNone = "let zero = 0.0\nlet none = zero / zero\n";
    EXPECT_EQ(whole(std::format("{}out(none <= 1.0)\n", kNone)), 0);
    EXPECT_EQ(whole(std::format("{}out(none >= 1.0)\n", kNone)), 0);
    EXPECT_EQ(whole(std::format("{}out(none < 1.0)\n", kNone)), 0);
    EXPECT_EQ(whole(std::format("{}out(none == none)\n", kNone)), 0);
    EXPECT_EQ(whole(std::format("{}out(none != none)\n", kNone)), 1);
  }

  TEST_F(command_kinds_tests, a_float_is_made_whole_only_by_asking) {
    EXPECT_EQ(whole("out(int(2.9))\n"), 2);
    EXPECT_EQ(whole("out(int(-2.9))\n"), -2);
    EXPECT_EQ(whole("out(round(2.5))\n"), 3);
    EXPECT_EQ(whole("out(round(-2.5))\n"), -3);
    EXPECT_EQ(whole("out(round(2.4))\n"), 2);
    /// of a whole number they are the number
    EXPECT_EQ(whole("out(int(7) + round(-7))\n"), 0);
    /// as a command's words too
    EXPECT_EQ(whole("let x = 9.75\nlet n = int x\nout(n)\n"), 9);
    EXPECT_EQ(decimal("outf(float(3) / float(2))\n"), 1.5);
    EXPECT_EQ(decimal("let n = 3\noutf(float(n) / 2)\n"), 1.5);

    EXPECT_TRUE(refused("out(1.5)\n", "'out' takes a whole number as argument 1, and was given a float; 'int(x)' drops what is after the point and 'round(x)' takes the nearest whole number"));
    EXPECT_TRUE(refused("let n = 1\nn = 2.5\n", "'n' is a whole number, and was given a float"));
    EXPECT_TRUE(refused("out(int(\"a\"))\n", "'int' takes a number, and was given a text"));
    EXPECT_TRUE(refused("out(round(1.5, 2))\n", "'round' takes one number and was given 2 argument(s)"));
  }

  TEST_F(command_kinds_tests, a_function_of_the_build_called_round_is_that_function) {
    EXPECT_EQ(whole("fn round(x) { return 42 }\nout(round(1))\n"), 42);
  }

  TEST_F(command_kinds_tests, a_let_takes_the_kind_of_its_value_and_keeps_it) {
    EXPECT_EQ(decimal("let x = 1.5\nx = 2\noutf(x)\n"), 2.0);
    EXPECT_EQ(decimal("fn float f() {\n  let x = 0.5\n  x = x + 1\n  return x\n}\noutf(f())\n"), 1.5);
    /// yes and no are 1 and 0, and a variable made with one holds nothing else
    EXPECT_EQ(whole("let ok = false\nok = 5\nout(ok)\n"), 1);
    EXPECT_EQ(whole("let ok = true\nout(ok + 1)\n"), 2);
  }

  TEST_F(command_kinds_tests, a_value_written_out_outside_every_block_runs_nothing) {
    const std::string oasm = lower("let n = -5\nlet half = 0.5\nlet up = [0.0, 1.0, 0.0]\nlet low = -2.5\n");
    ASSERT_FALSE(oasm.empty()) << said;
    EXPECT_TRUE(oasm.contains(std::format("  .v_n : uint64 = {}\n", static_cast<uint64_t>(int64_t{ -5 }))));
    EXPECT_TRUE(oasm.contains(std::format("  .v_half : = {}\n", std::bit_cast<uint64_t>(0.5))));
    EXPECT_TRUE(oasm.contains(std::format("  .p0_v_up : = 0\n  .p1_v_up : = {}\n  .p2_v_up : = 0\n", std::bit_cast<uint64_t>(1.0))));
    EXPECT_TRUE(oasm.contains(std::format("  .v_low : uint64 = {}\n", std::bit_cast<uint64_t>(-2.5))));
    EXPECT_TRUE(oasm.contains("$m_test:\n  stopdev\nend"));

    /// so a file that is not the entry has them, and is not told its statements are dropped
    EXPECT_FALSE(lower("let n = -5\nlet half = 0.5\nlet up = [0.0, 1.0, 0.0]\n", { .entry_unit = false, .strict = true }).empty()) << said;
    EXPECT_EQ(decimal("let low = -2.5\nlet up = [0.0, 1.0, 0.0]\nfn float f() { return low + up.y }\noutf(f())\n"), -1.5);
  }

  TEST_F(command_kinds_tests, a_kind_is_written_before_a_parameter_and_before_a_functions_name) {
    EXPECT_EQ(decimal("fn float half(float x) { return x / 2 }\noutf(half(3))\n"), 1.5);
    EXPECT_EQ(decimal("fn float half(float x) { return x / 2 }\nlet n = 5\noutf(half(n))\n"), 2.5);
    EXPECT_EQ(whole("fn int twice(int n) { return n * 2 }\nout(twice(-4))\n"), -8);
    EXPECT_EQ(whole("fn bool truth(bool b) { return b }\nout(truth(5))\n"), 1);
    EXPECT_EQ(whole("fn object same(object door) { return door }\nout(probe.object_id(same(probe.object(6))))\n"), 6);
    EXPECT_EQ(whole("fn asset same(asset a) { return a }\nout(same(probe.asset(9)) == 9)\n"), 1);
    EXPECT_EQ(whole("fn int size(text t) { return probe.length(t) }\nout(size(\"four\"))\n"), 4);
    /// what the plan writes
    EXPECT_EQ(decimal("fn float speed_of(object door) { return 2.5 }\nfn spin(object door, float speed) { probe note speed }\n"
                      "let door = probe object 3\nspin door speed_of(door)\noutf(speed_of(door))\n"),
              2.5);
    ASSERT_EQ(record().noted.size(), 1);
    EXPECT_EQ(record().noted[0], 2.5);
  }

  TEST_F(command_kinds_tests, a_parameter_that_says_nothing_is_a_whole_number_and_carries_what_it_carried) {
    EXPECT_EQ(whole("fn pass(x) { return x }\nlet door = pass(probe.object(5))\nout(probe.object_id(door))\n"), 5);
    EXPECT_EQ(whole("fn pass(x) { return x }\nout(probe.length(pass(\"four\")))\n"), 4);
    EXPECT_EQ(whole("fn pass(x) { return x }\nout(pass(true) + pass(null))\n"), 1);
  }

  TEST_F(command_kinds_tests, a_function_of_another_file_is_called_by_its_kinds) {
    const std::pair<std::string_view, std::string_view> files[] = {
      { "main.ocmd", "fn float outf(float value) { return value }\nlet v = scaled([1.0, 2.0, 3.0], 3)\noutf(half(v.z))\n" },
      { "lib.ocmd", "fn float half(float x) { return x / 2 }\nfn vec3 scaled(vec3 v, float by) { return v * by }\n" },
    };
    const obin_build_result built = build(files);
    ASSERT_TRUE(built.success) << said;
    const opt<program_end> end = run_bytes(built.bytes);
    ASSERT_TRUE(end.has_value());
    EXPECT_EQ(std::bit_cast<double>(end->rf), 4.5);

    const std::pair<std::string_view, std::string_view> wrong[] = {
      { "main.ocmd", "half([1.0, 2.0])\n" },
      { "lib.ocmd", "fn float half(float x) { return x / 2 }\n" },
    };
    said.clear();
    EXPECT_FALSE(build(wrong).success);
    EXPECT_TRUE(said.contains("'half' takes a float as argument 1, and was given a vec2")) << said;
  }

  TEST_F(command_kinds_tests, a_kind_that_is_no_kind_is_told_with_the_kinds_there_are) {
    EXPECT_TRUE(refused("fn number f() { return 1 }\n", "'number' is not a kind, so it cannot be the kind of what 'f' gives back. the kinds are: int, float, bool, text, asset, object, vec2, vec3, vec4, quat"));
    EXPECT_TRUE(refused("fn f(number x) { return 1 }\n", "'number' is not a kind, so it cannot be the kind of 'x', a parameter of 'f'. the kinds are: int"));
    /// as it was once written
    EXPECT_TRUE(refused("fn f() -> float { return 1.5 }\n", "the kind of what a function gives back is written before its name: 'fn float f(...)'"));
  }

  TEST_F(command_kinds_tests, a_function_gives_back_the_kind_it_says) {
    EXPECT_TRUE(refused("fn f() { return 1.5 }\n", "'f' gives back a whole number, as no kind is written before its name ('fn float f(...)'), and was given a float"));
    EXPECT_TRUE(refused("fn int f() { return 1.5 }\n", "'f' gives back a whole number, and was given a float"));
    EXPECT_TRUE(refused("fn float f() { return \"a\" }\n", "'f' gives back a float, and was given a text"));
    EXPECT_TRUE(refused("fn vec3 f() { return [1.0, 2.0] }\n", "'f' gives back a vec3, and was given a vec2"));
    EXPECT_TRUE(refused("fn vec3 f() { return }\n", "'f' gives back a vec3, so 'return' needs a value"));
    EXPECT_TRUE(refused("on pre_load { return 1.5 }\n", "a handler gives back a whole number, and was given a float"));
    /// a whole number is made a float where a float is given back
    EXPECT_EQ(decimal("fn float f() { return 2 }\noutf(f())\n"), 2.0);
  }

  TEST_F(command_kinds_tests, an_argument_is_the_kind_its_parameter_says) {
    EXPECT_TRUE(refused("fn f(float x) { return 1 }\nf(true)\n", "'f' takes a float as argument 1, and was given a bool"));
    EXPECT_TRUE(refused("fn f(int a, object door) { return 1 }\nf(1, \"door\")\n", "'f' takes an object as argument 2, and was given a text"));
    EXPECT_TRUE(refused("fn f(text t) { return 1 }\nf(1.5)\n", "'f' takes a text as argument 1, and was given a float"));
    EXPECT_TRUE(refused("fn f(n) { return n }\nf([1.0, 2.0, 3.0])\n", "'f' takes a whole number as argument 1, and was given a vec3"));
    EXPECT_TRUE(refused("fn f(vec3 v) { return 1 }\nf(1.5)\n", "'f' takes a vec3 as argument 1, and was given a float"));
    EXPECT_TRUE(refused("fn f(vec3 v) { return 1 }\nf([1.0, 2.0])\n", "'f' takes a vec3 as argument 1, and was given a vec2"));
    EXPECT_TRUE(refused("fn f(quat q) { return 1 }\nf([1.0, 2.0, 3.0, 4.0])\n", "'f' takes a quat as argument 1, and was given a vec4"));
  }

  TEST_F(command_kinds_tests, a_row_is_given_and_gives_the_kinds_it_says) {
    EXPECT_EQ(decimal("outf(probe.half(3))\n"), 1.5);
    EXPECT_EQ(decimal("let n = 3\noutf(probe.half(n))\n"), 1.5);
    EXPECT_EQ(decimal("let x = probe half 0.5\noutf(x + 1)\n"), 1.25);
    EXPECT_EQ(whole("out(probe.flip(5))\n"), 0);
    EXPECT_EQ(whole("out(probe.flip(0))\n"), 1);
    EXPECT_EQ(whole("let lit = probe flip false\nout(lit && true)\n"), 1);

    EXPECT_TRUE(refused("out(probe.half(3.0))\n", "'out' takes a whole number as argument 1, and was given a float"));
    EXPECT_TRUE(refused("probe mark 1.5\n", "'probe.mark' takes a whole number as its value, and was given a float"));
    EXPECT_TRUE(refused("probe note \"a\"\n", "'probe.note' takes a float as its value, and was given a text"));
    EXPECT_TRUE(refused("probe flip 0.5\n", "'probe.flip' takes a bool as its flag, and was given a float"));
    EXPECT_TRUE(refused("probe object_id \"door\"\n", "'probe.object_id' takes an object as its object, and was given a text"));
    EXPECT_TRUE(refused("probe length 1.5\n", "'probe.length' takes a text as its text, and was given a float"));
    EXPECT_TRUE(refused("probe see [1.0, 2.0]\n", "'probe.see' takes a vec3 as its value, and was given a vec2"));
    EXPECT_TRUE(refused("probe see 1\n", "'probe.see' takes a vec3 as its value, and was given a whole number"));
    EXPECT_TRUE(refused("let n = probe mark 1\n", "'probe.mark' does not give back a value"));
    /// a text a row gives back holds until the program is next entered
    EXPECT_TRUE(refused("let t = probe echo \"a\"\n", "'t' is outside every block, and this text is made while the program runs"));
    EXPECT_EQ(whole("fn held() {\n  let t = probe echo \"abc\"\n  return probe.length(t)\n}\nout(held())\n"), 3);
    EXPECT_TRUE(refused("probe count 1\n", "'probe.count' takes a list of objects as its objects, which a program cannot make yet"));
  }

  TEST_F(command_kinds_tests, a_float_is_made_32_bits_where_a_row_takes_a_vector) {
    ASSERT_TRUE(run("probe see [0.1, 0.2, 0.3]\nprobe note 0.1\n").has_value());
    ASSERT_EQ(record().seen.size(), 1);
    EXPECT_EQ(record().seen[0][0], 0.1f);
    EXPECT_EQ(record().seen[0][1], 0.2f);
    EXPECT_EQ(record().seen[0][2], 0.3f);
    /// and is all 64 where it takes a number
    ASSERT_EQ(record().noted.size(), 1);
    EXPECT_EQ(record().noted[0], 0.1);
  }

  TEST_F(command_kinds_tests, an_object_and_an_asset_are_not_numbers) {
    constexpr std::string_view kDoor = "let door = probe object 5\nlet model = probe asset 9\n";
    EXPECT_EQ(whole(std::format("{}out(door == 5)\n", kDoor)), 1);
    EXPECT_EQ(whole(std::format("{}out(door != probe.object(5))\n", kDoor)), 0);
    EXPECT_EQ(whole(std::format("{}out(model == null)\n", kDoor)), 0);
    EXPECT_EQ(whole(std::format("{}if (door && !probe.object(0)) {{\n  out(7)\n}}\n", kDoor)), 7);
    /// handed on
    EXPECT_EQ(whole(std::format("{}let other = door\nout(probe.object_id(other))\n", kDoor)), 5);

    EXPECT_TRUE(refused(std::format("{}out(door + 1)\n", kDoor),
                        "'+' works on numbers and vectors, and was given an object and a whole number. an object, an asset and a text can be compared with '==' and '!=', handed on, and nothing else"));
    EXPECT_TRUE(refused(std::format("{}out(door < 3)\n", kDoor), "'<' works on numbers, and was given an object and a whole number"));
    EXPECT_TRUE(refused(std::format("{}out(model % 2)\n", kDoor), "'%' works on numbers, and was given an asset and a whole number"));
    EXPECT_TRUE(refused(std::format("{}out(-door)\n", kDoor), "'-' works on numbers and vectors, and was given an object"));
    EXPECT_TRUE(refused(std::format("{}out(door == model)\n", kDoor), "'==' compares two values of one kind, and was given an object and an asset"));
    EXPECT_TRUE(refused(std::format("{}out(door != \"door\")\n", kDoor), "'!=' compares two values of one kind, and was given an object and a text"));
    EXPECT_TRUE(refused(std::format("{}out(door == 1.5)\n", kDoor), "'==' compares two values of one kind, and was given an object and a float"));
    EXPECT_TRUE(refused(std::format("{}probe note door\n", kDoor), "'probe.note' takes a float as its value, and was given an object"));
    EXPECT_TRUE(refused("out(\"a\" - 1)\n", "'-' works on numbers and vectors, and was given a text and a whole number"));
  }

  TEST_F(command_kinds_tests, a_float_is_not_yes_or_no) {
    EXPECT_TRUE(refused("if (1.5) {\n  out(1)\n}\n", "a condition takes a yes or no, and was given a float; compare it with a number: 'x != 0.0'"));
    EXPECT_TRUE(refused("let x = 0.5\nwhile (x) {\n  out(1)\n}\n", "a condition takes a yes or no, and was given a float"));
    EXPECT_TRUE(refused("out(!1.5)\n", "'!' takes a yes or no, and was given a float"));
    EXPECT_TRUE(refused("out(true && 0.5)\n", "'&&' takes a yes or no, and was given a float"));
    EXPECT_TRUE(refused("out(0.5 || true)\n", "'||' takes a yes or no, and was given a float"));
    EXPECT_TRUE(refused("out(7 % 2.0)\n", "'%' works on whole numbers, and was given a whole number and a float"));
    EXPECT_EQ(whole("let x = 0.5\nif (x != 0.0) {\n  out(3)\n}\n"), 3);
  }

  TEST_F(command_kinds_tests, a_vector_is_its_numbers_and_each_is_read_by_its_letter) {
    EXPECT_EQ(decimal("let v = [1.0, 2.0, 3.0]\noutf(v.x + v.y * v.z)\n"), 7.0);
    EXPECT_EQ(decimal("let v = [1.5, 2.5]\noutf(v.y - v.x)\n"), 1.0);
    EXPECT_EQ(decimal("let v = [1.0, 2.0, 3.0, 4.0]\noutf(v.w)\n"), 4.0);
    /// of any floats: whole numbers are made floats, and a number can be worked out
    EXPECT_EQ(decimal("let n = 3\nlet v = [n, n * 0.5, probe.half(9)]\noutf(v.x + v.y + v.z)\n"), 9.0);
    EXPECT_EQ(decimal("let v = [1, -2]\nlet y = v.y\noutf(y)\n"), -2.0);
    EXPECT_EQ(decimal("fn float third() {\n  let v = [1.0, 2.0, 3.0]\n  return v.z\n}\noutf(third())\n"), 3.0);

    EXPECT_TRUE(refused("let v = [1.0]\n", "a vector has two, three or four numbers, and this has 1"));
    EXPECT_TRUE(refused("let v = [1.0, 2.0, 3.0, 4.0, 5.0]\n", "a vector has two, three or four numbers, and this has 5"));
    EXPECT_TRUE(refused("let n = 1\nlet v = [n, \"a\"]\n", "a vector is made of numbers, and was given a text"));
    EXPECT_TRUE(refused("let v = [1.0, 2.0, 3.0]\noutf(v.w + 1.0)\n", "'v' is a vec3, which has x, y and z; it has no 'w'"));
    EXPECT_TRUE(refused("let v = [1.0, 2.0]\noutf(v.z + 1.0)\n", "'v' is a vec2, which has x and y; it has no 'z'"));
    EXPECT_TRUE(refused("let v = [1.0, 2.0]\noutf(v.length + 1.0)\n", "it has no 'length'"));
  }

  TEST_F(command_kinds_tests, vectors_are_added_taken_away_and_made_longer_or_shorter) {
    constexpr std::string_view kTwo = "let a = [1.0, 2.0, 3.0]\nlet b = [0.5, 0.25, -1.0]\n";
    EXPECT_EQ(decimal(std::format("{}let c = a + b\noutf(c.x * 100 + c.y * 10 + c.z)\n", kTwo)), 174.5);
    EXPECT_EQ(decimal(std::format("{}let c = a - b\noutf(c.x * 100 + c.y * 10 + c.z)\n", kTwo)), 71.5);
    EXPECT_EQ(decimal(std::format("{}let c = a * 2\noutf(c.x * 100 + c.y * 10 + c.z)\n", kTwo)), 246.0);
    EXPECT_EQ(decimal(std::format("{}let c = 0.5 * a\noutf(c.x * 100 + c.y * 10 + c.z)\n", kTwo)), 61.5);
    EXPECT_EQ(decimal(std::format("{}let c = a / 2\noutf(c.x * 100 + c.y * 10 + c.z)\n", kTwo)), 61.5);
    EXPECT_EQ(decimal(std::format("{}let c = -a\noutf(c.x * 100 + c.y * 10 + c.z)\n", kTwo)), -123.0);
    EXPECT_EQ(decimal(std::format("{}let c = (a + b) * 2 - a\noutf(c.x * 100 + c.y * 10 + c.z)\n", kTwo)), 226.0);
    EXPECT_EQ(decimal("let v = [1.0, 2.0] + [0.5, 0.5]\noutf(v.x + v.y)\n"), 4.0);
    EXPECT_EQ(decimal("let v = [1.0, 2.0, 3.0, 4.0] * 2\noutf(v.w)\n"), 8.0);

    EXPECT_TRUE(refused(std::format("{}let c = a + 1.0\n", kTwo), "'+' takes two vectors of one size, or two numbers, and was given a vec3 and a float"));
    EXPECT_TRUE(refused(std::format("{}let c = a - [1.0, 2.0]\n", kTwo), "'-' takes two vectors of one size, or two numbers, and was given a vec3 and a vec2"));
    EXPECT_TRUE(refused(std::format("{}let c = a * b\n", kTwo), "'*' makes a vector longer or shorter by a number: 'v * 2.0', and was given a vec3 and a vec3"));
    EXPECT_TRUE(refused(std::format("{}let c = 2.0 / a\n", kTwo), "'/' makes a vector longer or shorter by a number: 'v / 2.0', and was given a float and a vec3"));
    EXPECT_TRUE(refused(std::format("{}let c = a * \"a\"\n", kTwo), "'*' makes a vector longer or shorter by a number: 'v * 2.0', and was given a vec3 and a text"));
    EXPECT_TRUE(refused(std::format("{}out(a == b)\n", kTwo),
                        "'==' does not work on vectors, and was given a vec3 and a vec3. they are added, taken away, and made longer or shorter by a number; compare their numbers one by one: 'a.x == b.x'"));
    EXPECT_TRUE(refused(std::format("{}out(a < b)\n", kTwo), "'<' does not work on vectors"));
    EXPECT_TRUE(refused(std::format("{}let c = a % 2\n", kTwo), "'%' does not work on vectors"));
    EXPECT_TRUE(refused(std::format("{}if (a) {{\n  out(1)\n}}\n", kTwo), "a condition takes a yes or no, and was given a vec3"));
    EXPECT_TRUE(refused(std::format("{}out(!a)\n", kTwo), "'!' takes a yes or no, and was given a vec3"));
    EXPECT_TRUE(refused(std::format("{}out(int(a))\n", kTwo), "'int' takes a number, and was given a vec3"));
  }

  TEST_F(command_kinds_tests, a_vector_is_kept_and_a_copy_of_it_is_its_own) {
    EXPECT_EQ(decimal("let a = [1.0, 2.0, 3.0]\nlet b = a\nb = b * 10\noutf(a.x + b.x)\n"), 11.0);
    EXPECT_EQ(decimal("let a = [1.0, 2.0, 3.0]\na = a + a\na = a + a\noutf(a.z)\n"), 12.0);
    EXPECT_EQ(decimal("fn float f() {\n  let a = [1.0, 2.0]\n  let b = a\n  a = a * 3\n  return a.y + b.y\n}\noutf(f())\n"), 8.0);
    /// in a loop the fields are written again each time round
    EXPECT_EQ(decimal("let sum = [0.0, 0.0]\nlet n = 0\nwhile (n < 4) {\n  let step = [n, 1]\n  sum = sum + step\n  n = n + 1\n}\noutf(sum.x * 10 + sum.y)\n"), 64.0);
    EXPECT_TRUE(refused("let a = [1.0, 2.0, 3.0]\na = [1.0, 2.0]\n", "'a' is a vec3, and was given a vec2"));
    EXPECT_TRUE(refused("let a = [1.0, 2.0, 3.0]\na = 1.5\n", "'a' is a vec3, and was given a float"));
    EXPECT_TRUE(refused("let n = 1.5\nn = [1.0, 2.0]\n", "'n' is a float, and was given a vec2"));
  }

  TEST_F(command_kinds_tests, a_vector_is_handed_to_a_function_and_got_back) {
    constexpr std::string_view kScaled = "fn vec3 scaled(vec3 v, float by) { return v * by }\n";
    EXPECT_EQ(decimal(std::format("{}let w = scaled([1.0, 2.0, 3.0], 2)\noutf(w.x * 100 + w.y * 10 + w.z)\n", kScaled)), 246.0);
    EXPECT_EQ(decimal(std::format("{}let v = [1.0, 2.0, 3.0]\nlet w = scaled(scaled(v, 2), 0.25) + v\noutf(w.z)\n", kScaled)), 4.5);
    EXPECT_EQ(decimal("fn vec2 flipped(vec2 v) { return [v.y, v.x] }\nlet w = flipped([1.0, 2.0])\noutf(w.x * 10 + w.y)\n"), 21.0);
    EXPECT_EQ(decimal("fn vec4 same(vec4 v) { return v }\nlet w = same([1.0, 2.0, 3.0, 4.0])\noutf(w.x + w.y + w.z + w.w)\n"), 10.0);
    /// what a function does to one it was handed stays the function's
    EXPECT_EQ(decimal("fn float first(vec3 v) {\n  v = v * 2\n  return v.x\n}\nlet v = [1.0, 2.0, 3.0]\noutf(first(v) + v.x)\n"), 3.0);
    /// between other arguments, and one worked out by a call of its own
    EXPECT_EQ(decimal("fn vec3 mixed(vec3 a, float t, vec3 b) { return a + (b - a) * t }\nfn vec3 twice(vec3 v) { return v * 2 }\nfn float half(float x) { return x / 2 }\n"
                      "let m = mixed([0.0, 0.0, 0.0], half(1), twice([1.0, 2.0, 3.0]))\noutf(m.x * 100 + m.y * 10 + m.z)\n"),
              123.0);
    /// a function that ends with no 'return' gives a vector of zeros
    EXPECT_EQ(decimal("fn vec3 none(float x) {\n  if (x > 0.0) {\n    return [x, x, x]\n  }\n}\nlet a = none(2)\nlet b = none(-1)\noutf(a.y + b.y)\n"), 2.0);
  }

  TEST_F(command_kinds_tests, a_vector_argument_is_as_it_was_when_its_turn_came) {
    EXPECT_EQ(decimal("let v = [1.0, 1.0, 1.0]\nfn float bump() {\n  v = v * 2\n  return 0.0\n}\nfn float first(vec3 a, float ignored) { return a.x }\n"
                      "let got = first(v, bump())\noutf(got * 10 + v.x)\n"),
              12.0);
  }

  TEST_F(command_kinds_tests, a_vector_is_handed_over_as_where_it_is_in_one_register) {
    const std::string oasm = lower("fn float first(vec3 v, float by) { return v.x * by }\nlet v = [1.0, 2.0, 3.0]\nfirst(v, 2)\n");
    ASSERT_FALSE(oasm.empty()) << said;
    EXPECT_TRUE(oasm.contains("  set r0, d_test.p0_v_v\n  set r1, [d_test.k_")) << oasm;
    EXPECT_TRUE(oasm.contains("  call f_first\n"));
    /// and the function takes its own copy, number by number
    EXPECT_TRUE(oasm.contains("  peek r0, re\n  write re, d_test.p0_l_"));
    EXPECT_TRUE(oasm.contains("  add r0, 8\n  peek r0, re\n  write re, d_test.p1_l_"));
  }

  TEST_F(command_kinds_tests, a_vector_is_handed_to_a_row_and_got_back) {
    EXPECT_EQ(decimal("let w = probe twice3 [1.0, 2.0, 3.0]\noutf(w.x * 100 + w.y * 10 + w.z)\n"), 246.0);
    EXPECT_EQ(decimal("let w = probe twice2 [1.5, 2.5]\noutf(w.x + w.y)\n"), 8.0);
    EXPECT_EQ(decimal("let w = probe twice4 [1.0, 2.0, 3.0, 4.0]\noutf(w.x + w.y + w.z + w.w)\n"), 20.0);
    EXPECT_EQ(decimal("let v = [1.0, 2.0, 3.0]\noutf(probe.sum(v + v))\n"), 12.0);
    EXPECT_EQ(decimal("let up = probe axis 1\noutf(up.x * 100 + up.y * 10 + up.z)\n"), 10.0);
    EXPECT_EQ(decimal("let w = probe.twice3(probe.twice3([1.0, 2.0, 3.0]))\noutf(w.z)\n"), 12.0);
    EXPECT_EQ(decimal("let m = probe.mix([0.0, 0.0, 0.0], probe.half(1), probe.twice3([1.0, 2.0, 3.0]))\noutf(m.x * 100 + m.y * 10 + m.z)\n"), 123.0);
    EXPECT_EQ(decimal("fn float f() {\n  let v = probe axis 2\n  v = v * 4\n  return probe.sum(v)\n}\noutf(f())\n"), 4.0);
  }

  TEST_F(command_kinds_tests, a_row_that_gives_a_vector_nothing_keeps_still_has_somewhere_to_put_it) {
    ASSERT_EQ(decimal("let before = 1.5\nprobe twice3 [1.0, 2.0, 3.0]\nprobe axis 0\nlet after = 2.5\noutf(before + after)\n"), 4.0);
    const std::string oasm = lower("probe axis 0\n");
    ASSERT_FALSE(oasm.empty()) << said;
    EXPECT_TRUE(oasm.contains("  set rf, d_test.p0_t_0\n  syscall probe.axis\n")) << oasm;
  }

  TEST_F(command_kinds_tests, a_quat_is_kept_and_handed_on_and_not_worked_with) {
    ASSERT_TRUE(run("let turn = probe turn\nlet kept = turn\nprobe same_turn kept\nfn quat same(quat q) { return q }\nlet back = same(probe.same_turn(turn))\nprobe same_turn back\n").has_value());
    ASSERT_EQ(record().seen.size(), 3);
    for (const std::array<float, 4>& seen : record().seen) {
      EXPECT_EQ(seen, (std::array<float, 4>{ 0.5f, -0.5f, 0.25f, 1.f }));
    }

    constexpr std::string_view kTurn = "let turn = probe turn\n";
    EXPECT_TRUE(refused(std::format("{}outf(turn.x + 1.0)\n", kTurn), "'turn' is a quat: it is kept and handed on, and its numbers are not read"));
    EXPECT_TRUE(refused(std::format("{}let twice = turn + turn\n", kTurn), "a quat is kept and handed on, and is not worked with; '+' was given a quat and a quat"));
    EXPECT_TRUE(refused(std::format("{}let more = turn * 2\n", kTurn), "a quat is kept and handed on, and is not worked with"));
    EXPECT_TRUE(refused(std::format("{}let back = -turn\n", kTurn), "'-' works on numbers and vectors, and was given a quat"));
    EXPECT_TRUE(refused(std::format("{}probe twice4 turn\n", kTurn), "'probe.twice4' takes a vec4 as its value, and was given a quat"));
    EXPECT_TRUE(refused(std::format("{}probe same_turn [0.0, 0.0, 0.0, 1.0]\n", kTurn), "'probe.same_turn' takes a quat as its value, and was given a vec4"));
  }

  TEST_F(command_kinds_tests, a_variable_outside_every_block_is_the_kind_of_what_is_above_it) {
    EXPECT_EQ(decimal("let x = 1.5\nlet y = x * 2\nlet v = [y, y]\nlet w = v + v\noutf(w.y)\n"), 6.0);
    EXPECT_EQ(decimal("fn float f() { return late + 1 }\nlet late = 0.5\noutf(f())\n"), 1.5);
    EXPECT_TRUE(refused("let a = b\nlet b = 1.5\n", "'a' was taken for a whole number by what is written above it, and was given a float"));
  }

  TEST_F(command_kinds_tests, a_row_told_of_a_vector_outside_the_programs_memory_sets_the_flag) {
    const auto run_oasm = [](const std::string_view code) -> opt<program_end> {
      command_bus bus;
      fill(bus);
      diagnostic_engine diag;
      const std::string text = std::format("/entry: m_raw\n\n#d_raw {{\n  .v_far : uint64 = 4294967295\n  .v_a : = 0\n  .v_b : = 0\n  .v_c : = 0\n}}\n\n$m_raw:\n{}  stopdev\nend\n", code);
      const oasm_source source = { .name = "raw.oasm", .text = text };
      const obin_build_result built = ocmd_toolchain{}.build_obin(bus, std::span{ &source, 1 }, &diag, { .debug_info = false });
      return built.success ? run_bytes(built.bytes) : std::nullopt;
    };

    /// the vector it is to read
    const opt<program_end> read = run_oasm("  set r0, [d_raw.v_far]\n  set rf, d_raw.v_a\n  syscall probe.twice3\n");
    ASSERT_TRUE(read.has_value());
    EXPECT_EQ(read->flag, VM_INVALID_MEMORY_ACCESS);
    /// where it is to write its answer
    const opt<program_end> written = run_oasm("  set r0, d_raw.v_a\n  set rf, [d_raw.v_far]\n  syscall probe.twice3\n");
    ASSERT_TRUE(written.has_value());
    EXPECT_EQ(written->flag, VM_INVALID_MEMORY_ACCESS);
    /// and both inside it is no error
    const opt<program_end> inside = run_oasm("  set r0, d_raw.v_a\n  set rf, d_raw.v_a\n  syscall probe.twice3\n");
    ASSERT_TRUE(inside.has_value());
    EXPECT_EQ(inside->flag, 0);
  }

}  // namespace other
