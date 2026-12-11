/**
 * \file asset/asset_handler.hpp
 **/
#ifndef OTHER_SCENE_ASSET_ASSET_HANDLER_HPP
#define OTHER_SCENE_ASSET_ASSET_HANDLER_HPP

#include <algorithm>
#include <deque>
#include <queue>
#include <string_view>
#include <unordered_set>
#include <utility>

#include "core/defines.hpp"
#include "core/job_system.hpp"
#include "core/state_machine.hpp"
#include "event/event_system.hpp"
#include "file/file_watcher.hpp"

#include "asset/asset.hpp"
#include "asset/asset_pipeline.hpp"
#include "asset/asset_resolver.hpp"

namespace other {
  namespace detail {

    static inline int32_t get_concurrency_limit() {
      int32_t concurrency = std::thread::hardware_concurrency();
      return concurrency > 0 ? concurrency : 4;
    }

  }  // namespace detail

  struct pipeline_definition;
  struct material;
  struct audio_clip;
  struct animation_clip;

  class scene;

  enum asset_state {
    LOADING = 0,
    LOADED,

    OUT_OF_DATE,
    REFRESHING_UNLOAD,
    REFRESHING_LOAD,

    UNLOADING,
    UNLOADED,

    ERROR_STATE,

    INVALID_STATE,
    NUM_STATES = INVALID_STATE,
  };

  enum asset_event {
    LOAD_REQUESTED = 0,
    LOAD_COMPLETED,
    LOAD_FAILED,

    TIMESTAMP_UPDATED,
    REFRESH_REQUESTED,
    REFRESH_COMPLETED,
    REFRESH_FAILED,

    UNLOAD_REQUESTED,
    UNLOAD_COMPLETED,
    UNLOAD_FAILED,

    NUM_EVENTS,
  };

  class asset_state_machine : public state_machine<asset_state, asset_event> {
   public:
    asset_state_machine()
        : state_machine<asset_state, asset_event>(asset_state::UNLOADED) {
      add_transition(asset_state::UNLOADED, asset_event::LOAD_REQUESTED, asset_state::LOADING);

      add_transition(asset_state::LOADING, asset_event::LOAD_COMPLETED, asset_state::LOADED);
      add_transition(asset_state::LOADING, asset_event::LOAD_FAILED, asset_state::ERROR_STATE);

      add_transition(asset_state::LOADED, asset_event::UNLOAD_REQUESTED, asset_state::UNLOADING);
      add_transition(asset_state::LOADED, asset_event::TIMESTAMP_UPDATED, asset_state::OUT_OF_DATE);
      add_transition(asset_state::LOADED, asset_event::REFRESH_REQUESTED, asset_state::REFRESHING_UNLOAD);

      add_transition(asset_state::OUT_OF_DATE, asset_event::REFRESH_REQUESTED, asset_state::REFRESHING_UNLOAD);
      add_transition(asset_state::OUT_OF_DATE, asset_event::UNLOAD_REQUESTED, asset_state::UNLOADING);

      add_transition(asset_state::REFRESHING_UNLOAD, asset_event::UNLOAD_COMPLETED, asset_state::REFRESHING_LOAD);
      add_transition(asset_state::REFRESHING_UNLOAD, asset_event::UNLOAD_FAILED, asset_state::ERROR_STATE);

      add_transition(asset_state::REFRESHING_LOAD, asset_event::LOAD_REQUESTED, asset_state::LOADING);
      add_transition(asset_state::REFRESHING_LOAD, asset_event::LOAD_FAILED, asset_state::ERROR_STATE);

      add_transition(asset_state::UNLOADING, asset_event::UNLOAD_COMPLETED, asset_state::UNLOADED);
      add_transition(asset_state::UNLOADING, asset_event::UNLOAD_FAILED, asset_state::ERROR_STATE);
    }
    ~asset_state_machine() = default;
  };

  class asset_handler {
   public:
    asset_handler(event_system& events, job_system& jobs, const std::string_view asset_mount = "assets")
        : events(events), jobs(jobs), default_mount(asset_mount) {
    }
    ~asset_handler() = default;

    job_system& get_job_system() { return jobs; }

    /// a script project's build, on a thread that may wait for the process
    ref<job> build_script_project(const filepath& project);
    /// the build of a project that was a root, begun before the roots were read: its load
    ///  takes it and does not build again. null when none was begun
    ref<job> take_early_build(const filepath& project);

