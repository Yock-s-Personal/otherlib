/**
 * \file driver/systems/scene_system.cpp
 **/
#include "driver/systems/scene_system.hpp"

#include <sol/types.hpp>

#include "core/named_values.hpp"
#include "input/input_system.hpp"
#include "serialization/component_codec.hpp"
#include "serialization/scene_serializer.hpp"

#include "lua/lua_sandbox.hpp"

#include "object/audio_listener_component.hpp"
#include "object/audio_source_component.hpp"
#include "object/character_controller_component.hpp"
#include "object/fog_component.hpp"
#include "object/grid_component.hpp"
#include "object/network_component.hpp"
#include "object/network_settings_component.hpp"
#include "object/physics_joint_component.hpp"
#include "object/post_effects_component.hpp"
#include "object/post_volume_component.hpp"
#include "object/probe_grid_component.hpp"
#include "object/reflection_probe_component.hpp"
#include "object/sky_component.hpp"
#include "object/ui_button_component.hpp"
#include "object/ui_canvas_component.hpp"
#include "object/ui_image_component.hpp"
#include "object/ui_rect_component.hpp"
#include "object/ui_text_component.hpp"

#include "driver/driver.hpp"
#include "driver/systems/asset_system.hpp"
#include "driver/systems/audio_system.hpp"
#include "driver/systems/project_system.hpp"
#include "driver/systems/rendering_system.hpp"
#include "driver/systems/vm_system.hpp"
#include "scripting/game_input.hpp"
#include "scripting/scene_interface.hpp"
#include "scripting/script_pictures.hpp"
#include "scripting/script_pipelines.hpp"
#include "scripting/script_storage.hpp"
#include "scripting/script_waits.hpp"
#include "scripting/script_window.hpp"

namespace other {

  namespace {

    /// by gui::button_event: what the engine calls each thing that happens to a button
    constexpr std::array<std::string_view, static_cast<size_t>(gui::button_event::NUM_BUTTON_EVENTS)> kButtonEventNames = {
      "ui.button-hovered",
      "ui.button-unhovered",
      "ui.button-pressed",
      "ui.button-released",
      "ui.button-clicked",
      "ui.button-focused",
      "ui.button-unfocused",
      "ui.cancelled",
    };

    /// by physics_notice::kind: what met, parted or broke. each carries named values: the
    ///  object, the other, and for a meeting the point and the normal from the one to the
    ///  other; a joint that broke carries the object, what it held to and the force
    constexpr std::array<std::string_view, 5> kPhysicsEventNames = {
      "physics.collision-began",
      "physics.collision-ended",
      "physics.trigger-entered",
      "physics.trigger-left",
      "physics.joint-broken",
    };

  }  // namespace

  void scene_system::initialize(driver_kernel* kernel) {
    PROFILE_SECTION("scene_system::initialize");
    project_scene_graph = make_scope<scene_graph>();
    OTHER_ASSERT(project_scene_graph != nullptr, "Failed to create project scene graph.");

    component_reg = make_scope<component_registry>();
    OTHER_ASSERT(component_reg != nullptr, "Failed to create component registry for scene system.");

    auto& events = get_driver().get_event_system();
    OTHER_ASSERT(events != nullptr, "Event system is not initialized.");

    events->register_event("scene.load-scene");
    events->add_listener("scene.load-scene", std::bind_front(&scene_system::handle_scene_load_event, this));
    events->register_event("scene.asset-loaded");
    events->add_listener("scene.asset-loaded", std::bind_front(&scene_system::handle_scene_asset_loaded_event, this));
    events->register_event("scene.asset-unloaded");
    events->add_listener("scene.asset-unloaded", std::bind_front(&scene_system::handle_scene_asset_unloaded_event, this));

    events->register_event("scene.unload-scene");
    events->add_listener("scene.unload-scene", std::bind_front(&scene_system::handle_scene_unload_event, this));
    events->register_event("scene.request-info");
    events->add_listener("scene.request-info", std::bind_front(&scene_system::handle_scene_info_event, this));
    events->register_event("scene.playback-command");
    events->add_listener("scene.playback-command", std::bind_front(&scene_system::handle_scene_playback_command_event, this));

    events->register_event("scene.activated");
    events->register_event("scene.deactivated");
    /// a scene of the project came into, or went out of, memory: its id
    events->register_event("scene.loaded");
    events->register_event("scene.unloaded");
    /// a change that waits for the scene it leads to: when the wait begins, when the scene
    ///  is ready, and when it could not be loaded. each with that scene's id
    events->register_event("scene.change-waiting");
    /// what happens to a button of the game's UI, each with the button's object: for
    ///  whoever the button does not name. the last is cancel, with the button in focus
    for (const std::string_view name : kButtonEventNames) {
      events->register_event(name);
    }
    for (const std::string_view name : kPhysicsEventNames) {
      events->register_event(name);
    }
    /// registered here and not by the audio system, so that a listener is taken
    ///  where no sound runs
    events->register_event(kAudioFinishedEvent);
    events->register_event(kAnimationFinishedEvent);
    events->register_event(kAnimationStateEnteredEvent);
    events->register_event(kAnimationStateLeftEvent);
    script_window::register_events(*events);
    events->register_event("scene.change-ready");
    events->register_event("scene.change-failed");

    events->register_event("ls.scenes");
    events->add_listener("ls.scenes", [this](const value& data) { handle_ls_scenes_event(&get_driver().get_kernel(), data); });

    register_components();

    scene_interface::initialize(&get_driver());
  }

  void scene_system::tick(driver_kernel* kernel, double dt) {
    PROFILE_SECTION("scene_system::tick");
    if (graph_stale) {
      graph_stale = false;
      follow_scene_graph();
    }
    if (waiting_change.has_value()) {
      settle_waiting_change();
    }
    {
      /// before the scene's update: what an update begins is due no sooner than the next frame
      const scene* active = get_active_scene();
      const bool playing = active != nullptr && active->is_playing();
      script_waits::pump(playing ? dt * active->time_scale_now() : 0.0, dt, playing);
    }
    if (scene* active_scene = get_active_scene(); active_scene != nullptr) {
      OTHER_ASSERT(kernel->has_core_system<asset_system>(), "Asset system is not available in driver kernel.");
      point_at_game_ui(kernel, *active_scene, dt);
      /// contacts can be many: they are kept and told only while something listens
      auto& events = get_driver().get_event_system();
      const bool contacts_heard = std::ranges::any_of(kPhysicsEventNames, [&events](const std::string_view name) -> bool {
        return events->has_listeners(name);
      });
      active_scene->keep_physics_notices(contacts_heard);
      active_scene->update(dt, sibling<asset_system>(*kernel).get_asset_manager());
      if (contacts_heard) {
        raise_physics_events(*active_scene);
      }
      raise_animation_state_changes(*events, *active_scene);
      raise_animation_ends(*events, *active_scene);
      active_scene->late_update(dt);
      /// not gated on playback, scripts draw debug/scene overlays every frame
      active_scene->render_update(dt);
    }
  }

  void raise_animation_ends(event_system& events, const scene& active) {
    for (const animation_end& ended : active.animation_ends()) {
      named_values told;
      told.object("object", ended.object).text("clip", ended.clip);
      /// one a graph played says which of its states it was
      if (!ended.state.empty()) {
        told.text("state", ended.state);
      }
      events.trigger_event(kAnimationFinishedEvent, told);
    }
  }

  void raise_animation_state_changes(event_system& events, const scene& active) {
    for (const animation_state_change& change : active.animation_state_changes()) {
      named_values told;
      told.object("object", change.object).text("state", change.state);
      events.trigger_event(change.entered ? kAnimationStateEnteredEvent : kAnimationStateLeftEvent, told);
    }
  }

