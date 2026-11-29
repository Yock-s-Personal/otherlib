/**
 * \file services/outside_commands.hpp
 * the editor's commands as code that is not C# adds and runs them. the list itself is
 * C#'s (Other.Editor.Commands), so that one list knows every key the editor answers to;
 * this is the way into it for a project's Lua
 **/
#ifndef OTHER_EDITOR_SERVICES_OUTSIDE_COMMANDS_HPP
#define OTHER_EDITOR_SERVICES_OUTSIDE_COMMANDS_HPP

#include <functional>
#include <string>
#include <string_view>

#include "core/defines.hpp"
#include "data-structures/std_container.hpp"

namespace other {

  struct outside_command {
    /// what it is run by: "tools.rebuild"
    std::string name;
    /// what a menu calls it
    std::string label;
    /// "Ctrl+Shift+B". empty for none
    std::string keys;
    /// where its item goes in the menu bar, "Tools" or "File/Project". empty for none
    std::string menu;
    std::function<void()> run;
    /// asked each frame while it has a menu item or keys. unset: it always would
    std::function<bool()> enabled;
  };

  struct listed_command {
    std::string name;
    std::string label;
    std::string keys;
    bool enabled = false;
    /// its code is not C#'s
    bool outside = false;
  };

  class outside_commands {
   public:
    /// what the C# list hands over when it is there. add answers 0 when it refused the
    ///  command (its name is taken), 1 when it took it, 2 when it took it without its keys
    using add_function = int32_t (*)(uint64_t id, const char* name, const char* label, const char* keys, const char* menu, int32_t asks_enabled);
    using remove_function = void (*)(uint64_t id);
    using run_function = int32_t (*)(const char* name);
    using list_function = void (*)();

    /// what comes back takes the command out again, and is 0 when it has no name or
    ///  nothing to run. it is given to the list at once when the list is there, and
    ///  otherwise when it is
    natural_t add(outside_command command);
    void remove(natural_t id);
    /// it is in the list: added, given, and not refused
    bool in_list(natural_t id) const;
    size_t count() const { return entries.size(); }
    bool has_list() const { return list_add != nullptr; }

    /// false when there is no list, no command of that name, it is not enabled, or it failed
    bool run(const std::string_view name);
    /// every command of the list, C#'s and the rest. empty when there is no list
    ostd::vector<listed_command> list();

    /// once a frame: commands added while there was no list are given to it
    void give_waiting();

    /// the list's own, set when it is there and unset before it goes. every command is
    ///  given again to a list that is new
    void set_list(add_function add, remove_function remove, run_function run, list_function list);
    /// what the list calls for a command it was given
    void run_outside(natural_t id);
    bool outside_enabled(natural_t id);
    void note_listed(listed_command command);

   private:
    enum class state : uint8_t {
      WAITING,
      GIVEN,
      REFUSED,
    };
    struct entry {
      natural_t id = 0;
      outside_command command;
      state held = state::WAITING;
    };

    add_function list_add = nullptr;
    remove_function list_remove = nullptr;
    run_function list_run = nullptr;
    list_function list_all = nullptr;

    natural_t last_id = 0;
    ostd::vector<entry> entries;
    ostd::vector<listed_command> being_listed;

    void give(entry& waiting);
  };

}  // namespace other

#endif  // OTHER_EDITOR_SERVICES_OUTSIDE_COMMANDS_HPP
