/**
 * \file project/project_lua.cpp
 **/
#include "project/project_lua.hpp"

#include <algorithm>
#include <cctype>
#include <format>

#include "core/profiler.hpp"

#include "script/scripting_environment.hpp"

#include "scripting/bindings.hpp"
#include "scripting/lua_behaviors.hpp"
#include "scripting/script_waits.hpp"

namespace other {
  namespace {

    constexpr std::string_view kProjectFilesScript = "project_files.lua";

    filepath one_spelling(const filepath& path) {
      std::error_code ec;
      filepath whole = std::filesystem::weakly_canonical(path, ec);
      if (ec) {
        whole = std::filesystem::absolute(path, ec);
      }
      if (ec) {
        whole = path;
      }
      whole.make_preferred();
      return whole;
    }

    /// what a file may be asked for by: words of letters, digits, '_' and '-' with one dot
    ///  between them. anything else could name a file outside the project's folders
    bool is_module_name(const std::string_view name) {
      if (name.empty() || name.front() == '.' || name.back() == '.' || name.contains("..")) {
        return false;
      }
      return std::ranges::all_of(name, [](char c) -> bool {
        return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_' || c == '-' || c == '.';
      });
    }

    /// the console's commands are a table of the engine's own Lua state
    sol::optional<sol::table> engine_console() {
      if (subsystem<scripting_environment>::inert) {
        return sol::nullopt;
      }
      auto* env = subsystem<scripting_environment>::get();
      if (env == nullptr) {
        return sol::nullopt;
      }

      sol::state& engine = env->get_lua_host().get_lua_state();
      sol::optional<sol::table> bridge = engine["Other"];
      if (!bridge.has_value()) {
        return sol::nullopt;
      }
      sol::optional<sol::table> console = (*bridge)["_console"];
      return console;
    }

  }  // namespace

  project_lua::project_lua(const config_table& config)
      : config(&config) {
    watching = config.get_value<bool>("filesystem.watch-assets", false);
    watch_interval = config.get_value<double>("filesystem.watch-interval-ms", 250.0) / 1000.0;
  }

  project_lua::~project_lua() {
    close();
  }

  void project_lua::add_binder(binder bind) {
    binders.push_back(std::move(bind));
  }

  void project_lua::on_load(std::function<void(bool)> told) {
    load_told = std::move(told);
  }

  void project_lua::set_files(std::span<const filepath> named_files) {
    named.assign(named_files.begin(), named_files.end());
  }

  void project_lua::set_behavior_folders(std::span<const filepath> behavior_folders) {
    folders.assign(behavior_folders.begin(), behavior_folders.end());
  }

  ostd::vector<project_lua::behavior_file> project_lua::behavior_files() const {
    ostd::vector<behavior_file> found;
    for (const filepath& written : folders) {
      const filepath folder = one_spelling(written);
      const size_t first = found.size();
      std::error_code ec;
      for (std::filesystem::recursive_directory_iterator entry(folder, ec), end; !ec && entry != end; entry.increment(ec)) {
        if (!entry->is_regular_file(ec) || entry->path().extension() != ".lua") {
          continue;
        }
        const filepath path = one_spelling(entry->path());
        const filepath inside = path.lexically_relative(folder);
        found.push_back({ .path = path, .shown = (written / inside).generic_string(), .stem = path.stem().string() });
      }
      /// a folder is listed in no order of its own
      std::ranges::sort(found.begin() + first, found.end(), {}, &behavior_file::shown);
    }
    return found;
  }

  void project_lua::watch(bool on, double interval_seconds) {
    watching = on;
    watch_interval = interval_seconds;
    watch_accumulator = 0.0;
  }

  void project_lua::request_reload() {
    reload_requested = true;
  }

