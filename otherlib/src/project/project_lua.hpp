/**
 * \file project/project_lua.hpp
 * a project's Lua: the files it names, run in a Lua state of their own that is thrown
 * away and made again when one of them changes
 **/
#ifndef OTHERLIB_PROJECT_PROJECT_LUA_HPP
#define OTHERLIB_PROJECT_PROJECT_LUA_HPP

#include <functional>
#include <span>
#include <string_view>
#include <tuple>

#include "core/config_table.hpp"
#include "core/defines.hpp"
#include "core/logger.hpp"
#include "data-structures/std_container.hpp"
#include "file/settled_changes.hpp"

#include "lua/lua_host.hpp"

#include "scripting/lua_event_listeners.hpp"

namespace other {

  class project_lua {
   public:
    enum class file_source : uint8_t {
      /// the project file names it
      NAMED,
      /// another file asked for it with require
      REQUIRED,
      /// it is in a behaviours folder
      BEHAVIOR,
    };

    struct file {
      /// one spelling for one file, however it was reached
      filepath path;
      /// as the project writes it, which is how an error names it
      std::string shown;
      file_source source = file_source::NAMED;
      bool ran = false;
    };

    using binder = std::function<void(project_lua&)>;

    explicit project_lua(const config_table& config);
    ~project_lua();

    project_lua(const project_lua&) = delete;
    project_lua& operator=(const project_lua&) = delete;

    /// called for each state as it is made, once the bridge is loaded and before a file runs
    void add_binder(binder bind);
    /// told after each load whether it worked
    void on_load(std::function<void(bool)> told);

    /// what the next open runs, in this order
    void set_files(std::span<const filepath> named);
    /// the folders whose every Lua file, and those under it, is a behaviour: run after
    ///  the named files, in the order of their names
    void set_behavior_folders(std::span<const filepath> folders);
    std::span<const filepath> behavior_folders() const { return folders; }
    /// throws away the state that is there, makes one and runs the files. a file that fails
    ///  leaves no state and nothing registered
    bool open();
    /// what the state registered is taken back at once. the state itself waits when it is
    ///  running something: whoever closes it may have been called by it
    void close();
    /// closes a state whose close had to wait, once it is running nothing
    void finish_close();
    /// done on the next tick: whoever asks may be code of the state itself
    void request_reload();
    void tick(double dt);
    /// whether a changed file opens the state again, and how long a file has to stay the same
    void watch(bool on, double interval_seconds);

    bool is_open() const { return opened && !close_wanted; }
    /// why the last open left no state. empty when it worked
    const std::string& error() const { return failure; }
    /// the named files and then whatever they asked for, as of the last open
    std::span<const file> files() const { return files_seen; }
    std::span<const filepath> named_files() const { return named; }

    lua_host& host() { return lua; }
    sol::state& state() { return lua.get_lua_state(); }
    /// the engine's events as this state listens to them
    lua_event_listeners& listeners() { return event_listeners; }

    /// a Lua function of this state that native code will call later. nothing native holds
    ///  the function itself: it holds what this gives back, which stops working when the
    ///  state goes
    natural_t keep(sol::protected_function function);
    void drop(natural_t kept_function);
    /// how something this state registered is taken back: run when the state closes, last
    ///  first, or sooner by what this gives back
    natural_t own(std::function<void()> take_back);
    bool take_back(natural_t owned_thing);

    /// false when the function is gone or it failed
    template <typename... Args>
    bool call(natural_t kept_function, Args&&... args) {
      const auto found = kept.find(kept_function);
      if (!is_open() || found == kept.end()) {
        return false;
      }

      /// a copy: the call may drop it
      sol::protected_function function = found->second;
      const running_call running{ *this };
      sol::protected_function_result result = function(std::forward<Args>(args)...);
      if (!result.valid()) {
        sol::error problem = result;
        CORE_LOG_ERROR("[PROJECT] Lua: {}", problem.what());
        return false;
      }
      return true;
    }

    /// what a kept function answers when it is asked a yes or no: anything but nil and
    ///  false is yes. none when it is gone or it failed; one that fails is let go, so it is
    ///  said once and not each time it is asked
    opt<bool> ask(natural_t kept_function);
    /// what a kept function answers in words when it is given some: empty when what it
    ///  answered is not text. none when it is gone or it failed
    opt<std::string> ask_text(natural_t kept_function, const std::string& given);

