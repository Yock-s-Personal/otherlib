/**
 * \file driver/systems/project_system.cpp
 **/
#include "driver/systems/project_system.hpp"

#include <filesystem>

#include <toml++/toml.hpp>

#include "core/defines.hpp"
#include "file/path_helpers.hpp"

#include "renderer/renderer_backend.hpp"
#include "script/scripting_environment.hpp"

#include "driver/driver.hpp"
#include "driver/systems/project_system.hpp"
#include "driver/systems/rendering_system.hpp"
#include "driver/systems/scene_system.hpp"
#include "scripting/script_storage.hpp"
#include "scripting/script_waits.hpp"
#include "ui/driver_ui.hpp"

namespace other {

  void bind_otherlib_driver_lua_functions(lua_host& lua_host, driver* host_driver);

  namespace detail {

    /**
     * \note file dialog callbacks may run off-thread; called functions must be thread safe
     **/

    void open_project_callback(void* userdata, const char* const* filelist, int32_t filter) {
      OTHER_ASSERT(userdata != nullptr, "User data is null in open project callback.");
      auto* driver = static_cast<other::driver*>(userdata);

      filepath project_file = std::string(filelist[0]);
      if (!std::filesystem::exists(project_file)) {
        CORE_LOG_ERROR("Selected project file '{}' does not exist.", project_file.string());
        return;
      }

      driver->queue_project_load(project_file);
    }

  }  // namespace detail

  void project_system::initialize(driver_kernel* kernel) {
    PROFILE_SECTION("project_system::initialize");
    loaded_project = make_scope<project>(this);
    OTHER_ASSERT(loaded_project != nullptr, "Failed to create project instance");

    lua = make_scope<project_lua>(get_driver().configuration());
    lua->add_binder([this](project_lua& made) { bind_project_lua(made); });
    lua->on_load([this](bool worked) { project_lua_loaded(worked); });
    lua->listeners().attach(get_driver().get_event_system().get());

    auto& events = *get_driver().get_event_system();
    events.register_event("project.lua-loaded");
    events.register_event("project.lua-failed");
    events.register_event("project.lua-command");
    events.add_listener("project.lua-command", [this](const value& data) { handle_lua_command(data); });

    events.register_event("project.loaded");
    events.register_event("project.load-failed");
    events.register_event("project.unloaded");
    events.register_event("project.assembly-refreshed");
    /// the refresh detached every behavior whose type lived in the old assembly; rebuild
    ///  those instances from the freshly loaded one
    events.add_listener("project.assembly-refreshed", [](const value&) {
      auto* env = subsystem<scripting_environment>::get();
      OTHER_ASSERT(env != nullptr, "Scripting environment subsystem is not available.");
      env->reattach_invalidated_dotnet_behaviors();
    });

    events.register_event("project.new-project");
    events.add_listener("project.new-project", [this, kernel](const value& data) { handle_new_project(kernel, data); });

    events.register_event("project.open-project");
    events.add_listener("project.open-project", [this, kernel](const value& data) { handle_open_project(kernel, data); });

    events.register_event("project.save-project");
    events.add_listener("project.save-project", [this, kernel](const value& data) { handle_save_project(kernel, data); });

    events.register_event("native-project.load");
    events.add_listener("native-project.load", [this, kernel](const value& data) {
      if (data.type() != value_type::USER_TYPE) {
        CORE_LOG_ERROR("Invalid data type for native-project.load event. Expected USER_TYPE containing project file path.");
        return;
      }
      handle_project_event(kernel, (project_event_data)data);
    });

    /// registered in asset_system::initialize
    events.add_listener("script-project.asset-loaded", [this, kernel](const value& data) { handle_script_project_loaded(kernel, data); });
    events.add_listener("script-project.asset-load-failed", [this, kernel](const value& data) { handle_script_project_load_failed(kernel, data); });
    events.add_listener("script-source.asset-loaded", [this, kernel](const value& data) { handle_script_source_loaded(kernel, data); });
    events.add_listener("script-source.asset-load-failed", [this, kernel](const value& data) { handle_script_source_load_failed(kernel, data); });
    events.add_listener("script-source.asset-unloaded", [this, kernel](const value& data) { handle_script_source_unloaded(kernel, data); });
    events.add_listener("script-file.asset-loaded", [this, kernel](const value& data) { handle_script_file_loaded(kernel, data); });
    events.add_listener("script-file.asset-unloaded", [this, kernel](const value& data) { handle_script_file_unloaded(kernel, data); });

    // scene asset events
    events.add_listener("scene.asset-load-failed", [this](const value& data) {
      /// recorded here and dropped in tick, so the scene graph is not changed from inside an asset callback.
      ///  a scene can fail after the project has loaded too: one that is loaded as its turn comes
      if ((loaded_project->is_loading() || loaded_project->is_loaded()) && data.type() == value_type::UINT64) {
        const natural_t asset_id = data;
        failed_scene_assets.push_back(asset_id);
      }
    });
  }

