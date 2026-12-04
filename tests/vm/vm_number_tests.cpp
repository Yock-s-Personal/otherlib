/**
 * \file tests/vm/vm_number_tests.cpp
 *
 * the VM's table of numbers, one instruction at a time: each is assembled from its name and run
 **/
#include <array>
#include <bit>
#include <cmath>
#include <limits>

#include "vm/builtin_command_devices.hpp"
#include "vm/command_bus.hpp"
#include "vm/command_files/ocmd_toolchain.hpp"
#include "vm/diagnostics/diagnostic_engine.hpp"
#include "vm/opcode.hpp"
#include "vm/other_device.hpp"
#include "vm/vm.hpp"
#include "vm/vm_error.hpp"

#include "other_test.hpp"

namespace other {
  namespace {

    constexpr int64_t kLeast = std::numeric_limits<int64_t>::min();
    constexpr int64_t kMost = std::numeric_limits<int64_t>::max();
    /// r0 and r1 from the first two fields
    constexpr std::string_view kLoadTwo = "  set r0, [d_numbers.v_0]\n  set r1, [d_numbers.v_1]\n";

    uint64_t bits(const double value) {
      return std::bit_cast<uint64_t>(value);
    }

    uint64_t bits(const int64_t value) {
      return static_cast<uint64_t>(value);
    }

    /// the registers and the flag as a program left them
    struct outcome {
      std::array<uint64_t, 16> r = {};
      uint64_t flag = 0;

      double decimal(const size_t index) const { return std::bit_cast<double>(r[index]); }
      int64_t whole(const size_t index) const { return static_cast<int64_t>(r[index]); }
    };

  }  // namespace

  class vm_number_tests : public other_test {
   protected:
    /// a program of fields v_0, v_1, ... of 64 bits each and the code given, with the
    ///  instruction that stops it after. empty when it does not assemble
    static ostd::vector<uint8_t> build(const std::span<const uint64_t> fields, const std::string_view code) {
      std::string text = "/entry: m_numbers\n\n#d_numbers {\n";
      for (size_t i = 0; i < fields.size(); ++i) {
        text += std::format("  .v_{} : uint64 = {}\n", i, fields[i]);
      }
      text += std::format("}}\n\n$m_numbers:\n{}  stopdev\nend\n", code);

      command_bus bus;
      register_builtin_command_devices(bus);
      diagnostic_engine diag;
      const oasm_source source = { .name = "numbers.oasm", .text = text };
      obin_build_result built = ocmd_toolchain{}.build_obin(bus, std::span{ &source, 1 }, &diag, { .debug_info = false });
      return built.success ? std::move(built.bytes) : ostd::vector<uint8_t>{};
    }

    static opt<outcome> run(const std::initializer_list<uint64_t> fields, const std::string_view code) {
      const ostd::vector<uint8_t> bytes = build(std::span<const uint64_t>{ fields.begin(), fields.size() }, code);
      if (bytes.empty()) {
        return std::nullopt;
      }

      other_command_device device;
      vm::initialize_device(&device);
      vm::load_program_from_bytes(&device, bytes);
      for (size_t step = 0; step < 256 && !vm::has_flag(&device, other_command_device::STOPPED); ++step) {
        vm::step(&device);
      }
      const bool stopped = vm::has_flag(&device, other_command_device::STOPPED);
      outcome result;
      for (size_t i = 0; i < result.r.size(); ++i) {
        result.r[i] = device.read_register_as_u64(static_cast<uint8_t>(i));
      }
      result.flag = device.read_flag_register();
      vm::shutdown_device(&device);
      return stopped ? opt<outcome>{ result } : std::nullopt;
    }

    /// r0 and r1 given two values, then one instruction
    static opt<outcome> two(const uint64_t a, const uint64_t b, const std::string_view instruction) {
      return run({ a, b }, std::format("{}  {}\n", kLoadTwo, instruction));
    }
  };

  TEST_F(vm_number_tests, the_table_is_the_sixth_and_holds_fifteen) {
    EXPECT_EQ(OPCODE_CATEGORY_NUMBERS, 0x5);
    EXPECT_EQ(NUM_NUMBER_OPCODES, 15);
    /// the category in the top nibble, the instruction in the next, then three registers
    EXPECT_EQ(opcode_number(NUMBER_FADD, 1, 2), 0x50010200u);
    EXPECT_EQ(opcode_number(NUMBER_SCMPLT, 1, 2, 3), 0x5B010203u);
    EXPECT_EQ(opcode_number(NUMBER_PEEK, 0xF, 0xE), 0x5E0F0E00u);
  }