  void scene_system::raise_physics_events(scene& active) {
    PROFILE_SECTION("scene_system::raise_physics_events");
    auto& events = get_driver().get_event_system();
    for (const physics_notice& notice : active.take_physics_notices()) {
      named_values told;
      told.object("object", notice.object).object("other", notice.other);
      switch (notice.what) {
        case physics_notice::COLLISION_BEGAN:
        case physics_notice::TRIGGER_ENTERED:
          told.vec3("point", notice.point).vec3("normal", notice.normal);
          break;
        case physics_notice::JOINT_BROKEN: told.decimal("force", static_cast<double>(notice.force)); break;
        default: break;
      }
      events->trigger_event(kPhysicsEventNames[notice.what], told);
    }
  }

  void scene_system::shutdown(driver_kernel* kernel) {
    OTHER_ASSERT(project_scene_graph != nullptr, "Project scene graph is not initialized.");
    OTHER_ASSERT(active_scene == nullptr, "There is an active scene. Cannot shutdown scene system while a scene is active.");
    PROFILE_SECTION("scene_system::shutdown");
    project_scene_graph->clear();
    project_scene_graph = nullptr;
  }

  void scene_system::load_project_scene_graph(project& p) {
    PROFILE_SECTION("scene_system::load_project_scene_graph");
    /// what was kept was the last project's
    kept_scenes.clear();
    for (auto& scene_data : p.get_scenes()) {
      /// the rest are loaded as the active scene comes to have an edge to them
      if (!scene_data.wanted) {
        continue;
      }
      if (!std::filesystem::exists(scene_data.path)) {
        CORE_LOG_ERROR("Scene file '{}' for scene '{}' in project does not exist. Skipping loading this scene.", scene_data.path.string(), scene_data.name);
        continue;
      }

      natural_t id = add_scene_to_scene_graph(scene_data.path);
      OTHER_ASSERT(scene_data.scene_id == id, "Scene ID mismatch for scene '{}'. Expected {}, got {}.", scene_data.name, scene_data.scene_id, id);
      CORE_LOG_DEBUG("Loaded scene '{}' with ID {} from project.", scene_data.name, id);
    }
  }

  natural_t scene_system::add_scene_to_scene_graph(const filepath& scene_path) {
    OTHER_ASSERT(project_scene_graph != nullptr, "Project scene graph is not initialized.");
    PROFILE_SECTION("scene_system::add_scene_to_scene_graph");
    if (!std::filesystem::exists(scene_path)) {
      CORE_LOG_ERROR("Scene file does not exist: {}", scene_path.string());
      CORE_LOG_ERROR("Can not add scene '{}' to scene graph", scene_path.filename().stem().string());
      return 0;
    }

    if (!serialization::is_scene_file_extension(scene_path.extension().string())) {
      CORE_LOG_ERROR("Scene file '{}' is not a scene document ({}/{} expected).", scene_path.string(), serialization::kSceneTomlExtension, serialization::kSceneBinaryExtension);
      CORE_LOG_ERROR("Lua scene files are no longer loadable - migrate the scene to a .oscn document and reference the lua as its behavior-hook `script`.");
      return 0;
    }

    if (project_scene_graph->has_scene(scene_path.filename().stem().string())) {
      CORE_LOG_DEBUG("Scene '{}' already exists in scene graph.", scene_path.filename().stem().string());
      return FNV(scene_path.filename().stem().string());
    }

    auto id = create_empty_scene(scene_path.filename().stem().string(), false);
    OTHER_ASSERT(id != 0, "Failed to add scene [{}] to scene graph.", scene_path.string());
    CORE_LOG_DEBUG("Added scene [{}] to scene graph with ID {}", scene_path.string(), id);

    auto* s = get_scene(id);
    OTHER_ASSERT(s != nullptr, "Failed to retrieve scene [{}] after adding to scene graph.", scene_path.string());

    /// set here, not on load success, so a failed load can still be matched to this scene
    s->asset_id = get_driver().add_scene_asset(s, scene_path);
    if (s->asset_id == 0) {
      CORE_LOG_ERROR("Failed to add scene asset for '{}'", scene_path.string());
    }
    return id;
  }

  natural_t scene_system::create_empty_scene(const std::string_view name, bool add_asset) {
    PROFILE_SECTION("scene_system::create_empty_scene");
    auto [id, ptr] = project_scene_graph->create_new_scene(name);
    if (add_asset) {
      get_driver().add_scene_asset(ptr);
    }
    return id;
  }

  natural_t scene_system::get_id_of_scene(const std::string_view name) {
    return project_scene_graph->get_id_of_scene(name);
  }

  scene* scene_system::get_scene(natural_t id) {
    OTHER_ASSERT(project_scene_graph != nullptr, "Project scene graph is not initialized.");
    return project_scene_graph->find_scene(id);
  }

  natural_t scene_system::id_of_project_scene(const std::string_view name) {
    if (project_scene_graph == nullptr) {
      return 0;
    }
    const scene* found = project_scene_graph->find_scene(std::string{ name });
    if (found != nullptr) {
      return found->id;
    }
    /// a scene that is not loaded is not in the graph, and a script still has to be able to
    ///  tell which scene an event is about
    auto& kernel = get_driver().get_kernel();
    if (!kernel.has_core_system<project_system>() || !kernel.get_core_system<project_system>().has_project()) {
      return 0;
    }
    return kernel.get_core_system<project_system>().get_project().scene_id_of(name);
  }

  natural_t scene_system::active_scene_id() const {
    return active_scene != nullptr ? active_scene->id : 0;
  }

  void scene_system::set_scene_to_active(natural_t scene_id) {
    OTHER_ASSERT(project_scene_graph != nullptr, "Project scene graph is not initialized.");
    PROFILE_SECTION("scene_system::set_scene_to_active");
    if (active_scene != nullptr && active_scene->id == scene_id) {
      CORE_LOG_DEBUG("Scene [{}:{}] is already active, no need to set active again.", active_scene->id, active_scene->name);
      return;
    }

    if (active_scene != nullptr) {
      CORE_LOG_DEBUG("Another scene [{}:{}] is already active, unloading it first.", active_scene->id, active_scene->name);
      unload_active_scene();
    }
    CORE_LOG_DEBUG("Setting scene [{}] to active.", scene_id);

    active_scene = project_scene_graph->find_scene(scene_id);
    OTHER_ASSERT(active_scene != nullptr, "Scene with ID {} not found in scene graph.", scene_id);
    CORE_LOG_DEBUG("Scene [{}:{}] Activation.", active_scene->id, active_scene->name);

    lua_sandbox& sandbox = active_scene->get_sandbox();
    opt<sol::table> native_table = sandbox["__other_native"];
    if (native_table.has_value() && native_table->valid()) {
      sol::table scene_table = sandbox["__other_native"]["__native_scene"];
      sol::table scene_interface_table = sandbox["__other_native"]["__scene_interface"];

      scene_table["__native_pointer"] = active_scene;
      scene_table.set_function(
        "create_scene_object",
        sol::overload(
          [s = active_scene](const std::string& name) -> natural_t {
            OTHER_ASSERT(s != nullptr, "Active scene is null.");
            CORE_LOG_DEBUG("Lua scene boundary: creating scene object with name '{}'", name);
            return s->create_object(name).id;
          },
          [s = active_scene](const std::string& name, const glm::vec3& world_position) -> natural_t {
            OTHER_ASSERT(s != nullptr, "Active scene is null.");
            CORE_LOG_DEBUG("Lua scene boundary: creating scene object with name '{}' at position ({}, {}, {})", name, world_position.x, world_position.y, world_position.z);
            return s->create_object(name, world_position).id;
          },
          [s = active_scene](const std::string& name, const glm::vec3& world_position, natural_t parent_id) -> natural_t {
            OTHER_ASSERT(s != nullptr, "Active scene is null.");
            CORE_LOG_DEBUG("Lua scene boundary: creating parented scene object with name '{}' at position ({}, {}, {}) with parent ID {}", name, world_position.x, world_position.y, world_position.z, parent_id);
            return s->create_object(name, world_position, &s->get_object(parent_id)).id;
          }));
    } else {
      CORE_LOG_WARN("Scene native binding table '__other_native' is invalid.");
    }

    /// declarative content first, then the behavior-hook script - both only happen the
    ///  first time the scene activates
    {
      PROFILE_SECTION("scene_system::set_scene_to_active--instantiate-scene");
      active_scene->instantiate_pending_document();
      active_scene->run_script_file();
    }

    auto& storage = active_scene->get_storage();
    if ((*storage.sandbox)["OnSceneActivate"].valid()) {
      PROFILE_SECTION("scene_system::set_scene_to_active--on_scene_activate");
      CORE_LOG_DEBUG("Calling 'OnSceneActivate' for scene [{}:{}]", active_scene->id, active_scene->name);
      sol::protected_function on_scene_activate_fn = (*storage.sandbox)["OnSceneActivate"];
      sol::protected_function_result result = on_scene_activate_fn();
      if (!result.valid()) {
        CORE_LOG_ERROR("Failed to execute 'OnSceneActivate' for scene [{}:{}]", active_scene->id, active_scene->name);
        sol::error err = result;
        CORE_LOG_ERROR("Lua Error: {}", err.what());
      }
    }

    auto& events = get_driver().get_event_system();
    events->trigger_event("scene.activated", active_scene->id);
    get_driver().on_scene_activated(active_scene->id);

    if (get_driver().should_auto_play_scenes()) {
      CORE_LOG_DEBUG("Auto-playing scene [{}:{}] on activation.", active_scene->id, active_scene->name);
      script_waits::begin_play();
      game_input::begin_play(get_driver());
      active_scene->play();
      get_driver().on_scene_played(active_scene->id);
    }
    /// by whatever route it became active, its neighbours are what is to be loaded now
    graph_stale = true;
  }