  void project_system::tick(driver_kernel* kernel, double dt) {
    PROFILE_SECTION("project_system::tick");
    const auto& config = get_driver().configuration();
    /// tried once: a hard failure leaves the project empty, which would reload it every tick
    if (get_driver().current_driver_state() == driver_state::DRIVER_STATE_RUNNING &&
        !config_project_attempted && loaded_project->is_empty() && config.project_file.has_value()) {
      config_project_attempted = true;
      filepath project_file = *config.project_file;
      load_project(kernel, project_file);
    }

    if (get_driver().current_driver_state() == driver_state::DRIVER_STATE_RUNNING &&
        loaded_project->is_loading()) {
      /// before the finished check: a drop can complete the scene graph
      drop_failed_scenes(kernel);

      const bool csproj_built_and_attached = !loaded_project->expects_script_project() || loaded_project->script_project_mounted();
      // loaded_project->script_project_mounted();
      const bool scene_graph_loaded = loaded_project->scene_graph_loaded();
      const bool finished_loading = csproj_built_and_attached && scene_graph_loaded;
      if (finished_loading) {
        loaded_project->set_state(project::state::LOADED);
        get_driver().trigger_event("project.loaded");
      }
    }

    if (get_driver().current_driver_state() == driver_state::DRIVER_STATE_RUNNING && loaded_project->is_loaded()) {
      drop_failed_scenes(kernel);
      activate_returning_starting_scene(kernel);
    }

    /// hard failures only (unparseable project file): soft ones drop their item and the load
    ///  carries on. nothing was resolved yet, so there are no assets to unload
    if (get_driver().current_driver_state() == driver_state::DRIVER_STATE_RUNNING &&
        loaded_project->load_failed()) {
      CORE_LOG_ERROR("Failed to load project '{}'.", last_loaded_project_file.value_or(filepath{}).string());
      loaded_project->fail_load();
      get_driver().trigger_event("project.load-failed");
    }

    if (script_rebuild_requested && get_driver().current_driver_state() == driver_state::DRIVER_STATE_RUNNING) {
      script_rebuild_requested = false;
      rebuild_script_project(kernel);
    }

    /// a state that was closed while it was running something goes now that it is not
    lua->finish_close();
    if (get_driver().current_driver_state() == driver_state::DRIVER_STATE_RUNNING && loaded_project->is_loaded()) {
      lua->tick(dt);
    }

    if (get_driver().current_driver_state() == driver_state::DRIVER_STATE_SHUTTING_DOWN &&
        loaded_project->is_unloading()) {
      const bool script_unload_complete = loaded_project->script_project_unmounted();
      const bool scene_unload_complete = loaded_project->scene_graph_unloaded();
      CORE_LOG_TRACE("[PROJECT] Script unload complete: {}", script_unload_complete);
      CORE_LOG_TRACE("[PROJECT] Scene unload complete: {}", scene_unload_complete);
      if (script_unload_complete && scene_unload_complete) {
        loaded_project->set_state(project::state::EMPTY);
        get_driver().trigger_event("project.unloaded");
      }
    }
  }

  void project_system::shutdown(driver_kernel* kernel) {
    PROFILE_SECTION("project_system::shutdown");
    OTHER_ASSERT(loaded_project != nullptr, "No project loaded in project system shutdown.");
    /// before the project: what its Lua registered is taken back while there is still
    ///  something to take it back from
    lua = nullptr;
    loaded_project = nullptr;
  }

  void project_system::open_project_lua() {
    OTHER_ASSERT(loaded_project != nullptr && lua != nullptr, "No project in the project system to run the Lua of.");
    PROFILE_SECTION("project_system::open_project_lua");
    if (subsystem<scripting_environment>::inert) {
      CORE_LOG_DEBUG("[PROJECT] Scripting is not part of this profile: the project's Lua is not run.");
      return;
    }

    lua->set_files(loaded_project->get_lua_files());
    lua->set_behavior_folders(loaded_project->get_lua_behavior_folders());
    lua->open();
  }

  void project_system::close_project_lua() {
    if (lua != nullptr) {
      lua->close();
    }
  }