  TEST_F(vm_number_tests, fadd_adds_two_decimals) {
    const opt<outcome> ran = two(bits(1.5), bits(2.25), "fadd r0, r1");
    ASSERT_TRUE(ran.has_value());
    EXPECT_EQ(ran->decimal(0), 3.75);
    EXPECT_EQ(ran->decimal(1), 2.25);
    EXPECT_EQ(ran->flag, 0);
  }

  TEST_F(vm_number_tests, fsub_takes_one_decimal_from_another) {
    const opt<outcome> ran = two(bits(1.5), bits(2.25), "fsub r0, r1");
    ASSERT_TRUE(ran.has_value());
    EXPECT_EQ(ran->decimal(0), -0.75);
  }

  TEST_F(vm_number_tests, fmul_multiplies_two_decimals) {
    const opt<outcome> ran = two(bits(-1.5), bits(2.5), "fmul r0, r1");
    ASSERT_TRUE(ran.has_value());
    EXPECT_EQ(ran->decimal(0), -3.75);
  }

  TEST_F(vm_number_tests, fdiv_divides_and_a_zero_is_no_error) {
    const opt<outcome> ran = two(bits(7.0), bits(2.0), "fdiv r0, r1");
    ASSERT_TRUE(ran.has_value());
    EXPECT_EQ(ran->decimal(0), 3.5);

    /// what IEEE says: no end one way, and no number the other. the flag is left alone
    const opt<outcome> endless = two(bits(1.0), bits(0.0), "fdiv r0, r1");
    ASSERT_TRUE(endless.has_value());
    EXPECT_TRUE(std::isinf(endless->decimal(0)));
    EXPECT_EQ(endless->flag, 0);
    const opt<outcome> none = two(bits(0.0), bits(0.0), "fdiv r0, r1");
    ASSERT_TRUE(none.has_value());
    EXPECT_TRUE(std::isnan(none->decimal(0)));
    EXPECT_EQ(none->flag, 0);
  }

  TEST_F(vm_number_tests, fcmp_says_whether_two_decimals_are_the_same) {
    const opt<outcome> same = two(bits(0.5), bits(0.5), "fcmp r0, r1, r2");
    ASSERT_TRUE(same.has_value());
    EXPECT_EQ(same->r[2], 1);
    /// the two it read are as they were
    EXPECT_EQ(same->decimal(0), 0.5);

    const opt<outcome> other = two(bits(0.5), bits(0.25), "fcmp r0, r1, r2");
    ASSERT_TRUE(other.has_value());
    EXPECT_EQ(other->r[2], 0);

    /// zero and less-than-nothing are the same number in two sets of bits
    const opt<outcome> zeros = two(bits(0.0), bits(-0.0), "fcmp r0, r1, r2");
    ASSERT_TRUE(zeros.has_value());
    EXPECT_EQ(zeros->r[2], 1);

    /// what is no number is not the same as itself
    const double none = std::numeric_limits<double>::quiet_NaN();
    const opt<outcome> nothing = two(bits(none), bits(none), "fcmp r0, r1, r2");
    ASSERT_TRUE(nothing.has_value());
    EXPECT_EQ(nothing->r[2], 0);
  }

  TEST_F(vm_number_tests, fcmpgt_and_fcmplt_order_two_decimals) {
    const opt<outcome> more = two(bits(-1.5), bits(-2.5), "fcmpgt r0, r1, r2");
    ASSERT_TRUE(more.has_value());
    EXPECT_EQ(more->r[2], 1);
    const opt<outcome> not_more = two(bits(-2.5), bits(-2.5), "fcmpgt r0, r1, r2");
    ASSERT_TRUE(not_more.has_value());
    EXPECT_EQ(not_more->r[2], 0);

    const opt<outcome> less = two(bits(-2.5), bits(1.0), "fcmplt r0, r1, r2");
    ASSERT_TRUE(less.has_value());
    EXPECT_EQ(less->r[2], 1);
    const opt<outcome> not_less = two(bits(1.0), bits(-2.5), "fcmplt r0, r1, r2");
    ASSERT_TRUE(not_less.has_value());
    EXPECT_EQ(not_less->r[2], 0);
  }

  TEST_F(vm_number_tests, a_compare_with_no_third_register_answers_in_the_first) {
    const opt<outcome> decimals = two(bits(1.0), bits(2.0), "fcmplt r0, r1");
    ASSERT_TRUE(decimals.has_value());
    EXPECT_EQ(decimals->r[0], 1);
    const opt<outcome> wholes = two(bits(int64_t{ -1 }), bits(int64_t{ 0 }), "scmplt r0, r1");
    ASSERT_TRUE(wholes.has_value());
    EXPECT_EQ(wholes->r[0], 1);
  }