  void scene_system::follow_scene_graph() {
    PROFILE_SECTION("scene_system::follow_scene_graph");
    auto& kernel = get_driver().get_kernel();
    if (!kernel.has_core_system<project_system>() || !kernel.get_core_system<project_system>().has_project()) {
      return;
    }
    project& open = kernel.get_core_system<project_system>().get_project();
    if (!open.is_loaded()) {
      return;
    }

    const natural_t active_id = active_scene != nullptr ? active_scene->id : 0;
    /// edges are the game's: a driver that edits has the scene it edits alone, until it
    ///  plays it. the scene a play began in stays for the stop to come back to
    const bool plays = active_scene != nullptr && (active_scene->is_playing() || active_scene->is_paused());
    const bool follow_edges = !get_driver().edits_projects() || plays || waiting_change.has_value();
    ostd::vector<natural_t> kept = kept_scenes;
    if (play_began_in != 0) {
      kept.push_back(play_began_in);
    }
    open.want_scenes_for(active_id, follow_edges, kept);

    bool changed = false;
    ostd::vector<natural_t> seen;
    for (const project::scene& entry : open.get_scenes()) {
      const natural_t id = entry.scene_id;
      if (id == 0 || std::ranges::contains(seen, id)) {
        continue;
      }
      seen.push_back(id);
      /// two of the project's names can be one scene's: wanted by either is wanted
      const bool wanted = std::ranges::any_of(open.get_scenes(), [id](const project::scene& other) -> bool { return other.scene_id == id && other.wanted; });

      if (wanted && entry.load_state == scene_load_state::NOT_LOADED) {
        if (add_scene_to_scene_graph(entry.path) == 0) {
          continue;
        }
        CORE_LOG_INFO("[SCENE] '{}' is being loaded.", entry.name);
        open.set_scene_load_state(id, scene_load_state::LOADING);
        changed = true;
      } else if (!wanted && entry.load_state == scene_load_state::LOADED && id != active_id) {
        scene* loaded = project_scene_graph->find_scene(id);
        if (loaded == nullptr || loaded->asset_id == 0) {
          continue;
        }
        CORE_LOG_INFO("[SCENE] '{}' is being unloaded: the active scene does not load it and nothing asks for it.", entry.name);
        open.set_scene_load_state(id, scene_load_state::UNLOADING);
        get_driver().begin_asset_unload(loaded->asset_id);
        changed = true;
      }
    }
    /// the files a scene needs come and go with it, but for what another scene still needs
    if ((changed || roots_stale) && kernel.has_core_system<asset_system>()) {
      kernel.get_core_system<asset_system>().change_roots(open.resolve_roots());
    }
    roots_stale = false;
  }

  void scene_system::let_go_of_scenes(std::span<const project::scene_that_left> left) {
    PROFILE_SECTION("scene_system::let_go_of_scenes");
    for (const project::scene_that_left& gone : left) {
      if (gone.load_state == scene_load_state::LOADING) {
        leaving_scenes.push_back(gone.scene_id);
        continue;
      }
      if (gone.load_state != scene_load_state::LOADED || !project_scene_graph->has_scene(gone.scene_id)) {
        continue;
      }
      const scene* loaded = project_scene_graph->find_scene(gone.scene_id);
      if (loaded == nullptr || loaded->asset_id == 0) {
        continue;
      }
      CORE_LOG_INFO("[SCENE] '{}' is being unloaded: it is no longer one of the project's scenes.", gone.name);
      get_driver().begin_asset_unload(loaded->asset_id);
    }
    if (!left.empty()) {
      roots_stale = true;
      graph_stale = true;
    }
  }

  bool scene_system::request_scene_load(const std::string_view scene_name) {
    PROFILE_SECTION("scene_system::request_scene_load");
    auto& kernel = get_driver().get_kernel();
    if (active_scene == nullptr || !kernel.has_core_system<project_system>() || !kernel.get_core_system<project_system>().has_project() ||
        !kernel.get_core_system<project_system>().get_project().is_loaded()) {
      CORE_LOG_ERROR("[SCENE] '{}' was not loaded: no project is open, or no scene is active.", scene_name);
      return false;
    }
    project& open = kernel.get_core_system<project_system>().get_project();
    if (open.scene_id_of(scene_name) == 0) {
      CORE_LOG_ERROR("[SCENE] '{}' was not loaded: the project has no scene '{}'.", scene_name, scene_name);
      return false;
    }
    if (!open.ask_for_scene(scene_name, active_scene->id)) {
      CORE_LOG_ERROR("[SCENE] '{}' was not loaded: there is no way to it from '{}' in the project's scene graph.", scene_name, open.scene_name_of(active_scene->id));
      return false;
    }
    graph_stale = true;
    return true;
  }

  scene_load_state scene_system::load_state_of(const std::string_view scene_name) {
    auto& kernel = get_driver().get_kernel();
    if (!kernel.has_core_system<project_system>() || !kernel.get_core_system<project_system>().has_project()) {
      return scene_load_state::UNKNOWN;
    }
    return kernel.get_core_system<project_system>().get_project().load_state_of(scene_name);
  }

  scene_load_state scene_system::load_state_of(natural_t scene_id) {
    auto& kernel = get_driver().get_kernel();
    if (scene_id == 0 || !kernel.has_core_system<project_system>() || !kernel.get_core_system<project_system>().has_project()) {
      return scene_load_state::UNKNOWN;
    }
    const project& open = kernel.get_core_system<project_system>().get_project();
    const std::string name = open.scene_name_of(scene_id);
    return name.empty() ? scene_load_state::UNKNOWN : open.load_state_of(name);
  }