  void project_system::bind_project_lua(project_lua& made) {
    PROFILE_SECTION("project_system::bind_project_lua");
    driver* host = &get_driver();
    bind_otherlib_driver_lua_functions(made.host(), host);

    /// over the driver's own, which keep what they are given for good: what a project's
    ///  state adds has to come out again when the state goes
    sol::table driver_table = made.state()["__other_native"]["__driver"];
    driver_table.set_function("add_menu_item", [&made, host](const std::string& path, const std::string& label, sol::protected_function action) -> natural_t {
      driver_ui* menus = host->find_ui();
      if (menus == nullptr) {
        CORE_LOG_DEBUG("[PROJECT] Lua: the menu item '{}/{}' was not added: this driver draws no UI.", path, label);
        return 0;
      }

      const natural_t run = made.keep(std::move(action));
      const natural_t id = menus->add_menu_item(path, label, [&made, run](natural_t) { made.call(run); });
      if (id == 0) {
        made.drop(run);
        return 0;
      }
      /// what Lua is given names the item among the state's own things, so it can take
      ///  out no item but its own
      return made.own([&made, host, id, run]() {
        if (driver_ui* still_there = host->find_ui(); still_there != nullptr) {
          still_there->remove_menu_item(id);
        }
        made.drop(run);
      });
    });
    driver_table.set_function("remove_menu_item", [&made](natural_t owned_item) -> bool {
      return made.take_back(owned_item);
    });
    driver_table.set_function("add_interface", [&made, host](const std::string& interface_name, sol::table interface_table) -> natural_t {
      const natural_t binding = host->get_interface_registry().register_interface_binding(interface_name, std::move(interface_table));
      if (binding != 0) {
        made.own([host, binding]() { host->get_interface_registry().unregister_interface_binding(binding); });
      }
      return binding;
    });
  }

  void project_system::project_lua_loaded(bool worked) {
    auto& events = *get_driver().get_event_system();
    if (worked) {
      events.trigger_event("console.info", std::format("The project's Lua ran: {} file(s).", lua->files().size()));
      events.trigger_event("project.lua-loaded");
      return;
    }
    events.trigger_event("console.error", std::format("The project's Lua did not run: {}", lua->error()));
    events.trigger_event("project.lua-failed", lua->error());
  }

  void project_system::handle_lua_command(const value& data) {
    auto& events = *get_driver().get_event_system();
    std::string asked = "list";
    if (data.type() == value_type::STRING) {
      asked = data.as_string();
    }
    if (loaded_project == nullptr || !loaded_project->is_loaded()) {
      events.trigger_event("console.error", std::string{ "No project is open." });
      return;
    }

    if (asked == "reload") {
      /// on the next tick: the command may have been run by the project's own Lua
      lua->request_reload();
      return;
    }
    if (asked != "list") {
      events.trigger_event("console.error", std::format("'lua {}' is not something the lua command does. See lua --help.", asked));
      return;
    }

    if (lua->files().empty()) {
      events.trigger_event("console.output", std::string{ "The project names no Lua files." });
      return;
    }
    std::string text = lua->is_open() ? "The project's Lua files:\n" : std::format("The project's Lua files, which did not run: {}\n", lua->error());
    for (const project_lua::file& entry : lua->files()) {
      text += std::format("  - {}{}\n", entry.shown, entry.source == project_lua::file_source::REQUIRED ? " (asked for by another)" : "");
    }
    events.trigger_event("console.output", text);
  }

  bool project_system::project_empty() const {
    OTHER_ASSERT(loaded_project != nullptr, "No project loaded in project system.");
    return loaded_project->is_empty();
  }

  bool project_system::project_loading() const {
    OTHER_ASSERT(loaded_project != nullptr, "No project loaded in project system.");
    return loaded_project->is_loading();
  }

  bool project_system::project_loaded() const {
    OTHER_ASSERT(loaded_project != nullptr, "No project loaded in project system.");
    return loaded_project->is_loaded();
  }

  bool project_system::project_unloading() const {
    OTHER_ASSERT(loaded_project != nullptr, "No project loaded in project system.");
    return loaded_project->is_unloading();
  }

  void project_system::abort_project_load() {
    OTHER_ASSERT(loaded_project != nullptr, "No project loaded in project system.");
    if (loaded_project->is_loading()) {
      loaded_project->set_state(project::state::LOAD_FAILED);
    }
    if (loaded_project->load_failed()) {
      loaded_project->fail_load();
    }
  }

  void project_system::generate_project_at(driver_kernel* kernel, const filepath& directory) {
    OTHER_ASSERT(loaded_project != nullptr, "No project loaded in project system.");
  }

  void project_system::cancel_asset_plan() {
    sibling<asset_system>(get_driver().get_kernel()).cancel_load_plan();
  }

