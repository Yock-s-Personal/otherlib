/**
 * \file project/project.cpp
 **/
#include "project/project.hpp"

#include <fstream>
#include <string_view>

#include <toml++/toml.hpp>

#include "core/defines.hpp"
#include "core/job_system.hpp"
#include "core/weak_ref.hpp"
#include "file/filesystem.hpp"
#include "file/path_helpers.hpp"
#include "input/input_map_declarations.hpp"
#include "serialization/scene_serializer.hpp"

#include "physics/physics_environment.hpp"
#include "script/scripting_environment.hpp"

#include "driver/driver.hpp"
#include "driver/systems/asset_system.hpp"
#include "driver/systems/project_system.hpp"
#include "project/project_file_changes.hpp"

namespace other {
  namespace detail {

    void process_metadata(const toml::table& table, project::metadata& metadata);

  }  // namespace detail

  project::project(project_system* proj_system)
      : system(proj_system) {
    OTHER_ASSERT(system != nullptr, "Project system pointer is null in project constructor.");
  }

  project::~project() {
  }

  opt<filepath> project::find_project_file(const filepath& path) {
    std::error_code ec;
    if (std::filesystem::is_regular_file(path, ec)) {
      return path;
    }
    if (!std::filesystem::is_directory(path, ec)) {
      return std::nullopt;
    }

    /// 'my-game/' ends in an empty part; the folder's name is one step up
    const filepath folder = path.has_filename() ? path : path.parent_path();
    for (const std::string_view extension : { ".toml", ".oproj" }) {
      filepath candidate = folder / folder.filename();
      candidate += extension;
      if (std::filesystem::is_regular_file(candidate, ec)) {
        return candidate;
      }
    }
    return std::nullopt;
  }

  opt<filepath> project::find_named_file(const filepath& project_folder, const filepath& written) {
    if (written.empty() || written.string().contains(file_system::kPathSeparator)) {
      return std::nullopt;
    }
    std::error_code ec;
    if (written.is_absolute()) {
      return std::filesystem::exists(written, ec) ? opt<filepath>{ written } : std::nullopt;
    }
    /// never the working folder first: the same file is found wherever the process was started
    for (const filepath& from : { project_folder, project_folder.parent_path(), std::filesystem::current_path(ec) }) {
      const filepath candidate = (from / written).lexically_normal();
      if (!from.empty() && std::filesystem::exists(candidate, ec)) {
        return candidate;
      }
    }
    return std::nullopt;
  }

  filepath project::named_file(const filepath& written) const {
    const opt<filepath> found = find_named_file(project_folder, written);
    if (!found.has_value()) {
      return written;
    }
    std::error_code ec;
    return std::filesystem::equivalent(written, *found, ec) ? written : *found;
  }

  void project::read_script_file_lists(const toml::table& table) {
    lua_files = read_project_lua_files(table);
    lua_behavior_folders = read_project_lua_behavior_folders(table);
    input_maps_listed = read_project_input_maps(table);
    for (ostd::vector<filepath>* list : { &lua_files, &lua_behavior_folders, &input_maps_listed }) {
      for (filepath& entry : *list) {
        entry = named_file(entry);
      }
    }
  }

  void project::load_from_file(driver_kernel* kernel, const filepath& path) {
    OTHER_ASSERT(kernel != nullptr, "Driver kernel is null in process_project_file.");

    OTHER_ASSERT(std::filesystem::exists(path), "Project file '{}' does not exist.", path.string());
    OTHER_ASSERT(std::filesystem::is_regular_file(path), "Project file '{}' is not a regular file.", path.string());
    PROFILE_SECTION("project::load_from_file");
    CORE_LOG_DEBUG("Loading project from file: '{}'", path.string());

    auto* fs = subsystem<file_system>::get();
    OTHER_ASSERT(fs != nullptr, "file_system subsystem is not available.");

    load_errors.clear();
    script_project_failure.reset();
    prebuilt_assembly.clear();
    project_file_notice.reset();
    asked_scenes.clear();
    dropped_scenes.clear();
    script_resolve_root.clear();

    /// the project root mount anchors every canonical virtual path (=> stable_id) the
    //  resolver produces; it must exist before anything under it is registered or virtualized
    const filepath project_root = std::filesystem::absolute(path).parent_path();
    project_mount_name = project_root.filename().string();
    ref<directory> project_mount = fs->mount_directory(project_mount_name, project_root, mount_scope::PROJECT);
    OTHER_ASSERT(project_mount != nullptr, "Failed to mount project root '{}'", project_root.string());
    OTHER_ASSERT(project_mount->get_scope() == mount_scope::PROJECT, "Mount '{}' already exists with non-project scope", project_mount_name);

    project_folder = project_root;
    project_file_handle = fs->register_local_file(path.string());
    OTHER_ASSERT(project_file_handle != nullptr, "Failed to open project file '{}'", path.string());
    current_state = LOADING;

    bool waiting_for_script_load = false;
    bool waiting_for_scene_load = false;

#ifdef OTHER_PROJECT_FILE_BINARY_FORMAT
    CORE_LOG_DEBUG("Loading TOML project file '{}'", project_file_handle->virtual_path());
    natural_t size = project_file_handle->size();
    file_buffer.allocate(size);

    const bool open = project_file_handle->open(file_mode::READ);
    uint64_t bytes_read = project_file_handle->read(file_buffer.view_bytes());
    project_file_handle->close();

    CORE_LOG_INFO("Successfully loaded project file '{}'", project_file_handle->virtual_path());
    CORE_LOG_DEBUG("Project file size: {} bytes", size);
    CORE_LOG_DEBUG("Data: {}", file_buffer.dump_buffer());
#elif defined(OTHER_PROJECT_FILE_TOML_FORMAT)
    CORE_LOG_DEBUG("Loading TOML project file '{}'", project_file_handle->virtual_path());
    std::string file_contents = project_file_handle->read_all_as_string();
    loaded_file_text = file_contents;
    CORE_LOG_DEBUG("\n{}", file_contents);

    bool finish_load = false;
    toml::table table;
    try {
      table = toml::parse(file_contents);
      finish_load = true;
    } catch (const std::exception& e) {
      CORE_LOG_ERROR("Failed to parse project file: {}", e.what());
    } catch (...) {
      CORE_LOG_ERROR("An unknown error occurred while parsing the project file.");
    }

    if (!finish_load) {
      CORE_LOG_ERROR("Failed to load project from file '{}'", project_file_handle->virtual_path());
      current_state = LOAD_FAILED;
      return;
    }

    detail::process_metadata(table, project_metadata);
    if (auto* physics = subsystem<physics_environment>::get(); physics != nullptr) {
      physics->set_layers(read_project_physics_layers(table));
    }
    {
      std::stringstream ss;
      ss << project_metadata.name << " v" << project_metadata.version << " by " << project_metadata.author;
      if (!project_metadata.description.empty()) {
        ss << " (" << project_metadata.description << ")";
      }
      CORE_LOG_INFO("[PROJECT] {}", ss.str());
    }

    waiting_for_script_load = process_scripting_sections(table, kernel);
    /// a built assembly is loaded as it is; a csproj is built first
    const bool prebuilt = !prebuilt_assembly.empty();
    const filepath script_root = prebuilt ? prebuilt_assembly : project_scripts.csproject_path;
    if (waiting_for_script_load && (script_root.empty() || !std::filesystem::exists(script_root))) {
      waiting_for_script_load = false;
      /// never resolved, so no asset plan covers it and a rebuild would have nothing to start
      drop_script_project(prebuilt ? "script assembly does not exist" : "C# project file does not exist", {}, false);
    }

    has_script_project = !project_scripts.csproject_path.empty() || !prebuilt_assembly.empty();

    waiting_for_scene_load = process_scene_sections(table);

    /// dropped before anything is resolved or added to the scene graph
    ostd::vector<natural_t> unusable = {};
    for (const project::scene& scene_data : scenes_in_project) {
      if (!std::filesystem::exists(scene_data.path) || !serialization::is_scene_file_extension(scene_data.path.extension().string())) {
        unusable.push_back(scene_data.scene_id);
      }
    }
    for (const natural_t id : unusable) {
      drop_scene(id, "scene file is missing or is not a scene document");
    }
    /// what is loaded with the project: the starting scene and the scenes its edges load
    ///  with it, or the starting scene alone for a driver that edits it
    want_scenes_for(0, !edited);
    for (project::scene& scene_data : scenes_in_project) {
      if (scene_data.wanted) {
        scene_data.load_state = scene_load_state::LOADING;
      }
    }
    waiting_for_scene_load = std::ranges::any_of(scenes_in_project, &scene::wanted);

    /// one resolve over what is loaded now: the csproj (scripts) and each of those scenes'
    //  documents (models/textures/hook scripts ride the scene's manifest edges)
    if (waiting_for_script_load && prebuilt) {
      CORE_LOG_INFO("Loading script assembly from '{}'", prebuilt_assembly.string());
      script_resolve_root = prebuilt_assembly;
    } else if (waiting_for_script_load) {
      CORE_LOG_INFO("Loading .NET project from '{}'", project_scripts.csproject_path.string());
      script_resolve_root = project_scripts.csproject_path;
    }

    const ostd::vector<filepath> roots = resolve_roots();
    if (!roots.empty()) {
      system->sibling<asset_system>(*kernel).resolve_and_load_roots(roots);
    }

    process_project_plugins(table);
#else
    static_assert(false, "No project file format defined. define OTHER_PROJECT_FILE_XXX_FORMAT macro.");
#endif

    all_scenes_loaded = !waiting_for_scene_load;
    if (!(waiting_for_script_load || waiting_for_scene_load)) {
      CORE_LOG_DEBUG("All project assets loaded successfully.");
      set_state(LOADED);
    }
  }