  void scene_system::keep_scene(natural_t scene_id, bool keep) {
    if (scene_id == 0 || keep == keeps_scene(scene_id)) {
      return;
    }
    if (keep) {
      kept_scenes.push_back(scene_id);
    } else {
      std::erase(kept_scenes, scene_id);
    }
    graph_stale = true;
  }

  void scene_system::settle_waiting_change() {
    if (!waiting_change->waits_for_load) {
      carry_out_scene_change();
      return;
    }

    auto& kernel = get_driver().get_kernel();
    const std::string to = waiting_change->plan.to;
    const natural_t to_id = waiting_change->to_id;
    const bool open = kernel.has_core_system<project_system>() && kernel.get_core_system<project_system>().has_project() && kernel.get_core_system<project_system>().get_project().is_loaded();
    const scene_load_state state = open ? kernel.get_core_system<project_system>().get_project().load_state_of(to) : scene_load_state::UNKNOWN;
    if (state == scene_load_state::LOADED && project_scene_graph->has_scene(to_id)) {
      CORE_LOG_INFO("[SCENE] '{}' is loaded: the change that waited for it happens now.", to);
      get_driver().get_event_system()->trigger_event("scene.change-ready", to_id);
      carry_out_scene_change();
    } else if (state == scene_load_state::FAILED || state == scene_load_state::UNKNOWN) {
      CORE_LOG_ERROR("[SCENE] The change from '{}' to '{}' was called off: '{}' could not be loaded.", waiting_change->plan.from, to, to);
      waiting_change.reset();
      get_driver().get_event_system()->trigger_event("scene.change-failed", to_id);
    }
  }

  void scene_system::unload_active_scene() {
    PROFILE_SECTION("scene_system::unload_active_scene");
    if (active_scene == nullptr) {
      return;
    }

    if (active_scene->is_playing()) {
      active_scene->stop();
      active_scene->reset();
    }

    auto& storage = active_scene->get_storage();
    if ((*storage.sandbox)["OnSceneDeactivate"].valid()) {
      CORE_LOG_DEBUG("Calling 'OnSceneDeactivate' for scene [{}:{}]", active_scene->id, active_scene->name);
      sol::protected_function on_scene_deactivate_fn = (*storage.sandbox)["OnSceneDeactivate"];
      sol::protected_function_result result = on_scene_deactivate_fn();
      if (!result.valid()) {
        CORE_LOG_ERROR("Failed to execute 'OnSceneDeactivate' for scene [{}:{}]", active_scene->id, active_scene->name);
        sol::error err = result;
        CORE_LOG_ERROR("Lua Error: {}", err.what());
      }
    }

    lua_sandbox& sandbox = active_scene->get_sandbox();
    opt<sol::table> native_table = sandbox["__other_native"];
    if (native_table.has_value() && native_table->valid()) {
      sol::table scene_table = sandbox["__other_native"]["__native_scene"];
      sol::table scene_interface_table = sandbox["__other_native"]["__scene_interface"];

      scene_table["__native_pointer"] = sol::nil;
      scene_table.set_function(
        "create_scene_object",
        sol::overload(
          [](const std::string& name) -> natural_t {
            OTHER_ASSERT(false, "Active scene is null. Should not be accessing scene through lua script with no scene active.");
          },
          [](const std::string& name, const glm::vec3& world_position) -> natural_t {
            OTHER_ASSERT(false, "Active scene is null. Should not be accessing scene through lua script with no scene active.");
          }));
    } else {
      CORE_LOG_WARN("Scene native binding table '__other_native' is invalid.");
    }

    get_driver().get_event_system()->trigger_event("scene.deactivated", active_scene->id);
    get_driver().on_scene_deactivated(active_scene->id);
    active_scene = nullptr;
  }

  namespace {

    /// "the lua function 'fade_out', on the way out of 'Menu' to 'Level',"
    std::string described(const transition_function& function, const std::string_view when, const std::string_view from, const std::string_view to) {
      return std::format("the {} function '{}', {} '{}' {} '{}',", transition_language_key(function.written_in), function.name, when, from, when == "on the way out of" ? "to" : "from", to);
    }

    constexpr std::string_view kOnTheWayOut = "on the way out of";
    constexpr std::string_view kOnTheWayIn = "on the way into";

  }  // namespace

  scene_change_answer scene_system::request_scene_change(const std::string_view scene_name) {
    PROFILE_SECTION("scene_system::request_scene_change");
    auto& kernel = get_driver().get_kernel();
    const auto refused = [scene_name](scene_change_answer answer, const std::string_view from) -> scene_change_answer {
      CORE_LOG_ERROR("[SCENE] The change to '{}' was refused: {}.", scene_name, scene_change_refusal(answer, from, scene_name));
      return answer;
    };

    if (active_scene == nullptr || !kernel.has_core_system<project_system>()) {
      return refused(scene_change_answer::NOTHING_TO_LEAVE, {});
    }
    auto& projects = kernel.get_core_system<project_system>();
    if (!projects.has_project() || !projects.get_project().is_loaded()) {
      return refused(scene_change_answer::NOTHING_TO_LEAVE, {});
    }

    project& open = projects.get_project();
    const std::string from = open.scene_name_of(active_scene->id);
    if (waiting_change.has_value()) {
      return refused(scene_change_answer::ANOTHER_WAITING, from);
    }

    scene_change_plan plan = plan_scene_change(open.get_graph_description(), from, scene_name);
    if (plan.answer != scene_change_answer::ACCEPTED) {
      return refused(plan.answer, from);
    }
    /// a scene that could not be loaded was dropped from the project
    const natural_t to_id = open.scene_id_of(scene_name);
    if (to_id == 0) {
      return refused(scene_change_answer::NO_SUCH_SCENE, from);
    }
    /// two of the project's names can be one scene's
    if (to_id == active_scene->id) {
      return refused(scene_change_answer::ALREADY_THERE, from);
    }

    CORE_LOG_INFO("[SCENE] A change from '{}' to '{}' was asked for.", from, scene_name);
    /// one that is not loaded is loaded first: the change waits and the game goes on
    const bool loaded = open.load_state_of(scene_name) == scene_load_state::LOADED && project_scene_graph->has_scene(to_id);
    if (!loaded) {
      open.ask_for_scene(scene_name, active_scene->id);
      graph_stale = true;
      CORE_LOG_INFO("[SCENE] '{}' is not loaded: the change waits for it.", scene_name);
      get_driver().get_event_system()->trigger_event("scene.change-waiting", to_id);
    }
    waiting_change = accepted_change{ .plan = std::move(plan), .to_id = to_id, .waits_for_load = !loaded };
    return scene_change_answer::ACCEPTED;
  }

  scene_change_answer scene_system::request_scene_change_along(const std::string_view from, const std::string_view to) {
    auto& kernel = get_driver().get_kernel();
    const bool open = active_scene != nullptr && kernel.has_core_system<project_system>() && kernel.get_core_system<project_system>().has_project();
    /// by the scene and not by the name: two of the project's names can be one scene's
    if (!open || kernel.get_core_system<project_system>().get_project().scene_id_of(from) != active_scene->id) {
      CORE_LOG_ERROR("[SCENE] The change from '{}' to '{}' was refused: the active scene is not '{}'.", from, to, from);
      return scene_change_answer::NO_EDGE;
    }
    return request_scene_change(to);
  }

  void scene_system::run_scene_handlers(bool leaving, const std::string_view scene_name, const std::string_view other_name, natural_t from_id, natural_t to_id) {
    auto& kernel = get_driver().get_kernel();
    if (!kernel.has_core_system<vm_system>()) {
      return;
    }
    /// as a function a transition names is: the scene left, then the scene entered
    const uint64_t scenes[] = { from_id, to_id };
    kernel.get_core_system<vm_system>().project_program().call_all(leaving ? callable_kind::SCENE_EXIT : callable_kind::SCENE_ENTER, scene_name, other_name, scenes);
  }

