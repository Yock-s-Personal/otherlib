/**
 * \file driver/systems/vm_system.cpp
 **/
#include "driver/systems/vm_system.hpp"

#include "core/engine_stats.hpp"

#include "driver/driver.hpp"
#include "scripting/script_waits.hpp"
#include "vm/builtin_command_devices.hpp"
#include "vm/command_files/ocmd_debug_info.hpp"
#include "vm/diagnostics/diagnostic_engine.hpp"
#include "vm/project_program.hpp"
#include "vm/vm.hpp"

namespace other {

  void vm_system::initialize(driver_kernel* kernel) {
    PROFILE_SECTION("vm_system::initialize");
    /// first: the device initialized last is the one the VM's own tools take as the device
    project_device.host_driver = &get_driver();
    vm::initialize_device(&project_device);
    vm::load_control_table(&project_device, OTHER_CONTROL_TABLE_V000);
    register_builtin_command_devices(*project_device.bus);

    core_device.host_driver = &get_driver();
    vm::initialize_device(&core_device);
    vm::load_control_table(&core_device, OTHER_CONTROL_TABLE_V000);

    OTHER_ASSERT(core_device.bus != nullptr, "Core device bus is null!");
    register_builtin_command_devices(*core_device.bus);

    script_waits::call_program_functions_with([this](const std::string_view name) -> bool {
      return callable.call_all(callable_kind::FUNCTION, name) != 0;
    });

    const bool vm_debug_mode_on = get_driver().get_config_value<bool>("driver.vm-debug-mode", false);
    vm::set_debug_mode(vm_debug_mode_on);
    instruction_budget = get_driver().get_config_value<uint32_t>("driver.vm-instruction-per-step-budget", kDefaultInstructionBudget);
  }

  void vm_system::tick(driver_kernel* kernel, double dt) {
    PROFILE_SECTION("vm_system::tick");
    if (!boot_loaded && get_driver().current_driver_state() == driver_state::DRIVER_STATE_RUNNING) {
      PROFILE_SECTION("vm_system::tick--boot_loading");
      if (vm::has_flag(&core_device, other_command_device::DEBUG)) {
        CORE_LOG_INFO("VM debug mode is ON");
        get_driver().trigger_event("open-driver-ui-window", std::string("vm-debugger"));
      }

      if (std::string boot_oasm_path = get_driver().get_config_value<std::string>("driver.boot-file"); !boot_oasm_path.empty()) {
        CORE_LOG_DEBUG("Loading VM boot file: {}", boot_oasm_path);
        const ostd::vector<uint8_t> boot_program = vm::load_program_from_file(&core_device, boot_oasm_path);
        /// a project's own program says so with its table of what can be called
        if (opt<ostd::vector<callable_block>> blocks = obin_callables::decode(obin_callable_bytes(boot_program)); blocks.has_value()) {
          close_project_program();
          boot_is_project_program = true;
          callable.attach(&core_device, std::move(*blocks), get_driver().get_event_system().get());
          CORE_LOG_INFO("[VM] The boot program is a project's own: {} block(s) the engine can call.", callable.blocks().size());
        }
      }

      boot_loaded = true;
    }

    callable.deliver_queued();
    if (!built_for.empty()) {
      watch_accumulator += dt;
      if (watch_accumulator >= kWatchInterval) {
        watch_accumulator = 0.0;
        /// a look in which the project file cannot be found says nothing of the sources:
        ///  the folder the program works from is not where it was, as while a dialog of
        ///  the system's is shown, or the file is being written. the next look is taken
        std::error_code ec;
        const bool file_there = std::filesystem::is_regular_file(built_for, ec);
        /// built again once a look finds the sources changed and the next finds them the
        ///  same: a file caught half written differs again when it is finished
        const std::string now = file_there ? sources_stamp() : built_from;
        if (now == built_from) {
          seen_changed.clear();
        } else if (now != seen_changed) {
          seen_changed = now;
        } else {
          CORE_LOG_INFO("[VM] A source of the project's program changed; it is built again.");
          rebuild_project_program();
        }
      }
    }

    if (vm::has_flag(&core_device, other_command_device::DEBUG)) {
      return;
    }

    {
      PROFILE_SECTION("vm_system::tick--execute_instructions");
      const uint32_t executed = vm::run_frame(&core_device, instruction_budget);
      OTHER_STAT_COUNT("vm.instructions", executed);
      if (executed > 0 && vm::has_flag(&core_device, other_command_device::VM_ERROR)) {
        CORE_LOG_ERROR("VM encountered an error");
      }
    }
  }