  TEST_F(vm_number_tests, itof_makes_a_whole_number_a_decimal) {
    const opt<outcome> ran = two(bits(int64_t{ -3 }), 0, "itof r0, r2");
    ASSERT_TRUE(ran.has_value());
    EXPECT_EQ(ran->decimal(2), -3.0);
    EXPECT_EQ(ran->whole(0), -3);

    /// with one register it is made in place
    const opt<outcome> in_place = two(bits(int64_t{ 7 }), 0, "itof r0");
    ASSERT_TRUE(in_place.has_value());
    EXPECT_EQ(in_place->decimal(0), 7.0);
  }

  TEST_F(vm_number_tests, ftoi_drops_what_is_after_the_point) {
    const opt<outcome> up = two(bits(2.9), 0, "ftoi r0, r2");
    ASSERT_TRUE(up.has_value());
    EXPECT_EQ(up->whole(2), 2);
    const opt<outcome> down = two(bits(-2.9), 0, "ftoi r0");
    ASSERT_TRUE(down.has_value());
    EXPECT_EQ(down->whole(0), -2);
  }

  TEST_F(vm_number_tests, ftoi_of_what_does_not_fit_is_the_nearest_end_and_of_no_number_is_zero) {
    const opt<outcome> high = two(bits(1e300), 0, "ftoi r0");
    ASSERT_TRUE(high.has_value());
    EXPECT_EQ(high->whole(0), kMost);
    const opt<outcome> low = two(bits(-1e300), 0, "ftoi r0");
    ASSERT_TRUE(low.has_value());
    EXPECT_EQ(low->whole(0), kLeast);
    const opt<outcome> none = two(bits(std::numeric_limits<double>::quiet_NaN()), 0, "ftoi r0");
    ASSERT_TRUE(none.has_value());
    EXPECT_EQ(none->whole(0), 0);
  }

  TEST_F(vm_number_tests, fround_takes_the_nearest_whole_number_and_a_half_goes_away_from_zero) {
    const opt<outcome> half = two(bits(2.5), 0, "fround r0, r2");
    ASSERT_TRUE(half.has_value());
    EXPECT_EQ(half->whole(2), 3);
    const opt<outcome> below = two(bits(-2.5), 0, "fround r0");
    ASSERT_TRUE(below.has_value());
    EXPECT_EQ(below->whole(0), -3);
    const opt<outcome> nearer = two(bits(2.4), 0, "fround r0");
    ASSERT_TRUE(nearer.has_value());
    EXPECT_EQ(nearer->whole(0), 2);
  }

  TEST_F(vm_number_tests, scmpgt_and_scmplt_know_a_number_below_zero) {
    const opt<outcome> less = two(bits(int64_t{ -1 }), bits(int64_t{ 0 }), "scmplt r0, r1, r2");
    ASSERT_TRUE(less.has_value());
    EXPECT_EQ(less->r[2], 1);
    /// the compare there was reads the same bits as the largest number there is
    const opt<outcome> unsigned_less = two(bits(int64_t{ -1 }), bits(int64_t{ 0 }), "cmplt r0, r1, r2");
    ASSERT_TRUE(unsigned_less.has_value());
    EXPECT_EQ(unsigned_less->r[2], 0);

    const opt<outcome> more = two(bits(int64_t{ 3 }), bits(int64_t{ -5 }), "scmpgt r0, r1, r2");
    ASSERT_TRUE(more.has_value());
    EXPECT_EQ(more->r[2], 1);
    const opt<outcome> ends = two(bits(kLeast), bits(kMost), "scmpgt r0, r1, r2");
    ASSERT_TRUE(ends.has_value());
    EXPECT_EQ(ends->r[2], 0);
  }

  TEST_F(vm_number_tests, sdiv_keeps_the_sign_and_drops_what_is_left_over) {
    const opt<outcome> below = two(bits(int64_t{ -7 }), bits(int64_t{ 2 }), "sdiv r0, r1");
    ASSERT_TRUE(below.has_value());
    EXPECT_EQ(below->whole(0), -3);
    const opt<outcome> by_below = two(bits(int64_t{ 7 }), bits(int64_t{ -2 }), "sdiv r0, r1");
    ASSERT_TRUE(by_below.has_value());
    EXPECT_EQ(by_below->whole(0), -3);
    const opt<outcome> both = two(bits(int64_t{ -8 }), bits(int64_t{ -2 }), "sdiv r0, r1");
    ASSERT_TRUE(both.has_value());
    EXPECT_EQ(both->whole(0), 4);
  }