  void scene_system::carry_out_scene_change() {
    PROFILE_SECTION("scene_system::carry_out_scene_change");
    const accepted_change change = std::move(*waiting_change);
    waiting_change.reset();
    const scene_change_plan& plan = change.plan;
    if (active_scene == nullptr || !project_scene_graph->has_scene(change.to_id)) {
      CORE_LOG_ERROR("[SCENE] The change from '{}' to '{}' was called off: one of the two scenes is no longer there.", plan.from, plan.to);
      return;
    }

    /// at each step what the project file names runs first, then what the project's
    ///  command-language sources handle of the same step
    const natural_t from_id = active_scene->id;
    for (size_t i = 0; i < plan.on_exit.size(); ++i) {
      if (i == plan.scene_exits) {
        run_scene_handlers(true, plan.from, {}, from_id, change.to_id);
      }
      run_transition_function(plan.on_exit[i], kOnTheWayOut, plan.from, plan.to);
    }
    if (plan.scene_exits >= plan.on_exit.size()) {
      run_scene_handlers(true, plan.from, {}, from_id, change.to_id);
    }
    run_scene_handlers(true, plan.from, plan.to, from_id, change.to_id);

    /// a scene that is played is left for one that plays: a driver that plays every scene
    ///  it makes active has done so already
    const bool was_playing = active_scene->is_playing();
    set_scene_to_active(change.to_id);
    if (was_playing && active_scene != nullptr && !active_scene->is_playing()) {
      active_scene->play();
      get_driver().on_scene_played(active_scene->id);
    }

    for (size_t i = 0; i < plan.on_enter.size(); ++i) {
      if (i == plan.edge_enters) {
        run_scene_handlers(false, plan.to, plan.from, from_id, change.to_id);
      }
      run_transition_function(plan.on_enter[i], kOnTheWayIn, plan.to, plan.from);
    }
    if (plan.edge_enters >= plan.on_enter.size()) {
      run_scene_handlers(false, plan.to, plan.from, from_id, change.to_id);
    }
    run_scene_handlers(false, plan.to, {}, from_id, change.to_id);
    CORE_LOG_INFO("[SCENE] Changed from '{}' to '{}'.", plan.from, plan.to);
  }

  gui::navigation scene_system::read_ui_navigation(double dt) {
    const input_system* input = subsystem<input_system>::get();
    constexpr float kStick = 0.5f;
    /// an action the project's input map has is the project's to bind, and the engine's
    ///  own keys for it are then not read
    const auto asked = [input](const std::string_view action, const auto& otherwise) -> bool {
      return input->has_action(action) ? input->is_action_pressed(action) : otherwise();
    };

    const bool pad = input->is_gamepad_connected();
    const float across = pad ? input->get_gamepad_axis(gamepad_axis::LEFT_STICK_X) : 0.f;
    const float down = pad ? input->get_gamepad_axis(gamepad_axis::LEFT_STICK_Y) : 0.f;
    const bool left = asked("ui-left", [&]() { return input->is_key_down(key_code::ARROW_LEFT) || input->is_key_down(key_code::A) || (pad && (input->is_gamepad_button_down(gamepad_button::DPAD_LEFT) || across < -kStick)); });
    const bool right = asked("ui-right", [&]() { return input->is_key_down(key_code::ARROW_RIGHT) || input->is_key_down(key_code::D) || (pad && (input->is_gamepad_button_down(gamepad_button::DPAD_RIGHT) || across > kStick)); });
    const bool up = asked("ui-up", [&]() { return input->is_key_down(key_code::ARROW_UP) || input->is_key_down(key_code::W) || (pad && (input->is_gamepad_button_down(gamepad_button::DPAD_UP) || down < -kStick)); });
    const bool below = asked("ui-down", [&]() { return input->is_key_down(key_code::ARROW_DOWN) || input->is_key_down(key_code::S) || (pad && (input->is_gamepad_button_down(gamepad_button::DPAD_DOWN) || down > kStick)); });

    /// two that are against each other are neither
    gui::nav_direction held = gui::nav_direction::NONE;
    if (left != right) {
      held = left ? gui::nav_direction::LEFT : gui::nav_direction::RIGHT;
    } else if (up != below) {
      held = up ? gui::nav_direction::UP : gui::nav_direction::DOWN;
    }

    gui::navigation asked_for;
    asked_for.move = ui_repeat.step(held, dt);
    asked_for.submit = asked("ui-submit", [&]() { return input->is_key_down(key_code::ENTER) || input->is_key_down(key_code::NUMPAD_ENTER) || input->is_key_down(key_code::SPACE) || (pad && input->is_gamepad_button_down(gamepad_button::FACE_DOWN)); });
    asked_for.cancel = input->has_action("ui-cancel") ? input->is_action_just_pressed("ui-cancel") :
                                                        input->is_key_pressed(key_code::ESCAPE) || (pad && input->is_gamepad_button_pressed(gamepad_button::FACE_RIGHT));
    return asked_for;
  }

  void scene_system::point_at_game_ui(driver_kernel* kernel, scene& active, double dt) {
    gui::scene_canvases& canvases = active.canvases();
    const gui::pointed before = canvases.pointing();

    /// a stopped scene's buttons are looked at and not pressed: nothing is under the
    ///  pointer then, held or in focus, and none is left so from when it played
    const bool answers = active.is_playing() && !active.is_paused() && kernel->has_core_system<rendering_system>() && kernel->get_core_system<rendering_system>().game_ui_on();
    if (answers) {
      canvases.point(kernel->get_core_system<rendering_system>().game_pointer());
      canvases.navigate(active, read_ui_navigation(dt));
    } else {
      canvases.reset_pointer();
      ui_repeat = {};
    }

    ui_changes.clear();
    gui::changes_between(before, canvases.pointing(), ui_changes);
    if (ui_changes.empty()) {
      return;
    }
    /// told first, with the button still as it was: a function a click runs may take it away
    auto& events = get_driver().get_event_system();
    natural_t clicked = 0;
    for (const gui::button_change& change : ui_changes) {
      events->trigger_event(kButtonEventNames[static_cast<size_t>(change.what)], static_cast<uint64_t>(change.button));
      if (change.what == gui::button_event::CLICKED) {
        clicked = change.button;
      }
    }
    if (clicked != 0) {
      run_click_functions(active, clicked);
    }
  }