  void project_system::request_script_rebuild() {
    script_rebuild_requested = true;
  }

  bool project_system::script_project_building() {
    OTHER_ASSERT(loaded_project != nullptr, "No project loaded in project system.");
    if (script_rebuild_requested) {
      return true;
    }

    /// the asset layer keys on the path string, and the project file may spell it with '/'
    filepath csproj = loaded_project->script_project_path();
    if (csproj.empty()) {
      return false;
    }
    csproj.make_preferred();

    /// asked of the asset layer, not tracked here: a saved source file starts builds too
    auto& assets = sibling<asset_system>(get_driver().get_kernel());
    const natural_t asset_id = assets.get_asset_id_from_path(csproj);
    if (asset_id == 0) {
      return false;
    }

    const auto state = static_cast<asset_state>(assets.get_asset_state(asset_id));
    return state != asset_state::LOADED && state != asset_state::UNLOADED && state != asset_state::ERROR_STATE;
  }

  void project_system::rebuild_script_project(driver_kernel* kernel) {
    OTHER_ASSERT(loaded_project != nullptr, "No project loaded in project system.");
    PROFILE_SECTION("project_system::rebuild_script_project");
    if (!loaded_project->is_loaded()) {
      CORE_LOG_WARN("Cannot rebuild the C# project while the project is in state {}.", loaded_project->get_state());
      return;
    }

    const opt<script_failure>& failure = loaded_project->get_script_failure();
    if (failure.has_value() && !failure->can_retry) {
      CORE_LOG_WARN("C# project '{}' was not part of this project load; reopen the project to pick it up.", failure->csproj_path.string());
      return;
    }

    const filepath csproj = loaded_project->script_project_path();
    if (csproj.empty()) {
      CORE_LOG_WARN("Project has no C# project to rebuild.");
      return;
    }
    if (!std::filesystem::exists(csproj)) {
      loaded_project->record_script_failure("C# project file does not exist", csproj.string());
      return;
    }

    /// the path a saved source file takes: the plan rebuilds the csproj, then reloads its assembly
    CORE_LOG_INFO("Rebuilding C# project '{}'", csproj.string());
    sibling<asset_system>(*kernel).file_changed(csproj);
  }

  void project_system::drop_failed_scenes(driver_kernel* kernel) {
    PROFILE_SECTION("project_system::drop_failed_scenes");
    if (failed_scene_assets.empty()) {
      return;
    }

    auto& project_scene_graph = kernel->get_core_system<scene_system>().get_scene_graph();
    for (const natural_t asset_id : failed_scene_assets) {
      /// the load plan reports a parent it never dispatched with asset id 0
      if (asset_id == 0) {
        continue;
      }

      /// only graph scenes are project scenes; a failed document node or dependency
      ///  was already logged by the asset layer and its scene still loads
      scene* s = project_scene_graph.find_scene([asset_id](const scene& sc) -> bool { return sc.asset_id == asset_id; });
      if (s == nullptr) {
        continue;
      }

      const natural_t scene_id = s->id;
      project_scene_graph.remove_scene(scene_id);
      loaded_project->drop_scene(scene_id, "scene document failed to load");
    }
    failed_scene_assets.clear();
  }

  std::string project_system::retry_scene(const std::string_view name) {
    PROFILE_SECTION("project_system::retry_scene");
    if (loaded_project == nullptr || !loaded_project->is_loaded()) {
      return "no project is open, or it is still being loaded";
    }

    const bool had_starting_scene = loaded_project->get_starting_scene_id() != 0;
    std::string why = loaded_project->retry_scene(name);
    if (!why.empty()) {
      return why;
    }
    if (!had_starting_scene) {
      returning_starting_scene = loaded_project->get_starting_scene_id();
    }
    /// it is loaded as any scene that is wanted and not loaded is
    auto& kernel = get_driver().get_kernel();
    if (kernel.has_core_system<scene_system>()) {
      kernel.get_core_system<scene_system>().scene_graph_changed();
    }
    return why;
  }

  void project_system::activate_returning_starting_scene(driver_kernel* kernel) {
    if (returning_starting_scene == 0) {
      return;
    }
    /// dropped again, or another scene was made active meanwhile: there is nothing to do
    const natural_t id = returning_starting_scene;
    if (!kernel->has_core_system<scene_system>() || loaded_project->get_starting_scene_id() != id || kernel->get_core_system<scene_system>().active_scene_id() != 0) {
      returning_starting_scene = 0;
      return;
    }
    const std::span<const project::scene> scenes = std::as_const(*loaded_project).get_scenes();
    const auto entry = std::ranges::find(scenes, id, &project::scene::scene_id);
    if (entry == scenes.end() || entry->load_state != scene_load_state::LOADED) {
      return;
    }
    returning_starting_scene = 0;
    kernel->get_core_system<scene_system>().set_scene_to_active(id);
  }