  void project::generate_at(driver_kernel* kernel, const filepath& directory) {
    OTHER_ASSERT(kernel != nullptr, "Driver kernel is null in project generate_at.");
  }

  void project::fail_load() {
    OTHER_ASSERT(load_failed(), "Project load has not failed. Cannot call fail_load.");
    unload();
    set_state(EMPTY);
    CORE_LOG_INFO("Project reset successful.");
  }

  void project::unload() {
    PROFILE_SECTION("project::unload");
    if (current_state != LOADED && current_state != LOAD_FAILED) {
      return;
    }

    if (project_assembly != nullptr) {
      auto* env = subsystem<scripting_environment>::get();
      OTHER_ASSERT(env != nullptr, "Scripting environment subsystem is not available.");
      env->unload_dotnet_module(project_assembly);
    }

    system->unload_plugins();

    /// the answers were the project's. its assembly is gone, so nothing is made again
    if (!subsystem<scripting_environment>::inert && subsystem<scripting_environment>::get() != nullptr) {
      type_cache* types = subsystem<scripting_environment>::get()->get_dotnet_host().get_type_cache();
      for (const script_type_choice& choice : type_choices) {
        types->set_choice(choice.name, {});
      }
    }
    type_choices.clear();

    /// the layers were the project's
    if (auto* physics = subsystem<physics_environment>::get(); physics != nullptr) {
      physics->set_layers({});
    }

    if (project_file_handle != nullptr && project_file_handle->is_open()) {
      project_file_handle->close();
    }
    project_file_handle = nullptr;
    file_buffer.release();

    /// before the unmount: a load still in flight would otherwise dispatch its parent through
    ///  a virtual path under the mount that is about to go
    system->cancel_asset_plan();

    /// unmounting the project root also drops its domain watcher, so no re_resolve
    //  can arrive between project close and the next resolve_roots
    if (!project_mount_name.empty()) {
      auto* fs = subsystem<file_system>::get();
      OTHER_ASSERT(fs != nullptr, "file_system subsystem is not available.");
      fs->unmount(project_mount_name);
      project_mount_name.clear();
    }

    project_assembly = nullptr;
    set_state(UNLOADING);
  }

  void project::set_state(state new_state) {
    if (new_state == current_state) {
      return;
    }
    switch (new_state) {
      case EMPTY:
      case LOADING:
      case LOADED:
      case LOAD_FAILED:
      case UNLOADING:
        break;
      default:
        CORE_LOG_WARN("Project state changed to unknown state {}", new_state);
        break;
    }
    current_state = new_state;
  }

  void project::add_built_script(const filepath& script_path) {
    OTHER_ASSERT(is_loading(), "add_built_script is boot-only; hot reload goes through begin_assembly_refresh/refresh_built_script.");
    OTHER_ASSERT(std::filesystem::exists(script_path), "Script asset file '{}' does not exist.", script_path.string());
    CORE_LOG_TRACE("[PROJECT] Adding built script: {}", script_path.string());
    if (script_path.extension() == ".dll") {
      attach_project_dll(script_path);
    } else {
      CORE_LOG_WARN("[PROJECT] Unimplemented script type for built script '{}'.", script_path.string());
    }
  }

  void project::add_script_file(const filepath& script_file_path) {
    OTHER_ASSERT(std::filesystem::exists(script_file_path), "Script file '{}' does not exist.", script_file_path.string());
    CORE_LOG_TRACE("[PROJECT] Script file: {}", script_file_path.string());
    if (script_file_path.extension() == ".cs") {
      attach_project_cs_file(script_file_path);
    } else if (script_file_path.extension() == ".lua") {
      attach_project_lua_file(script_file_path);
    } else {
      CORE_LOG_WARN("[PROJECT] Unimplemented script type for script file '{}'.", script_file_path.string());
    }
  }

  void project::remove_built_script(const filepath& script_asset_path) {
    OTHER_ASSERT(std::filesystem::exists(script_asset_path), "Script asset '{}' does not exist.", script_asset_path.string());
    CORE_LOG_TRACE("[PROJECT] Detaching built script '{}'.", script_asset_path.string());
    if (script_asset_path.extension() == ".dll") {
      detach_project_dll(script_asset_path);
    } else {
      CORE_LOG_WARN("[PROJECT] Unimplemented script type for built script '{}'.", script_asset_path.string());
    }
  }