  void scene_system::run_click_functions(scene& s, natural_t button_object) {
    PROFILE_SECTION("scene_system::run_click_functions");
    if (!s.has_object(button_object)) {
      return;
    }
    const scene_object& object = s.get_object(button_object);
    const ui_button_component* button = s.get_component<ui_button_component>(&object);
    if (button == nullptr || !button->interactable) {
      return;
    }

    /// what a function does may take the button, or its scene, away: its list is kept
    const ostd::vector<ui_function> functions = button->on_click;
    const std::string object_name = object.name;
    auto& kernel = get_driver().get_kernel();
    for (const ui_function& named : functions) {
      static_assert(static_cast<uint32_t>(ui_function_language::DOTNET) == static_cast<uint32_t>(transition_function::language::DOTNET) &&
                      static_cast<uint32_t>(ui_function_language::LUA) == static_cast<uint32_t>(transition_function::language::LUA) &&
                      static_cast<uint32_t>(ui_function_language::OCMD) == static_cast<uint32_t>(transition_function::language::OCMD),
                    "a click's function and a scene change's are written in the same languages, in the same order.");
      const transition_function function{ .written_in = static_cast<transition_function::language>(named.written_in), .name = named.name };
      const std::string what = std::format("the {} function '{}' of button '{}'", transition_language_key(function.written_in), function.name, object_name);
      if (function.name.empty()) {
        continue;
      }

      switch (function.written_in) {
        case transition_function::language::LUA:
          if (!has_transition_function(function)) {
            CORE_LOG_ERROR("[GAME UI] {} was not run: the project's Lua files have no function of that name.", what);
          } else if (!kernel.get_core_system<project_system>().get_project_lua().call_function(function.name, button_object)) {
            CORE_LOG_ERROR("[GAME UI] {} failed.", what);
          }
          break;

        case transition_function::language::DOTNET: {
          auto* env = subsystem<scripting_environment>::inert ? nullptr : subsystem<scripting_environment>::get();
          const int32_t ran = env == nullptr ? 0 :
                                               env->call_static_dotnet_method<int32_t>("Other.GameUI", "RunClick", static_cast<const void*>(function.name.data()),
                                                                                       static_cast<int32_t>(function.name.size()), static_cast<uint64_t>(button_object));
          if (ran == 0) {
            CORE_LOG_ERROR("[GAME UI] {} was not run: no script assembly has a static method of that name that takes the object clicked or nothing.", what);
          } else if (ran != 1) {
            CORE_LOG_ERROR("[GAME UI] {} failed.", what);
          }
        } break;

        case transition_function::language::OCMD: {
          if (!has_transition_function(function)) {
            CORE_LOG_ERROR("[GAME UI] {} was not run: the project's command-language sources have no function of that name, or did not build.", what);
            break;
          }
          /// a number is what a program can be handed: the object by its id
          const uint64_t arguments[] = { static_cast<uint64_t>(button_object) };
          if (kernel.get_core_system<vm_system>().project_program().call_all(callable_kind::FUNCTION, function.name, {}, arguments) == 0) {
            CORE_LOG_ERROR("[GAME UI] {} failed.", what);
          }
        } break;

        default: break;
      }
    }
  }

  bool scene_system::has_transition_function(const transition_function& function) {
    auto& kernel = get_driver().get_kernel();
    switch (function.written_in) {
      case transition_function::language::LUA:
        return kernel.has_core_system<project_system>() && kernel.get_core_system<project_system>().has_project_lua() &&
          kernel.get_core_system<project_system>().get_project_lua().has_function(function.name);

      case transition_function::language::DOTNET: {
        if (subsystem<scripting_environment>::inert) {
          return false;
        }
        auto* env = subsystem<scripting_environment>::get();
        return env != nullptr && env->call_static_dotnet_method<int32_t>("Other.Scenes", "HasTransition", static_cast<const void*>(function.name.data()), static_cast<int32_t>(function.name.size())) == 1;
      }

      case transition_function::language::OCMD: return kernel.has_core_system<vm_system>() && kernel.get_core_system<vm_system>().project_program().has(callable_kind::FUNCTION, function.name);
      default: return false;
    }
  }

  bool scene_system::run_transition_function(const transition_function& function, const std::string_view when, const std::string_view scene_name, const std::string_view other_name) {
    PROFILE_SECTION("scene_system::run_transition_function");
    /// what a function is handed is always the scene left and then the scene entered
    const bool leaving = when == kOnTheWayOut;
    const std::string from{ leaving ? scene_name : other_name };
    const std::string to{ leaving ? other_name : scene_name };
    const std::string what = described(function, when, scene_name, other_name);

    auto& kernel = get_driver().get_kernel();
    switch (function.written_in) {
      case transition_function::language::LUA: {
        if (!has_transition_function(function)) {
          CORE_LOG_ERROR("[SCENE] {} was not run: the project's Lua files have no function of that name.", what);
          return false;
        }
        if (!kernel.get_core_system<project_system>().get_project_lua().call_function(function.name, from, to)) {
          CORE_LOG_ERROR("[SCENE] {} failed. The change goes on.", what);
          return false;
        }
        return true;
      }

      case transition_function::language::DOTNET: {
        auto* env = subsystem<scripting_environment>::inert ? nullptr : subsystem<scripting_environment>::get();
        const int32_t ran = env == nullptr ? 0 :
                                             env->call_static_dotnet_method<int32_t>("Other.Scenes", "RunTransition", static_cast<const void*>(function.name.data()), static_cast<int32_t>(function.name.size()), static_cast<const void*>(from.data()),
                                                                                     static_cast<int32_t>(from.size()), static_cast<const void*>(to.data()), static_cast<int32_t>(to.size()));
        if (ran == 0) {
          CORE_LOG_ERROR("[SCENE] {} was not run: no script assembly has a static method of that name that takes the two scenes' names or nothing.", what);
          return false;
        }
        if (ran != 1) {
          CORE_LOG_ERROR("[SCENE] {} failed. The change goes on.", what);
          return false;
        }
        return true;
      }

      case transition_function::language::OCMD: {
        if (!has_transition_function(function)) {
          CORE_LOG_ERROR("[SCENE] {} was not run: the project's command-language sources have no function of that name, or did not build.", what);
          return false;
        }
        /// a number is what a program can be handed: the two scenes by their ids
        const project& open = kernel.get_core_system<project_system>().get_project();
        const uint64_t scenes[] = { open.scene_id_of(from), open.scene_id_of(to) };
        if (kernel.get_core_system<vm_system>().project_program().call_all(callable_kind::FUNCTION, function.name, {}, scenes) == 0) {
          CORE_LOG_ERROR("[SCENE] {} failed. The change goes on.", what);
          return false;
        }
        return true;
      }

      default: return false;
    }
  }

  void scene_system::check_transition_functions() {
    PROFILE_SECTION("scene_system::check_transition_functions");
    auto& kernel = get_driver().get_kernel();
    if (!kernel.has_core_system<project_system>() || !kernel.get_core_system<project_system>().has_project()) {
      return;
    }
    const scene_graph_description& graph = kernel.get_core_system<project_system>().get_project().get_graph_description();

    const auto check = [this](const ostd::vector<transition_function>& functions, const std::string_view where) {
      for (const transition_function& function : functions) {
        if (!has_transition_function(function)) {
          CORE_LOG_ERROR("[SCENE] The {} function '{}', named by {}, is not there. It will not be run.", transition_language_key(function.written_in), function.name, where);
        }
      }
    };
    for (const project_scene_row& row : graph.scenes) {
      check(row.on_exit, std::format("the scene '{}'", row.name));
      check(row.on_enter, std::format("the scene '{}'", row.name));
    }
    for (const scene_transition& edge : graph.transitions) {
      check(edge.on_exit, std::format("the transition from '{}' to '{}'", edge.from, edge.to));
      check(edge.on_enter, std::format("the transition from '{}' to '{}'", edge.from, edge.to));
    }
  }

  void scene_system::push_scene_object_to_context_stack(scene_object* object) {
    PROFILE_SECTION("scene_system::push_scene_object_to_context_stack");
    if (context_stack_top >= kObjectContextStackSize) {
      CORE_LOG_ERROR("Context stack overflow when pushing scene object '{}'", object->name);
      return;
    }

    CORE_LOG_DEBUG("Pushing scene object '{}' to context stack at position {}", object->name, context_stack_top);
    context_stack[context_stack_top++] = object;
  }

  scene_object* scene_system::pop_scene_object_from_context_stack() {
    PROFILE_SECTION("scene_system::pop_scene_object_from_context_stack");
    if (context_stack_top == 0) {
      CORE_LOG_ERROR("Context stack underflow when popping scene object");
      return nullptr;
    }

    CORE_LOG_DEBUG("Popping scene object '{}' from context stack at position {}", context_stack[context_stack_top - 1]->name, context_stack_top - 1);
    return context_stack[--context_stack_top];
  }