  void project_system::load_project(driver_kernel* kernel, const filepath& project_file) {
    OTHER_ASSERT(kernel != nullptr, "Kernel pointer is null in project system load_project.");
    OTHER_ASSERT(loaded_project != nullptr, "No project loaded in project system.");
    OTHER_ASSERT(std::filesystem::exists(project_file), "Project file '{}' does not exist.", project_file.string());
    OTHER_ASSERT(std::filesystem::is_regular_file(project_file), "Project file '{}' is not a regular file.", project_file.string());

    PROFILE_SECTION("project_system::load_project");
    if (loaded_project->is_loaded()) {
      CORE_LOG_ERROR("Can not load project file '{}' while other project is open.", project_file.string());
      return;
    }

    CORE_LOG_DEBUG("Begin project load: {}", project_file.string());
    failed_scene_assets.clear();
    returning_starting_scene = 0;
    /// before anything of the project is loaded: a font made from its file is kept in
    ///  the project's own folder, so that it is made once on a machine. a packaged game
    ///  has its fonts baked, and writes nothing into its own folder
    if (!subsystem<renderer_backend>::inert && !is_packaged_build()) {
      subsystem<renderer_backend>::get()->set_kept_fonts_folder(project_file.parent_path() / ".other" / "fonts");
    }
    loaded_project->set_load_every_scene(get_driver().loads_every_scene());
    loaded_project->load_from_file(kernel, project_file);
    last_loaded_project_file = project_file;
    /// where its scripts keep what they keep, from this project on
    script_storage::set_folder(script_storage::folder_for(get_driver().get_config_value<std::string>("storage.folder", ""), project_file, loaded_project->get_project_name(), is_packaged_build()));

    if (kernel->has_core_system<scene_system>()) {
      auto& scenes = kernel->get_core_system<scene_system>();
      scenes.load_project_scene_graph(*loaded_project);
    }
  }

  void project_system::unload_project(driver_kernel* kernel) {
    OTHER_ASSERT(kernel != nullptr, "Kernel pointer is null in project system unload_project.");
    OTHER_ASSERT(loaded_project != nullptr, "No project loaded in project system.");
    PROFILE_SECTION("project_system::unload_project");

    if (!loaded_project->is_loaded()) {
      return;
    }

    /// first: the scenes and scripts it may reach are about to go
    close_project_lua();
    /// what the project's program still waited for would find no function to call
    script_waits::clear();
    /// what its scripts changed and did not save is saved while its folder is still known
    script_storage::end_play();
    script_storage::set_folder({});
    /// what could not be loaded was this project's to try again
    if (kernel->has_core_system<asset_system>()) {
      kernel->get_core_system<asset_system>().get_asset_manager()->forget_failed_loads();
    }
    loaded_project->unload();
    if (!subsystem<renderer_backend>::inert) {
      subsystem<renderer_backend>::get()->set_kept_fonts_folder({});
    }
    // have to do this here because need access to scene system
    if (kernel->has_core_system<scene_system>()) {
      OTHER_ASSERT(kernel->has_core_system<asset_system>(), "Asset system is not available in the kernel.");
      auto& assets = kernel->get_core_system<asset_system>();
      auto& scenes = kernel->get_core_system<scene_system>();
      auto& project_scene_graph = scenes.get_scene_graph();
      for (auto& data : loaded_project->get_scenes()) {
        /// a scene the graph did not want loaded has nothing to unload
        natural_t id = data.scene_id;
        if (!project_scene_graph.has_scene(id)) {
          continue;
        }
        scene* s = project_scene_graph.find_scene(id);
        OTHER_ASSERT(s != nullptr, "Scene with ID '{}' not found in project scene graph.", id);

        assets.begin_asset_unload(s->asset_id);
      }
    }
  }

  bool project_system::is_project_empty() const {
    OTHER_ASSERT(loaded_project != nullptr, "No project loaded in project system.");
    return loaded_project->is_empty();
  }

  bool project_system::is_project_loading() const {
    OTHER_ASSERT(loaded_project != nullptr, "No project loaded in project system.");
    return loaded_project->is_loading();
  }

  bool project_system::is_project_unloading() const {
    OTHER_ASSERT(loaded_project != nullptr, "No project loaded in project system.");
    return loaded_project->is_unloading();
  }