  void project::remove_script_file(const filepath& script_file_path) {
    OTHER_ASSERT(std::filesystem::exists(script_file_path), "Script file '{}' does not exist.", script_file_path.string());
    CORE_LOG_DEBUG("[PROJECT] Removing script file '{}'.", script_file_path.string());
    if (script_file_path.extension() == ".cs") {
      detach_project_cs_file(script_file_path);
    } else if (script_file_path.extension() == ".lua") {
      detach_project_lua_file(script_file_path);
    } else {
      CORE_LOG_WARN("[PROJECT] Unimplemented script type for script file '{}'.", script_file_path.string());
    }
  }

  void project::begin_assembly_refresh(const filepath& dll_path) {
    PROFILE_SECTION("project::begin_assembly_refresh");
    if (dll_path != project_scripts.cs_script_source) {
      return;
    }

    CORE_LOG_INFO("[PROJECT] Assembly refresh: detaching '{}'", dll_path.string());
    if (project_assembly != nullptr) {
      auto* env = subsystem<scripting_environment>::get();
      OTHER_ASSERT(env != nullptr, "Scripting environment subsystem is not available.");
      env->unload_dotnet_module(project_assembly);
      project_assembly = nullptr;
    }
  }

  bool project::refresh_built_script(const filepath& script_asset_path) {
    if (script_asset_path.extension() != ".dll") {
      return false;
    }

    /// scripts dropped at load never recorded a source; the csproj's own assembly mounts
    ///  here the first time a rebuild gets through
    const bool first_mount = script_project_failure.has_value() && script_project_failure->can_retry &&
      project_scripts.cs_script_source.empty() && script_asset_path.stem() == script_project_failure->csproj_path.stem();
    if (!first_mount && script_asset_path != project_scripts.cs_script_source) {
      return false;
    }

    CORE_LOG_INFO("[PROJECT] Assembly refresh: reattaching '{}'", script_asset_path.string());
    attach_project_dll(script_asset_path);
    clear_script_failure();
    return true;
  }

  void project::refresh_from_file(const filepath& path, std::span<const natural_t> held) {
    PROFILE_SECTION("project::refresh_from_file");
    std::ifstream file(path, std::ios::binary);
    if (!file.is_open()) {
      CORE_LOG_WARN("[PROJECT] The project file '{}' changed on disk and cannot be opened.", path.string());
      return;
    }
    const std::string text{ std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };

    const project_file_changes changes = compare_project_files(loaded_file_text, text);
    if (changes.error.has_value()) {
      CORE_LOG_ERROR("[PROJECT] The project file changed on disk: {}. The open project is as it was.", *changes.error);
      project_file_notice = file_notice{ .error = *changes.error };
      return;
    }
    const toml::table table = toml::parse(text);

    /// taken as the file has them now, whatever they were at load
    metadata on_disk = {};
    detail::process_metadata(table, on_disk);
    if (on_disk.name != project_metadata.name || on_disk.description != project_metadata.description || on_disk.author != project_metadata.author ||
        on_disk.version != project_metadata.version) {
      project_metadata = std::move(on_disk);
      CORE_LOG_INFO("[PROJECT] The project file changed on disk: its metadata was read again.");
    }

    /// the list of scenes is taken as the file has it: a scene called something else is
    ///  the scene it was, one that is new is loaded when it is wanted, one that is gone
    ///  is let go
    ostd::vector<std::string> needs_reopen = changes.needs_reopen;
    if (std::ranges::contains(needs_reopen, std::string_view{ "the scene list" }) && take_scene_list(table, held)) {
      std::erase(needs_reopen, "the scene list");
    }

    const std::string starting_scene = table.at_path("scene-graph.starting-scene").value_or(std::string{});
    const auto named = std::ranges::find(scenes_in_project, starting_scene, &scene::name);
    if (named != scenes_in_project.end() && named->scene_id != starting_scene_id) {
      starting_scene_id = named->scene_id;
      CORE_LOG_INFO("[PROJECT] The project file changed on disk: the starting scene is now '{}'.", starting_scene);
    } else if (named == scenes_in_project.end() && !starting_scene.empty()) {
      CORE_LOG_WARN("[PROJECT] The project file on disk names the starting scene '{}', which is not one of the open project's scenes.", starting_scene);
    }

    /// the ways between the scenes are taken as the file has them now, while its scenes
    ///  are the ones that were loaded
    if (!std::ranges::contains(needs_reopen, std::string_view{ "the scene list" })) {
      const scene_graph_description was = graph_description;
      read_graph_description(table);
      if (!(was == graph_description)) {
        CORE_LOG_INFO("[PROJECT] The project file changed on disk: its transitions were read again.");
      }
    }

    /// read again whatever they were: the project system runs the project's Lua again
    ///  when the list is not the one it ran
    read_script_file_lists(table);
    /// which assembly a type name means is taken as the file has it now: what was made
    ///  from the other is made again
    take_script_type_choices(table);
    /// and its physics layers, which every body is given again
    if (auto* physics = subsystem<physics_environment>::get(); physics != nullptr) {
      physics->set_layers(read_project_physics_layers(table));
    }

    if (needs_reopen.empty()) {
      project_file_notice.reset();
      return;
    }
    std::string parts;
    for (const std::string& part : needs_reopen) {
      parts += std::format("{}{}", parts.empty() ? "" : ", ", part);
    }
    CORE_LOG_WARN("[PROJECT] The project file changed on disk in parts an open project does not read again ({}). Open the project again to apply them.", parts);
    project_file_notice = file_notice{ .needs_reopen = std::move(needs_reopen) };
  }

