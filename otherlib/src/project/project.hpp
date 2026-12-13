/**
 * \file project/project.hpp
 **/
#ifndef OTHERLIB_PROJECT_PROJECT_HPP
#define OTHERLIB_PROJECT_PROJECT_HPP

#include <toml++/toml.hpp>

#include "core/arena_buffer.hpp"
#include "core/defines.hpp"
#include "file/file_handle.hpp"

#include "dotnet/dotnet_assembly.hpp"
#include "physics/physics_layers.hpp"

#include "project/project_file_changes.hpp"
#include "project/scene_transitions.hpp"
#include "project/script_type_choices.hpp"
#include "tools/project_tool.hpp"

namespace other {

  class driver_kernel;
  class project_system;

  struct project_event_data {
    std::string type;
    std::string project_name;
    std::string project_path;
  };

  /// the Lua files a project file names, in the order they run: [scripting] lua-files, or
  ///  the one file of projectrc-path, which is how a project named it before it could name
  ///  several
  ostd::vector<filepath> read_project_lua_files(const toml::table& project_file);
  /// the folders a project file says its Lua behaviours are in: [scripting] lua-behaviors,
  ///  one path or a list of them
  ostd::vector<filepath> read_project_lua_behavior_folders(const toml::table& project_file);
  /// the input maps a packaged project's file names: [input] maps, which the project
  ///  compiler writes for a game, since a game looks through no folders. a project in work
  ///  names none
  ostd::vector<filepath> read_project_input_maps(const toml::table& project_file);

  /// the physics layers a project file names, in the order it names them, and what each
  ///  collides with: [physics] layers = [ { name = "walls" }, { name = "shots", collides =
  ///  ["walls"] } ]. a layer that says nothing collides with every layer. one layer,
  ///  default, for a file that names none
  physics_layers read_project_physics_layers(const toml::table& project_file);

  /// what a load error is about, which is what says whether it can be tried again
  enum class load_error_kind : uint8_t {
    SCENE = 0,
    SCRIPT_PROJECT,
    SCENE_GRAPH,
  };

  struct load_error {
    /// scene name, csproj path or assembly path
    std::string subject;
    std::string message;
    load_error_kind kind = load_error_kind::SCENE;
  };

  /// a scene a project dropped because it could not be loaded, with what trying it again
  ///  needs
  struct dropped_scene {
    std::string name;
    filepath path;
  };

  /// why the C# project is not running its current sources; kept until a build gets through
  struct script_failure {
    filepath csproj_path;
    std::string reason;
    /// msbuild errors when a build failed, otherwise whatever else is known
    std::string details;
    /// false when the csproj was never resolved, so no asset plan can rebuild it
    bool can_retry = true;
  };

  class project {
   public:
    enum state {
      EMPTY = 0,
      LOADING,
      LOADED,
      LOAD_FAILED,
      UNLOADING,

      NUM_STATES,
      INVALID_STATE = NUM_STATES,
    };
    struct metadata {
      std::string name;
      std::string description;
      std::string author;
      std::string version;
    };
    struct scene {
      std::string name;
      filepath path;

      bool scene_loaded = false;
      natural_t scene_id = 0;
      /// the graph, or a script, wants it loaded now
      bool wanted = false;
      scene_load_state load_state = scene_load_state::NOT_LOADED;
    };
    struct script_data {
      filepath csproject_path;
      filepath cs_script_source;
      ostd::vector<filepath> cs_scripts;
      ostd::vector<filepath> lua_scripts;
    };

    project(project_system* proj_system);
    ~project();

    /// the project file a path stands for: the path itself when it is a file, or the .toml or
    ///  .oproj a folder holds under the folder's own name. empty when there is no such file
    static opt<filepath> find_project_file(const filepath& path);
    /// the file or folder a project file names with no mount: in the project's own folder,
    ///  else in the folder beside it, where `oecli new` writes paths from, else from the
    ///  working folder. whole; nothing when it is in none of them
    static opt<filepath> find_named_file(const filepath& project_folder, const filepath& written);

    void load_from_file(driver_kernel* kernel, const filepath& path);
    void generate_at(driver_kernel* kernel, const filepath& directory);

