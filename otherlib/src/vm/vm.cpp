/**
 * \file vm/vm.cpp
 **/
#include "vm/vm.hpp"

#include <chrono>

#include "core/logger.hpp"
#include "core/profiler.hpp"
#include "data-structures/std_container.hpp"
#include "memory/arena_allocator.hpp"
#include "thread/thread_safety.hpp"

#include "vm/command_bus.hpp"
#include "vm/command_files/ocmd_debug_info.hpp"
#include "vm/command_files/ocmd_headers.hpp"
#include "vm/command_files/ocmd_toolchain.hpp"
#include "vm/control_table.hpp"
#include "vm/opcode.hpp"

namespace other {
  namespace {

    /// \todo get rid of this
    inline other_command_device* initialized_device = nullptr;

  }  // namespace

  other_command_device* vm::get_initialized_device() {
    return initialized_device;
  }

  void vm::set_debug_mode(bool enable) {
    if (initialized_device == nullptr) {
      return;
    }

    if (enable) {
      CORE_LOG_INFO("[VM] Debug mode enabled.");
      add_flag(initialized_device, other_command_device::DEBUG);
    } else {
      remove_flag(initialized_device, other_command_device::DEBUG);
    }
  }

  void vm::add_flag(other_command_device* device, other_command_device::state flag) {
    device->current_state = static_cast<other_command_device::state>(device->current_state | flag);
  }

  void vm::remove_flag(other_command_device* device, other_command_device::state flag) {
    device->current_state = static_cast<other_command_device::state>(device->current_state & ~flag);
  }

  bool vm::has_flag(other_command_device* device, other_command_device::state flag) {
    return (device->current_state & flag) != 0;
  }

  void vm::initialize_device(other_command_device* device) {
    ASSERT_MAIN_THREAD();
    OTHER_ASSERT(device != nullptr, "Null device!");
    PROFILE_SECTION("vm::initialize_device");

    device->memory = arena_allocator<other_command_device::memory_t>{}.allocate();
    OTHER_ASSERT(device->memory != nullptr, "Failed to allocate device memory!");

    device->bus = arena_allocator<command_bus>{}.allocate();
    OTHER_ASSERT(device->bus != nullptr, "Failed to allocate device bus!");

    auto data = std::span(device->memory->data, other_command_device::kMemorySize);
    std::ranges::fill(data, 0);

    device->program_load_cursor = device->kProgramStartAddress;
    device->scratch_used = 0;
    device->pc = device->kProgramStartAddress;
    device->index = 0;

    device->stopped = true;

    device->sp = 0;

    // reset device timers
    device->epoch_time = std::chrono::steady_clock::now().time_since_epoch().count();
    device->device_init_time = device->epoch_time;
    device->time_since_init = 0;
    device->delay_timer = 0;
    device->sound_timer = 0;

    /// can be overridden later if needed
    load_builtin_control_table(device, OTHER_CONTROL_TABLE_V000);
    add_flag(device, other_command_device::INITIALIZED);
    add_flag(device, other_command_device::IDLE);

    CORE_LOG_INFO("[VM] : Device initialized successfully");
    initialized_device = device;
  }

  void vm::load_control_table(other_command_device* device, control_tables table) {
    ASSERT_MAIN_THREAD();
    OTHER_ASSERT(device != nullptr, "Null VM device!");
    load_builtin_control_table(device, table);
  }

  ostd::vector<uint8_t> vm::load_program_from_file(other_command_device* device, const filepath& file_path) {
    ASSERT_MAIN_THREAD();
    OTHER_ASSERT(device != nullptr, "Null VM device!");
    PROFILE_SECTION("vm::load_program_from_file");
    if (!std::filesystem::exists(file_path)) {
      CORE_LOG_ERROR("[VM] : {} does not exist. can not load file", file_path.string());
      return {};
    }

    const std::string extension = file_path.extension().string();
    ostd::vector<uint8_t> bytes;
    if (extension == ".oasm") {
      bytes = ocmd_toolchain{}.assemble_oasm_source(device, file_path);
    } else if (extension == ".ocmd") {
      bytes = ocmd_toolchain{}.assemble_command_source(device, file_path);
    } else if (extension == ".obin") {
      bytes = ocmd_toolchain{}.read_obin(file_path);
    } else {
      CORE_LOG_ERROR("[VM] : Unsupported file type for VM program: {}", extension);
      return {};
    }

    /// the toolchain logged the reason; either way nothing was loaded and the device stays stopped
    if (bytes.empty()) {
      CORE_LOG_ERROR("[VM] : Failed to load program from file {}", file_path.string());
      return {};
    }

    /// load_bytes_to_address asserts on a program that does not fit, so it is refused here
    const size_t program_size = obin_program_bytes(bytes).size();
    if (device->program_load_cursor + program_size >= other_command_device::kMemorySize) {
      CORE_LOG_ERROR("[VM] : {} needs {} bytes at {:#06x}, past the end of device memory", file_path.string(), program_size, device->program_load_cursor);
      return {};
    }

    load_program_from_bytes(device, bytes);
    return bytes;
  }