  bool project::take_scene_list(const toml::table& table, std::span<const natural_t> held) {
    PROFILE_SECTION("project::take_scene_list");
    ostd::vector<project_scene_name> now = scene_names_of(table);
    const opt<scene_list_change> change = scene_list_changes(scene_names_read, now);
    if (!change.has_value()) {
      CORE_LOG_WARN("[PROJECT] The project file on disk gives a scene no name, or two scenes one name: its list of scenes is not followed.");
      return false;
    }

    const auto is_removed = [&change](const std::string_view name) -> bool {
      return std::ranges::contains(change->removed, name, &project_scene_name::name);
    };
    /// a scene that is held stays while another of the project's names is still its
    for (const scene& entry : scenes_in_project) {
      if (!is_removed(entry.name) || !std::ranges::contains(held, entry.scene_id)) {
        continue;
      }
      const bool still_named = std::ranges::any_of(scenes_in_project, [&](const scene& other) -> bool { return other.scene_id == entry.scene_id && !is_removed(other.name); });
      if (!still_named) {
        CORE_LOG_WARN("[PROJECT] The project file on disk no longer has the scene '{}', which is the scene that is active or the one play began in: its list of scenes is not followed.", entry.name);
        return false;
      }
    }

    /// scenes taken out, by the names the project had for them
    for (const project_scene_name& gone : change->removed) {
      const auto entry = std::ranges::find(scenes_in_project, gone.name, &scene::name);
      if (entry != scenes_in_project.end()) {
        const natural_t id = entry->scene_id;
        const scene_load_state was = entry->load_state;
        scenes_in_project.erase(entry);
        /// one that another name still has stays loaded for that name
        if (!has_scene_id(id) && !std::ranges::contains(scenes_that_left, id, &scene_that_left::scene_id)) {
          scenes_that_left.push_back({ .scene_id = id, .name = gone.name, .load_state = was });
        }
      }
      std::erase(asked_scenes, gone.name);
      std::erase_if(dropped_scenes, [&gone](const dropped_scene& dropped) -> bool { return dropped.name == gone.name; });
      CORE_LOG_INFO("[PROJECT] The project file changed on disk: the scene '{}' is no longer one of the project's.", gone.name);
    }
    if (starting_scene_id != 0 && !has_scene_id(starting_scene_id)) {
      starting_scene_id = 0;
    }

    /// each name is looked up once, so two scenes that take each other's names do
    const auto renamed = [&change](std::string& name) {
      for (const auto& [was, is] : change->renamed) {
        if (name == was) {
          name = is;
          return;
        }
      }
    };
    for (scene& entry : scenes_in_project) {
      renamed(entry.name);
    }
    std::ranges::for_each(asked_scenes, renamed);
    for (dropped_scene& dropped : dropped_scenes) {
      renamed(dropped.name);
    }
    for (const auto& [was, is] : change->renamed) {
      CORE_LOG_INFO("[PROJECT] The project file changed on disk: the scene '{}' is now '{}'.", was, is);
    }

    for (const project_scene_name& added : change->added) {
      const filepath file = named_file(added.path);
      std::error_code ec;
      if (!std::filesystem::is_regular_file(file, ec)) {
        CORE_LOG_ERROR("[PROJECT] The project file changed on disk: its new scene '{}' is not loaded, since there is no file '{}'.", added.name, added.path);
        load_errors.push_back({ .subject = added.name, .message = std::format("there is no file '{}'", added.path), .kind = load_error_kind::SCENE });
        dropped_scenes.push_back({ .name = added.name, .path = file });
        continue;
      }

      scene entry = { .name = added.name, .path = file, .scene_id = FNV(file.filename().stem().string()) };
      /// a file that is loaded under another of the project's names is loaded for this one
      if (const auto same = std::ranges::find(scenes_in_project, entry.scene_id, &scene::scene_id); same != scenes_in_project.end()) {
        entry.scene_loaded = same->scene_loaded;
        entry.load_state = same->load_state;
      }
      scenes_in_project.push_back(std::move(entry));
      CORE_LOG_INFO("[PROJECT] The project file changed on disk: the scene '{}' is new, from '{}'.", added.name, added.path);
    }

    /// in the order the file lists them, which is the order everything else goes by
    const auto place = [&now](const scene& entry) -> size_t {
      return static_cast<size_t>(std::ranges::find(now, entry.name, &project_scene_name::name) - now.begin());
    };
    std::ranges::stable_sort(scenes_in_project, [&place](const scene& a, const scene& b) -> bool { return place(a) < place(b); });

    scene_names_read = std::move(now);
    all_scenes_unloaded = std::ranges::all_of(scenes_in_project, [](const scene& s) { return !s.scene_loaded; });
    recount_scenes();
    return true;
  }

  void project::add_loaded_scene(natural_t scene_id) {
    auto it = std::ranges::find_if(scenes_in_project, [scene_id](const scene& s) { return s.scene_id == scene_id; });
    OTHER_ASSERT(it != scenes_in_project.end(), "Scene with ID '{}' not found in project.", scene_id);
    CORE_LOG_DEBUG("[PROJECT] Adding loaded scene with ID '{}'.", scene_id);

    it->scene_id = scene_id;
    /// two entries can name one scene file, and the scene graph loads it once for both
    for (scene& entry : scenes_in_project) {
      if (entry.scene_id == scene_id) {
        entry.scene_loaded = true;
        entry.load_state = scene_load_state::LOADED;
      }
    }
    recount_scenes();
    all_scenes_unloaded = false;
    CORE_LOG_DEBUG(" - scene loaded. all_scenes_loaded: {}", all_scenes_loaded);
  }

  void project::remove_loaded_scene(natural_t scene_id) {
    auto it = std::ranges::find_if(scenes_in_project, [scene_id](const scene& s) { return s.scene_id == scene_id; });
    OTHER_ASSERT(it != scenes_in_project.end(), "Scene with ID '{}' not found in project.", scene_id);
    CORE_LOG_DEBUG("[PROJECT] Removing loaded scene with ID '{}'.", scene_id);

    for (scene& entry : scenes_in_project) {
      if (entry.scene_id == scene_id) {
        entry.scene_loaded = false;
        entry.load_state = scene_load_state::NOT_LOADED;
      }
    }
    all_scenes_unloaded = std::ranges::all_of(scenes_in_project, [](const scene& s) { return !s.scene_loaded; });
    recount_scenes();
    CORE_LOG_DEBUG(" - scene removed. all_scenes_unloaded: {}", all_scenes_unloaded);
  }

  bool drop_project_scene(project_scene_lists lists, natural_t scene_id, const std::string_view reason) {
    const auto dropped = std::ranges::find(lists.scenes, scene_id, &project::scene::scene_id);
    if (dropped == lists.scenes.end()) {
      return false;
    }

    CORE_LOG_ERROR("[PROJECT] Dropping scene '{}' ({}): {}", dropped->name, dropped->path.string(), reason);
    lists.errors.push_back({ .subject = dropped->name, .message = std::string{ reason }, .kind = load_error_kind::SCENE });

    if (lists.starting_scene_id == scene_id) {
      CORE_LOG_ERROR("[PROJECT] Starting scene '{}' was dropped; no scene will be activated.", dropped->name);
      lists.starting_scene_id = 0;
    }

    lists.dropped.push_back({ .name = dropped->name, .path = dropped->path });
    lists.scenes.erase(dropped);
    return true;
  }

  std::string retry_project_scene(project_scene_lists lists, const std::string_view name, std::span<const project_scene_name> listed, const std::string_view starting_scene) {
    /// a name handed in from the list it is about to leave is copied first
    const std::string scene_name{ name };
    const auto dropped = std::ranges::find(lists.dropped, scene_name, &dropped_scene::name);
    if (dropped == lists.dropped.end()) {
      return std::format("the project dropped no scene '{}'", scene_name);
    }

    const auto its_error = [&scene_name](const load_error& said) -> bool {
      return said.kind == load_error_kind::SCENE && said.subject == scene_name;
    };
    std::error_code ec;
    if (!std::filesystem::is_regular_file(dropped->path, ec) || !serialization::is_scene_file_extension(dropped->path.extension().string())) {
      /// still dropped, and what is said of it is what is wrong now
      std::string why = std::format("there is no scene document '{}'", dropped->path.generic_string());
      std::erase_if(lists.errors, its_error);
      lists.errors.push_back({ .subject = scene_name, .message = why, .kind = load_error_kind::SCENE });
      return why;
    }

    project::scene back = { .name = scene_name, .path = dropped->path, .scene_id = FNV(dropped->path.filename().stem().string()) };
    /// a file that is loaded under another of the project's names is loaded for this one
    if (const auto same = std::ranges::find(lists.scenes, back.scene_id, &project::scene::scene_id); same != lists.scenes.end()) {
      back.scene_loaded = same->scene_loaded;
      back.load_state = same->load_state;
    }
    if (lists.starting_scene_id == 0 && !starting_scene.empty() && starting_scene == scene_name) {
      lists.starting_scene_id = back.scene_id;
    }
    lists.scenes.push_back(std::move(back));
    /// in the order the file lists them, which is the order everything else goes by
    const auto place = [&listed](const project::scene& entry) -> size_t {
      return static_cast<size_t>(std::ranges::find(listed, entry.name, &project_scene_name::name) - listed.begin());
    };
    std::ranges::stable_sort(lists.scenes, [&place](const project::scene& a, const project::scene& b) -> bool { return place(a) < place(b); });

    std::erase_if(lists.errors, its_error);
    lists.dropped.erase(dropped);
    return {};
  }