  bool project_lua::open() {
    PROFILE_SECTION("project_lua::open");
    close();
    reload_requested = false;
    if (opened) {
      /// asked for again on the next tick, by which time it has returned
      CORE_LOG_WARN("[PROJECT] Lua: the files are not run again while the state is still running something.");
      reload_requested = true;
      return false;
    }
    failure.clear();
    files_seen.clear();
    own_functions.clear();
    roots.clear();

    for (const filepath& written : named) {
      const filepath path = one_spelling(written);
      if (std::ranges::contains(files_seen, path, &file::path)) {
        CORE_LOG_WARN("[PROJECT] Lua: '{}' is named twice and runs once.", written.generic_string());
        continue;
      }
      files_seen.push_back({ .path = path, .shown = written.generic_string(), .source = file_source::NAMED });

      const filepath folder = path.parent_path();
      if (!std::ranges::contains(roots, folder, &root::path)) {
        roots.push_back({ .path = folder, .shown = written.parent_path().generic_string() });
      }
    }
    const ostd::vector<behavior_file> behaviors = behavior_files();
    folder_listing.clear();
    for (const behavior_file& behavior : behaviors) {
      folder_listing.push_back(behavior.path);
    }
    if (files_seen.empty() && behaviors.empty()) {
      observe();
      return true;
    }

    /// from here a failure closes the state, whatever is in it
    opened = true;
    try {
      lua.load_host(*config);
      if (lua.get_environment_script_directory().empty()) {
        return fail("the engine's Lua folder is not there, so a project's Lua cannot be run");
      }
      bind_otherlib_lua_functions(lua, false);
    } catch (const std::exception& e) {
      return fail(std::format("the engine's Lua could not be loaded into the project's Lua state: {}", e.what()));
    }

    bind_own_functions();
    for (binder& bind : binders) {
      bind(*this);
    }

    if (opt<std::string> problem = run_files_script(); problem.has_value()) {
      return fail(std::move(*problem));
    }

    /// what the engine put there, so that what the files add can be told from it
    const ostd::vector<std::string> engine_functions = global_functions();

    /// by number: a file that asks for another adds to the list while it is gone through
    const size_t named_count = files_seen.size();
    for (size_t i = 0; i < named_count; ++i) {
      const filepath path = files_seen[i].path;
      const std::string shown = files_seen[i].shown;
      std::error_code ec;
      if (!std::filesystem::is_regular_file(path, ec)) {
        return fail(std::format("the project names the Lua file '{}', which is not there", shown));
      }

      if (opt<std::string> problem = run_file(path, shown); problem.has_value()) {
        return fail(std::move(*problem));
      }
      files_seen[i].ran = true;
    }

    /// the behaviours, after the files that may have made what they use
    for (const behavior_file& behavior : behaviors) {
      if (std::ranges::contains(files_seen, behavior.path, &file::path)) {
        return fail(std::format("'{}' is in a behaviours folder and is also run as one of the project's files: a behaviour's file is run once, as a behaviour", behavior.shown));
      }
      files_seen.push_back({ .path = behavior.path, .shown = behavior.shown, .source = file_source::BEHAVIOR });
      if (opt<std::string> problem = run_behavior_file(behavior); problem.has_value()) {
        return fail(std::move(*problem));
      }
      files_seen.back().ran = true;
    }

    for (std::string& name : global_functions()) {
      if (!std::ranges::binary_search(engine_functions, name)) {
        own_functions.push_back(std::move(name));
      }
    }

    observe();
    lua_behaviors::opened(*this);
    CORE_LOG_INFO("[PROJECT] Lua: {} of the project's files ran, {} of them asked for by another and {} of them behaviors", files_seen.size(), files_seen.size() - named_count - behaviors.size(), behaviors.size());
    if (load_told) {
      load_told(true);
    }
    return true;
  }

  /// these two hold what they take from the state only while they run: fail closes the
  ///  state, and nothing of it may be held by then
  opt<std::string> project_lua::run_files_script() {
    const filepath files_script = lua.retrieve_script_path(kProjectFilesScript);
    const running_call running{ *this };
    sol::protected_function_result made = state().safe_script_file(files_script.string(), sol::script_pass_on_error);
    if (!made.valid()) {
      sol::error problem = made;
      return std::format("'{}' could not be run: {}", files_script.string(), problem.what());
    }
    return std::nullopt;
  }

  opt<std::string> project_lua::run_file(const filepath& path, const std::string& shown) {
    sol::protected_function run = state()["__run_project_file"];
    const running_call running{ *this };
    sol::protected_function_result result = run(path.string(), shown);
    if (!result.valid()) {
      sol::error problem = result;
      return std::string{ problem.what() };
    }
    if (!result.get<bool>(0)) {
      return result.get<std::string>(1);
    }
    return std::nullopt;
  }

  opt<std::string> project_lua::run_behavior_file(const behavior_file& behavior) {
    sol::protected_function run = state()["__run_behavior_file"];
    const running_call running{ *this };
    sol::protected_function_result result = run(behavior.path.string(), behavior.shown, behavior.stem);
    if (!result.valid()) {
      sol::error problem = result;
      return std::string{ problem.what() };
    }
    if (!result.get<bool>(0)) {
      return result.get<std::string>(1);
    }
    return std::nullopt;
  }