  void vm::unload_program(other_command_device* device) {
    ASSERT_MAIN_THREAD();
    OTHER_ASSERT(device != nullptr && device->memory != nullptr, "Only a device that was initialized holds a program to take out.");
    PROFILE_SECTION("vm::unload_program");
    std::ranges::fill(std::span(device->memory->data, other_command_device::kMemorySize), uint8_t{ 0 });
    std::ranges::fill(device->stack, uint16_t{ 0 });
    for (uint8_t i = 0; i <= vm_register_idx::VM_RFLAG; ++i) {
      device->write_register_from_u64(i, 0);
    }
    device->program_load_cursor = other_command_device::kProgramStartAddress;
    device->scratch_used = 0;
    device->pc = other_command_device::kProgramStartAddress;
    device->index = 0;
    device->sp = 0;
    device->stopped = true;
    device->current_instruction = 0x0;
    device->current_program_metadata = {};
    device->current_state = static_cast<other_command_device::state>(other_command_device::STOPPED | other_command_device::INITIALIZED | other_command_device::IDLE);
  }

  void vm::load_program_from_bytes(other_command_device* device, const std::span<const uint8_t> bytes) {
    ASSERT_MAIN_THREAD();
    OTHER_ASSERT(device, "Device is null!");
    OTHER_ASSERT(device->memory, "Device memory is null");
    PROFILE_SECTION("vm::load_program_from_bytes");

    /// \todo we may not want to run it right away?
    ocmd_file_header header = *reinterpret_cast<const ocmd_file_header*>(bytes.data());
    if (header.file_signature[0] != 'O' || header.file_signature[1] != 'C' || header.file_signature[2] != 'M' || header.file_signature[3] != 'D') {
      CORE_LOG_ERROR("Invalid OCMD file signature!");
      return;
    }

    /// a debug section may follow the program in bytes; it stays out of the device
    const std::span<const uint8_t> bytes_no_header = obin_program_bytes(bytes);

    uint16_t code_size = header.prog_header.data_section_offset - header.prog_header.code_section_offset;
    uint16_t data_size = bytes_no_header.size() - header.prog_header.data_section_offset;
    device->current_program_metadata = {
      .load_address = device->program_load_cursor,
      .code_size = code_size,
      .data_size = data_size,
      .header = header,
      .state = other_command_device::program_state::PROGRAM_RUNNING,
    };
    CORE_LOG_DEBUG("[VM] Loading program at address: {:#06x}", device->program_load_cursor);
    CORE_LOG_DEBUG("     - entry point address: {:#06x}", header.prog_header.entry_point_address + device->program_load_cursor);
    CORE_LOG_DEBUG("     - data section address: {:#06x}", header.prog_header.data_section_offset + device->program_load_cursor);
    CORE_LOG_DEBUG("     - number of instructions: {}", code_size / other_command_device::kOpCodeSize);
    CORE_LOG_DEBUG("     - data section size: {}", device->current_program_metadata.data_size);

    const std::span<const uint8_t> program_bytes = bytes_no_header;
    size_t program_size = std::ranges::size(program_bytes);
    const uint8_t* program = program_bytes.data();
    load_bytes_to_address(device, device->program_load_cursor, program, program_size);

    device->pc = device->globalize_address(&device->current_program_metadata, device->current_program_metadata.entry_point());
    device->program_load_cursor += program_size;
    device->scratch_used = 0;
    device->stopped = false;
    device->current_instruction = { opcode_read_program_counter(device) };

    remove_flag(device, other_command_device::STOPPED);
    if (!has_flag(device, other_command_device::DEBUG)) {
      remove_flag(device, other_command_device::IDLE);
      add_flag(device, other_command_device::RUNNING);
    }
  }

  void vm::step(other_command_device* device) {
    ASSERT_MAIN_THREAD();
    OTHER_ASSERT(device != nullptr, "Null VM device!");
    OTHER_ASSERT(device->memory != nullptr, "Null VM device memory!");

    // flag STOPPED means there is no program to execute
    if (has_flag(device, other_command_device::STOPPED)) {
      return;
    }

    // device->stopped means 'execution paused'
    if (device->stopped) {
      return;
    }

    execute_current_instruction(device);
  }