  bool project_system::is_project_loaded() const {
    OTHER_ASSERT(loaded_project != nullptr, "No project loaded in project system.");
    return loaded_project->is_loaded();
  }

  void project_system::project_file_changed() {
    PROFILE_SECTION("project_system::project_file_changed");
    ++file_revision;
    /// a project that is still loading or on its way out reads the file itself, or not at all
    if (loaded_project == nullptr || !loaded_project->is_loaded() || !last_loaded_project_file.has_value()) {
      return;
    }
    /// the scene that is active, and the one a stop goes back to, stay whatever the file says
    ostd::vector<natural_t> held;
    scene_system* scenes = get_driver().get_kernel().has_core_system<scene_system>() ? &get_driver().get_kernel().get_core_system<scene_system>() : nullptr;
    if (scenes != nullptr) {
      for (const natural_t id : { scenes->active_scene_id(), scenes->play_began_in_scene() }) {
        if (id != 0) {
          held.push_back(id);
        }
      }
    }
    loaded_project->refresh_from_file(*last_loaded_project_file, held);
    /// its scenes and its edges may have changed, and with them what is to be loaded
    if (scenes != nullptr) {
      scenes->let_go_of_scenes(loaded_project->take_scenes_that_left());
      scenes->scene_graph_changed();
    }

    if (!std::ranges::equal(loaded_project->get_lua_files(), lua->named_files()) || !std::ranges::equal(loaded_project->get_lua_behavior_folders(), lua->behavior_folders())) {
      CORE_LOG_INFO("[PROJECT] The project file changed on disk: it names other Lua files, which are run again.");
      lua->set_files(loaded_project->get_lua_files());
      lua->set_behavior_folders(loaded_project->get_lua_behavior_folders());
      lua->request_reload();
    }
  }

  void project_system::handle_project_event(driver_kernel* kernel, const project_event_data& data) {
    PROFILE_SECTION("project_system::handle_project_event");
    CORE_LOG_DEBUG("Received project event '{}' for project '{}' at path '{}'", data.type, data.project_name, data.project_path);

    std::string type = data.type;
    if (type == "load") {
      /// \todo refactor this to something more robust to check lots of possible project files
      const opt<filepath> project_file = project::find_project_file(data.project_path);
      if (!project_file.has_value()) {
        CORE_LOG_ERROR("Project path '{}' is not a project file, nor a directory with a same-named .toml or .oproj file, for project load event.", data.project_path);
        return;
      }

      load_project(kernel, *project_file);
    } else if (type == "save") {
      // handle_save_project(kernel, data);
    }
  }

  void project_system::handle_new_project(driver_kernel* kernel, const value& data) {
    get_driver().on_create_project();
  }

  void project_system::handle_open_project(driver_kernel* kernel, const value& data) {
    sibling<rendering_system>(*kernel).show_open_file_dialog(&detail::open_project_callback, &get_driver(), 0);
  }

  void project_system::handle_save_project(driver_kernel* kernel, const value& data) {
  }

  void project_system::handle_script_project_loaded(driver_kernel* kernel, const value& data) {
    OTHER_ASSERT(loaded_project != nullptr, "No project loaded in project system.");
    OTHER_ASSERT(data.type() == value_type::UINT64, "Expected asset ID as uint64 in script project loaded event data.");
    PROFILE_SECTION("project_system::handle_script_project_loaded");

    CORE_LOG_DEBUG("Script project loaded. Project state: {}", loaded_project->get_state());
    if (loaded_project->is_loading()) {
      natural_t asset_id = data;
      opt<filepath> script = sibling<asset_system>(*kernel).get_local_asset_path(asset_id);
      if (!script.has_value()) {
        CORE_LOG_ERROR("Failed to get local asset path for loaded script project asset with ID: {}", asset_id);
        return;
      }
      OTHER_ASSERT(std::filesystem::exists(script.value()), "Local asset path '{}' for loaded script project asset with ID {} does not exist.", script.value().string(), asset_id);
    } else {
      CORE_LOG_WARN("Unimplemented handling of script project asset loaded event in project", loaded_project->get_state());
    }
  }