    bool idle() const { return asset_pipelines.empty(); }
    bool empty() const { return all_assets.empty() && idle(); }

    void begin_unload();
    void update_pipelines();

    using load_completion_callback = std::function<void(asset*)>;
    using load_error_callback = std::function<void(asset*)>;

    void resolve_roots(std::span<const filepath> roots);
    /// the same for roots that changed while their project is open: what the new roots
    ///  reach and is not loaded is loaded, what only the old ones reached is unloaded, and
    ///  what both reach is left as it is
    void change_roots(std::span<const filepath> roots);
    void re_resolve(const filepath& changed);
    /// stops the plan dispatching anything further; loads already in flight still finish
    void cancel_plan();

    natural_t load_asset(const filepath& file_path, load_completion_callback on_complete = nullptr);
    natural_t load_asset(const std::string_view engine_path, load_completion_callback on_complete = nullptr);
    /// a mesh a script made, whole or in parts that each have a material. its name is its
    ///  asset: made again once loaded, the new one takes its place in the renderer within
    ///  the call, and 0 comes back if it has no triangles. main thread only
    natural_t add_model_source_asset(const std::string& name, const std::span<const vertex> vertices, const std::span<const index> indices, const std::span<const mesh_part> parts = {});
    /// a texture a script made, rgba8 row by row. its name is its asset: made again once
    ///  loaded its pixels are changed where they are, and 0 comes back if that failed. main thread only
    natural_t add_texture_asset(const std::string& name, const glm::ivec2& size, const std::span<const uint8_t> pixels, const texture_importer::texture_settings& settings);
    /// writes a rectangle (x, y, width, height) of a loaded texture a script made. false while
    ///  it is not loaded: the whole of it is given to add_texture_asset then
    bool update_texture_asset(natural_t asset_id, const glm::ivec4& rect, const std::span<const uint8_t> pixels);
    /// a material a script made. it is the renderer's at once, so a value of it can be set in
    ///  the call after; made again under its name it is the same asset with the values given
    natural_t add_material_asset(const std::string& name, material mat);
    /// a sound a script made from samples. the audio has it when this returns. made again
    ///  under its name it is the same asset, and what plays the one before is stopped: a
    ///  voice reads its clip's own samples. 0 where no audio runs. main thread only
    natural_t add_audio_asset(const std::string& name, audio_clip&& clip);
    /// an animation clip a script made from keys. the renderer has it when this returns.
    ///  made again under its name it is the same asset with the keys given, and what plays
    ///  it goes on with them. 0 with no renderer to hold it. main thread only
    natural_t add_animation_asset(const std::string& name, animation_clip&& clip);
    /// the path an asset made in memory under that name is held by, made or not
    std::string memory_asset_path(asset::type kind, const std::string_view name) const;
    natural_t add_scene_asset(scene* scene_ptr, opt<filepath> scene_path = std::nullopt);
    natural_t add_rendering_pipeline_asset(const std::string_view name, const pipeline_definition& definition);
    void unload_asset(natural_t asset_id);

    void reload_asset(natural_t asset_id);

    /// a file whose last load failed. kept until the file is asked for again, or until
    ///  the failures are forgotten with the project they were in
    struct failed_load {
      filepath path;
      asset::type kind = asset::type::EMPTY;
      /// what the loader said, where it said anything
      std::string reason;
      natural_t path_hash = 0;
    };
    inline std::span<const failed_load> get_failed_loads() const { return failed_loads; }
    bool load_failed(const filepath& path) const;
    void forget_failed_loads();
    /// loads a file's asset again, as a change of the file on disk does: one that is
    ///  loaded is reloaded, one whose last load failed is asked for anew. false for a file
    ///  that is neither, for one on its way in or out, and for a scene that failed, which
    ///  its project tries again
    bool load_again(const filepath& path);

    /// -- a script's hold: what a script loads is kept for as long as it holds it