    /// a global function of the project's files, by its name
    bool has_function(const std::string_view name);
    /// the global functions the project's files made, by name, in the order of the
    ///  alphabet: what was not there before the first of them ran. as of the last open
    std::span<const std::string> functions() const { return own_functions; }
    template <typename... Args>
    bool call_function(const std::string_view name, Args&&... args) {
      if (!has_function(name)) {
        return false;
      }

      sol::protected_function function = state()[name];
      const running_call running{ *this };
      sol::protected_function_result result = function(std::forward<Args>(args)...);
      if (!result.valid()) {
        sol::error problem = result;
        CORE_LOG_ERROR("[PROJECT] Lua: '{}' failed: {}", name, problem.what());
        return false;
      }
      return true;
    }

    /// while one of these lives the state is running something of its own: held by
    ///  whoever calls into the state, so that it is not closed under the call
    struct running_call {
      explicit running_call(project_lua& state_running)
          : state_running(state_running) {
        ++state_running.calls_running;
      }
      ~running_call() { --state_running.calls_running; }
      running_call(const running_call&) = delete;
      running_call& operator=(const running_call&) = delete;

      project_lua& state_running;
    };

   private:
    struct owned_thing {
      natural_t id = 0;
      std::function<void()> take_back;
    };

    struct observation {
      bool there = false;
      uintmax_t size = 0;
      std::filesystem::file_time_type written;
      bool waiting = false;
    };

    /// a folder require looks in: where a named file is
    struct root {
      filepath path;
      std::string shown;
    };

    const config_table* config = nullptr;
    lua_host lua;
    bool opened = false;
    bool close_wanted = false;
    int32_t calls_running = 0;
    bool reload_requested = false;
    std::string failure;

    ostd::vector<filepath> named;
    ostd::vector<filepath> folders;
    /// a behaviours folder's file: where it is, how an error names it, and its name
    struct behavior_file {
      filepath path;
      std::string shown;
      std::string stem;
    };
    /// the files the folders hold now, in the order they are run
    ostd::vector<behavior_file> behavior_files() const;
    /// what the folders held at the last open: a file added or gone is a change
    ostd::vector<filepath> folder_listing;
    ostd::vector<file> files_seen;
    ostd::vector<std::string> own_functions;
    /// the names of the global functions that are there now
    ostd::vector<std::string> global_functions();
    ostd::vector<observation> seen;
    ostd::vector<root> roots;

    ostd::vector<binder> binders;
    std::function<void(bool)> load_told;

    natural_t last_kept = 0;
    ostd::unordered_map<natural_t, sol::protected_function> kept;
    natural_t last_owned = 0;
    ostd::vector<owned_thing> owned;
    /// what this state waits for: its kept function, and the wait that will call it
    ostd::unordered_map<natural_t, natural_t> waits;
    /// the console commands this state added, by name, as things it owns
    ostd::unordered_map<std::string, natural_t> commands;
    lua_event_listeners event_listeners;

    bool watching = false;
    double watch_interval = 0.25;
    double watch_accumulator = 0.0;
    settled_changes changes;

    /// what went wrong, when something did
    opt<std::string> run_files_script();
    opt<std::string> run_file(const filepath& path, const std::string& shown);
    opt<std::string> run_behavior_file(const behavior_file& behavior);
    bool fail(std::string message);
    void take_everything_back();
    static observation observed(const filepath& path);
    void observe();
    void bind_own_functions();
    /// what Lua knows a wait by, or 0. begun is the wait, given the function it will call
    natural_t add_wait(sol::protected_function function, const std::function<natural_t(natural_t)>& begun);
    bool end_wait(natural_t wait);

    /// the path of the file a name asks for and how to show it, or where it was looked for
    std::tuple<sol::optional<std::string>, std::string> find_module(const std::string& name);
    bool add_console_command(const std::string& name, const std::string& description, sol::protected_function handler, sol::optional<std::string> long_description);
    bool remove_console_command(const std::string& name);
  };

}  // namespace other

#endif  // OTHERLIB_PROJECT_PROJECT_LUA_HPP