    void fail_load();
    void unload();
    void set_state(state new_state);

    void add_built_script(const filepath& script_asset_path);
    void add_script_file(const filepath& script_file_path);

    void remove_built_script(const filepath& script_asset_path);
    void remove_script_file(const filepath& script_file_path);

    void begin_assembly_refresh(const filepath& dll_path);
    bool refresh_built_script(const filepath& script_asset_path);

    /// what the project file on disk says that this project, loaded from an earlier text of
    ///  it, has not taken
    struct file_notice {
      /// set when the file on disk cannot be read as a project file
      std::string error;
      /// the parts that differ and are only read when a project is opened
      ostd::vector<std::string> needs_reopen;
    };
    /// a scene that left the project's list, and where it was between its file and the game
    struct scene_that_left {
      natural_t scene_id = 0;
      std::string name;
      scene_load_state load_state = scene_load_state::NOT_LOADED;
    };
    /// re-reads the project file after it changed on disk. the metadata, the starting
    ///  scene, the ways between the scenes and the list of scenes are taken as the file
    ///  has them; whatever else differs is left for the next time the project is opened,
    ///  and noted. held are scenes that cannot leave while the project is open, the active
    ///  scene among them: a file that takes one of those out is not followed in its list
    void refresh_from_file(const filepath& path, std::span<const natural_t> held = {});
    /// the scenes the last refresh took out of the project, once: whoever holds them loaded
    ///  lets them go
    ostd::vector<scene_that_left> take_scenes_that_left() { return std::exchange(scenes_that_left, {}); }
    inline const opt<file_notice>& get_file_notice() const { return project_file_notice; }

    void add_loaded_scene(natural_t scene_id);
    void remove_loaded_scene(natural_t scene_id);

    void drop_scene(natural_t scene_id, const std::string_view reason);
    /// tries a scene that was dropped again: it is one of the project's scenes again, not
    ///  loaded, and is loaded when it is wanted as any other is. empty when it was put
    ///  back; otherwise why not, which is what its load error says from then on
    std::string retry_scene(const std::string_view name);
    inline std::span<const dropped_scene> get_dropped_scenes() const { return dropped_scenes; }
    void drop_script_project(const std::string_view reason, const std::string_view details = {}, bool can_retry = true);
    /// a build failed without dropping anything: whatever assembly is mounted stays mounted
    void record_script_failure(const std::string_view reason, const std::string_view details);

    const std::string& get_project_name() const { return project_metadata.name; }
    inline const metadata& get_metadata() const { return project_metadata; }

    /// the csproj a rebuild would build: the mounted one, or the one that failed
    filepath script_project_path() const;
    inline const opt<script_failure>& get_script_failure() const { return script_project_failure; }

    inline const ostd::vector<filepath>& get_lua_files() const { return lua_files; }
    inline const ostd::vector<filepath>& get_lua_behavior_folders() const { return lua_behavior_folders; }
    /// the files of the project's input maps: those its file names, or every file under
    ///  its folder that declares one, looked for as this is asked
    ostd::vector<filepath> input_map_files() const;
    inline const filepath get_csproj_path() const { return project_scripts.csproject_path; }
    /// the assembly the project's C# project built, while it is loaded. empty when there
    ///  is none, and while it is being built again
    inline filepath loaded_script_assembly() const { return project_assembly != nullptr ? project_scripts.cs_script_source : filepath{}; }

    inline void set_dotnet_assembly(ref<assembly> a) { project_assembly = a; }
    inline state get_state() const { return current_state; }
    inline bool is_empty() const { return current_state == EMPTY; }
    inline bool is_loading() const { return current_state == LOADING; }
    inline bool is_loaded() const { return current_state == LOADED; }
    inline bool load_failed() const { return current_state == LOAD_FAILED; }
    inline bool is_unloading() const { return current_state == UNLOADING; }

