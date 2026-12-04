/**
 * \file vm/callable_program.hpp
 * a loaded program and the table of what in it can be called: finds the blocks that are for
 * a thing, runs them, and listens to the engine events the program has handlers for
 **/
#ifndef OTHERLIB_VM_CALLABLE_PROGRAM_HPP
#define OTHERLIB_VM_CALLABLE_PROGRAM_HPP

#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/defines.hpp"
#include "core/value.hpp"
#include "data-structures/std_container.hpp"
#include "event/event_system.hpp"

#include "vm/command_files/callable_blocks.hpp"

namespace other {

  struct other_command_device;

  class callable_program {
   public:
    /// a handler that raises the event it handles calls itself; this deep it is stopped
    constexpr static inline int32_t kDeepestCall = 8;

    callable_program() = default;
    ~callable_program();

    callable_program(const callable_program&) = delete;
    callable_program& operator=(const callable_program&) = delete;

    /// the device the program is loaded in, and its table. what was attached before is let
    ///  go first. with no events to listen on, its handlers of engine events never run
    void attach(other_command_device* loaded_in, ostd::vector<callable_block> blocks, event_system* listened_on);
    /// lets go of the program and stops listening
    void clear();

    bool attached() const { return device != nullptr; }
    std::span<const callable_block> blocks() const { return table; }
    bool has(callable_kind kind, std::string_view key, std::string_view other = {}) const;

    /// runs every block that is for that, in the order of the table, and says in the log
    ///  which did not come back. how many did. arguments go to the first registers
    size_t call_all(callable_kind kind, std::string_view key, std::string_view other = {}, std::span<const uint64_t> arguments = {});

    /// hands the handlers the events that were raised on other threads since the last call
    void deliver_queued();

   private:
    struct listener {
      natural_t event_id = 0;
      event_system::listener_id on_event = 0;
    };
    struct queued_event {
      std::string name;
      value data;
    };

    other_command_device* device = nullptr;
    ostd::vector<callable_block> table;
    event_system* events = nullptr;
    ostd::vector<listener> listeners;
    int32_t calls_in_flight = 0;

    std::mutex queue_mutex;
    ostd::vector<queued_event> queue;

    void raised(const std::string& name, const value& data);
    /// call_all for the handlers of an event, each handed the event's data as the kind it takes
    size_t call_handlers(const std::string& name, const value& data);
    /// runs the blocks that are for that. handed, when set, gives each block its one argument
    size_t call_matching(callable_kind kind, std::string_view key, std::string_view other, std::span<const uint64_t> arguments, const value* handed);
  };

}  // namespace other

#endif  // OTHERLIB_VM_CALLABLE_PROGRAM_HPP