  TEST_F(vm_number_tests, smod_gives_what_is_left_over_with_the_sign_of_what_was_divided) {
    const opt<outcome> below = two(bits(int64_t{ -7 }), bits(int64_t{ 2 }), "smod r0, r1");
    ASSERT_TRUE(below.has_value());
    EXPECT_EQ(below->whole(0), -1);
    const opt<outcome> by_below = two(bits(int64_t{ 7 }), bits(int64_t{ -2 }), "smod r0, r1");
    ASSERT_TRUE(by_below.has_value());
    EXPECT_EQ(by_below->whole(0), 1);
  }

  TEST_F(vm_number_tests, a_signed_division_by_zero_sets_the_flag_and_leaves_the_number) {
    const opt<outcome> divided = two(bits(int64_t{ -7 }), 0, "sdiv r0, r1");
    ASSERT_TRUE(divided.has_value());
    EXPECT_EQ(divided->flag, 1);
    EXPECT_EQ(divided->whole(0), -7);
    const opt<outcome> left_over = two(bits(int64_t{ -7 }), 0, "smod r0, r1");
    ASSERT_TRUE(left_over.has_value());
    EXPECT_EQ(left_over->flag, 1);
    EXPECT_EQ(left_over->whole(0), -7);
  }

  TEST_F(vm_number_tests, the_smallest_number_by_minus_one_is_itself_with_nothing_left_over) {
    const opt<outcome> divided = two(bits(kLeast), bits(int64_t{ -1 }), "sdiv r0, r1");
    ASSERT_TRUE(divided.has_value());
    EXPECT_EQ(divided->whole(0), kLeast);
    EXPECT_EQ(divided->flag, 0);
    const opt<outcome> left_over = two(bits(kLeast), bits(int64_t{ -1 }), "smod r0, r1");
    ASSERT_TRUE(left_over.has_value());
    EXPECT_EQ(left_over->whole(0), 0);
  }

  TEST_F(vm_number_tests, peek_reads_the_field_a_register_holds_the_address_of) {
    const opt<outcome> ran = run({ 11, 22, 33 }, "  set r0, d_numbers.v_1\n  peek r0, r1\n  add r0, 8\n  peek r0, r2\n");
    ASSERT_TRUE(ran.has_value());
    EXPECT_EQ(ran->r[1], 22);
    EXPECT_EQ(ran->r[2], 33);
    EXPECT_EQ(ran->flag, 0);
  }

  TEST_F(vm_number_tests, peek_outside_the_programs_memory_reads_zero_and_sets_the_flag) {
    const opt<outcome> ran = run({ 0xFFFFFFFFull, 77 }, "  set r0, [d_numbers.v_0]\n  set r1, [d_numbers.v_1]\n  peek r0, r1\n");
    ASSERT_TRUE(ran.has_value());
    EXPECT_EQ(ran->r[1], 0);
    EXPECT_EQ(ran->flag, VM_INVALID_MEMORY_ACCESS);
  }

  TEST_F(vm_number_tests, the_instructions_take_registers_and_nothing_else) {
    const uint64_t field = 0;
    const auto assembles = [&](const std::string_view instruction) -> bool {
      return !build(std::span{ &field, 1 }, std::format("  {}\n", instruction)).empty();
    };
    for (const std::string_view name : { "fadd", "fsub", "fmul", "fdiv", "sdiv", "smod", "peek" }) {
      EXPECT_TRUE(assembles(std::format("{} r0, r1", name))) << name;
      EXPECT_FALSE(assembles(std::format("{} r0", name))) << name;
      EXPECT_FALSE(assembles(std::format("{} r0, 5", name))) << name;
    }
    for (const std::string_view name : { "fcmp", "fcmpgt", "fcmplt", "scmpgt", "scmplt" }) {
      EXPECT_TRUE(assembles(std::format("{} r0, r1, r2", name))) << name;
      EXPECT_FALSE(assembles(std::format("{} r0", name))) << name;
    }
    for (const std::string_view name : { "itof", "ftoi", "fround" }) {
      EXPECT_TRUE(assembles(std::format("{} r0, r1", name))) << name;
      EXPECT_TRUE(assembles(std::format("{} r0", name))) << name;
    }
  }

}  // namespace other