    /// the file's asset, held once more, its load begun if nothing has begun it. 0 with
    ///  why when there is no such file or it is of another kind than the one asked for.
    ///  a hold that is no script's (an asset's on what it loads) is not a play's to drop
    natural_t hold_asset(const filepath& file_path, asset::type kind, std::string* why = nullptr, bool by_script = true);
    /// one hold fewer; false when there was none. when the last goes, an asset whose load
    ///  a hold began is unloaded, unless a root reaches it or a component still has it:
    ///  then it goes when no component has (sweep_released). an asset that was loaded
    ///  before it was held is left to whatever loaded it
    bool release_hold(natural_t asset_id, bool by_script = true);
    size_t holds_on(natural_t asset_id) const;
    /// holds taken from now until drop_play_holds are a play's
    void begin_play_holds();
    /// the play ended: the holds its scripts left are let go. what they were on
    ostd::vector<natural_t> drop_play_holds();
    /// asked of an asset that was let go: whether a component of a loaded scene has it
    void set_named_check(std::function<bool(natural_t)> named) { still_named = std::move(named); }
    /// unloads what was let go and no component has any more. nothing to do when nothing
    ///  was let go while a component had it
    void sweep_released();
    bool has_released() const { return !released.empty(); }

    asset* get_asset(natural_t asset_id);
    asset* get_asset_by_virtual_path(const filepath& virtual_path);
    /// the asset made in memory that is held under the path (memory_asset_path). 0 for a
    ///  path none is held under, and for one that is being let go
    natural_t memory_asset_at(const std::string_view path);
    ostd::vector<asset*> get_assets_of_type(asset::type type);

    std::span<const natural_t> get_all_asset_ids() const;

    /// checks if asset is ready for use
    inline bool asset_loaded(natural_t asset_id) const {
      return loaded_assets.find(asset_id) != loaded_assets.end();
    }
    /// checks if asset is currently loading
    inline bool asset_loading(natural_t asset_id) const {
      auto it = asset_pipelines.find(asset_id);
      return it != asset_pipelines.end();
    }
    /// checks if asset exists in system, usable or not
    inline bool asset_exists(natural_t asset_id) const {
      return asset_states.find(asset_id) != asset_states.end() || was_unloaded(asset_id);
    }
    /// goes up when an asset begins to exist, is loaded, is unloaded or is gone: what
    ///  asset_exists, asset_loaded and get_asset_hash said before it moved they say now
    uint64_t tables_changed_count() const { return table_changes; }

    inline bool all_assets_unloaded() const {
      return loaded_assets.empty() && asset_pipelines.empty();
    }

    void set_default_mount(const std::string_view mount_name) { default_mount = mount_name; }

    asset_state get_asset_state(natural_t asset_id) const;
    asset_state get_asset_state_by_path_hash(natural_t path_hash) const;
    natural_t get_asset_hash(natural_t asset_id) const;
    natural_t get_asset_id_from_path(const filepath& path) const;
    natural_t get_asset_id_by_path_hash(natural_t path_hash) const;
    opt<filepath> get_local_asset_path(natural_t asset_id) const;
    opt<filepath> get_virtual_asset_path(natural_t asset_id) const;

    const asset* get_loaded_asset(natural_t asset_id) const;
    ostd::vector<natural_t> get_all_tracked_ids() const;

    void execute_plan();
    void dispatch_slot(uint32_t slot);

    void on_planned_child_loaded(natural_t stable_id);
    void on_planned_child_failed(natural_t stable_id, const std::string_view error_msg);

    size_t get_num_loading_assets() const { return asset_pipelines.size(); }
    size_t get_num_loaded_assets() const { return loaded_assets.size(); }
    size_t get_num_assets_in_flight() const { return asset_pipelines.size() + loaded_assets.size(); }

    size_t get_num_pending_unloads() const { return pending_unloads.size(); }

    inline bool is_asset_extension(const std::string_view extension) const {
      return asset_pipeline::is_extension_supported(extension);
    }

    struct pipeline_context {
      scope<asset_pipeline> pipeline = nullptr;
      asset loading_asset;
      load_completion_callback on_complete = nullptr;
      load_error_callback on_error = nullptr;
    };

    /// to be called only inside 'assets.new-asset-(un)loaded' or various 'xxx.asset-(un)loaded' events.
    asset_handler::pipeline_context* get_asset_pipeline_context(natural_t asset_id);

    inline natural_t runtime_id(natural_t stable_id) const {
      const auto it = runtime_by_stable.find(stable_id);
      return it != runtime_by_stable.end() ?
        it->second :
        0;
    }

    inline bool in_snapshot(natural_t stable_id) const {
      return snapshot.find(stable_id) != nullptr;
    }

    inline std::span<const manifest_domain> manifest_domains() const {
      return resolver.manifest_domains();
    }