  void project_system::handle_script_project_load_failed(driver_kernel* kernel, const value& data) {
    OTHER_ASSERT(loaded_project != nullptr, "No project loaded in project system.");
    OTHER_ASSERT(data.type() == value_type::UINT64, "Expected asset ID as uint64 in script project load failed event data.");
    PROFILE_SECTION("project_system::handle_script_project_load_failed");

    CORE_LOG_DEBUG("Script project load failed. Project state: {}", loaded_project->get_state());
    if (!loaded_project->is_loading() && !loaded_project->is_loaded()) {
      CORE_LOG_WARN("Unimplemented handling of script project asset load failed event in project for project state {}", loaded_project->get_state());
      return;
    }

    natural_t asset_id = data;
    opt<filepath> script = sibling<asset_system>(*kernel).get_local_asset_path(asset_id);

    /// id 0 is a csproj the plan never built because something it depends on failed
    const bool build_ran = asset_id != 0 && script.has_value();
    const std::string_view reason = build_ran ? "C# project failed to build" : "a dependency of the C# project failed to load";
    const std::string details = build_ran ? project_tool::read_build_log(*script) : std::string{};

    if (loaded_project->is_loading() && loaded_project->expects_script_project()) {
      loaded_project->drop_script_project(reason, details);
    } else if (build_ran || !loaded_project->get_script_failure().has_value()) {
      /// already dropped, or past load (hot reload, a requested rebuild): there is nothing new to
      ///  drop. an event with no build behind it never replaces what a build reported
      loaded_project->record_script_failure(reason, details);
    }

    if (!script.has_value()) {
      CORE_LOG_ERROR("Failed to get local asset path for script project asset with ID: {} that failed to load", asset_id);
      return;
    }

    CORE_LOG_ERROR("Failed to load script project asset with ID: {} at path '{}'", asset_id, script.value().string());
  }

  void project_system::handle_script_source_loaded(driver_kernel* kernel, const value& data) {
    OTHER_ASSERT(loaded_project != nullptr, "No project loaded in project system.");
    OTHER_ASSERT(data.type() == value_type::UINT64, "Expected asset ID as uint64 in script source loaded event data.");
    PROFILE_SECTION("project_system::handle_script_source_loaded");

    natural_t asset_id = data;
    opt<filepath> script_source_path = sibling<asset_system>(*kernel).get_local_asset_path(asset_id);

    if (!script_source_path.has_value()) {
      CORE_LOG_ERROR("Failed to get local asset path for loaded script source asset with ID: {}", asset_id);
      return;
    }
    OTHER_ASSERT(std::filesystem::exists(script_source_path.value()), "Local asset path '{}' for loaded script source asset with ID {} does not exist.", script_source_path.value().string(), asset_id);
    CORE_LOG_DEBUG("Script source loaded with path '{}' for asset ID {}", script_source_path.value().string(), asset_id);

    CORE_LOG_DEBUG("Script source loaded. Project State: {}", loaded_project->get_state());
    if (loaded_project->is_loading()) {
      loaded_project->add_built_script(script_source_path.value());
    } else if (loaded_project->is_loaded()) {
      /// hot reload: the plan just refreshed the project assembly artifact
      if (loaded_project->refresh_built_script(script_source_path.value())) {
        get_driver().trigger_event("project.assembly-refreshed");  /// instance-refresh consumers
      }
    } else {
      CORE_LOG_WARN("Unimplemented handling of script source asset loaded event in project for project state {}", loaded_project->get_state());
    }
  }

  void project_system::handle_script_source_load_failed(driver_kernel* kernel, const value& data) {
    OTHER_ASSERT(loaded_project != nullptr, "No project loaded in project system.");
    OTHER_ASSERT(data.type() == value_type::UINT64, "Expected asset ID as uint64 in script source load failed event data.");
    PROFILE_SECTION("project_system::handle_script_source_load_failed");
    natural_t asset_id = data;
    CORE_LOG_ERROR("Failed to load script source asset with ID: {}", asset_id);

    /// id 0 is a slot the plan never dispatched: the csproj failed and its own event reports
    ///  it. a real id is an assembly that built but would not load, which never mounts
    if (asset_id == 0) {
      return;
    }

    const opt<filepath> assembly = sibling<asset_system>(*kernel).get_local_asset_path(asset_id);
    const std::string_view reason = "the built assembly failed to load";
    const std::string details = assembly.has_value() ? std::format("Could not load '{}'. The editor log has the loader's error.", assembly->string()) : std::string{};

    if (loaded_project->is_loading() && loaded_project->expects_script_project()) {
      loaded_project->drop_script_project(reason, details);
    } else if (loaded_project->is_loaded() && assembly.has_value() && assembly->stem() == loaded_project->script_project_path().stem()) {
      /// the csproj's own assembly only: other script sources can load, and fail, after the project has
      loaded_project->record_script_failure(reason, details);
    }
  }