  void project::drop_scene(natural_t scene_id, const std::string_view reason) {
    if (drop_project_scene({ .scenes = scenes_in_project, .dropped = dropped_scenes, .errors = load_errors, .starting_scene_id = starting_scene_id }, scene_id, reason)) {
      recount_scenes();
    }
  }

  std::string project::retry_scene(const std::string_view name) {
    PROFILE_SECTION("project::retry_scene");
    const std::string scene_name{ name };
    /// a file that was nowhere when it was dropped may be in any place it is looked for now
    if (const auto dropped = std::ranges::find(dropped_scenes, scene_name, &dropped_scene::name); dropped != dropped_scenes.end()) {
      dropped->path = named_file(dropped->path);
    }
    std::string why = retry_project_scene({ .scenes = scenes_in_project, .dropped = dropped_scenes, .errors = load_errors, .starting_scene_id = starting_scene_id }, scene_name, scene_names_read,
                                          graph_description.starting_scene);
    if (!why.empty()) {
      CORE_LOG_ERROR("[PROJECT] The scene '{}' was not tried again: {}.", scene_name, why);
      return why;
    }
    CORE_LOG_INFO("[PROJECT] The scene '{}' is one of the project's again, and is loaded when it is wanted.", scene_name);
    recount_scenes();
    return why;
  }

  void project::recount_scenes() {
    all_scenes_loaded = std::ranges::all_of(scenes_in_project, [](const scene& s) -> bool { return !s.wanted || s.scene_loaded; });
  }

  void project::want_scenes_for(natural_t active_scene_id, bool follow_edges, std::span<const natural_t> kept) {
    PROFILE_SECTION("project::want_scenes_for");
    const natural_t active = active_scene_id != 0 ? active_scene_id : starting_scene_id;
    std::erase_if(asked_scenes, [this, active](const std::string& asked) -> bool {
      return std::ranges::none_of(scenes_in_project, [&](const scene& entry) -> bool {
        return entry.scene_id == active && active != 0 && graph_description.transition(entry.name, asked) != nullptr;
      });
    });
    want_project_scenes(scenes_in_project, graph_description, { .active = active, .follow_edges = follow_edges, .asked = asked_scenes, .kept = kept });
    recount_scenes();
  }

  void want_project_scenes(std::span<project::scene> scenes, const scene_graph_description& graph, const wanted_scenes& what) {
    ostd::vector<natural_t> wanted(what.kept.begin(), what.kept.end());
    if (what.follow_edges) {
      /// two of the project's names can be one scene's: an edge from either leads on from it
      for (const project::scene& entry : scenes) {
        if (entry.scene_id != what.active || what.active == 0) {
          continue;
        }
        for (const std::string& neighbour : scenes_wanted(graph, entry.name, what.asked)) {
          const auto found = std::ranges::find(scenes, neighbour, &project::scene::name);
          wanted.push_back(found != scenes.end() ? found->scene_id : 0);
        }
      }
    }
    for (project::scene& entry : scenes) {
      entry.wanted = entry.scene_id != 0 && (entry.scene_id == what.active || std::ranges::contains(wanted, entry.scene_id));
    }
  }

  bool project::ask_for_scene(const std::string_view name, natural_t active_scene_id) {
    if (scene_id_of(name) == 0) {
      return false;
    }
    const bool led_to = std::ranges::any_of(scenes_in_project, [&](const scene& entry) -> bool {
      return entry.scene_id == active_scene_id && active_scene_id != 0 && graph_description.transition(entry.name, name) != nullptr;
    });
    if (!led_to) {
      return false;
    }
    if (!std::ranges::contains(asked_scenes, name)) {
      asked_scenes.emplace_back(name);
    }
    return true;
  }

  scene_load_state project::load_state_of(const std::string_view name) const {
    const auto found = std::ranges::find(scenes_in_project, name, &scene::name);
    if (found != scenes_in_project.end()) {
      return found->load_state;
    }
    return std::ranges::contains(dropped_scenes, name, &dropped_scene::name) ? scene_load_state::FAILED : scene_load_state::UNKNOWN;
  }

  void project::set_scene_load_state(natural_t scene_id, scene_load_state load_state) {
    for (scene& entry : scenes_in_project) {
      if (entry.scene_id == scene_id) {
        entry.load_state = load_state;
      }
    }
  }

  ostd::vector<filepath> project::resolve_roots() const {
    ostd::vector<filepath> roots;
    if (!script_resolve_root.empty() && std::filesystem::exists(script_resolve_root)) {
      roots.push_back(script_resolve_root);
    }
    for (const scene& entry : scenes_in_project) {
      const bool held = entry.load_state == scene_load_state::LOADING || entry.load_state == scene_load_state::LOADED;
      if (held && std::filesystem::exists(entry.path) && !std::ranges::contains(roots, entry.path)) {
        roots.push_back(entry.path);
      }
    }
    return roots;
  }

  void project::drop_script_project(const std::string_view reason, const std::string_view details, bool can_retry) {
    /// a built assembly has no csproj: the assembly is what failed, and nothing can rebuild it
    const bool prebuilt = !prebuilt_assembly.empty();
    const std::string subject = prebuilt ? prebuilt_assembly.string() : project_scripts.csproject_path.string();
    CORE_LOG_ERROR("[PROJECT] Dropping script project '{}': {}", subject, reason);
    load_errors.push_back({ .subject = subject, .message = std::string{ reason }, .kind = load_error_kind::SCRIPT_PROJECT });
    script_project_failure = script_failure{
      .csproj_path = project_scripts.csproject_path,
      .reason = std::string{ reason },
      .details = std::string{ details },
      .can_retry = can_retry && !prebuilt,
    };
    project_scripts.csproject_path.clear();
    prebuilt_assembly.clear();
    has_script_project = false;
  }

  void project::record_script_failure(const std::string_view reason, const std::string_view details) {
    CORE_LOG_ERROR("[PROJECT] Script project '{}' failed: {}", script_project_path().string(), reason);
    /// a dropped project keeps its record: the path and the retry flag still hold
    if (!script_project_failure.has_value()) {
      script_project_failure = script_failure{ .csproj_path = project_scripts.csproject_path };
    }
    script_project_failure->reason = reason;
    script_project_failure->details = details;
  }