  bool scene_system::names_asset(natural_t asset_id) {
    PROFILE_SECTION("scene_system::names_asset");
    if (project_scene_graph == nullptr) {
      return active_scene != nullptr && serialization::scene_names_asset(*active_scene, asset_id);
    }
    return project_scene_graph->find_scene([asset_id](const scene& s) -> bool { return serialization::scene_names_asset(s, asset_id); }) != nullptr;
  }

  scene_graph& scene_system::get_scene_graph() {
    OTHER_ASSERT(project_scene_graph != nullptr, "Project scene graph is not initialized.");
    return *project_scene_graph;
  }

  // void scene_system::handle_scene_load_empty_event(const value& data) {
  //   if (data.type() != value_type::STRING) {
  //     CORE_LOG_ERROR("Invalid data type for force-load-empty-scene event. Expected string.");
  //     return;
  //   }

  //   std::string scene_name = data.as_string();
  //   if (project_scene_graph->has_scene(scene_name)) {
  //     CORE_LOG_WARN("Scene with name [{}] already exists in the scene graph. Cannot force load empty scene with duplicate name.", scene_name);
  //     return;
  //   }

  //   natural_t scene_id = create_empty_scene(scene_name);
  //   set_scene_to_active(scene_id);
  //   OTHER_ASSERT(active_scene != nullptr, "Active scene is null after creating/loading scene.");

  //   CORE_LOG_INFO("Created and loaded empty scene [{}:{}] from console command.", scene_id, scene_name);
  //   constexpr bool is_empty = true;
  //   constexpr bool requires_udp_binding = true;
  //   get_driver().send_load_command(active_scene->name, scene_id, is_empty, requires_udp_binding);
  // }

  void scene_system::register_components() {
    OTHER_ASSERT(component_reg != nullptr, "Component registry is not initialized in scene system.");
    PROFILE_SECTION("scene_system::register_components");

    component_reg->register_component_type<transform>("Transform");
    component_reg->register_component_type<script_component>("Script");
    component_reg->register_component_type<render_component>("Graphics Object");
    component_reg->register_component_type<physics_component>("Physics Object");
    component_reg->register_component_type<physics_joint_component>("Physics Joint");
    component_reg->register_component_type<character_controller_component>("Character Controller");
    component_reg->register_component_type<point_light_component>("Point Light");
    component_reg->register_component_type<direction_light_component>("Directional Light");
    component_reg->register_component_type<spot_light_component>("Spot Light");
    component_reg->register_component_type<sky_component>("Sky");
    component_reg->register_component_type<reflection_probe_component>("Reflection Probe");
    component_reg->register_component_type<probe_grid_component>("Probe Grid");
    component_reg->register_component_type<post_effects_component>("Post Effects");
    component_reg->register_component_type<post_volume_component>("Post Volume");
    component_reg->register_component_type<fog_component>("Fog");
    component_reg->register_component_type<camera_component>("Camera");
    component_reg->register_component_type<grid_component>("Grid");
    component_reg->register_component_type<animation_component>("Animation");
    component_reg->register_component_type<audio_source_component>("Audio Source");
    component_reg->register_component_type<audio_listener_component>("Audio Listener");
    component_reg->register_component_type<network_component>("Network");
    component_reg->register_component_type<network_settings_component>("Network Settings");
    component_reg->register_component_type<ui_canvas_component>("UI Canvas");
    component_reg->register_component_type<ui_rect_component>("UI Rectangle");
    component_reg->register_component_type<ui_image_component>("UI Image");
    component_reg->register_component_type<ui_text_component>("UI Text");
    component_reg->register_component_type<ui_button_component>("UI Button");
  }

  void scene_system::handle_scene_load_event(const value& data) {
    PROFILE_SECTION("scene_system::handle_scene_load_event");
    natural_t scene_id = 0;

    if (data.type() == value_type::STRING) {
      std::string scene_path_str = data.as_string();
      filepath scene_path(scene_path_str);
      if (!std::filesystem::exists(scene_path)) {
        CORE_LOG_ERROR("Scene file '{}' does not exist. Cannot load scene.", scene_path.string());
        return;
      }

      CORE_LOG_DEBUG("Loading scene '{}' and adding to scene graph.", scene_path.string());
      scene_id = add_scene_to_scene_graph(scene_path);
    } else if (data.type() == value_type::UINT64) {
      scene_id = data;
    } else {
      CORE_LOG_ERROR("Invalid data type for scene.load-scene event. Expected string (scene path) or uint64 (scene ID).");
      return;
    }

    if (scene_id == 0) {
      CORE_LOG_ERROR("Failed to load scene from file via console command");
      return;
    }

    auto* s = get_scene(scene_id);
    if (s == nullptr) {
      CORE_LOG_ERROR("Scene with ID {} not found in scene graph. Cannot load scene.", scene_id);
      return;
    }

    // this was loaded by command which means user wants the scene now
    s->activate_on_load = true;
    CORE_LOG_DEBUG("Scene loaded with ID {}.", scene_id);
  }

  void scene_system::handle_scene_asset_loaded_event(const value& data) {
    PROFILE_SECTION("scene_system::handle_scene_asset_loaded_event");
    OTHER_ASSERT(data.type() == value_type::UINT64, "Invalid data type for scene.asset-loaded event. Expected uint64 (scene ID).");

    natural_t scene_asset_id = data;
    CORE_LOG_DEBUG("Handling scene asset loaded event for scene asset ID {}.", scene_asset_id);

    /// scene.asset_id should have been set in scene pipeline
    CORE_LOG_TRACE("Looking for scene with asset ID {} in scene graph.", scene_asset_id);
    auto* s = project_scene_graph->find_scene([scene_asset_id](const scene& s) {
      CORE_LOG_TRACE(" - scene name: {}, id: {}, asset-id: {}", s.name, s.id, s.asset_id);
      return s.asset_id == scene_asset_id;
    });
    if (s == nullptr && get_driver().get_kernel().has_core_system<asset_system>()) {
      /// resolver-dispatched scene documents are snapshot-node file assets with no graph
      ///  scene; only assets born through add_scene_asset resolve to one
      auto& assets = get_driver().get_kernel().get_core_system<asset_system>();
      const asset* scene_asset = assets.get_asset(scene_asset_id);
      if (scene_asset != nullptr && assets.get_asset_manager()->in_snapshot(scene_asset->stable_id)) {
        CORE_LOG_DEBUG("Scene document asset {} ('{}') loaded; no graph scene attached.", scene_asset_id, scene_asset->virtual_path.string());
        return;
      }
    }
    OTHER_ASSERT(s != nullptr, "Scene with asset ID {} not found in scene graph after scene asset loaded event.", scene_asset_id);

    /// this happens here so it only happens once when the asset is fully loaded and registered
    // if project is loading don't check this
    bool try_activate = get_driver().get_kernel().has_core_system<project_system>();
    if (try_activate) {
      auto& project_sys = get_driver().get_kernel().get_core_system<project_system>();
      try_activate = !project_sys.project_loading();
    }

    if (get_driver().get_kernel().has_core_system<project_system>()) {
      auto& project_sys = get_driver().get_kernel().get_core_system<project_system>();
      /// while the project loads, and after it: a scene is loaded as an edge comes to lead to it.
      ///  a scene loaded from a file by hand is not one of the project's
      const bool counted = (project_sys.project_loading() || project_sys.is_project_loaded()) && project_sys.get_project().has_scene_id(s->id);
      if (counted) {
        project_sys.get_project().add_loaded_scene(s->id);
        get_driver().get_event_system()->trigger_event("scene.loaded", s->id);
        /// one that stopped being wanted while it loaded goes again
        graph_stale = true;
      } else if (std::erase(leaving_scenes, s->id) > 0) {
        /// it left the project while it was on its way: it goes as soon as it is here
        CORE_LOG_INFO("[SCENE] '{}' is being unloaded: it is no longer one of the project's scenes.", s->name);
        get_driver().begin_asset_unload(scene_asset_id);
        roots_stale = true;
        graph_stale = true;
        return;
      }
    }

    /** \note briefly activates the scene to run its creation script (no event/network
     *   side effects), then restores the prior state **/

    CORE_LOG_DEBUG("Scene asset loaded: {}", s->name);
    CORE_LOG_DEBUG("try_activate: {}, activate_on_load: {}", try_activate, s->activate_on_load);
    if (try_activate && s->activate_on_load) {
      /// 'real activation'
      set_scene_to_active(s->id);
    }
  }

