/**
 * \file driver/systems/vm_system.hpp
 **/
#ifndef OTHERLIB_DRIVER_SYSTEMS_VM_SYSTEM_HPP
#define OTHERLIB_DRIVER_SYSTEMS_VM_SYSTEM_HPP

#include <queue>

#include "driver/systems/core_system.hpp"
#include "vm/callable_program.hpp"
#include "vm/command_bus.hpp"
#include "vm/other_device.hpp"

namespace other {

  class OTHER_CLASS vm_system : public core_system<vm_system> {
   public:
    vm_system(driver* driver_instance)
        : core_system<vm_system>(driver_instance, static_cast<uint32_t>(driver_system_type::VM_DRIVER_SYSTEM)) {}

    std::string name() const override { return "VM System"; }
    other_command_device& get_device() { return core_device; }

    void initialize(driver_kernel* kernel) override;
    void tick(driver_kernel* kernel, double dt) override;
    void shutdown(driver_kernel* kernel) override;

    void write_id_at_address(uint16_t address, natural_t id);
    void emit_instruction(const instruction& op);
    void execute_driver_command(const std::string& command);

    /// the open project's own program, for what the engine calls in it: its functions by
    ///  name and its handlers of events and of changes of scene. it is the program the
    ///  driver booted from when that one is a project's. otherwise it is built from the
    ///  project's sources when the project is loaded, kept in a device of its own with its
    ///  entry never run, and built again when a source or the project file changes
    callable_program& project_program() { return callable; }
    void open_project_program(const filepath& project_file);
    void close_project_program();
    /// builds it again now, as a change of a source would. false when it did not build
    bool rebuild_project_program();
    /// runs the statements outside every function of the project's main file, when the
    ///  program has one. they run when the project has loaded, before its Lua, and again
    ///  each time the program is built again
    void run_project_main();

    /// true once the boot file was attempted, loaded or not
    inline bool boot_attempted() const { return boot_loaded; }
    /// no program left to run: never loaded, ended, or faulted. not the device's IDLE flag,
    ///  which is cleared for good once a program loads
    bool idle();

    constexpr static inline uint32_t kDefaultInstructionBudget = 2048;
    /// how often the sources of a project's program are looked at, in seconds
    constexpr static inline double kWatchInterval = 0.5;

   private:
    other_command_device core_device;
    /// holds a project's program when the boot program is not it
    /// \todo one device that holds several programs, or swaps between programs kept in
    ///  memory: the boot program and a project's own, with the line between what is the
    ///  driver's and what is the project's drawn in one place. it is also what waiting
    ///  without blocking and calls between programs need
    other_command_device project_device;
    callable_program callable;
    bool boot_is_project_program = false;
    /// the project file the program in project_device was built for; empty for none
    filepath built_for;
    /// the sources as they were when it was built, and as a look found them changed
    std::string built_from;
    std::string seen_changed;
    double watch_accumulator = 0.0;

    std::string sources_stamp() const;

    bool boot_loaded = false;
    uint32_t instruction_budget = kDefaultInstructionBudget;

    ostd::queue<instruction> emitted_instructions;
  };

}  // namespace other

#endif  // OTHERLIB_DRIVER_SYSTEMS_VM_SYSTEM_HPP