  filepath project::script_project_path() const {
    return script_project_failure.has_value() ?
      script_project_failure->csproj_path :
      project_scripts.csproject_path;
  }

  void project::clear_script_failure() {
    if (!script_project_failure.has_value()) {
      return;
    }

    /// the load error a drop left behind is resolved too
    const std::string subject = script_project_failure->csproj_path.string();
    std::erase_if(load_errors, [&subject](const load_error& e) -> bool { return e.kind == load_error_kind::SCRIPT_PROJECT && e.subject == subject; });

    project_scripts.csproject_path = script_project_failure->csproj_path;
    has_script_project = !project_scripts.csproject_path.empty();
    script_project_failure.reset();
  }

  void project::attach_project_dll(const filepath& dll_path) {
    OTHER_ASSERT(std::filesystem::exists(dll_path), "Project assembly file '{}' does not exist.", dll_path.string());
    PROFILE_SECTION("project::attach_project_dll");
    auto* env = subsystem<scripting_environment>::get();
    OTHER_ASSERT(env != nullptr, "Scripting environment subsystem is not available.");

    if (project_assembly != nullptr) {
      env->unload_dotnet_module(project_assembly);
      project_assembly = nullptr;
    }

    ref<assembly> asm_ref = env->get_dotnet_module(dll_path.stem().string());
    OTHER_ASSERT(asm_ref != nullptr, "Failed to load project assembly from '{}'", dll_path.string());

    project_assembly = asm_ref;
    project_scripts.cs_script_source = dll_path;
  }

  void project::attach_project_cs_file(const filepath& cs_file) {
    OTHER_ASSERT(std::filesystem::exists(cs_file), "C# script file '{}' does not exist.", cs_file.string());
    project_scripts.cs_scripts.push_back(cs_file);
  }

  void project::attach_project_lua_file(const filepath& cs_file) {
    OTHER_ASSERT(std::filesystem::exists(cs_file), "Lua script file '{}' does not exist.", cs_file.string());
    project_scripts.lua_scripts.push_back(cs_file);
  }

  void project::detach_project_dll(const filepath& dll_path) {
    OTHER_ASSERT(std::filesystem::exists(dll_path), "DLL file '{}' does not exist.", dll_path.string());
    OTHER_ASSERT(dll_path == project_scripts.cs_script_source, "DLL file '{}' does not match the project's C# script source '{}'.", dll_path.string(), project_scripts.cs_script_source.string());
    project_scripts.cs_script_source.clear();
  }

  void project::detach_project_cs_file(const filepath& cs_file) {
    OTHER_ASSERT(std::filesystem::exists(cs_file), "C# script file '{}' does not exist.", cs_file.string());
    auto it = std::find(project_scripts.cs_scripts.begin(), project_scripts.cs_scripts.end(), cs_file);
    OTHER_ASSERT(it != project_scripts.cs_scripts.end(), "C# script file '{}' is not attached to the project.", cs_file.string());
    project_scripts.cs_scripts.erase(it);
  }

  void project::detach_project_lua_file(const filepath& lua_file) {
    OTHER_ASSERT(std::filesystem::exists(lua_file), "Lua script file '{}' does not exist.", lua_file.string());
    auto it = std::find(project_scripts.lua_scripts.begin(), project_scripts.lua_scripts.end(), lua_file);
    OTHER_ASSERT(it != project_scripts.lua_scripts.end(), "Lua script file '{}' is not attached to the project.", lua_file.string());
    project_scripts.lua_scripts.erase(it);
  }

  void project::process_project_plugins(const toml::table& table) {
    PROFILE_SECTION("project::process_project_plugins");
    toml::node_view plugins_node = table.at_path("project.plugins");
    if (!plugins_node) {
      CORE_LOG_DEBUG("No 'plugins' section found in project file, skipping project plugin processing.");
      return;
    }
    if (!plugins_node.is_array_of_tables()) {
      CORE_LOG_ERROR("Expected 'plugins' section to be an array of tables.");
      return;
    }

    const auto* plugins_array = plugins_node.as_array();
    if (plugins_array == nullptr) {
      CORE_LOG_ERROR("'plugins' section is not a valid array of tables.");
      return;
    }

    for (const auto& item : *plugins_array) {
      if (!item.is_table()) {
        CORE_LOG_ERROR("Expected each item in 'plugins' array to be a table.");
        continue;
      }
      const auto* plugin_table = item.as_table();
      OTHER_ASSERT(plugin_table != nullptr, "Plugin item is not a table.");

      toml::node_view name_node = plugin_table->at_path("name");
      toml::node_view path_node = plugin_table->at_path("path");

      if (!name_node || !path_node) {
        CORE_LOG_ERROR("Plugin entry is missing required 'name' or 'path' field.");
        CORE_LOG_ERROR("!name_node: {}, !path_node: {}", !name_node, !path_node);
        continue;
      }
      if (!name_node.is_string() || !path_node.is_string()) {
        CORE_LOG_ERROR("Plugin entry 'name' and 'path' fields must be strings.");
        CORE_LOG_ERROR("name_node type: {}, path_node type: {}", name_node.type(), path_node.type());
        continue;
      }

      /// a plugin for the editor's own windows is no part of a game: only a driver that
      ///  edits the project loads it
      if (plugin_table->at_path("editor-only").value_or(false) && !edited) {
        CORE_LOG_DEBUG("Project plugin '{}' is for the editor only and is not loaded.", name_node.as_string()->get());
        continue;
      }

      std::string plugin_name = name_node.as_string()->get();
      filepath plugin_path = named_file(perform_tag_replacement(path_node.as_string()->get()));
      CORE_LOG_DEBUG("Project plugin specified in project file: '{}' at path '{}'", plugin_name, plugin_path.string());
      if (!std::filesystem::exists(plugin_path)) {
        CORE_LOG_ERROR("Plugin file '{}' specified in project file does not exist.", plugin_path.string());
        continue;
      }
      if (!std::filesystem::is_regular_file(plugin_path)) {
        CORE_LOG_ERROR("Plugin file '{}' specified in project file is not a regular file.", plugin_path.string());
        continue;
      }
      if (plugin_path.extension() != ".dll" && plugin_path.extension() != ".so" && plugin_path.extension() != ".dylib") {
        CORE_LOG_ERROR("Plugin file '{}' specified in project file does not have a valid library extension (.dll, .so, .dylib).", plugin_path.string());
        continue;
      }

      system->load_plugin(plugin_name, plugin_path);
    }
  }