  uint32_t vm::run_frame(other_command_device* device, uint32_t max_instructions) {
    OTHER_ASSERT(device != nullptr, "Null VM device!");
    PROFILE_SECTION("vm::run_frame");
    /// a yield lasts until the frame after the one it was made in
    remove_flag(device, other_command_device::YIELDED);
    /// what the last frame's run made is done with
    device->scratch_used = 0;

    uint32_t executed = 0;
    while (executed < max_instructions && !device->stopped && !has_flag(device, other_command_device::STOPPED) &&
           !has_flag(device, other_command_device::YIELDED)) {
      step(device);
      ++executed;
      if (has_flag(device, other_command_device::VM_ERROR)) {
        break;
      }
    }
    return executed;
  }

  void vm::execute_current_instruction(other_command_device* device) {
    OTHER_ASSERT(device != nullptr, "Null VM device!");

    device->current_instruction = { opcode_read_program_counter_and_shift(device) };
    uint8_t instr_nib = device->current_instruction.category_nibble();

    OTHER_ASSERT(device->control_table != nullptr, "Null control table!");
    update_device_timers(device);
    (*device->control_table)[instr_nib](device);

    device->current_instruction = { opcode_read_program_counter(device) };
  }

  vm::call_result vm::call(other_command_device* device, uint16_t address, std::span<const uint64_t> arguments, uint32_t max_instructions) {
    ASSERT_MAIN_THREAD();
    OTHER_ASSERT(device != nullptr, "Null VM device!");
    OTHER_ASSERT(arguments.size() <= kCallArguments, "A call into a program hands over at most {} values, not {}.", kCallArguments, arguments.size());
    PROFILE_SECTION("vm::call");
    call_result result;

    const ocmd_file_header& header = device->current_program_metadata.header;
    if (device->memory == nullptr || device->current_program_metadata.code_size == 0) {
      result.stopped_by = "the device holds no program";
      return result;
    }
    if (address < header.prog_header.code_section_offset || address >= header.prog_header.data_section_offset) {
      result.stopped_by = "the address is not in the program's code";
      return result;
    }
    if (device->sp + 1 >= other_command_device::kStackSize) {
      result.stopped_by = "the program's call stack is full";
      return result;
    }

    /// kept whole: the program may be in the middle of its own work, waiting or stopped
    vm_register kept_registers[vm_register::kNumRegisters + 1];
    std::ranges::copy(device->registers, kept_registers);
    const uint16_t kept_pc = device->pc;
    const uint8_t kept_sp = device->sp;
    const other_command_device::state kept_state = device->current_state;
    const bool kept_stopped = device->stopped;
    const instruction kept_instruction = device->current_instruction;
    /// what the block makes as it runs is given back with it; what its caller made stays
    const uint16_t kept_scratch = device->scratch_used;

    for (size_t i = 0; i < arguments.size(); ++i) {
      device->write_register_from_u64(static_cast<uint8_t>(i), arguments[i]);
    }
    device->write_flag_register(0);
    remove_flag(device, other_command_device::STOPPED);
    remove_flag(device, other_command_device::YIELDED);
    remove_flag(device, other_command_device::VM_ERROR);
    device->stopped = false;

    /// as the program's own call does: where it was is what the block returns to
    device->stack[device->sp] = device->pc;
    ++device->sp;
    device->pc = device->globalize_address(&device->current_program_metadata, address);
    device->current_instruction = { opcode_read_program_counter(device) };

    while (true) {
      if (device->sp <= kept_sp) {
        result.returned = true;
        break;
      }
      if (has_flag(device, other_command_device::VM_ERROR)) {
        result.stopped_by = "it hit an error";
        break;
      }
      if (device->stopped || has_flag(device, other_command_device::STOPPED)) {
        result.stopped_by = "it stopped the device";
        break;
      }
      if (has_flag(device, other_command_device::YIELDED)) {
        result.stopped_by = "it gave up the frame, which a block that is called cannot";
        break;
      }
      if (result.executed >= max_instructions) {
        result.stopped_by = "it did not end within the limit of instructions";
        break;
      }
      execute_current_instruction(device);
      ++result.executed;
    }
    result.value = device->read_return_register();
    result.flag = device->read_flag_register();

    for (uint8_t i = kept_sp; i < device->sp && i < other_command_device::kStackSize; ++i) {
      device->stack[i] = 0;
    }
    std::ranges::copy(kept_registers, device->registers);
    device->pc = kept_pc;
    device->sp = kept_sp;
    device->current_state = kept_state;
    device->stopped = kept_stopped;
    device->current_instruction = kept_instruction;
    device->scratch_used = kept_scratch;
    return result;
  }