  void scene_system::handle_scene_asset_unloaded_event(const value& data) {
    PROFILE_SECTION("scene_system::handle_scene_asset_unloaded_event");
    OTHER_ASSERT(data.type() == value_type::UINT64, "Invalid data type for scene.asset-loaded event. Expected uint64 (scene ID).");

    natural_t scene_asset_id = data;
    CORE_LOG_DEBUG("Handling scene asset unloaded event for scene asset ID: {}", scene_asset_id);

    CORE_LOG_TRACE("Looking for scene with asset ID {} in scene graph.", scene_asset_id);
    auto* s = project_scene_graph->find_scene([scene_asset_id](const scene& sc) {
      return sc.asset_id == scene_asset_id;
    });
    if (s == nullptr && get_driver().get_kernel().has_core_system<asset_system>()) {
      /// scene documents (snapshot nodes) unload on refresh/teardown with no graph
      //  scene attached - same contract split as handle_scene_asset_loaded_event
      auto& assets = get_driver().get_kernel().get_core_system<asset_system>();
      const asset* scene_asset = assets.get_asset(scene_asset_id);
      if (scene_asset != nullptr && assets.get_asset_manager()->in_snapshot(scene_asset->stable_id)) {
        CORE_LOG_DEBUG("Scene document asset {} ('{}') unloaded; no graph scene attached.", scene_asset_id, scene_asset->virtual_path.string());
        return;
      }
    }
    /// a document that went because its scene is no longer wanted has left the snapshot
    ///  before its unload is heard, and a scene that failed has left the graph: neither is
    ///  a scene of the graph to take out
    if (s == nullptr) {
      CORE_LOG_DEBUG("Scene asset {} unloaded; no graph scene attached.", scene_asset_id);
      return;
    }

    if (get_driver().get_kernel().has_core_system<project_system>()) {
      auto& project_sys = get_driver().get_kernel().get_core_system<project_system>();
      if ((project_sys.is_project_loaded() || project_sys.is_project_unloading()) && project_sys.get_project().has_scene_id(s->id)) {
        project_sys.get_project().remove_loaded_scene(s->id);
        if (project_sys.is_project_loaded()) {
          get_driver().get_event_system()->trigger_event("scene.unloaded", s->id);
          /// one that was asked for again while it went is loaded again
          graph_stale = true;
        }
      }
    }

    project_scene_graph->remove_scene(s->id);
    CORE_LOG_TRACE("Scene with asset ID {} removed from scene graph.", scene_asset_id);
  }

  void scene_system::handle_scene_unload_event(const value& data) {
    PROFILE_SECTION("scene_system::handle_scene_unload_event");
    scene* active_scene = get_active_scene();
    if (active_scene == nullptr) {
      CORE_LOG_ERROR("No active scene to unload.");
      return;
    }
    CORE_LOG_INFO("Unloading active scene '{}'", active_scene->name);
    unload_active_scene();
  }

  void scene_system::handle_scene_info_event(const value& data) {
    PROFILE_SECTION("scene_system::handle_scene_info_event");
    scene* active_scene = get_active_scene();
    if (active_scene == nullptr) {
      CORE_LOG_ERROR("No active scene to get info from.");
      return;
    }

    std::stringstream ss;
    ss << "Active Scene Information:\n";
    ss << "  - Scene ID: " << active_scene->id << "\n";
    ss << "  - Scene Name: " << active_scene->name << "\n";
    ss << "  - Number of Objects: " << active_scene->get_num_objects() << "\n";
    ss << "  - Synchronized: " << (active_scene->synchronized ? "Yes" : "No") << "\n";

    CORE_LOG_INFO("{}", ss.str());
  }

  void scene_system::handle_scene_playback_command_event(const value& data) {
    PROFILE_SECTION("scene_system::handle_scene_playback_command_event");
    scene* active_scene = get_active_scene();
    if (active_scene == nullptr) {
      CORE_LOG_ERROR("No active scene to send playback command to.");
      return;
    }

    if (data.type() != value_type::STRING) {
      CORE_LOG_ERROR("Invalid data type for scene-playback-command event. Expected string.");
      return;
    }

    std::string command = data.as_string();
    if (command == "play") {
      /// where a play began is where a stop comes back to, however many scenes it crossed
      if (!active_scene->is_playing() && !active_scene->is_paused()) {
        play_began_in = active_scene->id;
        /// what a script loads and holds from here on is this play's
        get_driver().get_kernel().get_core_system<asset_system>().get_asset_manager()->begin_play_holds();
        script_waits::begin_play();
        game_input::begin_play(get_driver());
      }
      active_scene->play();
      get_driver().on_scene_played(active_scene->id);
      /// what its edges load with it is loaded now, for a driver that had it alone
      graph_stale = true;
    } else if (command == "pause") {
      active_scene->pause();
      get_driver().on_scene_paused(active_scene->id);
    } else if (command == "stop") {
      active_scene->stop();
      /// each scene the play left was put back as it left it. this is not a change of
      ///  scene: no edge is needed and no function runs
      const natural_t began_in = play_began_in;
      play_began_in = 0;
      waiting_change.reset();
      if (began_in != 0 && began_in != active_scene->id && project_scene_graph->has_scene(began_in)) {
        set_scene_to_active(began_in);
      }
      /// after the scene is as it was: what only the play's objects had is let go with them
      asset_system& assets = get_driver().get_kernel().get_core_system<asset_system>();
      [[maybe_unused]] const ostd::vector<natural_t> left = assets.get_asset_manager()->drop_play_holds();
#ifdef OTHER_DEBUG_BUILD
      for (const natural_t asset_id : left) {
        CORE_LOG_WARN("The play ended with asset {} ('{}') still held by a script: it was let go.", asset_id, assets.saved_path_of(asset_id));
      }
#endif
      /// what the play's scripts kept is in its files, and the next play reads them
      script_storage::end_play();
      script_waits::end_play();
      /// what the play's scripts set for a pipeline's passes is not the next play's
      script_pipelines::clear_values();
      script_pictures::end_play();
      get_driver().on_scene_stopped(active_scene->id);
      /// what the play loaded goes, for a driver that edits
      graph_stale = true;
    } else if (command == "debug-physics-on") {
      active_scene->enable_physics_debug_rendering();
    } else if (command == "debug-physics-off") {
      active_scene->disable_physics_debug_rendering();
    } else {
      CORE_LOG_ERROR("Unknown scene playback command '{}'", command);
    }
  }

  void scene_system::handle_ls_scenes_event(driver_kernel* kernel, const value& data) {
    PROFILE_SECTION("scene_system::handle_ls_scenes_event");
    auto& events = get_driver().get_event_system();
    OTHER_ASSERT(events != nullptr, "Event system is not initialized.");

    auto& graph = get_scene_graph();

    std::stringstream ss;
    ss << "Scenes in Scene Graph:\n";
    for (const auto& node : graph) {
      if (node.value == nullptr) {
        continue;
      }
      ss << "  - ID: " << node.value->id << ", Name: " << node.value->name << "\n";
    }

    events->trigger_event("console.output", ss.str());
  }

}  // namespace other