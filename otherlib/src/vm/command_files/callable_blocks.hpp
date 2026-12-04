/**
 * \file vm/command_files/callable_blocks.hpp
 * the blocks of a linked program that the engine can call by what they are for: a function
 * by its name, a handler by the event or the change of scene it answers. written after the
 * program, and never loaded into the device
 **/
#ifndef OTHERLIB_VM_COMMAND_FILES_CALLABLE_BLOCKS_HPP
#define OTHERLIB_VM_COMMAND_FILES_CALLABLE_BLOCKS_HPP

#include <span>
#include <string>
#include <string_view>

#include "core/defines.hpp"
#include "data-structures/std_container.hpp"

#include "vm/vm_function.hpp"

namespace other {

  enum class callable_kind : uint8_t {
    /// a function, by its name
    FUNCTION = 1,
    /// a handler of an engine event, by the event's name
    EVENT = 2,
    /// a handler of leaving a scene. key is the scene; other is the scene the change is to,
    ///  when the handler is for that one edge, and empty when it is for every way out
    SCENE_EXIT = 3,
    /// a handler of entering a scene. key is the scene entered; other is the scene the
    ///  change comes from, when the handler is for that one edge
    SCENE_ENTER = 4,
    /// the statements outside every function of the project's main file, which run when
    ///  the project has loaded. key and other are empty
    MAIN = 5,
  };

  /// "function", "event", "exit", "enter", "main"
  std::string_view callable_kind_name(callable_kind kind);

  struct callable_block {
    callable_kind kind = callable_kind::FUNCTION;
    std::string key;
    std::string other;
    /// where the block is in the program, as the header's entry point is written
    uint16_t address = 0;
    /// a handler of an event: the kinds it takes the event's data as, one a register.
    ///  empty for a block handed whole numbers, or nothing
    ostd::vector<device_value_kind> takes = {};
    /// and what the handler calls each, which is the name an event of named values is
    ///  asked for it by. as many as takes
    ostd::vector<std::string> names = {};

    bool operator==(const callable_block&) const = default;
  };

  /// what a build asks a link to make callable: a block by its name, and what it is for
  struct callable_request {
    callable_kind kind = callable_kind::FUNCTION;
    std::string key;
    std::string other;
    std::string block;
    ostd::vector<device_value_kind> takes = {};
    ostd::vector<std::string> names = {};
  };

  /// 2: a row ends with the kinds its block takes. 3: and then the name of each
  constexpr inline uint8_t kCallableSectionVersion = 3;

#pragma pack(push, 1)
  struct callable_section_header {
    char signature[4] = { 'O', 'C', 'A', 'L' };
    uint8_t version = kCallableSectionVersion;
    uint8_t reserved[3] = {};
    /// bytes in the whole section, this header included
    uint32_t size = 0;
    uint32_t count = 0;
  };
#pragma pack(pop)
  static_assert(sizeof(callable_section_header) == 16, "Callable section header size must be 16 bytes");

  namespace obin_callables {

    /// the section, with its blocks in the order given: handlers of one thing run in it
    ostd::vector<uint8_t> encode(std::span<const callable_block> blocks);
    /// none when the bytes are cut short or were written by tools this build does not match
    opt<ostd::vector<callable_block>> decode(std::span<const uint8_t> section);

  }  // namespace obin_callables

  /// the callable section of a linked file, which follows the program, its debug section
  ///  and its assets. empty when the header says there is none
  std::span<const uint8_t> obin_callable_bytes(std::span<const uint8_t> file);

}  // namespace other

#endif  // OTHERLIB_VM_COMMAND_FILES_CALLABLE_BLOCKS_HPP
