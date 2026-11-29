/**
 * \file services/outside_commands.cpp
 **/
#include "services/outside_commands.hpp"

#include <algorithm>

#include "core/logger.hpp"
#include "core/profiler.hpp"

namespace other {

  natural_t outside_commands::add(outside_command command) {
    if (command.name.empty() || !command.run) {
      CORE_LOG_ERROR("A command needs a name and something to run.");
      return 0;
    }
    if (command.label.empty()) {
      command.label = command.name;
    }

    const natural_t id = ++last_id;
    entries.push_back({ .id = id, .command = std::move(command) });
    if (list_add != nullptr) {
      give(entries.back());
    }
    return id;
  }

  void outside_commands::remove(natural_t id) {
    const auto found = std::ranges::find(entries, id, &entry::id);
    if (found == entries.end()) {
      return;
    }
    if (found->held == state::GIVEN && list_remove != nullptr) {
      list_remove(id);
    }
    entries.erase(found);
  }

  bool outside_commands::in_list(natural_t id) const {
    const auto found = std::ranges::find(entries, id, &entry::id);
    return found != entries.end() && found->held == state::GIVEN;
  }

  bool outside_commands::run(const std::string_view name) {
    if (list_run == nullptr) {
      return false;
    }
    const std::string text{ name };
    return list_run(text.c_str()) != 0;
  }

  ostd::vector<listed_command> outside_commands::list() {
    being_listed.clear();
    if (list_all != nullptr) {
      list_all();
    }
    return std::move(being_listed);
  }

  void outside_commands::give_waiting() {
    if (list_add == nullptr) {
      return;
    }
    for (entry& waiting : entries) {
      if (waiting.held == state::WAITING) {
        give(waiting);
      }
    }
  }

  void outside_commands::give(entry& waiting) {
    PROFILE_SECTION("outside_commands::give");
    const outside_command& command = waiting.command;
    const int32_t taken = list_add(waiting.id, command.name.c_str(), command.label.c_str(), command.keys.c_str(), command.menu.c_str(), command.enabled ? 1 : 0);
    /// the list says why in the log: the name is taken, or the keys are another's
    waiting.held = taken != 0 ? state::GIVEN : state::REFUSED;
  }

  void outside_commands::set_list(add_function add, remove_function remove, run_function run, list_function list) {
    list_add = add;
    list_remove = remove;
    list_run = run;
    list_all = list;
    /// a list that is new has none of them, and one that is gone took them with it
    for (entry& held : entries) {
      held.held = state::WAITING;
    }
  }

  void outside_commands::run_outside(natural_t id) {
    const auto found = std::ranges::find(entries, id, &entry::id);
    if (found == entries.end()) {
      return;
    }
    /// a copy: what it runs may take the command out
    const std::function<void()> run = found->command.run;
    run();
  }

  bool outside_commands::outside_enabled(natural_t id) {
    const auto found = std::ranges::find(entries, id, &entry::id);
    if (found == entries.end()) {
      return false;
    }
    if (!found->command.enabled) {
      return true;
    }
    const std::function<bool()> enabled = found->command.enabled;
    return enabled();
  }

  void outside_commands::note_listed(listed_command command) {
    being_listed.push_back(std::move(command));
  }

}  // namespace other