  physics_layers read_project_physics_layers(const toml::table& project_file) {
    const toml::array* rows = project_file.at_path("physics.layers").as_array();
    if (rows == nullptr || rows->empty()) {
      return {};
    }

    physics_layers layers = physics_layers::none();
    for (const toml::node& row : *rows) {
      const toml::table* written = row.as_table();
      const std::string name = written != nullptr ? (*written)["name"].value_or(std::string{}) : std::string{};
      if (!layers.add(name)) {
        CORE_LOG_WARN("[PROJECT] The physics layer '{}' is not taken: a layer has a name, no two have one name, and there are at most {}.", name, physics_layers::kMaxLayers);
      }
    }
    if (layers.count() == 0) {
      return {};
    }

    /// what each collides with is read once every name is known
    for (const toml::node& row : *rows) {
      const toml::table* written = row.as_table();
      const opt<uint32_t> bit = written != nullptr ? layers.bit_of((*written)["name"].value_or(std::string{})) : std::nullopt;
      const toml::array* collides = written != nullptr ? (*written)["collides"].as_array() : nullptr;
      if (!bit.has_value() || collides == nullptr) {
        continue;
      }
      uint32_t mask = 0;
      for (const toml::node& other : *collides) {
        const std::string with = other.value_or(std::string{});
        if (const opt<uint32_t> named = layers.bit_of(with); named.has_value()) {
          mask |= *named;
        } else {
          CORE_LOG_WARN("[PROJECT] The physics layer '{}' collides with '{}', which is no layer of the project.", (*written)["name"].value_or(std::string{}), with);
        }
      }
      layers.set_collides(static_cast<size_t>(std::countr_zero(*bit)), mask);
    }
    return layers;
  }

  ostd::vector<filepath> read_project_lua_files(const toml::table& project_file) {
    ostd::vector<filepath> files;
    const toml::node_view listed = project_file.at_path("scripting.lua-files");
    const opt<std::string> one = project_file.at_path("scripting.projectrc-path").value<std::string>();
    if (!listed) {
      if (one.has_value() && !one->empty()) {
        files.emplace_back(*one);
      }
      return files;
    }

    if (one.has_value()) {
      CORE_LOG_WARN("[PROJECT] The project file has both 'lua-files' and 'projectrc-path': 'lua-files' is what is read.");
    }
    const toml::array* paths = listed.as_array();
    if (paths == nullptr) {
      CORE_LOG_ERROR("[PROJECT] 'lua-files' is not a list of paths: the project runs no Lua.");
      return files;
    }
    for (const toml::node& entry : *paths) {
      const opt<std::string> path = entry.value<std::string>();
      if (!path.has_value() || path->empty()) {
        CORE_LOG_ERROR("[PROJECT] An entry of 'lua-files' is not a path and is left out.");
        continue;
      }
      files.emplace_back(*path);
    }
    return files;
  }

  ostd::vector<filepath> read_project_input_maps(const toml::table& project_file) {
    ostd::vector<filepath> maps;
    const toml::array* listed = project_file.at_path("input.maps").as_array();
    if (listed == nullptr) {
      return maps;
    }
    for (const toml::node& entry : *listed) {
      const opt<std::string> path = entry.value<std::string>();
      if (!path.has_value() || path->empty()) {
        CORE_LOG_ERROR("[PROJECT] An entry of '[input] maps' is not a file and is left out.");
        continue;
      }
      maps.emplace_back(*path);
    }
    return maps;
  }

  ostd::vector<filepath> project::input_map_files() const {
    if (!input_maps_listed.empty() || project_folder.empty()) {
      return input_maps_listed;
    }
    return find_input_map_files(project_folder);
  }

  ostd::vector<filepath> read_project_lua_behavior_folders(const toml::table& project_file) {
    ostd::vector<filepath> folders;
    const toml::node_view listed = project_file.at_path("scripting.lua-behaviors");
    if (!listed) {
      return folders;
    }
    if (const opt<std::string> one = listed.value<std::string>(); one.has_value()) {
      if (!one->empty()) {
        folders.emplace_back(*one);
      }
      return folders;
    }

    const toml::array* paths = listed.as_array();
    if (paths == nullptr) {
      CORE_LOG_ERROR("[PROJECT] 'lua-behaviors' is not a folder or a list of folders: the project has no Lua behaviors.");
      return folders;
    }
    for (const toml::node& entry : *paths) {
      const opt<std::string> path = entry.value<std::string>();
      if (!path.has_value() || path->empty()) {
        CORE_LOG_ERROR("[PROJECT] An entry of 'lua-behaviors' is not a folder and is left out.");
        continue;
      }
      folders.emplace_back(*path);
    }
    return folders;
  }

  void project::take_script_type_choices(const toml::table& table) {
    PROFILE_SECTION("project::take_script_type_choices");
    ostd::vector<std::string> problems;
    type_choices = read_script_type_choices(table, &problems);
    for (const std::string& problem : problems) {
      CORE_LOG_WARN("[PROJECT] In the project file, {}.", problem);
    }
    if (subsystem<scripting_environment>::inert || subsystem<scripting_environment>::get() == nullptr) {
      return;
    }

    ostd::vector<std::pair<std::string, std::string>> answers;
    for (const script_type_choice& choice : type_choices) {
      answers.emplace_back(choice.name, choice.assembly);
    }
    subsystem<scripting_environment>::get()->set_script_type_choices(answers);
  }

  bool project::process_scripting_sections(const toml::table& table, driver_kernel* kernel) {
    PROFILE_SECTION("project::process_scripting_sections");
    read_script_file_lists(table);
    /// before any script assembly of the project is loaded, so a name means its type from the first
    take_script_type_choices(table);
    CORE_LOG_DEBUG("The project names {} Lua file(s) and {} folder(s) of Lua behaviors", lua_files.size(), lua_behavior_folders.size());
    /// a scene may be loaded before the project's Lua has run: a behaviour nobody has
    ///  yet is then kept by its name
    if (!subsystem<scripting_environment>::inert && subsystem<scripting_environment>::get() != nullptr) {
      subsystem<scripting_environment>::get()->expect_behavior_runtime(behavior_language::LUA, !lua_behavior_folders.empty());
    }
    toml::node_view scripting_node = table.at_path("scripting");
    if (!scripting_node) {
      CORE_LOG_DEBUG("No 'scripting' section found in project file, skipping scripting data processing.");
      return false;
    }
    if (!scripting_node.is_table()) {
      CORE_LOG_ERROR("Expected 'scripting' section to be a table.");
      return false;
    }

    const auto& scripting_table = scripting_node.as_table();
    if (scripting_table == nullptr) {
      CORE_LOG_ERROR("'scripting' section is not a valid table.");
      return false;
    }

    CORE_LOG_DEBUG("Processing project scripting data");

    // fix this, this is kind of messy
    bool waiting_for_script_load = false;
    scripting_table->for_each([this, &waiting_for_script_load](const toml::key& key, const toml::node& value) {
      std::string k{ key.str() };

      CORE_LOG_DEBUG("Processing scripting entry with key '{}'", k);
      if (k == "cs_project" && value.is_string()) {
        project_scripts.csproject_path = named_file(value.as_string()->get());
        waiting_for_script_load = true;
      }
    });

    /// a packaged project names the assembly that was built for it. it wins over cs_project,
    ///  so a project that has both is loaded without a build
    const auto assembly = scripting_table->get("assembly");
    if (assembly && assembly->is_string()) {
      /// written like any asset path: tags are replaced and a mount is followed. with no mount
      ///  it is found as cs_project beside it is
      const std::string written = perform_tag_replacement(assembly->as_string()->get());
      if (written.contains(file_system::kPathSeparator)) {
        /// kept as written when the mount or the file is not there, so the error names it
        const asset_path mounted = resolve_asset_path(written);
        prebuilt_assembly = mounted.found() ? mounted.resolved : filepath{ written };
      } else {
        prebuilt_assembly = named_file(written);
      }
      project_scripts.csproject_path.clear();
      waiting_for_script_load = true;
      CORE_LOG_DEBUG("Project script assembly set to '{}'; no C# project will be built", prebuilt_assembly.string());
    }

    return waiting_for_script_load;
  }