  void vm::shutdown_device(other_command_device* device) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("vm::shutdown_device");
    if (device == nullptr) {
      return;
    }
    initialized_device = nullptr;

    std::ranges::fill(std::span(device->memory->data, other_command_device::kMemorySize), 0);
    arena_allocator<command_bus>{}.free(device->bus);
    arena_allocator<other_command_device::memory_t>{}.free(device->memory);
    *device = {};
  }

  natural_t vm::get_register_as_u64(other_command_device* device, uint8_t reg_idx) {
    ASSERT_MAIN_THREAD();
    if (device == nullptr) {
      return 0;
    }
    return device->read_register_as_u64(reg_idx);
  }

  void vm::write_register_from_u64(other_command_device* device, uint8_t reg_idx, uint64_t value) {
    ASSERT_MAIN_THREAD();
    if (device == nullptr) {
      return;
    }
    device->write_register_from_u64(reg_idx, value);
  }

  void* vm::register_memory(other_command_device* device, uint8_t reg_idx) {
    ASSERT_MAIN_THREAD();
    if (device == nullptr) {
      return nullptr;
    }
    if (reg_idx >= vm_register_idx::VM_RFLAG) {
      return nullptr;
    }
    return device->registers[reg_idx].memory.memory();
  }

  const void* vm::register_memory(const other_command_device* device, uint8_t reg_idx) {
    ASSERT_MAIN_THREAD();
    if (device == nullptr) {
      return nullptr;
    }
    if (reg_idx >= vm_register_idx::VM_RFLAG) {
      return nullptr;
    }
    return device->registers[reg_idx].memory.memory();
  }

  void vm::write_u64_at(other_command_device* device, uint64_t address, uint64_t value) {
    ASSERT_MAIN_THREAD();
    if (device == nullptr || device->memory == nullptr) {
      return;
    }

    std::memcpy(device->memory->data + address, &value, sizeof(uint64_t));
  }

  uint64_t vm::read_u64_at(const other_command_device* device, uint64_t address) {
    ASSERT_MAIN_THREAD();
    if (device == nullptr || device->memory == nullptr) {
      return 0;
    }

    uint64_t value;
    std::memcpy(&value, device->memory->data + address, sizeof(uint64_t));
    return value;
  }

  void* vm::memory_pointer(other_command_device* device, uint64_t address) {
    if (device == nullptr || device->memory == nullptr) {
      return nullptr;
    }
    if (address >= other_command_device::kMemorySize) {
      return nullptr;
    }
    return device->memory->data + address;
  }

  const void* vm::memory_pointer(const other_command_device* device, uint64_t address) {
    if (device == nullptr || device->memory == nullptr) {
      return nullptr;
    }
    if (address >= other_command_device::kMemorySize) {
      return nullptr;
    }
    return device->memory->data + address;
  }

  void vm::update_device_timers(other_command_device* device) {
    ASSERT_MAIN_THREAD();
    OTHER_ASSERT(device != nullptr, "Null device!");
    if (device->delay_timer > 0) {
      --device->delay_timer;
    }
    if (device->sound_timer > 0) {
      --device->sound_timer;
    }

    device->epoch_time = std::chrono::steady_clock::now().time_since_epoch().count();
    device->time_since_init = device->epoch_time - device->device_init_time;
  }

  void vm::load_bytes_to_address(other_command_device* device, uint64_t address, const uint8_t* data, size_t size) {
    ASSERT_MAIN_THREAD();
    OTHER_ASSERT(device, "Device is null!");
    OTHER_ASSERT(device->memory, "Device memory is null");
    OTHER_ASSERT(address + size < other_command_device::kMemorySize, "Address out of bounds!");
    PROFILE_SECTION("vm::load_bytes_to_address");
    if (size == 0) {
      return;
    }

    OTHER_ASSERT(data, "Data must not be null!");
    std::memcpy(device->memory->data + address, data, size);
  }

  void vm::write_instruction_at_address(other_command_device* device, uint64_t address, const instruction& instr) {
    ASSERT_MAIN_THREAD();
    vm::load_bytes_to_address(device, address, reinterpret_cast<const uint8_t*>(&instr.opcode), sizeof(instr.opcode));
  }

}  // namespace other