/**
 * \file driver/systems/project_system.hpp
 **/
#ifndef OTHERLIB_DRIVER_SYSTEMS_PROJECT_SYSTEM_HPP
#define OTHERLIB_DRIVER_SYSTEMS_PROJECT_SYSTEM_HPP

#include <toml++/toml.hpp>

#include "core/defines.hpp"
#include "core/value.hpp"

#include "driver/systems/core_system.hpp"
#include "project/project.hpp"
#include "project/project_lua.hpp"

namespace other {

  class OTHER_CLASS project_system : public core_system<project_system> {
   public:
    project_system(driver* driver_instance)
        : core_system(driver_instance, driver_system_type::PROJECT_DRIVER_SYSTEM) {}
    virtual ~project_system() = default;

    std::string name() const override { return "Project System"; }

    void initialize(driver_kernel* kernel) override;
    void tick(driver_kernel* kernel, double dt) override;
    void shutdown(driver_kernel* kernel) override;

    bool project_empty() const;
    bool project_loading() const;
    bool project_loaded() const;
    bool project_unloading() const;
    void abort_project_load();

    void generate_project_at(driver_kernel* kernel, const filepath& directory);
    void load_project(driver_kernel* kernel, const filepath& project_file);
    void unload_project(driver_kernel* kernel);
    bool is_project_empty() const;
    bool is_project_loading() const;
    bool is_project_unloading() const;
    bool is_project_loaded() const;

    void handle_project_event(driver_kernel* kernel, const project_event_data& data);

    /// rebuilds the C# project on the next tick; callers are usually mid-frame in a ui window
    void request_script_rebuild();
    /// a build of the csproj is requested or in flight
    bool script_project_building();

    inline const opt<filepath>& get_project_file() const {
      return last_loaded_project_file;
    }

    /// tries a scene the open project dropped again: it is put back among the project's
    ///  scenes and loaded as its turn comes. empty when it was put back; otherwise why not
    std::string retry_scene(const std::string_view name);

    /// the open project's file changed on disk and has stopped changing: a loaded project
    ///  re-reads what it can take as it is
    void project_file_changed();
    /// goes up each time that happens, for whoever shows what the file says
    inline uint64_t project_file_revision() const { return file_revision; }

    /// runs the Lua files the loaded project names, in a Lua state of their own. the driver
    ///  asks for it once the starting scene is active
    void open_project_lua();
    void close_project_lua();
    inline bool has_project_lua() const { return lua != nullptr; }
    inline project_lua& get_project_lua() {
      OTHER_ASSERT(lua != nullptr, "The project system has no project Lua: it is not initialized.");
      return *lua;
    }

    /// false before the system is initialized and after it is shut down
    inline bool has_project() const { return loaded_project != nullptr; }
    inline project& get_project() {
      OTHER_ASSERT(loaded_project != nullptr, "No project loaded in project system.");
      return *loaded_project;
    }

   private:
    friend class project;

    opt<filepath> next_project_file_to_load;
    opt<filepath> last_loaded_project_file;
    bool config_project_attempted = false;
    bool script_rebuild_requested = false;
    uint64_t file_revision = 0;
    scope<project> loaded_project = nullptr;
    scope<project_lua> lua = nullptr;

    /// asset ids from scene.asset-load-failed; their scenes are dropped on the next tick
    ostd::vector<natural_t> failed_scene_assets;
    /// a starting scene that was dropped and is tried again: made active once it is
    ///  loaded, while no other scene is
    natural_t returning_starting_scene = 0;

    void drop_failed_scenes(driver_kernel* kernel);
    void activate_returning_starting_scene(driver_kernel* kernel);
    void rebuild_script_project(driver_kernel* kernel);
    void cancel_asset_plan();

    void handle_new_project(driver_kernel* kernel, const value& data);
    void handle_open_project(driver_kernel* kernel, const value& data);
    void handle_save_project(driver_kernel* kernel, const value& data);

    void handle_script_project_loaded(driver_kernel* kernel, const value& data);
    void handle_script_project_load_failed(driver_kernel* kernel, const value& data);
    void handle_script_source_loaded(driver_kernel* kernel, const value& data);
    void handle_script_source_load_failed(driver_kernel* kernel, const value& data);
    void handle_script_source_unloaded(driver_kernel* kernel, const value& data);
    void handle_script_file_loaded(driver_kernel* kernel, const value& data);
    void handle_script_file_unloaded(driver_kernel* kernel, const value& data);

    void bind_project_lua(project_lua& made);
    void project_lua_loaded(bool worked);
    void handle_lua_command(const value& data);

    void load_plugin(const std::string& plugin_name, const filepath& plugin_path);
    void unload_plugins();
  };

}  // namespace other

#endif  // OTHERLIB_DRIVER_SYSTEMS_PROJECT_SYSTEM_HPP