  bool project::process_scene_sections(const toml::table& table) {
    PROFILE_SECTION("project::process_scene_sections");

    scene_names_read = scene_names_of(table);
    bool has_scenes = process_scenes_table(table.at_path("scene-graph.scenes"));
    if (!has_scenes) {
      return false;
    }

    read_graph_description(table);

    auto starting_scene_node = table.at_path("scene-graph.starting-scene");
    if (starting_scene_node) {
      if (starting_scene_node.is_string()) {
        std::string starting_scene_name = starting_scene_node.as_string()->get();
        auto it = std::ranges::find_if(scenes_in_project, [&starting_scene_name](const scene& s) { return s.name == starting_scene_name; });
        if (it != scenes_in_project.end()) {
          starting_scene_id = it->scene_id;
          CORE_LOG_DEBUG("Starting scene set to '{}' with project ID {} based on project file configuration.", it->name, it->scene_id);
        } else {
          CORE_LOG_ERROR("Starting scene name '{}' specified in project file does not match any scenes in the project.", starting_scene_name);
        }
      } else {
        CORE_LOG_ERROR("Invalid type for 'scene-graph.starting-scene' field. Expected string (scene name)");
      }
    }
    CORE_LOG_DEBUG("Finished processing scene sections of project file. Total scenes in project: {}", scenes_in_project.size());
    return true;
  }

  bool project::process_scenes_table(toml::node_view<const toml::node> scenes_node) {
    if (!scenes_node) {
      CORE_LOG_DEBUG("No 'scenes' section found in project file, skipping scene data processing.");
      return false;
    }

    if (!scenes_node.is_array_of_tables()) {
      CORE_LOG_ERROR("Expected 'scenes' section to be an array of tables.");
      return false;
    }

    const auto* scenes_array = scenes_node.as_array();
    if (scenes_array == nullptr) {
      CORE_LOG_ERROR("'scenes' section is not a valid array of tables.");
      return false;
    }

    for (const auto& item : *scenes_array) {
      if (!item.is_table()) {
        CORE_LOG_ERROR("Expected each item in 'scenes' array to be a table.");
        continue;
      }
      const auto* scene_table = item.as_table();
      OTHER_ASSERT(scene_table != nullptr, "Scene item is not a table.");

      project::scene data;

      toml::node_view name_node = scene_table->at_path("name");
      toml::node_view path_node = scene_table->at_path("path");

      if (!name_node || !path_node) {
        CORE_LOG_ERROR("Scene entry is missing required 'name', 'path', or 'id' field.");
        CORE_LOG_ERROR("!name_node: {}, !path_node: {}", !name_node, !path_node);
        continue;
      }
      if (!path_node.is_string() || !name_node.is_string()) {
        CORE_LOG_ERROR("Scene entry 'name' and 'path' fields must be strings.");
        CORE_LOG_ERROR("name_node type: {}, path_node type: {}", name_node.type(), path_node.type());
        continue;
      }

      scenes_in_project.push_back({
        .name = name_node.as_string()->get(),
        .path = named_file(path_node.as_string()->get()),
        // might get overwritten if binary scene file with baked id
        .scene_id = FNV(filepath(path_node.as_string()->get()).filename().stem().string()),
      });
    }

    CORE_LOG_DEBUG("Finished processing 'scenes' section. Total scenes loaded: {}", scenes_in_project.size());
    return true;
  }

  void project::read_graph_description(const toml::table& table) {
    PROFILE_SECTION("project::read_graph_description");
    scene_graph_reading reading = read_scene_graph(table);
    /// read again for a file that changed: what was wrong before is said afresh
    std::erase_if(load_errors, [](const load_error& said) -> bool { return said.kind == load_error_kind::SCENE_GRAPH; });
    for (const std::string& problem : reading.problems) {
      CORE_LOG_ERROR("[PROJECT] The scene graph: {}.", problem);
      load_errors.push_back({ .subject = "scene graph", .message = problem, .kind = load_error_kind::SCENE_GRAPH });
    }
    for (const std::string& note : reading.notes) {
      CORE_LOG_WARN("[PROJECT] The scene graph: {}.", note);
    }
    graph_description = std::move(reading.graph);
    CORE_LOG_DEBUG("[PROJECT] The scene graph has {} scene(s) and {} transition(s).", graph_description.scenes.size(), graph_description.transitions.size());
  }

  std::string project::scene_name_of(natural_t scene_id) const {
    const auto found = std::ranges::find(scenes_in_project, scene_id, &scene::scene_id);
    return found != scenes_in_project.end() && scene_id != 0 ? found->name : std::string{};
  }

  natural_t project::scene_id_of(const std::string_view name) const {
    const auto found = std::ranges::find(scenes_in_project, name, &scene::name);
    return found != scenes_in_project.end() ? found->scene_id : 0;
  }

  namespace detail {

    void process_metadata(const toml::table& table, project::metadata& metadata) {
      toml::node_view md = table.at_path("project.metadata");
      if (!md) {
        return;
      }
      if (!md.is_array_of_tables()) {
        CORE_LOG_ERROR("Expected 'project.metadata' to be an array of tables.");
        return;
      }
      const auto* metadata_array = md.as_array();
      if (metadata_array->empty()) {
        CORE_LOG_WARN("'project.metadata' array is empty.");
        return;
      }

      for (const auto& item : *metadata_array) {
        if (!item.is_table()) {
          CORE_LOG_ERROR("Expected each item in 'project.metadata' to be a table.");
          continue;
        }
        const auto* metadata_table = item.as_table();
        OTHER_ASSERT(metadata_table != nullptr, "Metadata item is not a table.");

        toml::node_view key = metadata_table->at_path("key");
        toml::node_view value = metadata_table->at_path("value");
        if (!key || !key.is_string()) {
          CORE_LOG_ERROR("Metadata item is missing a valid 'key' field.");
          continue;
        }
        if (!value || !value.is_string()) {
          CORE_LOG_ERROR("Metadata item is missing a valid 'value' field.");
          continue;
        }

        std::string key_str = key.value_or("");
        std::string value_str = value.value_or("");
        if (key_str.empty()) {
          CORE_LOG_ERROR("Metadata item has an empty 'key' field.");
          continue;
        }

        switch (FNV(key_str)) {
          case FNV("name"): metadata.name = value_str; break;
          case FNV("description"): metadata.description = value_str; break;
          case FNV("author"): metadata.author = value_str; break;
          case FNV("version"): metadata.version = value_str; break;
          default:
            CORE_LOG_WARN("Unknown project metadata key '{}'", key_str);
            break;
        }
      }
    }

  }  // namespace detail
}  // namespace other