   private:
    friend class asset_pipeline;

    struct load_plan {
      ostd::vector<uint32_t> remaining_children;
      ostd::vector<bool> failed;
      ostd::vector<bool> pending;
    };
    load_plan plan;

    asset_resolver resolver;
    dependency_snapshot snapshot;

    event_system& events;
    job_system& jobs;

    ostd::map<natural_t, pipeline_context> asset_pipelines;
    ostd::queue<natural_t> successful_pipelines;
    ostd::queue<natural_t> failed_pipelines;

    ostd::vector<natural_t> all_assets;
    ostd::unordered_map<natural_t, asset> loaded_assets;
    ostd::unordered_map<natural_t, asset> unloaded_assets;
    ostd::unordered_map<natural_t, asset_state_machine> asset_states;
    /// an asset that was unloaded is still asked after by its id (a script that let it go
    ///  asks its state): only the id is kept, in order, and its state record is not
    ostd::vector<natural_t> unloaded_ids;

    ostd::unordered_set<natural_t> needs_refresh;
    /// builds begun by resolve_roots, until their loads take them
    ostd::vector<std::pair<filepath, ref<job>>> early_builds;
    // stable_id -> id
    ostd::unordered_map<natural_t, natural_t> runtime_by_stable;
    /// the asset last begun for a path's hash: where load_asset looks first. it is only
    ///  believed when the asset it names still has that path, so nothing has to keep it right
    ostd::unordered_map<natural_t, natural_t> id_by_path_hash;
    uint64_t table_changes = 1;
    ostd::vector<failed_load> failed_loads;

    /// normally we might want to recreate, but if we are closing the editor
    // or doing
    bool remove_after_unload = false;
    /// unload requests that arrived while the asset was still loading; drained by
    /// update_pipelines once the load settles
    ostd::queue<natural_t> pending_unloads;
    /// a mesh or texture made again under the name of one that is held, by the held one's id. it
    ///  takes that asset's place once the asset is loaded; made a third time, only the newest waits
    ostd::unordered_map<natural_t, scope<asset_pipeline>> replacements;

    std::string default_mount = "assets";

    struct script_hold {
      uint32_t count = 0;
      /// how many of them were taken while a scene played
      uint32_t in_play = 0;
      /// how many are no script's: an asset's on what it loads. never a play's
      uint32_t not_script = 0;
      /// the first hold began the load: only then does the last one end it
      bool began_load = false;
    };
    ostd::unordered_map<natural_t, script_hold> holds;
    /// let go by the last that held them, and kept while a component has them
    ostd::vector<natural_t> released;
    bool play_holds = false;
    std::function<bool(natural_t)> still_named = nullptr;

    static inline natural_t next_asset_id = 1;
    bool was_unloaded(natural_t asset_id) const { return std::ranges::binary_search(unloaded_ids, asset_id); }

    static inline natural_t get_next_asset_id() {
      return next_asset_id++;
    }

    void begin_load(ostd::map<natural_t, pipeline_context>::iterator pipeline_it, ostd::unordered_map<natural_t, asset_state_machine>::iterator state_it);
    /// unloads a loaded asset and loads it again with the pipeline given, or with a new one of its kind
    void refresh_asset(natural_t asset_id, scope<asset_pipeline> pipeline);
    void begin_replacements();
    /// begins the load of an asset with no file, held under its stable id and the path made of its name
    natural_t add_memory_asset(asset::type kind, natural_t stable, const std::string& name, scope<asset_pipeline> pipeline);
    ostd::unordered_map<natural_t, asset>::iterator begin_unload(natural_t asset_id);

    asset* find_asset_by_path(const filepath& file_path) const;

    void notify_asset_load_complete(asset* asset_ptr);
    void notify_asset_load_failed(asset* asset_ptr, const std::string_view error_message);
    void notify_asset_unload_complete(asset* asset_ptr);
    void notify_asset_unload_failed(asset* asset_ptr, const std::string_view error_message);

    void on_asset_loaded(natural_t id);
    void on_asset_load_failed(natural_t id);

    void on_asset_unloaded(natural_t id);
    void on_asset_unload_failed(natural_t id);

    void register_asset_in_filesystem(const asset* asset_ptr);
    void unregister_asset_in_filesystem(const asset* asset_ptr);
  };

}  // namespace other

#endif  // OTHER_SCENE_ASSET_ASSET_HANDLER_HPP