    inline bool expects_script_project() const { return has_script_project; }
    inline bool script_project_mounted() const {
      return project_assembly != nullptr;
    }
    inline bool script_project_unmounted() const {
      return project_scripts.cs_script_source.empty() &&
        project_scripts.cs_scripts.empty() && project_scripts.lua_scripts.empty();
    }
    /// every scene that is wanted is loaded: the starting scene and the scenes its edges
    ///  load with it
    inline bool scene_graph_loaded() const { return all_scenes_loaded; }
    inline bool scene_graph_unloaded() const { return all_scenes_unloaded; }

    inline natural_t get_starting_scene_id() const { return starting_scene_id; }
    /// the scenes and the ways between them as the project file writes them, by name
    inline const scene_graph_description& get_graph_description() const { return graph_description; }
    /// what the project calls the scene of that id: the first of its rows that names the
    ///  scene's file. empty when none does
    std::string scene_name_of(natural_t scene_id) const;
    /// 0 when the project has no scene of that name
    natural_t scene_id_of(const std::string_view name) const;
    inline std::span<project::scene> get_scenes() { return scenes_in_project; }
    inline const std::span<const project::scene> get_scenes() const { return scenes_in_project; }

    /// the driver edits the project: it opens with its starting scene alone, whatever that
    ///  scene's edges load, and with the plugins that are for an editor. set before the
    ///  project is loaded
    inline void set_edited(bool by_driver) { edited = by_driver; }
    inline bool is_edited() const { return edited; }
    /// marks the scenes that are to be loaded while that scene is active, the starting scene
    ///  for 0: it, the ones kept, and with follow_edges what its edges load with it and
    ///  what a script asked for. forgets what was asked for that no edge leads to from it
    void want_scenes_for(natural_t active_scene_id, bool follow_edges, std::span<const natural_t> kept = {});
    /// a script asks for a scene to be loaded. false when the project has no such scene, or
    ///  no edge leads to it from the active scene
    bool ask_for_scene(const std::string_view name, natural_t active_scene_id);
    inline bool has_scene_id(natural_t scene_id) const { return std::ranges::contains(scenes_in_project, scene_id, &scene::scene_id); }
    scene_load_state load_state_of(const std::string_view name) const;
    void set_scene_load_state(natural_t scene_id, scene_load_state load_state);
    /// what the asset plan starts from: the script project, and the file of each scene that
    ///  is loaded or on its way
    ostd::vector<filepath> resolve_roots() const;

    inline std::span<const load_error> get_load_errors() const { return load_errors; }

    /// the answers the project file has for the type names more than one script assembly
    ///  has, by name. they are given to the scripting environment as they are read
    inline std::span<const script_type_choice> get_script_type_choices() const { return type_choices; }

   private:
    struct project_args {
      std::string name;
      std::string working_directory;
    };

    /// what the project file names, found: spelled as written when that leads to it from the
    ///  working folder, whole when it does not, and as written when it is nowhere
    filepath named_file(const filepath& written) const;
    void read_script_file_lists(const toml::table& table);

    state current_state = EMPTY;

    project_system* system = nullptr;
    metadata project_metadata;
    arena_buffer file_buffer;

    /// PROJECT-scope mount created at load, removed at unload
    std::string project_mount_name;

    ostd::vector<filepath> lua_files;
    ostd::vector<filepath> lua_behavior_folders;
    ostd::vector<filepath> input_maps_listed;
    /// the folder the project file is in
    filepath project_folder;
    ref<file_handle> project_file_handle;
    ref<assembly> project_assembly;
    script_data project_scripts;

    natural_t starting_scene_id = 0;
    scene_graph_description graph_description;
    ostd::vector<scene> scenes_in_project;
    bool all_scenes_loaded = false;
    bool all_scenes_unloaded = true;
    bool edited = false;
    /// scenes a script asked for, by name: kept while an edge leads to each from the active scene
    ostd::vector<std::string> asked_scenes;
    /// scenes that were dropped because they could not be loaded
    ostd::vector<dropped_scene> dropped_scenes;
    /// the project file's list of scenes as this project has it: what was read at load,
    ///  with the names that were taken from the file since
    ostd::vector<project_scene_name> scene_names_read;
    ostd::vector<scene_that_left> scenes_that_left;
    /// takes the list of scenes the file has now: scenes called something else, scenes
    ///  added, scenes taken out. false, and nothing taken, when the list cannot be a
    ///  project's or takes out a scene that is held
    bool take_scene_list(const toml::table& table, std::span<const natural_t> held);
    /// the csproj or the built assembly the load resolved, when it resolved one
    filepath script_resolve_root;
    void recount_scenes();