  void project_system::handle_script_source_unloaded(driver_kernel* kernel, const value& data) {
    OTHER_ASSERT(loaded_project != nullptr, "No project loaded in project system.");
    OTHER_ASSERT(data.type() == value_type::UINT64, "Expected asset ID as uint64 in script source unloaded event data.");
    PROFILE_SECTION("project_system::handle_script_source_unloaded");

    natural_t asset_id = data;
    opt<filepath> script_source_path = sibling<asset_system>(*kernel).get_local_asset_path(asset_id);

    if (!script_source_path.has_value()) {
      CORE_LOG_ERROR("Failed to get local asset path for unloaded script source asset with ID: {}", asset_id);
      return;
    }
    /// the file may be gone by now: a build that replaces an assembly removes it first, and
    ///  detaching what was loaded from it does not need it
    CORE_LOG_DEBUG("Script source unloaded with path '{}' for asset ID {}", script_source_path.value().string(), asset_id);

    CORE_LOG_DEBUG("Script source unloaded. Project State: {}", loaded_project->get_state());
    if (loaded_project->is_unloading()) {
      loaded_project->remove_built_script(script_source_path.value());
    } else if (loaded_project->is_loaded()) {
      loaded_project->begin_assembly_refresh(script_source_path.value());  /// unload half of a refresh
    } else {
      CORE_LOG_WARN("Unimplemented handling of script source asset unloaded event in project for project state {}", loaded_project->get_state());
    }
  }

  void project_system::handle_script_file_loaded(driver_kernel* kernel, const value& data) {
    OTHER_ASSERT(loaded_project != nullptr, "No project loaded in project system.");
    OTHER_ASSERT(data.type() == value_type::UINT64, "Expected asset ID as uint64 in script file loaded event data.");
    PROFILE_SECTION("project_system::handle_script_file_loaded");

    natural_t asset_id = data;
    opt<filepath> script_file_path = sibling<asset_system>(*kernel).get_local_asset_path(asset_id);

    if (!script_file_path.has_value()) {
      CORE_LOG_ERROR("Failed to get local asset path for loaded script file asset with ID: {}", asset_id);
      return;
    }
    OTHER_ASSERT(std::filesystem::exists(script_file_path.value()), "Local asset path '{}' for loaded script file asset with ID {} does not exist.", script_file_path.value().string(), asset_id);
    CORE_LOG_DEBUG("Script file loaded with path '{}' for asset ID {}", script_file_path.value().string(), asset_id);

    loaded_project->add_script_file(script_file_path.value());
  }

  void project_system::handle_script_file_unloaded(driver_kernel* kernel, const value& data) {
    OTHER_ASSERT(loaded_project != nullptr, "No project loaded in project system.");
    OTHER_ASSERT(data.type() == value_type::UINT64, "Script file unloaded event data must be of type UINT64.");
    PROFILE_SECTION("project_system::handle_script_file_unloaded");

    natural_t asset_id = data;
    auto script_file_path = sibling<asset_system>(*kernel).get_local_asset_path(asset_id);
    if (!script_file_path.has_value()) {
      CORE_LOG_ERROR("Failed to get local asset path for unloaded script file asset with ID: {}", asset_id);
      return;
    }
    OTHER_ASSERT(std::filesystem::exists(script_file_path.value()), "Local asset path '{}' for unloaded script file asset with ID {} does not exist.", script_file_path.value().string(), asset_id);
    CORE_LOG_DEBUG("Script file unloaded with path '{}' for asset ID {}", script_file_path.value().string(), asset_id);

    loaded_project->remove_script_file(script_file_path.value());
  }

  void project_system::load_plugin(const std::string& plugin_name, const filepath& plugin_path) {
    OTHER_ASSERT(std::filesystem::exists(plugin_path), "Plugin file '{}' does not exist.", plugin_path.string());
    OTHER_ASSERT(std::filesystem::is_regular_file(plugin_path), "Plugin file '{}' is not a regular file.", plugin_path.string());
    // clang-format off
    OTHER_ASSERT(plugin_path.extension() == ".dll" || plugin_path.extension() == ".so" || plugin_path.extension() == ".dylib", 
                 "Plugin file '{}' does not have a valid dynamic library extension.", plugin_path.string());
    // clang-format on
    PROFILE_SECTION("project_system::load_plugin");

    CORE_LOG_DEBUG("Loading project plugin: '{}' @ {}", plugin_name, plugin_path.string());
    auto* lib = plugin::load_plugin_library(plugin_path.string());
    if (lib == nullptr) {
      CORE_LOG_ERROR("Failed to load project plugin library: {}", plugin_path.string());
      return;
    }

    auto& driver_kernel = get_driver().get_kernel();
    driver_kernel.register_project_plugin(plugin_path, lib);
  }

  void project_system::unload_plugins() {
    get_driver().get_kernel().unload_project_plugins();
  }

}  // namespace other