/**
 * \file vm/vm.hpp
 **/
#ifndef OTHERLIB_VM_VM_HPP
#define OTHERLIB_VM_VM_HPP

#include <span>
#include <string_view>

#include "vm/control_table.hpp"
#include "vm/diagnostics/diagnostic_engine.hpp"
#include "vm/other_device.hpp"

namespace other {

  struct other_command_device;

  struct vm {
    static other_command_device* get_initialized_device();
    static void set_debug_mode(bool enable);

    static void add_flag(other_command_device* device, other_command_device::state flag);
    static void remove_flag(other_command_device* device, other_command_device::state flag);
    static bool has_flag(other_command_device* device, other_command_device::state flag);

    static void initialize_device(other_command_device* device);
    static void load_control_table(other_command_device* device, control_tables table);

    /// the whole file as it was loaded, the sections that stay out of the device too; empty
    ///  when nothing was loaded
    static ostd::vector<uint8_t> load_program_from_file(other_command_device* device, const filepath& file);
    /// takes the program out and leaves the device as one that was just initialized, with
    ///  the memory and the bus it has
    static void unload_program(other_command_device* device);
    static void load_program_from_bytes(other_command_device* device, const std::span<const uint8_t> bytes);
    static void step(other_command_device* device);
    /// a frame's share of a program: steps until max_instructions have run or the device has
    ///  stopped, paused, yielded or hit an error. returns how many instructions ran
    static uint32_t run_frame(other_command_device* device, uint32_t max_instructions);
    static void execute_current_instruction(other_command_device* device);

    /// what a call from outside the program came to
    struct call_result {
      /// the block came back to where it was called from
      bool returned = false;
      /// what it left in the return register and in the flag register
      uint64_t value = 0;
      uint64_t flag = 0;
      uint32_t executed = 0;
      /// why it did not come back, for a person. empty when it did
      std::string_view stopped_by = "";
    };
    /// how many instructions a called block may run before it is taken not to end
    constexpr static inline uint32_t kCallInstructionLimit = 100000;
    /// how many values a call hands over, in the first registers: as many as a function
    ///  of the language and a handler of an event can name
    constexpr static inline size_t kCallArguments = 8;
    /// runs the block at an address of the loaded program (as its header writes addresses)
    ///  to its return, and leaves the device as it was: where it was in its own program,
    ///  its registers, and whether it was stopped or waiting. a block that stops the device,
    ///  gives up the frame, faults or runs past the limit has not come back, and the device
    ///  is put back all the same
    static call_result call(other_command_device* device, uint16_t address, std::span<const uint64_t> arguments = {}, uint32_t max_instructions = kCallInstructionLimit);

    static void shutdown_device(other_command_device* device);

    static natural_t get_register_as_u64(other_command_device* device, uint8_t reg_idx);
    static void write_register_from_u64(other_command_device* device, uint8_t reg_idx, uint64_t value);

    static void* register_memory(other_command_device* device, uint8_t reg_idx);
    static const void* register_memory(const other_command_device* device, uint8_t reg_idx);

    static void write_u64_at(other_command_device* device, uint64_t address, uint64_t value);
    static uint64_t read_u64_at(const other_command_device* device, uint64_t address);

    static void* memory_pointer(other_command_device* device, uint64_t address);
    static const void* memory_pointer(const other_command_device* device, uint64_t address);

   private:
    static void update_device_timers(other_command_device* device);

    static void load_bytes_to_address(other_command_device* device, uint64_t address, const uint8_t* data, size_t size);
    static void write_instruction_at_address(other_command_device* device, uint64_t address, const instruction& instr);
  };

}  // namespace other

#endif  // OTHERLIB_VM_VM_HPP