    // assume there is one since that is default during project creation
    bool has_script_project = true;

    ostd::vector<load_error> load_errors;
    opt<script_failure> script_project_failure;

    /// [scripting] assembly: a built assembly that is loaded as it is. while it is set nothing
    ///  is built and the project has no csproj
    filepath prebuilt_assembly;

    /// the project file's text as it was when the project was loaded
    std::string loaded_file_text;
    opt<file_notice> project_file_notice;

    void clear_script_failure();

    ostd::vector<script_type_choice> type_choices;
    /// reads the file's answers and has the scripting environment mean those types
    void take_script_type_choices(const toml::table& table);

    void attach_project_dll(const filepath& dll_path);
    void attach_project_cs_file(const filepath& cs_file);
    void attach_project_lua_file(const filepath& cs_file);

    void detach_project_dll(const filepath& dll_path);
    void detach_project_cs_file(const filepath& cs_file);
    void detach_project_lua_file(const filepath& lua_file);

    void process_project_plugins(const toml::table& table);
    bool process_scripting_sections(const toml::table& table, driver_kernel* kernel);
    bool process_scene_sections(const toml::table& table);
    bool process_scenes_table(toml::node_view<const toml::node> scenes_node);
    /// reads the transitions and each scene's own functions, and says what is wrong in them
    void read_graph_description(const toml::table& table);
  };

  // struct project_description {
  //   enum type : uint16_t {
  //     APPLICATION = 0,
  //     MODULE,

  //     NUM_PROJECT_TYPES,
  //     INVALID_PROJECT_TYPE = NUM_PROJECT_TYPES,
  //   };
  //   type project_type = APPLICATION;
  //   std::string project_name = "NewProject";

  //   filepath environment_config = "${project-directory}/${project-name}.toml";
  //   filepath working_directory = "${project-directory}";
  //   filepath output_directory = "${project-directory}/build";
  //   filepath exe_name = "${project-directory}/${project-name}.exe";

  //   ostd::vector<std::string> configurations = { "Debug", "Release" };

  //   size_t active_configuration = 0;
  //   ostd::vector<std::string> cmd_args = {};

  //   std::string version = "0.1.0";
  //   std::string description = "An Other project.";
  //   std::string author = "Author Name";

  //   std::string license = "MIT";
  // };

  /// the lists of a project that a scene is in or out of as it is dropped and tried again
  struct project_scene_lists {
    ostd::vector<project::scene>& scenes;
    ostd::vector<dropped_scene>& dropped;
    ostd::vector<load_error>& errors;
    natural_t& starting_scene_id;
  };

  /// takes a scene that could not be loaded out of a project's scenes, says why among its
  ///  load errors and keeps what trying it again needs. false when there is no such scene
  bool drop_project_scene(project_scene_lists lists, natural_t scene_id, const std::string_view reason);

  /// puts a dropped scene back among a project's scenes as one that is not loaded, where
  ///  the project file's rows have it, and takes its load error away. it is the starting
  ///  scene again when the file names it and the project has none. a scene whose file is
  ///  still not there stays dropped. empty when it was put back; otherwise why not
  std::string retry_project_scene(project_scene_lists lists, const std::string_view name, std::span<const project_scene_name> listed, const std::string_view starting_scene);

  /// what marks a project's scenes as wanted: the scene that is active, the ones kept
  ///  whatever is active, and with follow_edges what the active scene's edges load with it
  ///  and what was asked for that one of its edges leads to
  struct wanted_scenes {
    natural_t active = 0;
    bool follow_edges = true;
    std::span<const std::string> asked = {};
    std::span<const natural_t> kept = {};
  };
  void want_project_scenes(std::span<project::scene> scenes, const scene_graph_description& graph, const wanted_scenes& what);

}  // namespace other

#endif  // OTHERLIB_PROJECT_PROJECT_HPP