  bool project_lua::fail(std::string message) {
    failure = std::move(message);
    CORE_LOG_ERROR("[PROJECT] Lua: {}", failure);
    close();
    observe();
    if (load_told) {
      load_told(false);
    }
    return false;
  }

  void project_lua::close() {
    if (!opened) {
      return;
    }
    PROFILE_SECTION("project_lua::close");
    take_everything_back();
    if (calls_running > 0 || event_listeners.delivering()) {
      close_wanted = true;
      return;
    }
    close_wanted = false;
    lua.shutdown();
    opened = false;
  }

  void project_lua::finish_close() {
    if (close_wanted) {
      close();
    }
  }

  void project_lua::take_everything_back() {
    /// while the state is there: what is taken back may hold or call into it
    while (!owned.empty()) {
      owned_thing last = std::move(owned.back());
      owned.pop_back();
      last.take_back();
    }
    for (const auto& [function, wait] : waits) {
      script_waits::cancel(wait);
    }
    waits.clear();
    commands.clear();
    event_listeners.clear();
    kept.clear();
  }

  natural_t project_lua::keep(sol::protected_function function) {
    const natural_t id = ++last_kept;
    kept.emplace(id, std::move(function));
    return id;
  }

  void project_lua::drop(natural_t kept_function) {
    kept.erase(kept_function);
  }

  natural_t project_lua::own(std::function<void()> take_back) {
    const natural_t id = ++last_owned;
    owned.push_back({ .id = id, .take_back = std::move(take_back) });
    return id;
  }

  bool project_lua::take_back(natural_t owned_id) {
    const auto found = std::ranges::find(owned, owned_id, &owned_thing::id);
    if (owned_id == 0 || found == owned.end()) {
      return false;
    }
    owned_thing taken = std::move(*found);
    owned.erase(found);
    taken.take_back();
    return true;
  }

  opt<bool> project_lua::ask(natural_t kept_function) {
    const auto found = kept.find(kept_function);
    if (!is_open() || found == kept.end()) {
      return std::nullopt;
    }

    sol::protected_function function = found->second;
    const running_call running{ *this };
    sol::protected_function_result result = function();
    if (!result.valid()) {
      sol::error problem = result;
      CORE_LOG_ERROR("[PROJECT] Lua: {}", problem.what());
      drop(kept_function);
      return std::nullopt;
    }
    if (result.return_count() == 0) {
      return false;
    }
    sol::object answer = result.get<sol::object>();
    return answer.is<bool>() ? answer.as<bool>() : answer.get_type() != sol::type::lua_nil;
  }

  opt<std::string> project_lua::ask_text(natural_t kept_function, const std::string& given) {
    const auto found = kept.find(kept_function);
    if (!is_open() || found == kept.end()) {
      return std::nullopt;
    }

    /// a copy: the call may drop it
    sol::protected_function function = found->second;
    const running_call running{ *this };
    sol::protected_function_result result = function(given);
    if (!result.valid()) {
      sol::error problem = result;
      CORE_LOG_ERROR("[PROJECT] Lua: {}", problem.what());
      return std::nullopt;
    }
    if (result.return_count() == 0) {
      return std::string{};
    }
    sol::object answer = result.get<sol::object>();
    return answer.get_type() == sol::type::string ? answer.as<std::string>() : std::string{};
  }

  ostd::vector<std::string> project_lua::global_functions() {
    ostd::vector<std::string> names;
    for (const auto& [key, held] : state().globals()) {
      if (key.is<std::string>() && held.get_type() == sol::type::function) {
        names.push_back(key.as<std::string>());
      }
    }
    std::ranges::sort(names);
    return names;
  }

  bool project_lua::has_function(const std::string_view name) {
    if (!is_open()) {
      return false;
    }
    sol::object named_value = state()[name];
    return named_value.is<sol::protected_function>();
  }

  project_lua::observation project_lua::observed(const filepath& path) {
    std::error_code ec;
    observation now;
    now.there = std::filesystem::is_regular_file(path, ec);
    if (now.there) {
      now.size = std::filesystem::file_size(path, ec);
      now.written = std::filesystem::last_write_time(path, ec);
    }
    return now;
  }

