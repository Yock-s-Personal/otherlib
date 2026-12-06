/**
 * \file driver/systems/asset_system.hpp
 **/
#ifndef OTHERLIB_DRIVER_SYSTEMS_ASSET_SYSTEM_HPP
#define OTHERLIB_DRIVER_SYSTEMS_ASSET_SYSTEM_HPP

#include "core/scope.hpp"
#include "file/settled_changes.hpp"

#include "renderer/pipeline_definition.hpp"

#include "driver/systems/core_system.hpp"

#include "asset/asset_database.hpp"
#include "asset/asset_handler.hpp"

namespace other {

  class scene;

  class OTHER_CLASS asset_system : public core_system<asset_system> {
   public:
    asset_system(driver* driver_instance)
        : core_system(driver_instance, driver_system_type::ASSET_DRIVER_SYSTEM) {}
    virtual ~asset_system() = default;

    std::string name() const override { return "Asset System"; }

    void initialize(driver_kernel* kernel) override;
    void tick(driver_kernel* kernel, double dt) override;
    void shutdown(driver_kernel* kernel) override;

    void resolve_and_load_roots(std::span<const filepath> roots);
    /// for an open project whose scenes come and go: loads what the new roots reach and
    ///  unloads what only the old ones did
    void change_roots(std::span<const filepath> roots);
    /// structural watch signal (created/deleted/unknown path) routed to the resolver
    void file_changed(const filepath& path);
    /// a watched file changed, appeared or went. nothing reacts until it has stopped
    ///  changing: a build replaces its output in steps, and a file caught between two of
    ///  them is missing or half written
    void note_file_change(const filepath& path);
    /// for a project that is about to unmount: nothing more is dispatched from its load plan
    void cancel_load_plan();

    natural_t begin_asset_load(const filepath& asset_path);
    void begin_asset_unload(natural_t asset_id);

    void reload_asset(natural_t asset_id);
    /// loads a file's asset again, whether it is loaded or its last load failed. false
    ///  when there is nothing of that file to load again
    bool load_again(const filepath& path);

    natural_t add_model_source_asset(const std::string& name, const std::span<const vertex> vertices, const std::span<const index> indices);
    natural_t add_texture_asset(const std::string& name, const glm::ivec2& size, const std::span<const uint8_t> pixels, const texture_importer::texture_settings& settings);
    bool update_texture_asset(natural_t asset_id, const glm::ivec4& rect, const std::span<const uint8_t> pixels);
    natural_t add_scene_asset(scene* scene_ptr, opt<filepath> scene_path = std::nullopt);
    natural_t add_rendering_pipeline_asset(const std::string_view name, const pipeline_definition& definition);
    void begin_full_unload();

    asset* get_asset(natural_t asset_id);
    asset* get_asset_by_virtual_path(const filepath& virtual_path);
    /// the path a scene saves the asset by. empty for an asset there is none of
    std::string saved_path_of(natural_t asset_id);
    /// to be called only inside 'assets.new-asset-(un)loaded' or various 'xxx.asset-(un)loaded' events.
    asset_handler::pipeline_context* get_asset_pipeline_context(natural_t asset_id);

    scope<asset_handler>& get_asset_manager();

    natural_t get_asset_hash(natural_t asset_id) const;
    natural_t get_asset_state(natural_t asset_id) const;
    natural_t get_asset_id_from_path(const filepath& path) const;

    opt<filepath> get_local_asset_path(natural_t asset_id) const;
    opt<filepath> get_virtual_asset_path(natural_t asset_id) const;

    inline bool is_asset_extension(const std::string_view extension) const {
      return asset_mgr->is_asset_extension(extension);
    }

    ostd::vector<asset*> get_assets_of_type(asset::type type) const;

    /// the files the open project has, and the engine's own, by folder and by kind. null
    ///  unless the driver's config asks for it with `[filesystem] asset-database`: an
    ///  editor does, a game does not
    asset_database* get_asset_database() { return database.get(); }

   private:
    scope<asset_handler> asset_mgr = nullptr;

    scope<asset_database> database = nullptr;
    /// the project folder the database has as a root. empty with no project open
    filepath database_project_folder;
    /// the database's roots are the open project's folder and the engine's resources
    void follow_project_with_database();

    /// watching is opt-in (editor); runtimes assume static assets
    bool watch_assets = false;
    double watch_interval = 0.25;
    double watch_accumulator = 0.0;
    settled_changes changed_files;

    /// what a scene's paths and ids were found to be this frame, forgotten at the next
    ///  tick: a scene made or saved asks for the same few assets once an object, all in
    ///  one frame, and nothing kept longer can go stale
    ostd::unordered_map<std::string, natural_t> resolved_this_frame;
    ostd::unordered_map<natural_t, std::string> saved_paths_this_frame;

    /// how often what a script let go is asked for again while a component has it
    static constexpr double kSweepInterval = 0.5;
    double sweep_accumulator = 0.0;

    /// set by begin_full_unload; the all-assets-unloaded event is owed once it has drained
    bool full_unload_requested = false;
    bool full_unload_confirmed = false;

    void mount_mounts(driver_kernel* kernel);
    void push_watch_filters();

    void handle_ls_event(driver_kernel* kernel, const value& data);
    void handle_ls_assets_event(driver_kernel* kernel, const value& data);
  };

}  // namespace other

#endif  // OTHERLIB_DRIVER_SYSTEMS_ASSET_SYSTEM_HPP