  void vm_system::shutdown(driver_kernel* kernel) {
    PROFILE_SECTION("vm_system::shutdown");
    core_device.stopped = true;

    script_waits::call_program_functions_with({});
    callable.clear();
    vm::shutdown_device(&core_device);
    vm::shutdown_device(&project_device);
  }

  void vm_system::open_project_program(const filepath& project_file) {
    if (boot_is_project_program) {
      run_project_main();
      return;
    }
    built_for = project_file;
    rebuild_project_program();
  }

  void vm_system::run_project_main() {
    if (!callable.has(callable_kind::MAIN, {})) {
      return;
    }
    CORE_LOG_DEBUG("[VM] The project's main file is run.");
    callable.call_all(callable_kind::MAIN, {});
  }

  void vm_system::close_project_program() {
    if (boot_is_project_program) {
      return;
    }
    callable.clear();
    if (project_device.memory != nullptr) {
      vm::unload_program(&project_device);
    }
    built_for.clear();
    built_from.clear();
    seen_changed.clear();
  }

  /// every source by its name, size and time of writing, and the project file, whose edges
  ///  the scripts are held to
  std::string vm_system::sources_stamp() const {
    const opt<project_vm_settings> settings = read_project_vm_settings(built_for);
    if (!settings.has_value()) {
      return {};
    }
    std::string stamp;
    const auto add = [&stamp](const filepath& path) {
      std::error_code ec;
      const uintmax_t size = std::filesystem::file_size(path, ec);
      const auto written = std::filesystem::last_write_time(path, ec);
      stamp += std::format("{}|{}|{};", path.generic_string(), size, written.time_since_epoch().count());
    };
    add(built_for);
    for (const project_vm_source& source : collect_project_vm_sources(*settings)) {
      add(source.path);
    }
    return stamp;
  }

  bool vm_system::rebuild_project_program() {
    PROFILE_SECTION("vm_system::rebuild_project_program");
    if (boot_is_project_program || built_for.empty() || project_device.memory == nullptr) {
      return false;
    }
    callable.clear();
    vm::unload_program(&project_device);
    built_from = sources_stamp();
    seen_changed.clear();

    const opt<project_vm_settings> settings = read_project_vm_settings(built_for);
    if (!settings.has_value()) {
      return false;
    }
    const size_t source_count = collect_project_vm_sources(*settings).size();
    if (source_count == 0) {
      CORE_LOG_DEBUG("[VM] The project has no command-language sources, so no program of its own.");
      return true;
    }

    diagnostic_engine diag;
    const project_program_result built = build_project_program(*project_device.bus, built_for, &diag);
    opt<ostd::vector<callable_block>> blocks = built.success ? obin_callables::decode(obin_callable_bytes(built.bytes)) : std::nullopt;
    if (!blocks.has_value()) {
      CORE_LOG_ERROR("[VM] The project's command-language sources did not build. None of their functions and handlers run until they do.");
      return false;
    }
    if (obin_program_bytes(built.bytes).size() >= other_command_device::kMaxProgramSize) {
      CORE_LOG_ERROR("[VM] The project's program does not fit in a device's memory. None of its functions and handlers run.");
      return false;
    }

    /// loaded and left stopped: its entry is the project's load, which has happened
    vm::load_program_from_bytes(&project_device, built.bytes);
    project_device.stopped = true;
    vm::add_flag(&project_device, other_command_device::STOPPED);
    vm::remove_flag(&project_device, other_command_device::RUNNING);
    callable.attach(&project_device, std::move(*blocks), get_driver().get_event_system().get());
    CORE_LOG_INFO("[VM] The project's program was built from {} source(s): {} block(s) the engine can call.", source_count, callable.blocks().size());
    run_project_main();
    return true;
  }

  void vm_system::write_id_at_address(uint16_t address, natural_t id) {
    OTHER_ASSERT(address + sizeof(natural_t) <= other_command_device::kMemorySize, "Address out of bounds: {}", address);
    core_device.write_u64_at(address, id);
  }

  void vm_system::emit_instruction(const instruction& op) {
    if (core_device.stopped) {
      core_device.stopped = false;
    }

    auto data = std::span(reinterpret_cast<const uint8_t*>(&op.opcode), sizeof(op.opcode));
    vm::load_program_from_bytes(&core_device, data);
    core_device.program_load_cursor += data.size();
  }

  void vm_system::execute_driver_command(const std::string& command) {
  }

  bool vm_system::idle() {
    return vm::has_flag(&core_device, other_command_device::STOPPED) || vm::has_flag(&core_device, other_command_device::VM_ERROR);
  }

}  // namespace other