  void project_lua::observe() {
    seen.clear();
    for (const file& entry : files_seen) {
      seen.push_back(observed(entry.path));
    }
    /// a file caught half written differs from this again when it is finished
    changes = settled_changes{};
    watch_accumulator = 0.0;
  }

  void project_lua::tick(double dt) {
    finish_close();
    event_listeners.deliver_queued();
    if (reload_requested) {
      open();
      return;
    }
    if (!watching || (files_seen.empty() && folders.empty())) {
      return;
    }
    watch_accumulator += dt;
    if (watch_accumulator < watch_interval) {
      return;
    }
    watch_accumulator = 0.0;
    PROFILE_SECTION("project_lua::tick");

    /// a behaviour's file that is new, or gone: one that is half written fails its load,
    ///  and is watched from then as any file is
    if (!folders.empty() && !std::ranges::equal(behavior_files(), folder_listing, {}, &behavior_file::path)) {
      CORE_LOG_INFO("[PROJECT] Lua: a behaviors folder holds other files, the project's Lua is run again");
      open();
      return;
    }

    OTHER_ASSERT(seen.size() == files_seen.size(), "A project's Lua file is not watched: {} files, {} watched.", files_seen.size(), seen.size());
    for (size_t i = 0; i < files_seen.size(); ++i) {
      observation& last = seen[i];
      if (last.waiting) {
        continue;
      }

      const observation now = observed(files_seen[i].path);
      if (now.there == last.there && now.size == last.size && now.written == last.written) {
        continue;
      }

      changes.note(files_seen[i].path);
      last.waiting = true;
    }
    if (changes.empty()) {
      return;
    }

    /// one interval without a change is what settled means. a file that is gone for good
    ///  is a change too: the load says which file is missing
    const settled_changes::result result = changes.check();
    if (!result.settled.empty() || !result.gone.empty()) {
      CORE_LOG_INFO("[PROJECT] Lua: a file changed, the project's Lua is run again");
      open();
    }
  }

  void project_lua::bind_own_functions() {
    sol::state& lua_state = state();
    sol::table native = lua_state["__other_native"];

    sol::table project_table = lua_state.create_table();
    project_table.set_function("find_module", [this](const std::string& name) { return find_module(name); });
    project_table.set_function("find_engine_module", [this](const std::string& name) -> sol::optional<std::string> {
      if (!is_module_name(name) || name.contains('.')) {
        return sol::nullopt;
      }
      const filepath path = lua.retrieve_script_path(name + ".lua");
      std::error_code ec;
      if (!std::filesystem::is_regular_file(path, ec)) {
        return sol::nullopt;
      }
      return path.string();
    });
    native["__project"] = project_table;

    sol::table console_table = native["__environment_console"];
    console_table.set_function("register_command", [this](const std::string& name, const std::string& description, sol::protected_function handler, sol::optional<std::string> long_description) {
      return add_console_command(name, description, std::move(handler), std::move(long_description));
    });
    console_table.set_function("unregister_command", [this](const std::string& name) { return remove_console_command(name); });

    bind_lua_event_functions(lua_state, event_listeners);

    sol::table waits_table = lua_state.create_table();
    waits_table.set_function("after", [this](const double seconds, const bool repeats, const bool unscaled, sol::protected_function function) -> natural_t {
      return add_wait(std::move(function), [this, seconds, repeats, unscaled](const natural_t kept_function) -> natural_t {
        return script_waits::after(seconds, repeats, unscaled, [this, kept_function, repeats]() -> bool {
          const bool went = call(kept_function);
          if (!repeats || !went) {
            /// one that failed has said so, and is not called again
            waits.erase(kept_function);
            drop(kept_function);
          }
          return went;
        });
      });
    });
    waits_table.set_function("each_frame", [this](sol::protected_function function) -> natural_t {
      return add_wait(std::move(function), [this](const natural_t kept_function) -> natural_t {
        return script_waits::each_frame([this, kept_function](const double delta) {
          if (!call(kept_function, delta)) {
            end_wait(kept_function);
          }
        });
      });
    });
    waits_table.set_function("cancel", [this](const natural_t wait) -> bool { return end_wait(wait); });
    native["__waits"] = waits_table;

    lua_behaviors::bind(*this);
  }

  natural_t project_lua::add_wait(sol::protected_function function, const std::function<natural_t(natural_t)>& begun) {
    if (!function.valid()) {
      return 0;
    }
    /// a wait begun inside a coroutine hands over a function of that thread, which is not
    ///  running when the wait is due: the same function is kept as the state's own
    lua_State* main = sol::main_thread(function.lua_state(), function.lua_state());
    function.push(main);
    sol::protected_function of_state(main, -1);
    lua_pop(main, 1);

    const natural_t kept_function = keep(std::move(of_state));
    const natural_t wait = begun(kept_function);
    if (wait == 0) {
      drop(kept_function);
      return 0;
    }
    waits.emplace(kept_function, wait);
    return kept_function;
  }

  bool project_lua::end_wait(const natural_t wait) {
    const auto found = waits.find(wait);
    if (found == waits.end()) {
      return false;
    }
    script_waits::cancel(found->second);
    waits.erase(found);
    drop(wait);
    return true;
  }

  std::tuple<sol::optional<std::string>, std::string> project_lua::find_module(const std::string& name) {
    if (!is_module_name(name)) {
      return { sol::nullopt, std::format("\n\t'{}' is not a name a project's file can be asked for by", name) };
    }

    std::string relative = name;
    std::ranges::replace(relative, '.', '/');
    relative += ".lua";

    std::string looked;
    for (const root& folder : roots) {
      const std::string shown = folder.shown.empty() ? relative : std::format("{}/{}", folder.shown, relative);
      std::error_code ec;
      if (!std::filesystem::is_regular_file(folder.path / relative, ec)) {
        looked += std::format("\n\tno file '{}'", shown);
        continue;
      }

      const filepath path = one_spelling(folder.path / relative);
      if (!std::ranges::contains(files_seen, path, &file::path)) {
        files_seen.push_back({ .path = path, .shown = shown, .source = file_source::REQUIRED, .ran = true });
        /// a file first asked for after the load is watched from now
        seen.push_back(observed(path));
      }
      return { path.string(), shown };
    }
    return { sol::nullopt, looked };
  }

  bool project_lua::add_console_command(const std::string& name, const std::string& description, sol::protected_function handler, sol::optional<std::string> long_description) {
    sol::optional<sol::table> console = engine_console();
    if (!console.has_value()) {
      CORE_LOG_ERROR("[PROJECT] Lua: the console command '{}' was not added: there is no console to add it to.", name);
      return false;
    }
    if (name.empty() || !handler.valid()) {
      CORE_LOG_ERROR("[PROJECT] Lua: a console command needs a name and a function to run.");
      return false;
    }

    sol::table console_commands = (*console)["commands"];
    sol::object taken = console_commands[name];
    if (taken.valid() && taken.get_type() != sol::type::lua_nil) {
      CORE_LOG_ERROR("[PROJECT] Lua: the console command '{}' was not added: there is one of that name already.", name);
      return false;
    }

    /// the console calls a function of its own state, which hands the words to this one
    const natural_t run = keep(std::move(handler));
    sol::state_view engine{ console->lua_state() };
    sol::table holder = engine.create_table();
    holder.set_function("run", [this, run](sol::table words) {
      if (!is_open()) {
        return;
      }
      sol::table args = state().create_table();
      for (size_t i = 1; i <= words.size(); ++i) {
        sol::optional<std::string> word = words[i];
        args[i] = word.value_or(std::string{});
      }
      call(run, args);
    });

    sol::protected_function add = (*console)["RegisterConsoleCommand"];
    sol::object run_words = holder["run"];
    sol::object long_text = long_description.has_value() ? sol::make_object(engine, *long_description) : sol::make_object(engine, sol::lua_nil);
    sol::protected_function_result added = add(*console, name, description, run_words, long_text);
    if (!added.valid()) {
      sol::error problem = added;
      CORE_LOG_ERROR("[PROJECT] Lua: the console command '{}' was not added: {}", name, problem.what());
      drop(run);
      return false;
    }

    commands[name] = own([this, name, run]() {
      drop(run);
      sol::optional<sol::table> console = engine_console();
      if (!console.has_value()) {
        return;
      }
      sol::protected_function remove = (*console)["UnregisterConsoleCommand"];
      remove(*console, name);
    });
    return true;
  }

  bool project_lua::remove_console_command(const std::string& name) {
    const auto found = commands.find(name);
    if (found == commands.end()) {
      return false;
    }
    const natural_t owned_id = found->second;
    commands.erase(found);
    return take_back(owned_id);
  }

}  // namespace other
