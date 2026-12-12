/**
 * \file scene/scene.cpp
 **/
#include "scene/scene.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <ranges>

#include "core/defines.hpp"
#include "core/engine_stats.hpp"
#include "core/job_system.hpp"
#include "core/logger.hpp"
#include "core/profiler.hpp"
#include "math/matrix.hpp"
#include "serialization/prefab_link.hpp"
#include "serialization/scene_serializer.hpp"
#include "thread/thread_safety.hpp"

#include "model/model.hpp"
#include "model/skeleton.hpp"
#include "physics/physics_environment.hpp"
#include "renderer/camera.hpp"
#include "renderer/draw_command.hpp"
#include "renderer/gpu_structs.hpp"
#include "renderer/renderer.hpp"
#include "script/scripting_environment.hpp"

#include "object/animation_component.hpp"
#include "object/camera_component.hpp"
#include "object/character_controller_component.hpp"
#include "object/fog_component.hpp"
#include "object/light_component.hpp"
#include "object/physics_component.hpp"
#include "object/physics_joint_component.hpp"
#include "object/post_effects_component.hpp"
#include "object/post_volume_component.hpp"
#include "object/probe_grid_component.hpp"
#include "object/reflection_probe_component.hpp"
#include "object/render_component.hpp"
#include "object/scene_object.hpp"
#include "object/script_component.hpp"
#include "object/sky_component.hpp"
#include "object/transform.hpp"
#include "scene/object_tags.hpp"
#include "scene/object_transforms.hpp"
#include "scene/scene_network_context.hpp"
#include "scene/scene_storage.hpp"

#include "entt/entity/fwd.hpp"
#include "glm/fwd.hpp"

namespace other {

  void scene::scene_first_construction_initialization() {
    ASSERT_MAIN_THREAD();
    storage = make_scene_storage(this);
  }

  void scene::do_final_scene_destruction_cleanup() {
    ASSERT_MAIN_THREAD();
    clear_storage(storage);
    storage = nullptr;
  }

  void scene::do_scene_binding() {
    ASSERT_MAIN_THREAD();
    storage->registry.on_construct<script_component>().connect<&scene::on_create_script_component>(this);
    // storage->registry.on_update<script_component>().connect<&scene::on_update_script_component>(this);
    storage->registry.on_destroy<script_component>().connect<&scene::on_destroy_script_component>(this);

    storage->registry.on_construct<physics_component>().connect<&scene::on_create_physics_component>(this);
    // storage->registry.on_update<physics_component>().connect<&scene::on_update_physics_component>(this);
    storage->registry.on_destroy<physics_component>().connect<&scene::on_destroy_physics_component>(this);
  }

  void scene::do_scene_unbinding() {
    ASSERT_MAIN_THREAD();
    OTHER_ASSERT(storage != nullptr, "Scene storage is not initialized.");

    storage->registry.on_construct<physics_component>().disconnect<&scene::on_create_physics_component>(this);
    // storage->registry.on_update<physics_component>().disconnect<&scene::on_update_physics_component>(this);
    storage->registry.on_destroy<physics_component>().disconnect<&scene::on_destroy_physics_component>(this);

    storage->registry.on_construct<script_component>().disconnect<&scene::on_create_script_component>(this);
    // storage->registry.on_update<script_component>().disconnect<&scene::on_update_script_component>(this);
    storage->registry.on_destroy<script_component>().disconnect<&scene::on_destroy_script_component>(this);
  }

  scene::scene() {
    ASSERT_MAIN_THREAD();
    CORE_LOG_DEBUG("Constructing scene: {}", name);
    scene_first_construction_initialization();
    do_scene_binding();

    // Create the root object
    scene_object& root = create_object(name + ":Root", glm::vec3(0.0f));
    object_handle* tag = get_component<object_handle>(&root);
    OTHER_ASSERT(tag != nullptr, "Failed to retrieve object handle component for root scene object.");

    storage->scene_root_entity = entt::entity(root.registry_id);
  }

  scene::scene(const std::string_view name) {
    ASSERT_MAIN_THREAD();
    CORE_LOG_DEBUG("Constructing scene: {}", name);
    this->name = name;
    this->id = FNV(name);

    scene_first_construction_initialization();
    do_scene_binding();

    // Create the root object
    scene_object& root = create_object(this->name + ":Root", glm::vec3(0.0f));
    object_handle* tag = get_component<object_handle>(&root);
    OTHER_ASSERT(tag != nullptr, "Failed to retrieve object handle component for root scene object.");

    storage->scene_root_entity = entt::entity(root.registry_id);
  }

  scene::scene(scene&& other) {
    ASSERT_MAIN_THREAD();
    this->name = std::move(other.name);
    this->id = other.id;
    other.id = 0;
    other.name = "Untitled Scene";

    /// unbind them from the other scene first
    other.do_scene_unbinding();
    this->storage = std::move(other.storage);
    other.storage = nullptr;
    /// then bind to this scene
    do_scene_binding();

    /// transfer tree pointer (this probably needs to be done better)
    this->storage->tree.scene_ptr = this;
  }

  scene& scene::operator=(scene&& other) {
    ASSERT_MAIN_THREAD();
    if (this == &other) {
      return *this;
    }

    this->name = std::move(other.name);
    this->id = other.id;
    other.id = 0;
    other.name = "Untitled Scene";

    /// unbind them from the other scene first
    other.do_scene_unbinding();
    this->storage = std::move(other.storage);
    other.storage = nullptr;
    /// then bind to this scene
    do_scene_binding();

    /// transfer tree pointer (this probably needs to be done better)
    this->storage->tree.scene_ptr = this;
    return *this;
  }

  scene::~scene() {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::~scene");
    if (storage != nullptr) {
      storage->tree.destroy_all_objects();

      do_scene_unbinding();
      do_final_scene_destruction_cleanup();
    }
  }

  void scene::run_script_file() {
    ASSERT_MAIN_THREAD();
    if (!script_path.has_value() || script_loaded) {
      return;
    }
    PROFILE_SECTION("scene::run_script_file");

    if (!std::filesystem::exists(*script_path)) {
      CORE_LOG_ERROR("Scene '{}' hook script '{}' does not exist.", name, script_path->string());
      script_loaded = true;
      return;
    }

    /// the chunk defines behavior hooks (OnSceneLoad/Update/Render/...) in this scene's sandbox
    /// scene CONTENT comes from the scene document, never from lua
    CORE_LOG_DEBUG("Running Lua hook script '{}' in scene '{}'.", script_path->string(), name);
    auto* scripting_env = subsystem<scripting_environment>::get();
    OTHER_ASSERT(scripting_env != nullptr, "Failed to retrieve scripting environment.");

    lua_sandbox& sandbox = *storage->sandbox;
    lua_host& lua = scripting_env->get_lua_host();
    (void)sandbox.try_load_table(&lua, *script_path);  /// return value optional and unused

    if (sandbox["OnSceneLoad"].valid()) {
      CORE_LOG_DEBUG("Calling 'OnSceneLoad' from Lua file: {}", script_path->string());
      sol::protected_function on_scene_load_fn = sandbox["OnSceneLoad"];
      sol::protected_function_result result = on_scene_load_fn();
      if (!result.valid()) {
        CORE_LOG_ERROR("Failed to execute 'OnSceneLoad' from Lua file: {}", script_path->string());
        sol::error err = result;
        CORE_LOG_ERROR("Lua Error: {}", err.what());
      }
    }

    CORE_LOG_DEBUG("Scene '{}' Lua file '{}' executed", name, script_path->string());
    script_loaded = true;
  }

  void scene::set_pending_document(serialization::scene_document&& doc) {
    pending_document = std::move(doc);
  }

  void scene::instantiate_pending_document() {
    ASSERT_MAIN_THREAD();
    if (!pending_document.has_value()) {
      return;
    }
    PROFILE_SECTION("scene::instantiate_pending_document");

    CORE_LOG_DEBUG("Instantiating scene document into scene '{}' ({} objects).", name, pending_document->objects.size());
    serialization::instantiate_scene(*this, *pending_document, serialization::default_codec_services());

    script_source = pending_document->script;
    if (!script_source.empty()) {
      if (const filepath script_relative = filepath(script_source); script_relative.is_absolute()) {
        script_path = script_relative;
      } else if (source_path.has_value()) {
        script_path = source_path->parent_path() / script_relative;
      } else {
        CORE_LOG_ERROR("Scene '{}' declares hook script '{}' but has no source path to resolve it against.", name, script_source);
      }
    }

    pending_document.reset();
  }

  scene scene::create_scene(const std::string& name) {
    ASSERT_MAIN_THREAD();
    return scene(name);
  }

  void scene::play() {
    ASSERT_MAIN_THREAD();
    if (storage == nullptr) {
      CORE_LOG_ERROR("Cannot play scene because storage is not initialized.");
      return;
    }
    PROFILE_SECTION("scene::play");

    if (playing) {
      return;
    }
    /// played again after a pause it goes on from where it was held: what stop puts back is
    ///  still the scene from before the first play, and nothing is started a second time
    if (is_paused()) {
      playing = true;
      if (storage->physics != nullptr) {
        storage->physics->start_simulation();
      }
      return;
    }

    play_snapshot = capture_snapshot();
    reset_time();

    /// the snapshot records each object under its runtime id; the generation tells stop()
    ///  whether the object in that slot is still the one that was captured
    play_object_generations.clear();
    for (const natural_t id : get_all_object_ids()) {
      if (const scene_object* object = find_object(id); object != nullptr) {
        play_object_generations[id] = object->generation;
      }
    }

    playing = true;
    if (storage->physics != nullptr) {
      storage->registry.view<character_controller_component>().each([](character_controller_component& walker) {
        walker.forget_walk();
      });
      revalidate_physics();  /// restored/edited bodies must match their authored settings before simulating
      seed_physics_poses();  /// edit-mode moves happened while physics was frozen
      create_scene_joints();
      storage->physics->start_simulation();
    }

    storage->registry.view<script_component>().each([](entt::entity entity, script_component& comp) {
      /// what is switched off begins when it is switched on
      if (comp.object != nullptr && !comp.object->active_in_scene) {
        return;
      }
      comp.scene_start();
    });
  }

  void scene::pause() {
    ASSERT_MAIN_THREAD();
    if (storage == nullptr) {
      CORE_LOG_ERROR("Cannot pause scene because storage is not initialized.");
      return;
    }
    PROFILE_SECTION("scene::pause");

    if (storage->physics != nullptr) {
      storage->physics->stop_simulation();
    }
    playing = false;
  }

  void scene::stop() {
    ASSERT_MAIN_THREAD();
    if (storage == nullptr) {
      CORE_LOG_ERROR("Cannot stop scene because storage is not initialized.");
      return;
    }
    PROFILE_SECTION("scene::stop");

    drop_begun_step();
    if (storage->physics != nullptr) {
      destroy_scene_joints();  /// welds go before the restore tears their bodies down
    }
    pause();
    reset_time();
    early_animation_states.clear();

    storage->registry.view<script_component>().each([](entt::entity entity, script_component& comp) {
      comp.scene_stop();
    });

    /// end of the disable pass: restore invalidates every runtime id, so surviving managed instances
    ///  drop native bindings here and rebind during rebuild (Awake/Remove never fire on a play-stop cycle)
    if (!play_snapshot.empty()) {
      scene_object& root = root_object();
      storage->registry.view<script_component>().each([&root](entt::entity entity, script_component& comp) {
        if (comp.object == &root) {
          return;
        }
        comp.reset_dotnet_binding();
      });

      preserving_script_objects = true;
      reset();
      preserving_script_objects = false;
    }
  }

  bool scene::set_time_scale(const double wanted) {
    if (!(wanted >= 0.0 && wanted <= kMaxTimeScale)) {
      CORE_LOG_ERROR("scene '{}': a time scale of {} was refused; it is from 0 to {}", name, wanted, kMaxTimeScale);
      return false;
    }
    scale = wanted;
    return true;
  }

  void scene::reset_time() {
    scale = 1.0;
    held = false;
    told = 0.0;
    clock = 0.0;
  }

  void scene::reset() {
    ASSERT_MAIN_THREAD();
    if (play_snapshot.empty()) {
      return;
    }

    CORE_LOG_DEBUG("Restoring scene '{}' to its pre-play state ({} snapshot bytes).", name, play_snapshot.size());
    /// restore consumes the snapshot - the next play() captures a fresh one
    ostd::vector<uint8_t> snapshot = std::move(play_snapshot);
    play_snapshot.clear();
    restore_snapshot(snapshot);
    play_object_generations.clear();
  }

  ostd::vector<uint8_t> scene::capture_snapshot() {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::capture_snapshot");
    return serialization::write_scene_binary(serialization::capture_scene(*this, serialization::default_codec_services()));
  }

  void scene::restore_snapshot(std::span<const uint8_t> snapshot_bytes, ostd::map<natural_t, natural_t>* out_ids) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::restore_snapshot");

    serialization::scene_parse_result parsed = serialization::parse_scene_binary(snapshot_bytes);
    if (!parsed.success()) {
      CORE_LOG_ERROR("Cannot restore scene '{}' snapshot: {}", name, parsed.error);
      return;
    }

    destroy_all_non_root_objects();
    serialization::instantiate_scene(*this, *parsed.document, serialization::default_codec_services(), out_ids);

    /// whatever the rebuild did not reclaim was created during play and is not part of
    ///  the restored state - destroying it now is a genuine removal (Remove fires)
    if (!preserved_script_objects.empty() || !orphaned_script_objects.empty()) {
      auto* script_env = subsystem<scripting_environment>::get();
      OTHER_ASSERT(script_env != nullptr, "Scripting environment is not initialized.");
      for (const integer_t orphan_id : orphaned_script_objects) {
        CORE_LOG_DEBUG("Destroying script object with ID {} created during play.", orphan_id);
        script_env->destroy_object(orphan_id);
      }
      for (const auto& [object_id, script_id] : preserved_script_objects) {
        CORE_LOG_DEBUG("Destroying script object with ID {} left unclaimed by the restore (object {}).", script_id, object_id);
        script_env->destroy_object(script_id);
      }
      orphaned_script_objects.clear();
      preserved_script_objects.clear();
    }
    pending_object_source_id = 0;
  }

  std::string scene::free_object_name(const std::string_view wanted) const {
    if (find_object(wanted) == nullptr) {
      return std::string{ wanted };
    }
    /// what is before the number it ends in, where it ends in one after a space
    std::string_view stem = wanted;
    const size_t digits = wanted.find_last_not_of("0123456789");
    if (digits != std::string_view::npos && digits + 1 < wanted.size() && digits > 0 && wanted[digits] == ' ') {
      stem = wanted.substr(0, digits);
    }
    uint32_t number = 2;
    std::string name = std::format("{} {}", stem, number);
    while (find_object(name) != nullptr) {
      name = std::format("{} {}", stem, ++number);
    }
    return name;
  }

  void scene::restore_document(const serialization::scene_document& doc, ostd::map<natural_t, natural_t>* out_ids) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::restore_document");
    /// through the bytes a snapshot is: one way to make a scene again, with what it does
    ///  for the script objects that are to be kept
    if (serialization::has_linked_instances(doc)) {
      ostd::vector<std::string> warnings = {};
      const serialization::scene_document whole = serialization::expand_instances(doc, serialization::default_codec_services().prefab_of, &warnings);
      for (const std::string& warning : warnings) {
        CORE_LOG_ERROR("scene '{}': {}", name, warning);
      }
      restore_snapshot(serialization::write_scene_binary(whole), out_ids);
      return;
    }
    restore_snapshot(serialization::write_scene_binary(doc), out_ids);
  }

  scene_object* scene::instantiate_prefab(const std::string& prefab_path, const serialization::scene_document& prefab, scene_object* parent, const placement* placed) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::instantiate_prefab");
    if (prefab.objects.empty()) {
      return nullptr;
    }
    /// each object is told which object of the prefab it is, and the top which prefab
    serialization::scene_document laid = prefab;
    for (serialization::object_record& record : laid.objects) {
      OTHER_ASSERT(!record.linked, "The prefab '{}' has an instance in it that was not made whole.", prefab_path);
      record.prefab.clear();
      record.prefab_object = record.file_id;
    }
    laid.objects.front().prefab = prefab_path;

    /// no script of what is made wakes until the top is where it was asked for
    scripting_environment* script_env = subsystem<scripting_environment>::inert ? nullptr : subsystem<scripting_environment>::get();
    if (script_env != nullptr) {
      script_env->defer_behavior_awake(true);
    }

    ostd::map<natural_t, natural_t> made = {};
    serialization::instantiate_subtree(*this, laid, parent, serialization::default_codec_services(), &made);
    const auto top = made.find(laid.objects.front().file_id);
    scene_object* top_object = top != made.end() ? find_object(top->second) : nullptr;

    if (top_object != nullptr && placed != nullptr) {
      object_transforms::set_world_position(*this, top_object->id, placed->position);
      object_transforms::set_world_rotation(*this, top_object->id, placed->rotation);
      /// each body was made where the prefab has its object, and would pull it back there
      if (storage->physics != nullptr) {
        for (const auto& [file_id, object_id] : made) {
          const scene_object* object = find_object(object_id);
          physics_component* phys = object != nullptr ? storage->registry.try_get<physics_component>(entt::entity(object->registry_id)) : nullptr;
          if (phys != nullptr && phys->body != nullptr) {
            storage->physics->teleport_body(phys->body, get_world_transform(object_id));
          }
        }
      }
    }

    if (script_env != nullptr) {
      script_env->defer_behavior_awake(false);
    }
    return top_object;
  }

  scene_object* scene::instantiate_prefab(const std::string& prefab_path, scene_object* parent, const placement* placed) {
    const auto& prefab_of = serialization::default_codec_services().prefab_of;
    const serialization::scene_document* prefab = prefab_of != nullptr ? prefab_of(prefab_path) : nullptr;
    if (prefab == nullptr) {
      CORE_LOG_ERROR("The prefab '{}' cannot be read: nothing was made of it.", prefab_path);
      return nullptr;
    }
    return instantiate_prefab(prefab_path, *prefab, parent, placed);
  }

  scene_object* scene::prefab_instance_of(natural_t id) {
    ASSERT_MAIN_THREAD();
    scene_object* object = find_object(id);
    /// up through what was made from the prefab's objects, to the one that names it
    while (object != nullptr && object->prefab_object != 0) {
      if (!object->prefab.empty()) {
        return object;
      }
      object = get_parent(object->id);
    }
    return nullptr;
  }

  ostd::vector<natural_t> scene::prefab_instance_members(natural_t top_id) {
    ASSERT_MAIN_THREAD();
    ostd::vector<natural_t> members = {};
    const scene_object* top = find_object(top_id);
    if (top == nullptr || top->prefab.empty()) {
      return members;
    }
    members.push_back(top_id);
    for (size_t i = 0; i < members.size(); ++i) {
      for (const natural_t child_id : get_children_ids(members[i])) {
        const scene_object* child = find_object(child_id);
        /// what names a prefab of its own is another instance, and what was made from
        ///  no object of the prefab was added since
        if (child != nullptr && child->prefab.empty() && child->prefab_object != 0) {
          members.push_back(child_id);
        }
      }
    }
    return members;
  }

  void scene::cut_loose_from_prefab(natural_t id) {
    ASSERT_MAIN_THREAD();
    scene_object* top = prefab_instance_of(id);
    if (top == nullptr) {
      return;
    }
    for (const natural_t member : prefab_instance_members(top->id)) {
      if (scene_object* object = find_object(member); object != nullptr) {
        object->prefab.clear();
        object->prefab_object = 0;
      }
    }
    mark_changed();
  }

  void scene::link_to_prefab(natural_t top_id, const std::string& prefab_path, const ostd::map<natural_t, natural_t>& prefab_ids) {
    ASSERT_MAIN_THREAD();
    scene_object* top = find_object(top_id);
    if (top == nullptr || !prefab_ids.contains(top_id)) {
      return;
    }
    for (const auto& [object_id, prefab_id] : prefab_ids) {
      if (scene_object* object = find_object(object_id); object != nullptr) {
        /// a prefab that was inside it is part of this one now
        object->prefab.clear();
        object->prefab_object = prefab_id;
      }
    }
    top->prefab = prefab_path;
    mark_changed();
  }

  scene_object* scene::duplicate_object(natural_t id) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::duplicate_object");
    const scene_object* original = find_object(id);
    if (original == nullptr || id == root_object().id) {
      return nullptr;
    }
    serialization::scene_document copied = serialization::capture_object_subtree(*this, id, serialization::default_codec_services());
    if (copied.objects.empty()) {
      return nullptr;
    }
    /// a part of an instance copied is not a second one of that part: what was made from
    ///  a prefab's object, and is under no top of an instance that was copied with it, is
    ///  a plain object in the copy
    ostd::set<natural_t> of_an_instance = {};
    for (serialization::object_record& record : copied.objects) {
      if (!record.prefab.empty() || (record.prefab_object != 0 && of_an_instance.contains(record.parent_file_id))) {
        of_an_instance.insert(record.file_id);
      } else {
        record.prefab_object = 0;
      }
    }
    /// under another name: much of the engine finds an object by its name
    copied.objects.front().name = free_object_name(original->name);

    scene_object* parent = get_parent(id);
    ostd::map<natural_t, natural_t> made = {};
    serialization::instantiate_subtree(*this, copied, parent != nullptr && parent->id != root_object().id ? parent : nullptr, serialization::default_codec_services(), &made);
    const auto top = made.find(copied.objects.front().file_id);
    return top != made.end() ? find_object(top->second) : nullptr;
  }

  void scene::destroy_all_non_root_objects() {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::destroy_all_non_root_objects");
    const natural_t root_id = root_object().id;
    /// copy the child list - destroy mutates it
    const ostd::vector<uint64_t> children = get_children_ids(root_id);
    for (const natural_t child_id : children) {
      destroy_object(child_id);
    }
  }

  ostd::vector<std::string> scene::get_object_tags(natural_t id) const {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::get_object_tags");
    const scene_tree::node* node = storage->tree.node_at(id);
    OTHER_ASSERT(node != nullptr, "Node with the given ID does not exist in the scene storage->tree.");

    ostd::vector<std::string> tags = {};
    for (const object_tag& tag : node->tags) {
      tags.push_back(tag.name);
    }
    return tags;
  }

  void scene::enable_physics_debug_rendering() {
    ASSERT_MAIN_THREAD();
    debug_physics_rendering_enabled = true;
  }

  void scene::disable_physics_debug_rendering() {
    ASSERT_MAIN_THREAD();
    debug_physics_rendering_enabled = false;
  }

  void scene::fixed_update(double delta_time) {
    begin_fixed_step(delta_time);
    end_fixed_step();
  }

  void scene::begin_fixed_step(double delta_time, bool beside) {
    ASSERT_MAIN_THREAD();
    if (!playing) {
      return;
    }
    PROFILE_SECTION("scene::begin_fixed_step");
    OTHER_ASSERT(!step_begun, "scene '{}' began a fixed step before the last one was ended", name);
    ++fixed_steps;
    step_begun = true;
    begun_step = delta_time;

    if (storage->physics != nullptr) {
      OTHER_STAT_TIME("scene.physics");
      walk_characters(delta_time);         /// what walks goes its step, and its entity with it
      push_kinematic_targets(delta_time);  /// entity transform -> kinematic sweep target
      hear_contacts();
      storage->physics->begin_step(delta_time, beside);  /// exactly one fixed step
    }
  }

  void scene::drop_begun_step() {
    if (!step_begun) {
      return;
    }
    step_begun = false;
    if (storage->physics != nullptr) {
      storage->physics->end_step();
      step_contacts.clear();
      storage->physics->drain_contacts(step_contacts);
      step_contacts.clear();
    }
  }

  void scene::end_fixed_step() {
    ASSERT_MAIN_THREAD();
    if (!step_begun) {
      return;
    }
    PROFILE_SECTION("scene::end_fixed_step");
    step_begun = false;
    const double delta_time = begun_step;

    if (storage->physics != nullptr) {
      {
        OTHER_STAT_TIME("scene.physics");
        storage->physics->end_step();
        step_contacts.clear();
        storage->physics->drain_contacts(step_contacts);
      }
      OTHER_STAT_COUNT("physics.steps", 1);
      PROFILE_PLOT_VALUE("contacts a step", step_contacts.size());
      dispatch_contact_events(step_contacts);  /// scripts hear contacts before their FixedUpdate
      check_joint_breaks(delta_time);
    }

    {
      /// one zone for them all: a zone a call was eleven thousand zones a frame
      PROFILE_SECTION("scene::fixed_update--behaviors");
      if (!listeners.found) {
        find_stage_listeners();
      }
      /// by its place and by its id: a behaviour may make an object or let one go, and one
      ///  that is gone is not there to be told
      auto* scripts = subsystem<scripting_environment>::get();
      const scripting_environment::behavior_timing behaviors_timed{ scripts };
      for (size_t i = 0; i < listeners.fixed_update.size(); ++i) {
        scripts->call_behaviors(listeners.fixed_update[i], behavior_callback::FIXED_UPDATE);
      }
    }

    if (sol::protected_function on_fixed_update_fn = (*storage->sandbox)["OnSceneFixedUpdate"]; on_fixed_update_fn.valid()) {
      OTHER_STAT_TIME("scene.scripts-lua");
      sol::protected_function_result result = on_fixed_update_fn(delta_time);
      if (!result.valid()) {
        CORE_LOG_ERROR("Failed to execute 'OnFixedUpdate' for scene [{}:{}]", id, name);
        sol::error err = result;
        CORE_LOG_ERROR("Lua Error: {}", err.what());
      }
    }
  }

  namespace {

    /// how long the program has run, for what moves while a scene is edited
    float program_seconds() {
      static const std::chrono::steady_clock::time_point began = std::chrono::steady_clock::now();
      return std::chrono::duration<float>(std::chrono::steady_clock::now() - began).count();
    }

    /// two places that are one, given what going through a parent's matrix and back loses
    bool same_place(const glm::vec3& a, const glm::vec3& b) {
      return glm::distance(a, b) <= 1e-4f * std::max(1.f, glm::length(b));
    }

    /// where the object of a node of the scene's tree is in the world, from the pool of
    ///  transforms it is given. the pool is asked of the registry once and not here: that
    ///  asking makes checked iterators, which take the runtime's one lock in a build not
    ///  optimised, and the workers of a split loop would all wait on it
    template <typename Node, typename Pool>
    glm::mat4 world_from(const Node* node, const Pool& transforms) {
      OTHER_ASSERT(node != nullptr, "Node with the given ID does not exist in the scene storage->tree.");

      /// from the object up to the top: each parent's matrix goes on the left of what is
      ///  under it. every one of them places, turns and sizes, so the short product does
      glm::mat4 world = transforms.get(entt::entity(node->object->registry_id)).get_local_model_matrix();
      for (const Node* above = node->parent; above != nullptr; above = above->parent) {
        world = multiply_affine(transforms.get(entt::entity(above->object->registry_id)).get_local_model_matrix(), world);
      }
      return world;
    }

  }  // namespace

  void scene::sync_physics_transforms(float alpha) {
    PROFILE_SECTION("scene::sync_physics_transforms");
    storage->physics->interpolate_active_transforms(alpha, subsystem<physics_environment>::get()->steps_beside_frame());

    const scene_object* top = &root_object();
    const glm::mat4 top_world = get_world_transform(top->id);
    const bool top_as_shown = top_world == shown_top;
    shown_top = top_world;

    /// the bodies that can have moved, in the scene's order
    struct shown_body {
      natural_t object = 0;
      physics_component* body_of = nullptr;
      transform* place = nullptr;
    };
    ostd::frame_vector<shown_body> bodies;
    storage->registry.view<object_handle, physics_component, transform>().each(
      [&bodies](entt::entity entity, object_handle& handle, physics_component& phys_comp, transform& trans) {
        const physics_body* body = phys_comp.body;
        if (body == nullptr || !body->active || !body->in_world || body->body_type != physics_body::DYNAMIC) {
          return;  /// statics don't move, kinematics are entity-driven, one out of the world is where its object is
        }
        bodies.push_back({ .object = handle.id, .body_of = &phys_comp, .place = &trans });
      });

    const auto show = [top, top_as_shown](const shown_body& one, const scene_object* parent, const glm::mat4& from_parent) {
      physics_component& phys_comp = *one.body_of;
      transform& trans = *one.place;
      const physics_body* body = phys_comp.body;
      /// a body at rest whose object is still where this put it has nothing to be told.
      ///  one something else has put elsewhere is put back, and one under an object that
      ///  may have moved is worked out again, as every one was each frame before
      const bool under_the_top = parent == nullptr || (parent == top && top_as_shown);
      if (body->moving_at < 0 && under_the_top && phys_comp.shown &&
          trans.local_position == phys_comp.shown_position && trans.local_rotation_quat == phys_comp.shown_rotation) {
        return;
      }

      /// the body pose is world space, the entity stores local TRS under its parent
      glm::mat4 local = body->interpolated_transform;
      if (parent != nullptr) {
        local = multiply_affine(from_parent, local);
      }

      glm::vec3 unused_scale;  /// physics never writes scale
      decompose_mat4(local, trans.local_position, trans.local_rotation_quat, unused_scale);
      phys_comp.shown = true;
      phys_comp.shown_position = trans.local_position;
      phys_comp.shown_rotation = trans.local_rotation_quat;
    };

    /// one right under the top reads only the top's place, which none of these writes: those
    ///  are split over the workers. one deeper may be under a body, and is shown after, in turn
    const glm::mat4 from_top = inverse_affine(top_world);
    std::atomic<bool> deeper = false;
    constexpr static size_t kBodiesAPiece = 256;
    parallel_for(bodies.size(), kBodiesAPiece, [&](const size_t first, const size_t last, uint32_t) {
      for (size_t i = first; i < last; ++i) {
        const scene_object* parent = storage->tree.get_parent(bodies[i].object);
        if (parent != nullptr && parent != top) {
          deeper.store(true, std::memory_order_relaxed);
          continue;
        }
        show(bodies[i], parent, from_top);
      }
    });
    if (deeper.load(std::memory_order_relaxed)) {
      for (const shown_body& one : bodies) {
        const scene_object* parent = storage->tree.get_parent(one.object);
        if (parent != nullptr && parent != top) {
          show(one, parent, inverse_affine(world_transform_of(parent->id)));
        }
      }
    }
    storage->physics->release_rested();

    /// what walks is shown between its last two steps, as a body is. one that was put
    ///  somewhere else since it was last shown is left there: its next step starts from it
    const float between = std::clamp(alpha, 0.f, 1.f);
    storage->registry.view<object_handle, character_controller_component, transform>().each(
      [this, between](entt::entity entity, object_handle& handle, character_controller_component& walker, transform& trans) {
        if (!walker.walking) {
          return;
        }
        const scene_object* parent = get_parent(handle.id);
        const glm::mat4 parent_world = parent != nullptr ? get_world_transform(parent->id) : glm::mat4(1.f);
        const glm::vec3 placed = glm::vec3(parent_world * glm::vec4(trans.local_position, 1.f));
        if (!same_place(placed, walker.shown_position)) {
          return;
        }
        walker.shown_position = glm::mix(walker.previous_position, walker.current_position, between);
        trans.local_position = glm::vec3(glm::inverse(parent_world) * glm::vec4(walker.shown_position, 1.f));
      });
  }

  namespace {

    /// positions/indices borrowed from the entity's resolved render model for hull/mesh builds
    struct extracted_geometry {
      ostd::vector<glm::vec3> positions;
      ostd::vector<uint32_t> indices;
      bool valid() const { return !positions.empty(); }
    };

    /// towards a light, as a unit vector. one of no length is the environment's own sun's:
    ///  made a unit vector it is no number, and so is every pixel it lights
    glm::vec3 light_direction(const glm::vec3& written) {
      if (glm::dot(written, written) < 1e-12f) {
        static bool said = false;
        if (!said) {
          said = true;
          CORE_LOG_WARN("A directional light has the direction (0, 0, 0), which is none: the default sun's is used for it.");
        }
        return glm::normalize(glm::vec3(gpu::simulation_environment_buffer{}.sun_direction));
      }
      return glm::normalize(written);
    }

    /// what a light is given to the shaders as: its colour, as strong as it is
    glm::vec4 light_color(const glm::vec4& color, float intensity) {
      return glm::vec4(glm::vec3(color) * std::max(intensity, 0.f), color.a);
    }

    /// a lamp's range as the shaders divide by it
    float light_range(float range) {
      return std::max(range, 0.01f);
    }

    /// a spot light's cone as the shaders read it: the cosine of its edge, and one over what
    ///  is between that and the cosine of its full-strength part. both angles are whole widths
    glm::vec2 light_cone(float angle, float inner_angle) {
      const float outer = std::clamp(angle, 1.f, 179.f);
      const float edge = std::cos(glm::radians(outer * 0.5f));
      const float full = std::cos(glm::radians(std::clamp(inner_angle, 0.f, outer) * 0.5f));
      return { edge, 1.f / std::max(full - edge, 1e-4f) };
    }

    extracted_geometry extract_render_geometry(const model_data& data) {
      PROFILE_SECTION("extract_render_geometry");
      extracted_geometry geo;
      geo.positions.reserve(data.vertices.size());
      for (const vertex& v : data.vertices) {
        geo.positions.push_back(v.position);
      }
      geo.indices.reserve(data.indices.size() * 3);
      for (const index& tri : data.indices) {  /// model indices are whole triangles
        geo.indices.push_back(tri.v0);
        geo.indices.push_back(tri.v1);
        geo.indices.push_back(tri.v2);
      }
      return geo;
    }

  }  // namespace

  void scene::apply_component_shape(entt::entity entity, physics_component& phys_comp) {
    PROFILE_SECTION("scene::apply_component_shape");
    object_handle& handle = storage->registry.get<object_handle>(entity);

    glm::vec3 position, scale;
    glm::quat rotation;
    decompose_mat4(get_world_transform(handle.id), position, rotation, scale);

    /// hull/mesh/fit need the render model; unresolved models defer (revalidation retries)
    const model_data* data = nullptr;
    if (const render_component* rc = storage->registry.try_get<render_component>(entity);
        rc != nullptr && rc->obj_model.source != nullptr) {
      data = &rc->obj_model.source->source_data();
      phys_comp.shape_model = rc->obj_model.source;
    }

    const physics_shape_desc& desc = phys_comp.settings.shape;

    extracted_geometry geo;
    shape_geometry spans;
    shape_geometry* geo_ptr = nullptr;
    if (shape_needs_geometry(desc)) {
      if (data == nullptr || data->vertices.empty()) {
        return;
      }
      geo = extract_render_geometry(*data);
      spans.positions = geo.positions;
      spans.indices = geo.indices;
      geo_ptr = &spans;
    }

    const bounding_box* fit_bounds = (desc.fit_render_bounds && data != nullptr) ? &data->bounds : nullptr;
    phys_comp.shape = storage->physics->apply_shape(phys_comp.body, desc, scale, geo_ptr, fit_bounds);
  }

  physics_body::settings scene::effective_body_settings(natural_t object_id, const physics_component& phys_comp) const {
    physics_body::settings settings = phys_comp.settings;
    /// replica mode: net-registered dynamic bodies build kinematic so interpolated
    ///  poses drive them - authored settings untouched, role is runtime state
    if (storage->network.role == replication_role::REPLICA &&
        storage->network.net_of(object_id).has_value() && settings.body_type == physics_body::DYNAMIC) {
      settings.body_type = physics_body::KINEMATIC;
    }
    return settings;
  }

  void scene::rebuild_physics_body(entt::entity entity, physics_component& phys_comp) {
    PROFILE_SECTION("scene::rebuild_physics_body");
    object_handle& handle = storage->registry.get<object_handle>(entity);

    /// a body made again goes on as fast as it went
    glm::vec3 linear = {};
    glm::vec3 angular = {};
    const bool moved = phys_comp.body != nullptr && phys_comp.body->in_world && phys_comp.body->body_type != physics_body::STATIC;
    if (moved) {
      linear = storage->physics->get_linear_velocity(phys_comp.body);
      angular = storage->physics->get_angular_velocity(phys_comp.body);
    }

    if (phys_comp.shape != nullptr) {
      storage->physics->destroy_physics_shape(phys_comp.shape);
      phys_comp.shape = nullptr;
    }
    if (phys_comp.body != nullptr) {
      storage->physics->destroy_physics_body(phys_comp.body);
    }

    phys_comp.body = storage->physics->create_physics_body(effective_body_settings(handle.id, phys_comp), get_world_transform(handle.id));
    OTHER_ASSERT(phys_comp.body != nullptr, "Failed to rebuild physics body for object {}", handle.id);
    phys_comp.body->owner_object_id = handle.id;
    phys_comp.body->active = true;
    if (handle.object != nullptr && !handle.object->active_in_scene) {
      storage->physics->set_body_in_world(phys_comp.body, false);
    }
    if (moved && phys_comp.body->in_world && phys_comp.body->body_type != physics_body::STATIC) {
      storage->physics->set_linear_velocity(phys_comp.body, linear);
      storage->physics->set_angular_velocity(phys_comp.body, angular);
    }
  }

  void scene::fit_character_bodies() {
    storage->registry.view<character_controller_component, physics_component>().each([](character_controller_component& walker, physics_component& phys_comp) {
      fit_character_body(walker, phys_comp.settings);
    });
  }

  void scene::walk_characters(double step) {
    PROFILE_SECTION("scene::walk_characters");
    const float dt = static_cast<float>(step);
    const glm::vec3 gravity = subsystem<physics_environment>::get()->world_defaults().gravity;

    storage->registry.view<object_handle, character_controller_component, physics_component, transform>().each(
      [this, step, dt, &gravity](entt::entity entity, object_handle& handle, character_controller_component& walker, physics_component& phys_comp, transform& trans) {
        if (phys_comp.body == nullptr) {
          return;  /// physics-off profile
        }
        if (!phys_comp.body->in_world) {
          walker.forget_walk();  /// switched off: it walks from where it is when it is on again
          return;
        }

        const scene_object* parent = get_parent(handle.id);
        const glm::mat4 parent_world = parent != nullptr ? get_world_transform(parent->id) : glm::mat4(1.f);
        const glm::vec3 placed = glm::vec3(parent_world * glm::vec4(trans.local_position, 1.f));
        /// where it is, is its object's to say: one that a script or the editor put somewhere
        ///  else since it was last shown is there, and was there a step ago
        if (!walker.walking || !same_place(placed, walker.shown_position)) {
          walker.walking = true;
          walker.previous_position = placed;
          walker.current_position = placed;
        }

        /// the speed it has of its own. on ground and not leaving it, that is the ground's:
        ///  a floor that moves carries it. gravity is added either way, which holds it to
        ///  the floor it stands on and is taken off again by the floor
        const bool held = !walker.launched && walker.grounded && walker.kept_velocity.y - walker.ground_velocity.y < 0.1f;
        if (held) {
          walker.kept_velocity = walker.ground_velocity;
        }
        walker.kept_velocity += gravity * walker.gravity_factor * dt;
        const glm::vec3 asked = walker.kept_velocity + walker.pending_move / dt;

        /// its capsule is its body's, which is as large as its object's scale makes it
        glm::vec3 position, scale;
        glm::quat rotation;
        decompose_mat4(get_world_transform(handle.id), position, rotation, scale);
        const float across = std::max(std::abs(scale.x), std::abs(scale.z));
        const character_shape shape = {
          .radius = std::max(walker.radius, 0.f) * across,
          .half_height = walker.half_height() * std::abs(scale.y),
          .max_step = std::max(walker.step_height, 0.f) * std::abs(scale.y),
          .max_slope = glm::radians(walker.slope_limit),
          .skin = walker.skin,
        };

        const character_walk walk = storage->physics->walk_character(phys_comp.body, shape, walker.current_position, asked, step);
        walker.previous_position = walker.current_position;
        walker.current_position = walk.position;
        walker.velocity = walk.velocity;
        walker.grounded = walk.grounded;
        walker.ground_normal = walk.ground_normal;
        walker.ground_velocity = walk.ground_velocity;
        const physics_body* under = storage->physics->body_by_id(walk.ground_body);
        walker.ground_object_id = under != nullptr ? under->owner_object_id : 0;
        /// rising into something ends the rise
        if (walker.kept_velocity.y > 0.f && walk.velocity.y < walker.kept_velocity.y * 0.5f) {
          walker.kept_velocity.y = 0.f;
        }
        walker.pending_move = {};
        walker.launched = false;

        /// its object is where it is now: for its body, which is pushed there next, and
        ///  for whoever asks this step
        walker.shown_position = walk.position;
        trans.local_position = glm::vec3(glm::inverse(parent_world) * glm::vec4(walk.position, 1.f));
      });
  }

  void scene::revalidate_physics() {
    PROFILE_SECTION("scene::revalidate_physics");
    fit_character_bodies();

    const scene_object* top = &root_object();
    /// under a top object that changes nothing, the world's matrix is the object's own
    const bool top_changes_nothing = get_world_transform(top->id) == glm::mat4(1.f);
    const bool replica = storage->network.role == replication_role::REPLICA;

    storage->registry.view<object_handle, physics_component, transform>().each(
      [this, top, top_changes_nothing, replica](entt::entity entity, object_handle& handle, physics_component& phys_comp, transform& trans) {
        if (phys_comp.body == nullptr) {
          return;  /// physics-off profile
        }

        /// effective body diverged from the built body (restore, inspector, a script, replica-role
        ///  change). only another type makes the body again, and the fresh one starts shapeless
        ///  and falls through to the shape check below; anything else the live body takes.
        ///  only a replica's body is built as other than its settings say: every other is
        ///  compared as it stands, with no copy made of it each frame
        if (replica) {
          const physics_body::settings wanted = effective_body_settings(handle.id, phys_comp);
          if (wanted.body_type != phys_comp.body->applied_settings.body_type) {
            rebuild_physics_body(entity, phys_comp);
          } else if (!(wanted == phys_comp.body->applied_settings)) {
            storage->physics->apply_settings(phys_comp.body, wanted);
          }
        } else if (phys_comp.settings.body_type != phys_comp.body->applied_settings.body_type) {
          rebuild_physics_body(entity, phys_comp);
        } else if (!(phys_comp.settings == phys_comp.body->applied_settings)) {
          storage->physics->apply_settings(phys_comp.body, phys_comp.settings);
        }

        const bool never_built = phys_comp.shape == nullptr;
        const bool desc_dirty = !never_built && !(phys_comp.settings.shape == phys_comp.shape->applied);
        if (never_built || desc_dirty) {
          phys_comp.scale_checked = false;
          apply_component_shape(entity, phys_comp);
          return;
        }

        /// a shape made from the object's model is made again when the object has another: a
        ///  script made its mesh again, or the model's file was read again. while the model
        ///  is away the shape is as it was
        if (shape_needs_geometry(phys_comp.settings.shape) || phys_comp.settings.shape.fit_render_bounds) {
          const render_component* drawn = storage->registry.try_get<render_component>(entity);
          if (drawn != nullptr && drawn->obj_model.source != nullptr && drawn->obj_model.source != phys_comp.shape_model) {
            /// as one never built: if it is not made now, the next frame tries again
            phys_comp.shape->applied.shape_kind = NUM_PHYSICS_SHAPE_KINDS;
            phys_comp.scale_checked = false;
            apply_component_shape(entity, phys_comp);
            return;
          }
        }

        /// an object right under the top is sized by its own scale: while that is what it
        ///  was when its shape was last found right, the world's matrix is not taken apart
        const scene_object* parent = get_parent(handle.id);
        const bool under_the_top = parent == nullptr || (parent == top && top_changes_nothing);
        if (under_the_top && phys_comp.scale_checked && trans.local_scale == phys_comp.checked_scale) {
          return;
        }

        glm::vec3 position, scale;
        glm::quat rotation;
        decompose_mat4(get_world_transform(handle.id), position, rotation, scale);
        const bool scale_dirty = glm::length(scale - phys_comp.shape->applied_scale) > 0.0001f;
        phys_comp.scale_checked = !scale_dirty;
        phys_comp.checked_scale = trans.local_scale;
        if (scale_dirty) {
          apply_component_shape(entity, phys_comp);
        }
      });
  }

  void scene::seed_physics_poses() {
    PROFILE_SECTION("scene::seed_physics_poses");
    storage->registry.view<object_handle, physics_component>().each([this](entt::entity entity, object_handle& handle, physics_component& phys_comp) {
      if (phys_comp.body == nullptr) {
        return;
      }
      storage->physics->teleport_body(phys_comp.body, get_world_transform(handle.id));
    });
  }

  void scene::push_kinematic_targets(double step) {
    PROFILE_SECTION("scene::push_kinematic_targets");
    storage->registry.view<object_handle, physics_component>().each([this, step](entt::entity entity, object_handle& handle, physics_component& phys_comp) {
      if (phys_comp.body == nullptr || phys_comp.body->body_type != physics_body::KINEMATIC) {
        return;
      }
      storage->physics->move_kinematic(phys_comp.body, get_world_transform(handle.id), step);
    });
  }

  void scene::hear_contacts() {
    storage->physics->hear_every_contact(keeps_physics_notices);

    /// every object has a script component, so this goes through every body: only when a
    ///  behaviour was made or let go, or a body made, since it last did
    const auto* scripts = subsystem<scripting_environment>::get();
    if (scripts == nullptr) {
      return;
    }
    const uint64_t behaviors = scripts->behaviors_changed_count();
    const uint64_t bodies = storage->physics->bodies_made_count();
    if (behaviors == heard_behaviors_at && bodies == heard_bodies_at) {
      return;
    }
    heard_behaviors_at = behaviors;
    heard_bodies_at = bodies;

    PROFILE_SECTION("scene::hear_contacts");
    storage->registry.view<script_component, physics_component>().each([this](entt::entity entity, script_component& script, physics_component& phys) {
      if (phys.body != nullptr) {
        storage->physics->hear_contacts_of(phys.body, script.hears_contacts());
      }
    });
  }

  void scene::find_stage_listeners() {
    PROFILE_SECTION("scene::find_stage_listeners");
    listeners.fixed_update.clear();
    listeners.update.clear();
    listeners.late_update.clear();
    listeners.render.clear();

    auto* scripts = subsystem<scripting_environment>::get();
    if (scripts == nullptr) {
      return;
    }
    /// one that has yet to be started is told so at whichever stage comes first
    constexpr uint32_t kStart = behavior_callback_bit(behavior_callback::START);
    constexpr uint32_t kFixedUpdate = kStart | behavior_callback_bit(behavior_callback::FIXED_UPDATE);
    constexpr uint32_t kUpdate = kStart | behavior_callback_bit(behavior_callback::UPDATE);
    constexpr uint32_t kLateUpdate = kStart | behavior_callback_bit(behavior_callback::LATE_UPDATE);
    /// render reaches one that is not running, and starts nothing
    constexpr uint32_t kRender = behavior_callback_bit(behavior_callback::RENDER);
    storage->registry.view<script_component>().each([this, scripts](entt::entity entity, const script_component& comp) {
      const uint32_t heard = comp.script_object_id >= 0 ? scripts->heard_now(comp.script_object_id) : 0;
      if (heard == 0) {
        return;
      }
      if ((heard & kFixedUpdate) != 0) {
        listeners.fixed_update.push_back(comp.script_object_id);
      }
      if ((heard & kUpdate) != 0) {
        listeners.update.push_back(comp.script_object_id);
      }
      if ((heard & kLateUpdate) != 0) {
        listeners.late_update.push_back(comp.script_object_id);
      }
      if ((heard & kRender) != 0 && comp.object != nullptr) {
        listeners.render.push_back({ .script_object_id = comp.script_object_id, .object_id = comp.object->id });
      }
    });
  }

  void scene::dispatch_contact_events(const ostd::vector<contact_event>& events) {
    PROFILE_SECTION("scene::dispatch_contact_events");
    for (const contact_event& ev : events) {
      physics_body* a = storage->physics->body_by_id(ev.body_a);
      physics_body* b = storage->physics->body_by_id(ev.body_b);
      if (a == nullptr || b == nullptr) {
        continue;  /// a side was destroyed the same tick - dropped by contract
      }

      behavior_callback callback = behavior_callback::COLLISION_ENTER;
      switch (ev.type) {
        case contact_event::kBegin: callback = behavior_callback::COLLISION_ENTER; break;
        case contact_event::kEnd: callback = behavior_callback::COLLISION_EXIT; break;
        case contact_event::kTriggerBegin: callback = behavior_callback::TRIGGER_ENTER; break;
        case contact_event::kTriggerEnd: callback = behavior_callback::TRIGGER_EXIT; break;
      }

      /// both sides hear about the other; the normal points away from the receiver
      dispatch_physics_event_to(a->owner_object_id, callback, b->owner_object_id, ev.point, ev.normal);
      dispatch_physics_event_to(b->owner_object_id, callback, a->owner_object_id, ev.point, -ev.normal);

      if (keeps_physics_notices) {
        physics_notice::kind what = physics_notice::COLLISION_BEGAN;
        switch (ev.type) {
          case contact_event::kBegin: what = physics_notice::COLLISION_BEGAN; break;
          case contact_event::kEnd: what = physics_notice::COLLISION_ENDED; break;
          case contact_event::kTriggerBegin: what = physics_notice::TRIGGER_ENTERED; break;
          case contact_event::kTriggerEnd: what = physics_notice::TRIGGER_LEFT; break;
          default: break;
        }
        physics_notices.push_back({ .what = what, .object = a->owner_object_id, .other = b->owner_object_id, .point = ev.point, .normal = ev.normal });
      }
    }
  }

  void scene::keep_physics_notices(const bool keep) {
    keeps_physics_notices = keep;
    if (!keep) {
      physics_notices.clear();
    }
  }

  ostd::vector<physics_notice> scene::take_physics_notices() {
    return std::exchange(physics_notices, {});
  }

  void scene::dispatch_physics_event_to(natural_t object_id, behavior_callback callback, natural_t other_id,
                                        const glm::vec3& point, const glm::vec3& normal) {
    scene_object* obj = find_object(object_id);
    if (obj == nullptr) {
      return;
    }
    if (script_component* comp = storage->registry.try_get<script_component>(entt::entity(obj->registry_id)); comp != nullptr) {
      comp->dispatch_physics_event(callback, other_id, point, normal);
    }
  }

  size_t scene::send_message(const natural_t object_id, const behavior_message& message) {
    PROFILE_SECTION("scene::send_message");
    scene_object* obj = find_object(object_id);
    if (obj == nullptr) {
      return 0;
    }
    script_component* comp = storage->registry.try_get<script_component>(entt::entity(obj->registry_id));
    return comp != nullptr ? comp->send_message(message) : 0;
  }

  void scene::create_scene_joints() {
    PROFILE_SECTION("scene::create_scene_joints");
    storage->registry.view<object_handle, physics_joint_component>().each([this](entt::entity entity, object_handle& handle, physics_joint_component& joint_comp) {
      joint_comp.joint_id = -1;
      if (joint_comp.broken) {
        return;
      }

      scene_object* target = find_object(joint_comp.target_object_name);
      if (target == nullptr) {
        CORE_LOG_WARN("Physics joint on '{}' targets unknown object '{}'.", get_object(handle.id).name, joint_comp.target_object_name);
        return;
      }

      physics_component* own = storage->registry.try_get<physics_component>(entity);
      physics_component* other_comp = storage->registry.try_get<physics_component>(entt::entity(target->registry_id));
      if (own == nullptr || own->body == nullptr || other_comp == nullptr || other_comp->body == nullptr) {
        CORE_LOG_WARN("Physics joint between '{}' and '{}' requires physics bodies on both objects.",
                      get_object(handle.id).name, joint_comp.target_object_name);
        return;
      }

      joint_comp.joint_id = storage->physics->create_fixed_joint(own->body, other_comp->body);
    });
  }

  void scene::destroy_scene_joints() {
    PROFILE_SECTION("scene::destroy_scene_joints");
    storage->registry.view<physics_joint_component>().each([this](entt::entity entity, physics_joint_component& joint_comp) {
      if (joint_comp.joint_id >= 0) {
        storage->physics->destroy_joint(joint_comp.joint_id);
        joint_comp.joint_id = -1;
      }
    });
  }

  void scene::check_joint_breaks(double step) {
    PROFILE_SECTION("scene::check_joint_breaks");
    storage->registry.view<object_handle, physics_joint_component>().each([this, step](entt::entity entity, object_handle& handle, physics_joint_component& joint_comp) {
      if (joint_comp.joint_id < 0 || joint_comp.broken) {
        joint_comp.force = 0.f;
        return;
      }

      const float force = storage->physics->joint_reaction_force(joint_comp.joint_id, step);
      joint_comp.force = force;
      if (joint_comp.break_force <= 0.f || force <= joint_comp.break_force) {
        return;
      }

      storage->physics->destroy_joint(joint_comp.joint_id);
      joint_comp.joint_id = -1;
      joint_comp.broken = true;

      dispatch_joint_break_to(handle.id, force);
      scene_object* target = find_object(joint_comp.target_object_name);
      if (target != nullptr) {
        dispatch_joint_break_to(target->id, force);
      }
      if (keeps_physics_notices) {
        physics_notices.push_back({ .what = physics_notice::JOINT_BROKEN, .object = handle.id, .other = target != nullptr ? target->id : 0, .force = force });
      }
    });
  }

  void scene::dispatch_joint_break_to(natural_t object_id, float force) {
    scene_object* obj = find_object(object_id);
    if (obj == nullptr) {
      return;
    }
    if (script_component* comp = storage->registry.try_get<script_component>(entt::entity(obj->registry_id)); comp != nullptr) {
      comp->dispatch_joint_break(force);
    }
  }

  void scene::sync_edit_mode_physics_poses() {
    ASSERT_MAIN_THREAD();
    if (playing || storage->physics == nullptr) {
      return;
    }
    PROFILE_SECTION("scene::sync_edit_mode_physics_poses");
    fit_character_bodies();

    storage->registry.view<object_handle, physics_component>().each([this](entt::entity entity, object_handle& handle, physics_component& phys_comp) {
      if (phys_comp.body == nullptr) {
        return;
      }
      glm::mat4 world = get_world_transform(handle.id);
      glm::vec3 position, scale;
      glm::quat rotation;
      decompose_mat4(world, position, rotation, scale);

      const bool moved = glm::length(position - phys_comp.body->get_current_position()) > 1e-4f ||
        std::abs(glm::dot(rotation, phys_comp.body->get_current_rotation())) < 1.f - 1e-5f;
      if (moved) {
        storage->physics->teleport_body(phys_comp.body, world);
      }
    });
  }

  namespace {

    /// a model with no clip to play is posed by what a script holds of it, and stands in
    ///  its bind pose again once that is let go
    void pose_held_joints(animation_component& anim, render_component& render, const skeleton& skel) {
      if (anim.held_joints.empty() && !anim.held_posed) {
        return;
      }
      anim.working_pose.reset_to_bind(skel);
      apply_joint_holds(skel, anim.held_joints, anim.working_pose);
      anim.held_posed = !anim.held_joints.empty();

      render.obj_model.bone_matrices.resize(skel.joints.size());
      build_palette(skel, anim.working_pose, std::span<glm::mat4>{ render.obj_model.bone_matrices.data(), render.obj_model.bone_matrices.size() });
    }

    /// what an object's animation is in a frame. finding it asks the asset tables and the
    ///  renderer, which is the main thread's; posing it is the object's own and any thread's
    enum class animation_kind : uint8_t {
      NOTHING,
      /// no clip: posed by what a script holds of it
      HELD,
      CLIP,
      GRAPH,
    };

    /// resolves the component's clip; runs after every script surface so state set this
    ///  frame lands in this frame's pose
    animation_kind find_animation_clip(animation_component& anim, render_component& render, scope<asset_handler>& asset_handler) {
      model_source* source = render.obj_model.source.raw_ptr();
      if (source == nullptr || source->source_data().skel.empty()) {
        anim.clip = nullptr;
        anim.bound_skeleton = nullptr;
        return animation_kind::NOTHING;
      }

      /// the render_component validation dance, clip flavored
      /// a bad assignment reverts instead of killing playback
      if (anim.last_animation_asset_id != anim.animation_asset_id && anim.animation_asset_id != 0) {
        if (!asset_handler->asset_exists(anim.animation_asset_id)) {
          CORE_LOG_ERROR("Animation component clip asset ID {} does not exist.", anim.animation_asset_id);
          anim.animation_asset_id = anim.last_animation_asset_id;
        }
      }
      anim.last_animation_asset_id = anim.animation_asset_id;

      const animation_clip* resolved = nullptr;
      if (anim.animation_asset_id != 0) {
        /// standalone .oanim through the backend registry, which has it once it is loaded
        ///  and stays in bind pose until then. one a script made it has as soon as it is made
        if (asset_handler->asset_exists(anim.animation_asset_id)) {
          resolved = subsystem<renderer_backend>::get()->get_animation(asset_handler->get_asset_hash(anim.animation_asset_id));
        }
      } else if (!anim.clip_name.empty()) {
        resolved = source->find_clip(anim.clip_name);
      }

      const skeleton& skel = source->source_data().skel;
      if (resolved == nullptr) {
        anim.clip = nullptr;
        anim.bound_skeleton = nullptr;
        return animation_kind::HELD;
      }

      if (anim.clip != resolved || anim.bound_skeleton != &skel || !anim.binding.built_for(*resolved)) {
        /// first sight of this clip, or a hot reload swapped the clip/model underneath
        anim.clip = resolved;
        anim.bound_skeleton = &skel;
        anim.binding.build(*resolved, skel);
      }
      return animation_kind::CLIP;
    }

    /// advances the found clip's clock, samples the working pose, builds the model's palette.
    ///  true when a clip that does not loop came to its end in this tick
    bool tick_animation(animation_component& anim, render_component& render, double delta_time) {
      PROFILE_SECTION("tick_animation");
      const skeleton& skel = render.obj_model.source->source_data().skel;
      bool ended = false;
      if (anim.playing) {
        anim.time += static_cast<float>(delta_time) * anim.speed;
        const float duration = anim.clip->duration;
        if (duration <= 0.f) {
          anim.time = 0.f;
        } else if (anim.looping) {
          anim.time = std::fmod(anim.time, duration);
          if (anim.time < 0.f) {  // negative speed wraps in from the end
            anim.time += duration;
          }
        } else {
          /// its end is where its speed takes it: the start, for one played backwards.
          ///  it stops there and the pose stays
          ended = (anim.speed > 0.f && anim.time >= duration) || (anim.speed < 0.f && anim.time <= 0.f);
          anim.time = std::clamp(anim.time, 0.f, duration);
          if (ended) {
            anim.playing = false;
          }
        }
      }

      anim.working_pose.reset_to_bind(skel);
      sample_clip(*anim.clip, anim.binding, anim.time, anim.working_pose);
      apply_joint_holds(skel, anim.held_joints, anim.working_pose);
      anim.held_posed = !anim.held_joints.empty();

      render.obj_model.bone_matrices.resize(skel.joints.size());
      build_palette(skel, anim.working_pose, std::span<glm::mat4>{ render.obj_model.bone_matrices.data(), render.obj_model.bone_matrices.size() });
      return ended;
    }

    /// the graph the component names, as the renderer holds it once it is loaded. false
    ///  while the object waits for one: it is not played as a clip meanwhile
    bool find_animation_graph(animation_component& anim, const asset_handler& assets) {
      /// as a clip: a bad assignment reverts
      if (anim.last_graph_asset_id != anim.graph_asset_id) {
        if (anim.graph_asset_id != 0 && !assets.asset_exists(anim.graph_asset_id)) {
          CORE_LOG_ERROR("Animation component graph asset ID {} does not exist.", anim.graph_asset_id);
          anim.graph_asset_id = anim.last_graph_asset_id;
        } else {
          /// another graph, or none: the one given next is begun at its entry state
          anim.graph = nullptr;
          anim.player.end();
        }
      }
      anim.last_graph_asset_id = anim.graph_asset_id;
      if (anim.graph_asset_id == 0) {
        return true;
      }

      /// the renderer is asked, not whether the asset is loaded: a graph being read again
      ///  is not, and the renderer holds what it was until then, so the object plays on
      const renderer_backend* backend = subsystem<renderer_backend>::get();
      anim.graph = backend != nullptr ? backend->get_animation_graph(assets.get_asset_hash(anim.graph_asset_id)) : nullptr;
      return anim.graph != nullptr;
    }

    /// the component's graph in the place of its clip: its player is begun when the
    ///  graph or the play is new, moved on by the frame's time, and its pose made the model's
    void tick_animation_graph(animation_component& anim, render_component& render, double delta_time, ostd::vector<graph_notice>& told) {
      PROFILE_SECTION("tick_animation_graph");
      const model_source* source = render.obj_model.source.raw_ptr();
      if (source == nullptr || source->source_data().skel.empty()) {
        return;
      }
      if (!anim.player.runs(anim.graph) && !anim.player.begin(*anim.graph, told)) {
        return;
      }

      const skeleton& skel = source->source_data().skel;
      const graph_player::clip_finder find = [source](const graph_clip& clip) -> const animation_clip* {
        if (clip.asset == 0) {
          return source->find_clip(clip.name);
        }
        /// a clip in a file of its own is the renderer's once it is loaded
        const renderer_backend* backend = subsystem<renderer_backend>::get();
        return backend != nullptr ? backend->get_animation(clip.asset) : nullptr;
      };
      anim.player.advance(static_cast<float>(delta_time), skel, find, anim.working_pose, told);
      apply_joint_holds(skel, anim.held_joints, anim.working_pose);
      anim.held_posed = !anim.held_joints.empty();

      render.obj_model.bone_matrices.resize(skel.joints.size());
      build_palette(skel, anim.working_pose, std::span<glm::mat4>{ render.obj_model.bone_matrices.data(), render.obj_model.bone_matrices.size() });
    }

  }  // namespace

  void scene::update(double real_delta, scope<asset_handler>& asset_handler) {
    ASSERT_MAIN_THREAD();
    if (!playing) {
      return;
    }
    PROFILE_SECTION("scene::update");

    const double delta_time = real_delta * time_scale_now();
    told = delta_time;
    clock += delta_time;

    /// who hears each stage, once for the frame and before any of them is told. one given
    ///  a behaviour later in the frame hears from the next frame on
    find_stage_listeners();
    listeners.found = true;

    // check_synchronization_updates();

    if (playing && storage->physics != nullptr) {
      /// the tick begun last frame ran beside the rest of it: its poses are taken and
      ///  scripts are told of it before anything is made of this frame
      end_fixed_step();
      revalidate_physics();  /// live settings/shape edits apply at frame granularity

      /// gaffer-on-games accumulator
      /// ported from the deleted physx backend's single-step accumulator, upgraded to a catch-up loop
      /// the steps stay the size they are and a quickened scene takes more of them: what
      ///  it may take in a frame grows with the scale, so it is not dropped for being quick
      constexpr static double kCatchUpSteps = 5.0;
      constexpr static double kMostCatchUpSteps = 100.0;
      const uint32_t most_steps = static_cast<uint32_t>(std::clamp(std::ceil(kCatchUpSteps * time_scale_now()), kCatchUpSteps, kMostCatchUpSteps));
      const double step = subsystem<physics_environment>::get()->get_fixed_step();

      fixed_accumulator += delta_time;
      uint32_t steps = 0;
      const bool beside = subsystem<physics_environment>::get()->steps_beside_frame();
      while (fixed_accumulator >= step && steps < most_steps) {
        fixed_accumulator -= step;
        ++steps;
        /// the last one owed is left begun, its step running beside the rest of the frame.
        ///  every other is a full fixed tick here: physics + scripts (§4)
        const bool more = fixed_accumulator >= step && steps < most_steps;
        const bool left = beside && !more;
        begin_fixed_step(step, left);
        if (!left) {
          end_fixed_step();
        }
      }

      if (steps == most_steps && fixed_accumulator >= step) {
        /// death-spiral guard: drop the debt, keep alpha sane
        CORE_LOG_WARN("scene '{}' dropped {:.1f}ms of simulation time", name, 1000.0 * (fixed_accumulator - step));
        fixed_accumulator = std::fmod(fixed_accumulator, step);
      }
      /// presentation sync: entity transforms show the buffered fixed-step poses blended up
      ///  to this frame's leftover time; physics state itself only advances in fixed_update
      sync_physics_transforms(static_cast<float>(fixed_accumulator / step));

      /// a capture says what it was a capture of: without these a frame's cost has no scale
      PROFILE_PLOT_VALUE("scene objects", get_num_objects());
      PROFILE_PLOT_VALUE("bodies awake", storage->physics->awake_body_count());
      PROFILE_PLOT_VALUE("fixed steps a frame", steps);
    }

    {
      PROFILE_SECTION("scene::update--behaviors");
      auto* scripts = subsystem<scripting_environment>::get();
      const scripting_environment::behavior_timing behaviors_timed{ scripts };
      for (size_t i = 0; i < listeners.update.size(); ++i) {
        scripts->call_behaviors(listeners.update[i], behavior_callback::UPDATE, &delta_time);
      }
    }

    if ((*storage->sandbox)["OnSceneUpdate"].valid()) {
      OTHER_STAT_TIME("scene.scripts-lua");
      sol::protected_function on_update_fn = (*storage->sandbox)["OnSceneUpdate"];
      sol::protected_function_result result = on_update_fn(delta_time);
      if (!result.valid()) {
        CORE_LOG_ERROR("Failed to execute 'OnUpdate' for scene [{}:{}]", id, name);
        sol::error err = result;
        CORE_LOG_ERROR("Lua Error: {}", err.what());
      }
    }

    /// after the script view and the lua scene hook: every script surface that drives
    ///  animation state ran this frame before sampling
    OTHER_STAT_TIME("scene.animation");
    ended_animations.clear();
    changed_animation_states.clear();
    /// a player a script began before this tick has entered its first state already
    changed_animation_states.swap(early_animation_states);
    {
      PROFILE_SECTION("scene::update--animation");
      /// what each object plays is found here, in the order the scene has them
      struct posed_object {
        natural_t object = 0;
        animation_component* anim = nullptr;
        render_component* render = nullptr;
        animation_kind kind = animation_kind::NOTHING;
        bool ended = false;
        /// what its graph did in its tick: which thread's list it is in, and where
        uint32_t told_by = 0;
        uint32_t told_first = 0;
        uint32_t told_count = 0;
      };
      ostd::vector<posed_object> posed;
      bool graphs = false;
      storage->registry.view<object_handle, animation_component, render_component>().each(
        [&](entt::entity entity, const object_handle& handle, animation_component& anim, render_component& render) {
          /// one that is switched off stands where it was
          if (handle.object != nullptr && !handle.object->active_in_scene) {
            return;
          }
          if (!find_animation_graph(anim, *asset_handler)) {
            return;
          }
          const animation_kind kind = anim.graph != nullptr ? animation_kind::GRAPH : find_animation_clip(anim, render, asset_handler);
          if (kind == animation_kind::NOTHING) {
            return;
          }
          graphs = graphs || kind == animation_kind::GRAPH;
          posed.push_back({ .object = handle.id, .anim = &anim, .render = &render, .kind = kind });
        });

      /// each is posed from its own clock into its own palette: split over the workers
      ostd::vector<ostd::vector<graph_notice>> told_by_thread;
      if (graphs) {
        told_by_thread.resize(parallel_threads());
      }
      constexpr static size_t kPosedAPiece = 8;
      parallel_for(posed.size(), kPosedAPiece, [&](const size_t first, const size_t last, const uint32_t thread) {
        for (size_t i = first; i < last; ++i) {
          posed_object& one = posed[i];

          switch (one.kind) {
            case animation_kind::GRAPH: {
              ostd::vector<graph_notice>& told_here = told_by_thread[thread];
              one.told_by = thread;
              one.told_first = static_cast<uint32_t>(told_here.size());
              tick_animation_graph(*one.anim, *one.render, delta_time, told_here);
              one.told_count = static_cast<uint32_t>(told_here.size()) - one.told_first;
            } break;

            case animation_kind::CLIP: one.ended = tick_animation(*one.anim, *one.render, delta_time); break;
            case animation_kind::HELD: pose_held_joints(*one.anim, *one.render, one.render->obj_model.source->source_data().skel); break;
            default: break;
          }
        }
      });

      /// and what they did is told in the scene's order, as if each had been posed in turn
      for (const posed_object& one : posed) {
        if (one.kind == animation_kind::CLIP && one.ended) {
          ended_animations.push_back({ .object = one.object, .clip = one.anim->clip->name });
        }
        for (uint32_t i = 0; i < one.told_count; ++i) {
          const graph_notice& notice = told_by_thread[one.told_by][one.told_first + i];
          const graph_state& state = one.anim->graph->states[notice.state];
          if (notice.what == graph_notice::FINISHED) {
            ended_animations.push_back({ .object = one.object, .clip = state.clip.name, .state = state.name });
          } else {
            changed_animation_states.push_back({ .object = one.object, .state = state.name, .entered = notice.what == graph_notice::ENTERED });
          }
        }
      }
    }
  }

  graph_player* scene::running_graph(const natural_t object, asset_handler& assets) {
    ASSERT_MAIN_THREAD();
    animation_component* anim = playing && has_object(object) ? try_get_component<animation_component>(object) : nullptr;
    if (anim == nullptr || !find_animation_graph(*anim, assets) || anim->graph == nullptr) {
      return nullptr;
    }
    if (!anim->player.runs(anim->graph)) {
      /// what its tick would do first; the state it enters is told with the next update's
      ostd::vector<graph_notice> told;
      if (!anim->player.begin(*anim->graph, told)) {
        return nullptr;
      }
      for (const graph_notice& notice : told) {
        early_animation_states.push_back({ .object = object, .state = anim->graph->states[notice.state].name, .entered = notice.what == graph_notice::ENTERED });
      }
    }
    return &anim->player;
  }

  void scene::late_update(double real_delta) {
    ASSERT_MAIN_THREAD();
    if (!playing) {
      return;
    }
    PROFILE_SECTION("scene::late_update");
    const double delta_time = real_delta * time_scale_now();

    if (!listeners.found) {
      find_stage_listeners();
    }
    auto* scripts = subsystem<scripting_environment>::get();
    {
      const scripting_environment::behavior_timing behaviors_timed{ scripts };
      for (size_t i = 0; i < listeners.late_update.size(); ++i) {
        scripts->call_behaviors(listeners.late_update[i], behavior_callback::LATE_UPDATE, &delta_time);
      }
    }

    if ((*storage->sandbox)["OnSceneLateUpdate"].valid()) {
      OTHER_STAT_TIME("scene.scripts-lua");
      sol::protected_function on_late_update_fn = (*storage->sandbox)["OnSceneLateUpdate"];
      sol::protected_function_result result = on_late_update_fn(delta_time);
      if (!result.valid()) {
        CORE_LOG_ERROR("Failed to execute 'OnLateUpdate' for scene [{}:{}]", id, name);
        sol::error err = result;
        CORE_LOG_ERROR("Lua Error: {}", err.what());
      }
    }
  }

  void scene::render_update(double real_delta) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::render_update");
    const double delta_time = playing ? real_delta * time_scale_now() : real_delta;

    if (!listeners.found) {
      find_stage_listeners();
    }
    auto* scripts = subsystem<scripting_environment>::get();
    {
      const scripting_environment::behavior_timing behaviors_timed{ scripts };
      for (size_t i = 0; i < listeners.render.size(); ++i) {
        /// this hook reaches a behaviour that is not running, and one switched off draws nothing
        const scene_object* object = find_object(listeners.render[i].object_id);
        if (object == nullptr || !object->active_in_scene) {
          continue;
        }
        scripts->call_behaviors(listeners.render[i].script_object_id, behavior_callback::RENDER);
      }
    }
    /// the frame's last stage: the next frame finds them again
    listeners.found = false;

    if (sol::protected_function on_render_fn = (*storage->sandbox)["OnSceneRender"]; on_render_fn.valid()) {
      OTHER_STAT_TIME("scene.scripts-lua");
      sol::protected_function_result result = on_render_fn(delta_time);
      if (!result.valid()) {
        CORE_LOG_ERROR("Failed to execute 'OnSceneRender' for scene [{}:{}]", id, name);
        sol::error err = result;
        CORE_LOG_ERROR("Lua Error: {}", err.what());
      }
    }
  }

  scene_object& scene::root_object() {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::get_root_object");

    scene_tree::node* root_node = storage->tree.node_at(0);
    OTHER_ASSERT(root_node != nullptr, "Root node does not exist in the scene storage->tree.");
    OTHER_ASSERT(root_node->object != nullptr, "Root node object is null.");

    return *root_node->object;
  }

  scene_object& scene::create_object(const std::string& name, scene_object* parent_object) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::create_object_with_name");
    return create_object(name, glm::vec3(0.f), parent_object);
  }

  scene_object& scene::create_object(const std::string& name, const glm::vec3& world_position, scene_object* parent_object) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::create_object");
    scene_object& made = storage->tree.create_object(name, world_position, parent_object);
    /// under what is switched off or hidden it is so itself, from the first
    settle_branch(made.id);
    return made;
  }

  scene_object& scene::add_object(scene_object* object, const transform& transformation, scene_object* parent_object) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::add_object");
    scene_object& made = storage->tree.add_object(object, transformation, parent_object);
    settle_branch(made.id);
    return made;
  }

  scene_object* scene::get_parent(natural_t id) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION_VERBOSE("scene::get_parent");
    return storage->tree.get_parent(id);
  }

  const scene_object* scene::get_parent(natural_t id) const {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION_VERBOSE("scene::get_parent_const");
    return const_cast<scene*>(this)->get_parent(id);
  }

  scene_object* scene::get_parent(scene_object* object) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION_VERBOSE("scene::get_parent");
    if (object == nullptr) {
      return nullptr;
    }
    return get_parent(object->id);
  }

  const scene_object* scene::get_parent(const scene_object* object) const {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION_VERBOSE("scene::get_parent_const");
    if (object == nullptr) {
      return nullptr;
    }
    return get_parent(object->id);
  }

  ostd::vector<uint64_t> scene::get_children_ids(natural_t id) const {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::get_children_ids");
    const scene_tree::node* node = storage->tree.node_at(id);
    OTHER_ASSERT(node != nullptr, "Node with the given ID does not exist in the scene storage->tree.");
    ostd::vector<uint64_t> children_ids;
    for (const scene_tree::node* child : node->children) {
      if (child != nullptr && child->object != nullptr) {
        children_ids.push_back(child->object->id);
      }
    }
    return children_ids;
  }

  ostd::vector<uint64_t> scene::get_children_ids(const scene_object* object) const {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::get_children_ids");
    if (object == nullptr) {
      return {};
    }
    return get_children_ids(object->id);
  }

  ostd::vector<scene_object*> scene::get_children(natural_t id) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::get_children");

    const scene_tree::node* node = storage->tree.node_at(id);
    if (node == nullptr) {
      CORE_LOG_ERROR("Node with the given ID does not exist in the scene storage->tree.");
      return {};
    }

    ostd::vector<scene_object*> children;
    for (const scene_tree::node* child : node->children) {
      if (child != nullptr && child->object != nullptr) {
        children.push_back(child->object);
      }
    }
    return children;
  }

  scene_object* scene::find_main_camera_object() const {
    /// the one found last time, while it is still there and still has the tag
    if (main_camera_object != 0) {
      if (scene_object* kept = find_object(main_camera_object); kept != nullptr && kept->active_in_scene && storage->tree.node_has_tag(main_camera_object, object_tags::kMainCamera)) {
        return kept;
      }
    }
    /// a camera that is switched off is not the main one: the next that has the tag is
    scene_object* found = nullptr;
    for (const natural_t id : get_all_object_ids()) {
      scene_object* object = find_object(id);
      if (object != nullptr && object->active_in_scene && object_has_tag(id, object_tags::kMainCamera)) {
        found = object;
        break;
      }
    }
    main_camera_object = found != nullptr ? found->id : 0;
    return found;
  }

  natural_t scene::main_camera() const {
    ASSERT_MAIN_THREAD();
    const scene_object* found = find_main_camera_object();
    return found != nullptr ? found->id : 0;
  }

  bool scene::set_main_camera(const natural_t object_id) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::set_main_camera");
    if (find_object(object_id) == nullptr || !has_component<camera_component>(object_id)) {
      return false;
    }
    for (const natural_t id : get_all_object_ids()) {
      if (id != object_id && object_has_tag(id, object_tags::kMainCamera)) {
        remove_object_tag(id, object_tags::kMainCamera);
      }
    }
    if (!object_has_tag(object_id, object_tags::kMainCamera) && !add_object_tag(object_id, object_tags::kMainCamera)) {
      return false;
    }
    main_camera_object = object_id;
    return true;
  }

  scene_object* scene::find_object_with_tag(const std::string_view tag) const {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::find_object_with_tag");
    for (const auto& id : get_all_object_ids()) {
      scene_object* obj = find_object(id);
      if (obj != nullptr && object_has_tag(id, tag)) {
        return obj;
      }
    }
    return nullptr;
  }

  ostd::vector<scene_object*> scene::get_children(const scene_object* object) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::get_children");

    if (object == nullptr) {
      return {};
    }
    return get_children(object->id);
  }

  ostd::vector<uint64_t> scene::get_all_object_ids() const {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::get_all_object_ids");
    return storage->tree.get_all_object_ids();
  }

  bool scene::is_visible(natural_t id) const {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::is_visible");
    const scene_tree::node* node = storage->tree.node_at(id);
    if (node == nullptr || node->object == nullptr) {
      return false;
    }
    return node->object->visible;
  }

  void scene::destroy_object(natural_t id) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::destroy_object");
    storage->tree.destroy_object(id);
    mark_changed();
  }

  void scene::set_object_visible(natural_t id, bool visible) {
    ASSERT_MAIN_THREAD();
    scene_object* object = has_object(id) ? find_object(id) : nullptr;
    if (object == nullptr || object->visible == visible) {
      return;
    }
    object->visible = visible;
    mark_changed();
    settle_branch(id);
  }

  bool scene::is_active(natural_t id) const {
    ASSERT_MAIN_THREAD();
    const scene_tree::node* node = storage->tree.node_at(id);
    return node != nullptr && node->object != nullptr && node->object->active;
  }

  bool scene::is_active_in_scene(natural_t id) const {
    ASSERT_MAIN_THREAD();
    const scene_tree::node* node = storage->tree.node_at(id);
    return node != nullptr && node->object != nullptr && node->object->active_in_scene;
  }

  void scene::set_object_active(natural_t id, bool active) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::set_object_active");
    scene_object* object = has_object(id) ? find_object(id) : nullptr;
    if (object == nullptr || object->active == active) {
      return;
    }
    if (object == &root_object()) {
      CORE_LOG_ERROR("scene '{}': its root is not switched off; nothing would be left to switch it on.", name);
      return;
    }
    object->active = active;
    mark_changed();
    settle_branch(id);
  }

  void scene::settle_branch(natural_t id) {
    PROFILE_SECTION("scene::settle_branch");
    scene_tree::node* top = storage->tree.node_at(id);
    if (top == nullptr || top->object == nullptr) {
      return;
    }
    /// each after the one above it, and before the ones beside it that come later
    ostd::vector<scene_tree::node*> open = { top };
    while (!open.empty()) {
      scene_tree::node* at = open.back();
      open.pop_back();
      scene_object& object = *at->object;
      const scene_object* above = at->parent != nullptr ? at->parent->object : nullptr;
      const bool active_now = object.active && (above == nullptr || above->active_in_scene);
      const bool visible_now = object.visible && (above == nullptr || above->visible_in_scene);
      /// nothing under one that did not change has changed
      if (at != top && active_now == object.active_in_scene && visible_now == object.visible_in_scene) {
        continue;
      }
      object.visible_in_scene = visible_now;
      if (object.active_in_scene != active_now) {
        object.active_in_scene = active_now;
        apply_active(object);
      }
      for (auto child = at->children.rbegin(); child != at->children.rend(); ++child) {
        if (*child != nullptr && (*child)->object != nullptr) {
          open.push_back(*child);
        }
      }
    }
  }

  void scene::apply_active(scene_object& object) {
    const entt::entity entity = entt::entity(object.registry_id);
    if (!storage->registry.valid(entity)) {
      return;
    }
    const bool on = object.active_in_scene;

    if (physics_component* phys = storage->registry.try_get<physics_component>(entity); phys != nullptr && phys->body != nullptr && storage->physics != nullptr) {
      if (on) {
        /// where its object is now, and at rest: what it was doing when it went is not kept
        storage->physics->teleport_body(phys->body, get_world_transform(object.id));
      }
      storage->physics->set_body_in_world(phys->body, on);
    }
    if (character_controller_component* walker = storage->registry.try_get<character_controller_component>(entity); walker != nullptr) {
      walker->forget_walk();
    }
    /// last: a script that is told may switch things itself
    if (const script_component* script = storage->registry.try_get<script_component>(entity); playing && script != nullptr && script->script_object_id >= 0) {
      subsystem<scripting_environment>::get()->set_object_playing(script->script_object_id, on);
    }
  }

  void scene::mark_changed() {
    /// one count for every scene: main thread only, as every change to a scene is
    static uint64_t changes = 0;
    change_revision = ++changes;
  }

  void scene::rename_object(natural_t id, const std::string_view name) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::rename_object");
    if (name.empty()) {
      CORE_LOG_ERROR("Cannot rename scene object {}: the name is empty.", id);
      return;
    }

    scene_object* object = find_object(id);
    if (object == nullptr) {
      CORE_LOG_ERROR("Cannot rename scene object {}: it is not in scene '{}'.", id, this->name);
      return;
    }
    object->name = name;
    mark_changed();

    /// the script object carries the name as a label; keep the two in step
    const script_component* script = try_get_component<script_component>(id);
    if (script != nullptr && script->script_object_id >= 0) {
      auto* script_env = subsystem<scripting_environment>::get();
      OTHER_ASSERT(script_env != nullptr, "Scripting environment is not initialized.");
      script_env->rename_object(script->script_object_id, name);
    }
  }

  bool scene::move_among_siblings(natural_t id, int32_t by) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::move_among_siblings");
    if (!storage->tree.move_among_siblings(id, by)) {
      return false;
    }
    mark_changed();
    return true;
  }

  bool scene::reparent_object(natural_t id, natural_t new_parent_id) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::reparent_object");

    const glm::mat4 child_world = get_world_transform(id);
    const glm::mat4 parent_world = get_world_transform(new_parent_id);

    if (!storage->tree.reparent(id, new_parent_id)) {
      return false;
    }
    mark_changed();
    settle_branch(id);

    /// recompute the local transform so the object does not visually move
    const glm::mat4 new_local = glm::inverse(parent_world) * child_world;

    transform& t = get_transform(id);
    t.local_position = glm::vec3(new_local[3]);
    glm::vec3 col0 = glm::vec3(new_local[0]);
    glm::vec3 col1 = glm::vec3(new_local[1]);
    glm::vec3 col2 = glm::vec3(new_local[2]);
    t.local_scale = { glm::length(col0), glm::length(col1), glm::length(col2) };
    constexpr float kMinScale = 1e-6f;
    const glm::mat3 rot{
      col0 / std::max(t.local_scale.x, kMinScale),
      col1 / std::max(t.local_scale.y, kMinScale),
      col2 / std::max(t.local_scale.z, kMinScale)
    };
    t.local_rotation_quat = glm::quat_cast(rot);
    return true;
  }

  bool scene::has_object(const std::string_view name) const {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION_VERBOSE("scene::has_object_by_id");
    auto* node = storage->tree.find_object_by_name(name);
    return node != nullptr;
  }

  bool scene::has_object(natural_t id) const {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION_VERBOSE("scene::has_object_by_id");
    /// asked with an id from anywhere, a script's included: one past the tree is not an object
    if (id >= scene_tree::kMaxNodes) {
      return false;
    }
    scene_tree::node* node = storage->tree.node_at(id);
    OTHER_ASSERT(node != nullptr, "Scene nodes should never be null. Node with ID {} is null '{}'.", id, this->name);
    return node->object != nullptr;
  }

  scene_object& scene::get_object(const std::string_view name) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::get_object_by_name");
    auto* node = storage->tree.find_object_by_name(name);
    OTHER_ASSERT(node != nullptr, "Scene object with name '{}' not found in scene '{}'.", name, this->name);
    return *node;
  }

  const scene_object& scene::get_object(const std::string_view name) const {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::get_object_by_name_const");
    auto* node = storage->tree.find_object_by_name(name);
    OTHER_ASSERT(node != nullptr, "Scene object with name '{}' not found in scene '{}'.", name, this->name);
    return *node;
  }

  scene_object& scene::get_object(natural_t id) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::get_object");
    scene_tree::node* node = storage->tree.node_at(id);
    OTHER_ASSERT(node != nullptr, "Node with the given ID does not exist in the scene storage->tree.");
    /// a reset node means the id outlived its object (snapshot restores reassign runtime
    ///  ids) - callers that can hold stale ids must resolve through find_object instead
    OTHER_ASSERT(node->object != nullptr, "Scene object with ID {} no longer exists.", id);
    return *node->object;
  }

  const scene_object& scene::get_object(natural_t id) const {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION_VERBOSE("scene::get_object_const");
    const scene_tree::node* node = storage->tree.node_at(id);
    OTHER_ASSERT(node != nullptr, "Node with the given ID does not exist in the scene storage->tree.");
    OTHER_ASSERT(node->object != nullptr, "Scene object with ID {} no longer exists.", id);
    return *node->object;
  }

  scene_object* scene::find_object(const std::string_view name) const {
    ASSERT_MAIN_THREAD();
    scene_object* n = storage->tree.find_object_by_name(name);
    return n != nullptr ? n : nullptr;
  }

  scene_object* scene::find_object(natural_t id) const {
    ASSERT_MAIN_THREAD();
    scene_tree::node* node = storage->tree.node_at(id);
    return (node != nullptr && node->object != nullptr) ? node->object : nullptr;
  }

  scene_object* scene::find_object_by_file_id(natural_t file_id) const {
    ASSERT_MAIN_THREAD();
    const auto found = objects_by_file_id.find(file_id);
    return found != objects_by_file_id.end() ? find_object(found->second) : nullptr;
  }

  bool scene::keep_object_file_id(natural_t id, natural_t wanted) {
    ASSERT_MAIN_THREAD();
    scene_object* object = find_object(id);
    if (object == nullptr || object->file_id == 0 || wanted == 0) {
      return false;
    }
    if (object->file_id == wanted) {
      return true;
    }
    if (objects_by_file_id.contains(wanted)) {
      return false;
    }
    objects_by_file_id.erase(object->file_id);
    /// the number it was made with is the next again when it was the last given
    if (object->file_id + 1 == next_file_id) {
      --next_file_id;
    }
    object->file_id = wanted;
    objects_by_file_id.insert_or_assign(wanted, id);
    next_file_id = std::max(next_file_id, wanted + 1);
    return true;
  }

  size_t scene::get_object_count() const {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::get_object_count");
    OTHER_ASSERT(storage->tree.nodes != nullptr, "Scene tree nodes are not initialized.");
    return storage->tree.get_object_count();
  }

  camera* scene::get_primary_camera() {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::get_primary_camera");
    scene_object* obj = find_main_camera_object();
    if (obj != nullptr) {
      camera_component* cam_comp = get_component<camera_component>(obj);
      if (cam_comp != nullptr) {
        return &cam_comp->camera;
      }
    }
    return nullptr;
  }

  ostd::vector<camera_component*> scene::target_cameras() {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION_VERBOSE("scene::target_cameras");
    ostd::vector<camera_component*> found;
    if (storage == nullptr) {
      return found;
    }
    storage->registry.view<object_handle, camera_component>().each([this, &found](entt::entity entity, object_handle& handle, camera_component& held) {
      if (held.target_asset_id == 0) {
        return;
      }
      const scene_object* object = find_object(handle.id);
      if (object != nullptr && object->active_in_scene) {
        found.push_back(&held);
      }
    });
    return found;
  }

  const camera* scene::get_primary_camera() const {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::get_primary_camera_const");
    const scene_object* obj = find_main_camera_object();
    if (obj != nullptr) {
      const camera_component* cam_comp = get_component<camera_component>(obj);
      if (cam_comp != nullptr) {
        return &cam_comp->camera;
      }
    }
    return nullptr;
  }

  transform& scene::get_transform(scene_object* object) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION_VERBOSE("scene::get_transform");
    OTHER_ASSERT(object != nullptr, "Cannot get transform from a null scene object.");

    entt::entity entity = entt::entity(object->registry_id);
    transform* t = storage->registry.try_get<transform>(entity);
    OTHER_ASSERT(t != nullptr, "Transform component does not exist for the given scene object.");

    return *t;
  }

  const transform& scene::get_transform(const scene_object* object) const {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION_VERBOSE("scene::get_transform_const");
    OTHER_ASSERT(object != nullptr, "Cannot get transform from a null scene object.");

    entt::entity entity = entt::entity(object->registry_id);
    const transform* t = storage->registry.try_get<transform>(entity);
    OTHER_ASSERT(t != nullptr, "Transform component does not exist for the given scene object.");

    return *t;
  }

  void scene::set_transform(scene_object* object, const transform& t) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::set_transform");
    OTHER_ASSERT(object != nullptr, "Cannot set transform on a null scene object.");

    entt::entity entity = entt::entity(object->registry_id);
    storage->registry.replace<transform>(entity, t);
  }

  glm::mat4 scene::get_world_transform(scene_object* obj) const {
    ASSERT_MAIN_THREAD();
    OTHER_ASSERT(obj != nullptr, "Cannot get world transform from a null scene object.");
    return get_world_transform(obj->id);
  }

  glm::mat4 scene::get_world_transform(natural_t id) const {
    ASSERT_MAIN_THREAD();
    /// asked for every object that is drawn and every body, each frame
    PROFILE_SECTION_VERBOSE("scene::get_world_transform");
    return world_transform_of(id);
  }

  glm::mat4 scene::world_transform_of(natural_t id) const {
    return world_from(storage->tree.node_at(id), storage->registry.storage<transform>());
  }

  glm::mat4 scene::get_local_transform(scene_object* obj) const {
    OTHER_ASSERT(obj != nullptr, "Cannot get local transform from a null scene object.");
    return get_local_transform(obj->id);
  }

  glm::mat4 scene::get_local_transform(natural_t id) const {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::get_local_transform");

    scene_tree::node* node = storage->tree.node_at(id);
    OTHER_ASSERT(node != nullptr, "Node with the given ID does not exist in the scene storage->tree.");

    return get_transform(node->object).get_local_model_matrix();
  }

  glm::mat4 scene::get_local_to_world_matrix(scene_object* obj) const {
    OTHER_ASSERT(obj != nullptr, "Cannot get local to world matrix from a null scene object.");
    return get_local_to_world_matrix(obj->id);
  }

  glm::mat4 scene::get_local_to_world_matrix(natural_t id) const {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::get_local_to_world_matrix");

    scene_tree::node* node = storage->tree.node_at(id);
    OTHER_ASSERT(node != nullptr, "Node with the given ID does not exist in the scene storage->tree.");

    if (scene_tree::node* parent_node = node->parent; parent_node != nullptr) {
      return get_world_transform(parent_node->id);
    } else {
      return glm::mat4(1.0f);
    }
  }

  transform& scene::get_transform(natural_t id) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::get_transform_by_id");

    scene_tree::node* node = storage->tree.node_at(id);
    OTHER_ASSERT(node != nullptr, "Node with the given ID does not exist in the scene storage->tree.");
    return get_transform(node->object);
  }

  const transform& scene::get_transform(natural_t id) const {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::get_transform_by_id");

    const scene_tree::node* node = storage->tree.node_at(id);
    OTHER_ASSERT(node != nullptr, "Node with the given ID does not exist in the scene storage->tree.");
    return get_transform(node->object);
  }

  void scene::set_transform(natural_t id, const transform& t) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::set_transform_by_id");

    scene_tree::node* node = storage->tree.node_at(id);
    OTHER_ASSERT(node != nullptr, "Node with the given ID does not exist in the scene storage->tree.");
    set_transform(node->object, t);
  }

  bounding_box scene::get_bounding_box(scene_object* object) const {
    OTHER_ASSERT(object != nullptr, "Scene object is null.");
    PROFILE_SECTION("scene::get_bounding_box");
    const entt::entity entity = entt::entity(object->registry_id);

    bounding_box box = bounding_box::empty;
    {
      const render_component* rc = storage->registry.try_get<render_component>(entity);
      if (rc != nullptr && rc->obj_model.source != nullptr) {
        const model_data& source_data = rc->obj_model.source->source_data();
        box = source_data.bounds;

        /// a live palette means the draw skins with it, so bound the animated pose: union
        ///  of each joint's influenced bounds through its palette matrix
        const ostd::vector<glm::mat4>& palette = rc->obj_model.bone_matrices;
        if (!palette.empty() && !source_data.skel.empty()) {
          bounding_box animated = bounding_box::empty;
          const size_t joint_count = std::min(palette.size(), source_data.skel.joints.size());
          for (size_t i = 0; i < joint_count; ++i) {
            bounding_box joint_bounds = source_data.skel.joints[i].influenced_bounds;
            if (joint_bounds == bounding_box::empty) {
              continue;
            }
            animated = bounding_box::expand_to_include(animated, joint_bounds.transform(palette[i]));
          }
          if (!(animated == bounding_box::empty)) {
            box = animated;
          }
        }
      }

      const physics_component* pc = storage->registry.try_get<physics_component>(entity);
      if (pc != nullptr && pc->shape != nullptr) {
        /// a collider drives the bounds only once it actually built (kNone/deferred stay empty)
        if (bounding_box shape_box = pc->shape->get_bounding_box(); !(shape_box == bounding_box::empty)) {
          box = shape_box;
        }
      }
    }

    if (box == bounding_box::empty) {
      return bounding_box(glm::vec3(-1.f), glm::vec3(1.f)).transform(get_world_transform(object));
    } else {
      return box.transform(get_world_transform(object));
    }
  }

  bounding_box scene::get_bounding_box(natural_t id) const {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::get_bounding_box_by_id");

    scene_tree::node* node = storage->tree.node_at(id);
    OTHER_ASSERT(node != nullptr, "Node with the given ID does not exist in the scene storage->tree.");
    return get_bounding_box(node->object);
  }

  bounding_box scene::get_bounding_box(std::span<scene_object*> objects) const {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::get_bounding_box_by_objects");

    bounding_box box;
    for (scene_object* obj : objects) {
      if (obj != nullptr) {
        box = bounding_box::expand_to_include(box, get_bounding_box(obj));
      }
    }
    return box;
  }

  bounding_box scene::get_bounding_box(std::span<const natural_t> ids) const {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::get_bounding_box_by_ids");

    bounding_box box;
    for (natural_t id : ids) {
      scene_tree::node* node = storage->tree.node_at(id);
      if (node != nullptr) {
        box = bounding_box::expand_to_include(box, get_bounding_box(node->object));
      }
    }
    return box;
  }

  bounding_box scene::get_bounding_box() const {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::get_bounding_box_all");

    bounding_box box;
    for (const scene_tree::node& n : *storage->tree.nodes) {
      if (n.object != nullptr) {
        box = bounding_box::expand_to_include(box, get_bounding_box(n.object));
      }
    }
    return box;
  }

  bounding_box scene::get_bounding_box_from_camera_frustum(const camera& cam) const {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::get_bounding_box_from_camera_frustum");
    // this will contain the entire frustum even which gives weird results if far plane is very far away
    // we cut it off to give a 'local' camera frustum
    bounding_box bbox = cam.get_frustum().get_containing_aabb();

    constexpr float max_distance = 10.f;
    if (bbox.min.z < 0.f) {
      bbox.min.z = 0.f;
    }
    if (bbox.max.z < bbox.min.z) {
      bbox.max.z = 10.f;
    }
    if (bbox.max.z > max_distance) {
      bbox.max.z = max_distance;
    }

    /// make x and y sorta proportional w/ z so we get a more 'natural' box that isn't super long and flat
    const float z_range = bbox.max.z - bbox.min.z;
    const float y_center = (bbox.max.y + bbox.min.y) / 2.f;
    bbox.min.y = y_center - z_range / 2.f;
    bbox.max.y = y_center + z_range / 2.f;

    const float x_center = (bbox.max.x + bbox.min.x) / 2.f;
    bbox.min.x = x_center - z_range / 2.f;
    bbox.max.x = x_center + z_range / 2.f;

    return bbox;
  }

  namespace {

    /// the box, in the model's own space, of where a pose has moved what its joints move:
    ///  each joint's box of the vertices it moves, moved by it, and what no joint moves
    bounding_box posed_box(const skeleton& skel, std::span<const glm::mat4> palette) {
      bounding_box box = skel.unposed_bounds;
      const size_t joints = std::min(palette.size(), skel.joints.size());
      for (size_t i = 0; i < joints; ++i) {
        const instance_bound moved = bound_in_world(skel.joints[i].influenced_bounds, palette[i]);
        if (!moved.bounded()) {
          continue;
        }
        box.min = glm::min(box.min, moved.center - moved.half_size);
        box.max = glm::max(box.max, moved.center + moved.half_size);
      }
      return box;
    }

  }  // namespace

  render_data scene::prepare_render_data(scope<asset_handler>& asset_handler) const {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::prepare_render_data");

    render_data data;
    data.clear_color = storage->clear_color;

    const camera* primary_camera = get_primary_camera();

    storage->registry.view<object_handle, point_light_component>().each([&](const object_handle& handle, const point_light_component& light) {
      if (handle.object != nullptr && !handle.object->active_in_scene) {
        return;  /// switched off, it is dark
      }
      glm::vec3 world_pos = get_world_transform(handle.id) * glm::vec4(light.light.position, 1.f);
      gpu::light l{
        .position = { world_pos.x, world_pos.y, world_pos.z, 1.f },
        .color = light_color(light.light.color, light.light.intensity),
        .range = light_range(light.light.range),
        .light_type = gpu::light::kPoint,
      };
      data.lights.push_back(l);
      data.light_casts.push_back(light.light.casts_shadows ? 1 : 0);
    });

    storage->registry.view<object_handle, spot_light_component>().each([&](const object_handle& handle, const spot_light_component& light) {
      if (handle.object != nullptr && !handle.object->active_in_scene) {
        return;
      }
      const glm::vec2 cone = light_cone(light.angle, light.inner_angle);
      gpu::light l{
        .position = glm::vec4(glm::vec3(get_world_transform(handle.id)[3]), 1.f),
        .direction = glm::vec4(glm::normalize(object_transforms::forward(*this, handle.id)), 0.f),
        .color = light_color(light.color, light.intensity),
        .range = light_range(light.range),
        .cone_edge = cone.x,
        .cone_scale = cone.y,
        .light_type = gpu::light::kSpot,
      };
      data.lights.push_back(l);
      data.light_casts.push_back(light.casts_shadows ? 1 : 0);
    });

    const direction_light* scene_ambient_light = nullptr;
    storage->registry.view<object_handle, direction_light_component>().each([&](const object_handle& handle, const direction_light_component& light) {
      if (handle.object != nullptr && !handle.object->active_in_scene) {
        return;
      }
      /// the light tagged the sun lights through the environment, where its shadow map
      ///  and the sky's picture of it are: in the light buffer as well it would light twice
      const bool sun_tag = object_has_tag(handle.id, object_tags::kSun);
      if (scene_ambient_light == nullptr && sun_tag) {
        scene_ambient_light = &light.light;
        return;
      }
      if (sun_tag) {
        CORE_LOG_WARN("Multiple directional lights with the 'sun' tag detected. Using the first one as the scene ambient light.");
      }

      /// every other directional light shades through the light buffer; direction.xyz keeps
      ///  the component's TO-the-light convention (the same one sim env's sun_direction uses)
      gpu::light l{
        .direction = glm::vec4(light_direction(light.light.direction), 0.f),
        .color = light_color(light.light.color, light.light.intensity),
        .light_type = gpu::light::kDirection,
      };
      data.lights.push_back(l);
      data.light_casts.push_back(0);
    });

    {
      PROFILE_SECTION("scene::prepare_render_data--render_view");
      /// an object that is drawn, as it is met: where it is, which only its own matrices
      ///  say, is worked out for all of them over the workers
      struct met_object {
        natural_t object = 0;
        render_component* render = nullptr;
        glm::mat4 world{ 1.f };
        glm::mat4 before{ 1.f };
        /// where the pose has moved its rigged parts to, for all of them
        instance_bound posed_bound;
        /// how far from a view's camera the whole thing is under the size it is drawn
        ///  down to, but for the view's lens: its bounding sphere's size over that share
        float hides_past = 0.f;
        /// where it was the frame before: one not drawn then has not moved
        bool drawn_before = false;
      };
      /// what the one list of draws asks of an object, read out of it by the workers and
      ///  put side by side: the thread that makes the list then reads little else, and the
      ///  object's own memory, which the workers have just had, not at all
      struct met_draw {
        const model_source* source = nullptr;
        const material* override_material = nullptr;
        /// null for the many that have none
        const ostd::vector<const material*>* part_materials = nullptr;
        /// its parts, and the only one of an object of one part
        const uint32_t* parts = nullptr;
        uint32_t part_count = 0;
        uint32_t only_part = 0;
        natural_t material_key = 0;
        uint32_t bone_count = 0;
        /// its three axes as a box's edges: a negative volume is a mirrored object
        bool mirrored = false;
        bool unshadowed = false;
      };
      /// one of its parts, with the draw it is one of and which of the draw's it is: a draw's
      ///  instances are put side by side in the frame's list once every draw's count is known
      struct met_instance {
        uint32_t object = 0;
        uint32_t submesh = 0;
        uint32_t draw = 0;
        uint32_t nth = 0;
        glm::ivec4 place{ 0 };
      };
      /// how far things moved is kept only while a Post Effects of the scene asks for it
      bool keeps_moves = false;
      storage->registry.view<post_effects_component>().each([&keeps_moves](const post_effects_component& post) { keeps_moves = keeps_moves || post.motion_blur > 0.f || post.anti_aliasing == static_cast<uint32_t>(anti_aliasing::TEMPORAL); });
      const uint64_t frame = ++storage->frames_prepared;
      ostd::frame_vector<met_object> objects;
      ostd::frame_vector<met_draw> drawn_as;
      ostd::frame_vector<met_instance> met;
      /// where each draw's material is in the frame's list
      ostd::frame_vector<int32_t> material_places;
      renderer_backend* backend = subsystem<renderer_backend>::get();
      /// a scene with nothing to draw is asked with neither, as it always could be
      const uint64_t asset_changes = asset_handler != nullptr ? asset_handler->tables_changed_count() : 0;
      const uint64_t resource_changes = backend != nullptr ? backend->resources_changed_count() : 0;
      const size_t most_objects = storage->registry.storage<render_component>().size();
      objects.reserve(most_objects);
      met.reserve(most_objects);
      {
        PROFILE_SECTION("scene::prepare_render_data--met");
        storage->registry.view<object_handle, render_component>().each([&](const object_handle& handle, render_component& render) {
          if (!render.visible) {
            return;
          }
          /// hidden or switched off itself, or under what is
          const scene_object& obj = handle.object != nullptr ? *handle.object : get_object(handle.id);
          if (!obj.visible_in_scene || !obj.active_in_scene) {
            return;
          }

          /// no model is no mistake: the field was cleared. it stays cleared and nothing is drawn
          if (render.model_asset_id == 0) {
            render.last_model_asset_id = 0;
            render.obj_model = {};
            render.resolved = {};
            return;
          }

          /// what the ids came to is asked of the asset tables and the renderer only when one
          ///  of those has changed or an id has: this is every drawn object, every frame
          render_component::resolved_draw& kept = render.resolved;
          const bool as_kept =
            kept.asset_changes == asset_changes &&
            kept.resource_changes == resource_changes &&
            kept.model_asset_id == render.model_asset_id &&
            kept.material_asset_id == render.material_asset_id &&
            render.obj_model.source != nullptr;
          if (!as_kept) {
            kept = {};

            bool changed = render.last_model_asset_id != render.model_asset_id;
            if (changed) {
              if (!asset_handler->asset_exists(render.model_asset_id)) {
                CORE_LOG_ERROR("Render component model asset ID {} does not exist for object ID {}.", render.model_asset_id, handle.id);
                // avoids repeated failed lookups and objects don't disappear from scene
                render.model_asset_id = render.last_model_asset_id;
              }
            }

            /// the same validation dance for the material override; a bad assignment reverts
            ///  instead of killing the draw
            if (render.last_material_asset_id != render.material_asset_id && render.material_asset_id != 0) {
              if (!asset_handler->asset_exists(render.material_asset_id)) {
                CORE_LOG_ERROR("Render component material asset ID {} does not exist for object ID {}.", render.material_asset_id, handle.id);
                render.material_asset_id = render.last_material_asset_id;
              }
            }
            render.last_material_asset_id = render.material_asset_id;

            /// either they are the same or we already validated the change
            const bool is_loaded = asset_handler->asset_loaded(render.model_asset_id);
            if (!is_loaded) {
              /// loading, or being loaded again: a source it had is gone from the renderer
              render.obj_model = {};
              return;
            }

            natural_t hash = asset_handler->get_asset_hash(render.model_asset_id);
            OTHER_ASSERT(hash != 0, "Asset hash is 0 for asset ID {}.", render.model_asset_id);

            ref<model_source> model_src = backend->get_model_source(hash);
            if (model_src == nullptr) {
              /// unloaded from the renderer (or mid-reload): drop the draw and forget the stale instance
              render.obj_model = {};
              return;
            }
            if (render.obj_model.source != model_src) {
              /// first sight of this asset, or a hot reload swapped the source under the same hash
              render.obj_model = model_src->produce_model();
            }

            /// the model's own shape, checked when it is taken and not once a frame
            const std::span<const submesh> taken = render.obj_model.source->source_data().submeshes;
            OTHER_ASSERT(!taken.empty(), "Model source has no submeshes");
            OTHER_ASSERT(!render.obj_model.submesh_indices.empty(), "Model has no submeshes");
            for (const uint32_t sm_idx : render.obj_model.submesh_indices) {
              OTHER_ASSERT(sm_idx < taken.size(), "Submesh index out of bounds");
              OTHER_ASSERT(render.obj_model.local_submesh_transforms.contains(sm_idx), "Local submesh transform not found for submesh index {}", sm_idx);
            }

            /// effective material: component override if registered, else model's imported material per
            ///  submesh, else nullptr = layout defaults; the key keeps batching stable through async load
            if (render.material_asset_id != 0 && asset_handler->asset_exists(render.material_asset_id)) {
              kept.material_key = asset_handler->get_asset_hash(render.material_asset_id);
              kept.override_material = backend->get_material(kept.material_key);
            }
            /// a mesh a script made in parts names a material for each, found as the override is
            const std::span<const natural_t> part_assets = render.obj_model.source->source_data().submesh_material_assets;
            if (!part_assets.empty()) {
              kept.part_materials.resize(taken.size(), nullptr);
              for (size_t part = 0; part < part_assets.size() && part < taken.size(); ++part) {
                if (part_assets[part] != 0 && asset_handler->asset_exists(part_assets[part])) {
                  kept.part_materials[part] = backend->get_material(asset_handler->get_asset_hash(part_assets[part]));
                }
              }
            }
            kept.asset_changes = asset_changes;
            kept.resource_changes = resource_changes;
            kept.model_asset_id = render.model_asset_id;
            kept.material_asset_id = render.material_asset_id;
            render.last_model_asset_id = render.model_asset_id;
          }
          objects.push_back({ .object = handle.id, .render = &render });
        });
      }

      constexpr static size_t kObjectsAPiece = 128;
      drawn_as.resize(objects.size());
      {
        PROFILE_SECTION("scene::prepare_render_data--placed");
        const auto& transforms = storage->registry.storage<transform>();
        parallel_for(objects.size(), kObjectsAPiece, [&](const size_t first_object, const size_t last_object, uint32_t) {
          for (size_t i = first_object; i < last_object; ++i) {
            met_object& one = objects[i];
            render_component& render = *one.render;
            const model& draw_model = render.obj_model;
            const auto& source = draw_model.source->source_data();
            /// where the object is, once for all its submeshes
            one.world = world_from(storage->tree.node_at(one.object), transforms);
            met_draw& as = drawn_as[i];
            as.source = draw_model.source.raw_ptr();
            as.override_material = render.resolved.override_material;
            as.part_materials = render.resolved.part_materials.empty() ? nullptr : &render.resolved.part_materials;
            as.parts = draw_model.submesh_indices.data();
            as.part_count = static_cast<uint32_t>(draw_model.submesh_indices.size());
            as.only_part = draw_model.submesh_indices.front();
            as.material_key = render.resolved.material_key;
            as.bone_count = static_cast<uint32_t>(std::min(draw_model.bone_matrices.size(), kMaxBones));
            as.mirrored = glm::dot(glm::cross(glm::vec3(one.world[0]), glm::vec3(one.world[1])), glm::vec3(one.world[2])) < 0.f;
            as.unshadowed = !render.receives_shadows;
            one.drawn_before = keeps_moves && render.before.frame + 1 == frame;
            one.before = one.drawn_before ? render.before.world : one.world;
            if (keeps_moves) {
              render.before.frame = frame;
              render.before.world = one.world;
            }
            if (render.hidden_below > 0.f) {
              if (const instance_bound whole = bound_in_world(source.bounds, one.world); whole.bounded()) {
                one.hides_past = glm::length(whole.half_size) / render.hidden_below;
              }
            }
            if (draw_model.bone_matrices.empty()) {
              continue;
            }
            for (uint32_t part = 0; part < as.part_count; ++part) {
              if (source.submeshes[as.parts[part]].rigged) {
                const size_t bone_count = std::min(draw_model.bone_matrices.size(), kMaxBones);
                one.posed_bound = bound_in_world(posed_box(source.skel, std::span<const glm::mat4>{ draw_model.bone_matrices.data(), bone_count }), one.world);
                break;
              }
            }
          }
        });
      }

      /// which draw each part is one of, in the order they were met: this is the one list
      {
        PROFILE_SECTION("scene::prepare_render_data--draws");
        for (size_t at = 0; at < objects.size(); ++at) {
          const met_draw& as = drawn_as[at];
          const std::span<const submesh> submeshes = as.source->source_data().submeshes;
          const ostd::vector<material>& imported_materials = as.source->imported_materials();
          const uint32_t* const parts = as.part_count == 1 ? &as.only_part : as.parts;

          /// where its pose is in the frame's palettes, once it has been put there
          glm::ivec4 bone_range{ 0 };
          for (uint32_t part = 0; part < as.part_count; ++part) {
            const uint32_t sm_idx = parts[part];
            mesh_key key = {
              .model_source_handle = as.source->get_mesh_handle(),
              .render_state = render_polygon_mode::POLYGON_MODE_FILL,
              .draw_mode = mesh::primitive_type::TRIANGLES,
              .submesh_index = sm_idx,
              .material_key = as.material_key,
              .mirrored = as.mirrored,
            };

            const submesh& sm = submeshes[sm_idx];
            const material* draw_material = as.override_material;
            if (draw_material == nullptr && as.part_materials != nullptr && sm_idx < as.part_materials->size()) {
              draw_material = (*as.part_materials)[sm_idx];
            }
            if (draw_material == nullptr && sm.material_index < imported_materials.size()) {
              draw_material = &imported_materials[sm.material_index];
            }

            /// one draw for everything that is the same part of the same mesh with the same
            ///  material, however many they are
            auto it = data.mesh_indices.find(key);
            if (it == data.mesh_indices.end()) {
              const size_t draw_index = data.num_draw_calls++;
              data.mesh_keys.emplace_back() = key;
              data.draw_calls.emplace_back() = draw_call{
                .mesh_handle = as.source->get_mesh_handle(),
                .submesh_index = sm_idx,
                .vertex_offset = sm.base_vertex,
                .vertex_count = sm.vert_cnt,
                .index_offset = sm.base_idx,
                .index_count = sm.idx_cnt,
                .levels = sm.levels,
                .level_count = sm.level_count,
                .line_thickness = 1.f,
              };
              data.draw_materials.emplace_back() = draw_material;
              material_places.push_back(data.place_of(draw_material));

              auto [itr, inserted] = data.mesh_indices.insert({ key, draw_index });
              OTHER_ASSERT(inserted, "Failed to insert mesh key into map");
              it = itr;
            }
            const size_t mesh_index = it->second;
            const uint32_t nth = data.draw_calls[mesh_index].instance_count++;

            /// each instance has its own pose: the object's matrices go into the frame's palettes
            ///  once, at its first rigged submesh, and every instance of it says where they are.
            ///  an instance with none keeps its zeros and is drawn as it was modelled
            glm::ivec4 place{ 0, 0, material_places[mesh_index], as.unshadowed ? gpu::instance::kUnshadowed : 0 };
            if (sm.rigged && as.bone_count > 0) {
              if (bone_range.y == 0) {
                /// the few that are posed: their own matrices are read here
                render_component& render = *objects[at].render;
                const size_t bone_count = as.bone_count;
                bone_range = glm::ivec4{ static_cast<int32_t>(data.palettes.size()), static_cast<int32_t>(bone_count), 0, 0 };
                const std::span<const glm::mat4> posed{ render.obj_model.bone_matrices.data(), bone_count };
                data.palettes.insert(data.palettes.end(), posed.begin(), posed.end());
                if (keeps_moves) {
                  /// its pose of the frame before at the same places. one of another count
                  ///  of joints is another skeleton's: it has not moved
                  ostd::vector<glm::mat4>& pose_before = render.before.pose;
                  const std::span<const glm::mat4> was = objects[at].drawn_before && pose_before.size() == bone_count ? std::span<const glm::mat4>{ pose_before } : posed;
                  data.palettes_before.insert(data.palettes_before.end(), was.begin(), was.end());
                  pose_before.assign(posed.begin(), posed.end());
                }
              }
              place.x = bone_range.x;
              place.y = bone_range.y;
            }
            met.push_back({ .object = static_cast<uint32_t>(at), .submesh = sm_idx, .draw = static_cast<uint32_t>(mesh_index), .nth = nth, .place = place });
          }
        }
      }

      /// every draw's count is known: each is given its stretch of the list, in the order the
      ///  draws were met, and each instance goes to its place in its draw's
      uint32_t first = 0;
      for (draw_call& call : data.draw_calls) {
        call.base_instance = first;
        first += call.instance_count;
      }
      data.instances.resize(met.size());
      data.bounds.resize(met.size());
      if (keeps_moves) {
        data.instances_before.resize(met.size());
      }
      constexpr static size_t kInstancesAPiece = 256;
      {
        PROFILE_SECTION("scene::prepare_render_data--written");
        parallel_for(met.size(), kInstancesAPiece, [&](const size_t first_met, const size_t last_met, uint32_t) {
          for (size_t i = first_met; i < last_met; ++i) {
            const met_instance& part = met[i];
            const met_object& one = objects[part.object];
            const render_component& render = *one.render;
            /// a posed part is where its pose has put it, which can be far from where it was
            ///  modelled; a pose that moves nothing leaves it there
            const bool posed = part.place.y > 0 && one.posed_bound.bounded();
            instance_bound bound = posed ? one.posed_bound : bound_in_world(render.obj_model.source->source_data().submeshes[part.submesh].bounds, one.world);
            bound.hides_past = one.hides_past;
            bound.casts = render.casts_shadows;
            bound.layers = render.layers;

            const uint32_t at = data.draw_calls[part.draw].base_instance + part.nth;
            data.instances[at] = { .model = one.world, .tint = render.tint, .place = part.place };
            data.bounds[at] = bound;
            if (keeps_moves) {
              data.instances_before[at] = one.before;
            }
          }
        });
      }
    }

    /// the light tagged the sun says where the sun is, its colour and how strong it is. the
    ///  direction is a unit vector either way: the sky's shader reads how high it is
    gpu::simulation_environment_buffer& environment = data.simulation_environment;
    if (scene_ambient_light != nullptr) {
      environment.sun_direction = glm::vec4(light_direction(scene_ambient_light->direction), environment.sun_direction.w);
      environment.sun_color = glm::vec4(glm::vec3(scene_ambient_light->color), std::max(scene_ambient_light->intensity, 0.f));
      data.sun_casts_shadows = scene_ambient_light->casts_shadows;
    } else {
      environment.sun_direction = glm::vec4(glm::normalize(glm::vec3(environment.sun_direction)), environment.sun_direction.w);
    }

    /// the first sky found says what the sky is, and how large the sun is drawn in it
    const sky_component* scene_sky = nullptr;
    storage->registry.view<object_handle, sky_component>().each([&scene_sky](const object_handle& handle, const sky_component& sky) {
      if (scene_sky == nullptr && (handle.object == nullptr || handle.object->active_in_scene)) {
        scene_sky = &sky;
      }
    });
    if (scene_sky != nullptr) {
      environment.zenith_color = glm::vec4(scene_sky->zenith_color, environment.zenith_color.w);
      environment.horizon_color = glm::vec4(scene_sky->horizon_color, environment.horizon_color.w);
      environment.ground_color = glm::vec4(scene_sky->ground_color, environment.ground_color.w);
      environment.sun_direction.w = glm::radians(std::max(scene_sky->sun_size, 0.f));
      /// its picture, once that is loaded: until then the sky is its three colours
      const natural_t picture = scene_sky->texture_asset_id;
      if (picture != 0 && asset_handler != nullptr && asset_handler->asset_exists(picture) && asset_handler->asset_loaded(picture)) {
        data.sky_texture = asset_handler->get_asset_hash(picture);
        data.sky_rotation = glm::radians(scene_sky->rotation);
        data.sky_intensity = std::max(scene_sky->intensity, 0.f);
      }
    }

    /// the reflection probes, in the order the scene has them
    storage->registry.view<object_handle, reflection_probe_component>().each([&](const object_handle& handle, const reflection_probe_component& probe) {
      if (handle.object != nullptr && !handle.object->active_in_scene) {
        return;
      }
      data.probes.push_back({
        .object = handle.id,
        .place = glm::vec3(get_world_transform(handle.id)[3]),
        .half_size = glm::max(probe.box_size, glm::vec3(0.01f)) * 0.5f,
        .fade = std::max(probe.fade, 0.f),
        .intensity = std::max(probe.intensity, 0.f),
        .asked = probe.captures,
      });
    });

    const auto post_of = [](const post_effects_component& post) -> post_settings {
      return {
        .from_scene = true,
        .exposure = std::max(post.exposure, 0.f),
        .curve = post.tone_curve <= static_cast<uint32_t>(tone_curve::NONE) ? static_cast<tone_curve>(post.tone_curve) : tone_curve::ACES,
        .bloom = std::max(post.bloom, 0.f),
        .bloom_threshold = std::max(post.bloom_threshold, 0.f),
        .bloom_spread = post.bloom_spread,
        .contrast = post.contrast,
        .saturation = post.saturation,
        .color_filter = post.color_filter,
        .temperature = post.temperature,
        .vignette = post.vignette,
        .vignette_size = post.vignette_size,
        .grain = post.grain,
        .auto_exposure = post.auto_exposure,
        .exposure_min = post.exposure_min,
        .exposure_max = post.exposure_max,
        .exposure_speed = post.exposure_speed,
        .motion_blur = std::clamp(post.motion_blur, 0.f, 1.f),
        .aliasing = post.anti_aliasing <= static_cast<uint32_t>(anti_aliasing::TEMPORAL) ? static_cast<anti_aliasing>(post.anti_aliasing) : anti_aliasing::SMAA,
      };
    };
    const auto fog_of = [](const fog_component& fog) -> fog_settings {
      return {
        .color = fog.color,
        .density = std::max(fog.density, 0.f),
        .start = std::max(fog.start, 0.f),
        .height = fog.height,
        .height_falloff = std::max(fog.height_falloff, 0.f),
        .max_cover = fog.max_cover,
        .sky = fog.sky,
      };
    };

    /// the first Post Effects that is switched on says how the picture is finished, and
    ///  the first Fog what the scene's fog is. one on an object with a Post Volume is not
    ///  the scene's: it is for a camera in that box
    storage->registry.view<object_handle, post_effects_component>(entt::exclude<post_volume_component>).each([&](const object_handle& handle, const post_effects_component& post) {
      if (data.post.from_scene || (handle.object != nullptr && !handle.object->active_in_scene)) {
        return;
      }
      data.post = post_of(post);
    });
    bool has_fog = false;
    storage->registry.view<object_handle, fog_component>(entt::exclude<post_volume_component>).each([&](const object_handle& handle, const fog_component& fog) {
      if (has_fog || (handle.object != nullptr && !handle.object->active_in_scene)) {
        return;
      }
      has_fog = true;
      data.fog = fog_of(fog);
    });
    storage->registry.view<object_handle, post_volume_component>().each([&](const entt::entity entity, const object_handle& handle, const post_volume_component& box) {
      if (handle.object != nullptr && !handle.object->active_in_scene) {
        return;
      }
      post_volume volume{
        .place = glm::vec3(get_world_transform(handle.id)[3]),
        .half_size = glm::max(box.box_size, glm::vec3(0.01f)) * 0.5f,
        .fade = std::max(box.fade, 0.f),
        .weight = std::clamp(box.weight, 0.f, 1.f),
        .priority = box.priority,
      };
      if (const post_effects_component* post = storage->registry.try_get<post_effects_component>(entity); post != nullptr) {
        volume.has_post = true;
        volume.post = post_of(*post);
      }
      if (const fog_component* fog = storage->registry.try_get<fog_component>(entity); fog != nullptr) {
        volume.has_fog = true;
        volume.fog = fog_of(*fog);
      }
      /// a box with neither changes nothing
      if (volume.has_post || volume.has_fog) {
        data.volumes.push_back(volume);
      }
    });
    std::ranges::stable_sort(data.volumes, {}, &post_volume::priority);

    /// the first grid of probes that is switched on is the scene's
    storage->registry.view<object_handle, probe_grid_component>().each([&](const object_handle& handle, const probe_grid_component& grid) {
      if (data.grid.has_value() || (handle.object != nullptr && !handle.object->active_in_scene)) {
        return;
      }
      data.grid = grid_source{
        .object = handle.id,
        .place = glm::vec3(get_world_transform(handle.id)[3]),
        .half_size = glm::max(grid.size, glm::vec3(0.01f)) * 0.5f,
        .counts = { grid.count_x, grid.count_y, grid.count_z },
        .fade = std::max(grid.fade, 0.f),
        .intensity = std::max(grid.intensity, 0.f),
        .asked = grid.captures,
      };
    });

    /// average of all light contributions for now, we can do something more complex later if needed
    data.simulation_environment.ambient_color = glm::vec4(0.f);
    for (const auto& light : data.lights) {
      data.simulation_environment.ambient_color += light.color;
    }
    data.simulation_environment.ambient_color += data.simulation_environment.sun_color;
    data.simulation_environment.ambient_color /= static_cast<float>(data.lights.size() + 1);

    constexpr float kEnvHalfExtent = 16.0f;
    const float half = kEnvHalfExtent;
    const glm::vec3 voxel = glm::vec3(2.0f * half / 64.0f);

    data.primary_camera = const_cast<camera*>(primary_camera);
    /// a scene that is edited has no time of its own, and what a shader moves is seen moving
    data.shader_time = playing || is_paused() ? static_cast<float>(clock) : program_seconds();
    /// the cameras of the game's picture: the main one, and each that is ticked to draw
    ///  to the screen and has no texture to draw into. a scene with no main camera has none
    if (primary_camera != nullptr) {
      storage->registry.view<object_handle, camera_component>().each([&](const object_handle& handle, const camera_component& held) {
        const bool main = &held.camera == primary_camera;
        const bool off = handle.object != nullptr && !handle.object->active_in_scene;
        if (!main && (!held.on_screen || held.target_asset_id != 0 || off)) {
          return;
        }
        /// more than there is room for: the main one has the last place
        if (data.screen_camera_count == kMostScreenCameras && !main) {
          return;
        }
        const uint32_t at = std::min(data.screen_camera_count, kMostScreenCameras - 1);
        data.screen_cameras[at] = {
          .cam = const_cast<camera*>(&held.camera),
          .rectangle = held.rectangle,
          .order = held.order,
          .layers = held.draws_layers,
          .clear = clear_of(held),
          .main = main,
        };
        data.screen_camera_count = at + 1;
      });
      std::stable_sort(data.screen_cameras.begin(), data.screen_cameras.begin() + data.screen_camera_count, [](const screen_camera& a, const screen_camera& b) -> bool {
        return a.order < b.order;
      });
    }

    bounding_box scene_bounding_box = {};
    glm::vec3 c = {};
    if (data.primary_camera == nullptr) {
      scene_bounding_box = get_bounding_box();
      c = (scene_bounding_box.min + scene_bounding_box.max) / 2.0f;
    } else {
      scene_bounding_box = get_bounding_box_from_camera_frustum(*primary_camera);
      c = primary_camera->center();
    }

    c = glm::round(c / voxel) * voxel;
    data.simulation_environment.world_min = glm::vec4(c - half, 1.0f);
    data.simulation_environment.world_max = glm::vec4(c + half, 1.0f);  // exposure);

    return data;
  }

  bool scene::object_has_tag(natural_t id, const std::string_view tag) const {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION_VERBOSE("scene::object_has_tag");
    return storage->tree.node_has_tag(id, tag);
  }

  tag_answer scene::can_tag_object(natural_t id, const std::string_view tag) const {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::can_tag_object");
    if (!object_tags::is_name(tag)) {
      return tag_answer::NOT_A_TAG;
    }
    if (object_has_tag(id, tag)) {
      return tag_answer::HAS_IT;
    }
    const tag_rule* rule = object_tags::rule_of(tag);
    if (rule == nullptr) {
      return tag_answer::YES;
    }
    if (rule->fits != nullptr && !rule->fits(*this, id)) {
      return tag_answer::DOES_NOT_FIT;
    }
    if (rule->most > 0 && count_objects_with_tag(tag) >= rule->most) {
      return tag_answer::TOO_MANY;
    }
    return tag_answer::YES;
  }

  std::string scene::why_not_tag(natural_t id, const std::string_view tag) const {
    const tag_rule* rule = object_tags::rule_of(tag);
    switch (can_tag_object(id, tag)) {
      case tag_answer::NOT_A_TAG: return std::format("A tag is some text of one line, of {} bytes at most.", object_tags::kLongestName);
      case tag_answer::HAS_IT: return "It has that tag already.";
      case tag_answer::DOES_NOT_FIT: return std::format("It needs {}.", rule->needs);
      case tag_answer::TOO_MANY: {
        const scene_object* has = find_object_with_tag(tag);
        if (rule->most == 1 && has != nullptr) {
          return std::format("Only one object can have it, and '{}' does.", has->name);
        }
        return std::format("Only {} objects can have it, and {} do.", rule->most, count_objects_with_tag(tag));
      }

      case tag_answer::YES:
      default:
        return "";
    }
  }

  bool scene::add_object_tag(natural_t id, const std::string_view tag) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::add_object_tag");
    const tag_answer answer = can_tag_object(id, tag);
    if (answer == tag_answer::HAS_IT) {
      return true;
    }
    if (answer != tag_answer::YES) {
      CORE_LOG_WARN("The tag '{}' was not put on '{}': {}", tag, get_object(id).name, why_not_tag(id, tag));
      return false;
    }
    restore_object_tag(id, tag);
    return true;
  }

  void scene::restore_object_tag(natural_t id, const std::string_view tag) {
    ASSERT_MAIN_THREAD();
    scene_tree::node* n = storage->tree.node_at(id);
    OTHER_ASSERT(n != nullptr, "Node with the given ID does not exist in the scene storage->tree.");
    if (!storage->tree.node_has_tag(id, tag)) {
      n->tags.push_back(object_tag{ std::string{ tag } });
      mark_changed();
    }
  }

  void scene::settle_object_tags(natural_t id) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::settle_object_tags");
    scene_tree::node* n = storage->tree.node_at(id);
    OTHER_ASSERT(n != nullptr, "Node with the given ID does not exist in the scene storage->tree.");

    /// what it no longer fits goes: a camera taken off takes the main camera's tag with it
    const size_t had = n->tags.size();
    std::erase_if(n->tags, [this, id](const object_tag& held) -> bool {
      const tag_rule* rule = object_tags::rule_of(held.name);
      return rule != nullptr && rule->fits != nullptr && !rule->fits(*this, id);
    });
    if (n->tags.size() != had) {
      mark_changed();
    }

    for (const tag_rule& rule : object_tags::rules()) {
      if (rule.given && rule.fits != nullptr && rule.fits(*this, id) && count_objects_with_tag(rule.name) == 0) {
        restore_object_tag(id, rule.name);
      }
    }
  }

  size_t scene::count_objects_with_tag(const std::string_view tag) const {
    ASSERT_MAIN_THREAD();
    size_t count = 0;
    for (const natural_t id : get_all_object_ids()) {
      count += storage->tree.node_has_tag(id, tag) ? 1 : 0;
    }
    return count;
  }

  ostd::vector<std::string> scene::tags_in_use() const {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::tags_in_use");
    ostd::vector<std::string> used = {};
    for (const natural_t id : get_all_object_ids()) {
      const scene_tree::node* n = storage->tree.node_at(id);
      if (n == nullptr) {
        continue;
      }
      for (const object_tag& held : n->tags) {
        if (std::ranges::find(used, held.name) == used.end()) {
          used.push_back(held.name);
        }
      }
    }
    return used;
  }

  void scene::remove_object_tag(natural_t id, const std::string_view tag) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::remove_object_tag");
    scene_tree::node* n = storage->tree.node_at(id);
    OTHER_ASSERT(n != nullptr, "Node with the given ID does not exist in the scene storage->tree.");
    n->tags.erase(std::remove_if(n->tags.begin(), n->tags.end(), [&](const object_tag& t) { return t.name == tag; }), n->tags.end());
    mark_changed();
  }

  std::string scene::as_string(const scene& s) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::as_string");

    std::string result = "Scene Object Count: " + std::to_string(s.get_object_count()) + "\n";
    result += "Scene Tree:\n";
    for (size_t i = 0; i < s.storage->tree.nodes->size(); ++i) {
      const scene_tree::node* n = s.storage->tree.node_at(i);
      if (n != nullptr && n->object != nullptr) {
        result += "Node ID: " + std::to_string(n->id) + ", Object Name: " + n->object->name + "\n";
      }
    }
    return result;
  }

  scene::object_handle::operator scene_object*() const {
    ASSERT_MAIN_THREAD();
    OTHER_ASSERT(object != nullptr, "Object handle is null, cannot convert to scene_object*.");
    return object;
  }

  bool scene::object_handle::operator==(const object_handle& other) const {
    ASSERT_MAIN_THREAD();
    return id == other.id && object == other.object;
  }

  scene_object* scene::from_registry_id(entt::entity entity) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::from_registry_id");

    object_handle* handle = storage->registry.try_get<object_handle>(entity);
    if (handle == nullptr) {
      CORE_LOG_ERROR("Object handle not found for entity {}", (natural_t)entity);
      return nullptr;
    }
    return handle->object;
  }

  void scene::register_object(scene_object* object, const std::string& name, const glm::vec3& world_position) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::register_object");

    OTHER_ASSERT(name.size() > 0, "Scene object name cannot be empty.");
    OTHER_ASSERT(object != nullptr, "Cannot register a null scene object.");
    mark_changed();

    CORE_LOG_DEBUG(" - registering scene object '{}' in scene '{}'", name, this->name);
    entt::entity entity = storage->registry.create();
    object->name = name;
    object->registry_id = (uint32_t)entity;
    /// its place in the pool may have been an object of a prefab
    object->prefab.clear();
    object->prefab_object = 0;
    /// the root is in no file. any other object begins with the next number, and a document
    ///  it is made from may give it the one it had (keep_object_file_id)
    object->file_id = 0;
    if (storage->tree.has_root()) {
      object->file_id = next_file_id++;
      objects_by_file_id.insert_or_assign(object->file_id, object->id);
    }
    object->active_in_scene = object->active;
    object->visible_in_scene = object->visible;

    // object handle and component registery are 'invisible' components (user should not know about them)
    storage->registry.emplace<object_handle>(entity, object_handle{ .id = object->id, .object = object });
    storage->registry.emplace<object_component_registry>(entity, object_component_registry{});
    storage->registry.emplace<transform>(entity, transform{
                                                   orthonormal_basis(glm::vec3(0, 1, 0)),
                                                   world_position,
                                                   glm::vec3(1, 1, 1),
                                                   glm::quat(),
                                                 });
    storage->registry.emplace<script_component>(entity, script_component{ object });

    transform& transf = storage->registry.get<transform>(entity);
    script_component& script = storage->registry.get<script_component>(entity);

    auto& comp_reg = storage->registry.get<object_component_registry>(entity);
    comp_reg.register_component(transf);
    comp_reg.register_component(script);
  }

  void scene::register_object(scene_object* object, const std::string& name, const transform& transformation) {
    ASSERT_MAIN_THREAD();
    register_object(object, name, transformation.local_position);
    set_transform(object, transformation);
  }

  void scene::unregister_object(scene_object* object) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::unregister_object");
    if (object->file_id != 0) {
      objects_by_file_id.erase(object->file_id);
      object->file_id = 0;
      /// with no object left the next is the first again: a scene made again from a
      ///  snapshot numbers what is new after it as it did before
      if (objects_by_file_id.empty()) {
        next_file_id = 1;
      }
    }
    {
      // auto& comb_reg = get_component<object_component_registry>(object);
      // comp_reg.unregister_all();
    }

    storage->registry.remove<script_component>(entt::entity(object->registry_id));
    storage->registry.remove<transform>(entt::entity(object->registry_id));
    storage->registry.remove<object_component_registry>(entt::entity(object->registry_id));
    storage->registry.remove<object_handle>(entt::entity(object->registry_id));
    storage->registry.destroy(entt::entity(object->registry_id));
  }

  void scene::on_create_render_component(const entt::registry&, const entt::entity entity) {
    ASSERT_MAIN_THREAD();
  }

  void scene::on_update_render_component(const entt::registry&, const entt::entity entity) {
    ASSERT_MAIN_THREAD();
  }

  void scene::on_destroy_render_component(const entt::registry&, const entt::entity entity) {
    ASSERT_MAIN_THREAD();
  }

  void scene::on_create_script_component(const entt::registry&, const entt::entity entity) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::on_create_script_component");

    script_component* script = storage->registry.try_get<script_component>(entity);
    if (script == nullptr) {
      CORE_LOG_ERROR("Script component not found for entity {}", (natural_t)entity);
      return;
    }
    OTHER_ASSERT(script->object != nullptr, "Scene object reference in script component is null for entity {}", (natural_t)entity);

    auto* script_env = subsystem<scripting_environment>::get();
    OTHER_ASSERT(script_env != nullptr, "Scripting environment is not initialized.");

    /// consumed by every creation so a stale id can never reach a later object
    const natural_t source_id = std::exchange(pending_object_source_id, 0);
    if (preserving_script_objects && source_id != 0) {
      /// matched on the snapshot record's id, never the name: same-named objects must each
      ///  get their own instance back
      if (const auto it = preserved_script_objects.find(source_id); it != preserved_script_objects.end()) {
        script->script_object_id = it->second;
        script_env->set_object_owner(script->script_object_id, script->object->id);
        preserved_script_objects.erase(it);

        /// the object may have been renamed during play; the restored name wins
        script_env->rename_object(script->script_object_id, script->object->name);
        script_env->rebind_dotnet_object(script->script_object_id, (void*)script->object);
        CORE_LOG_DEBUG("Rebound script object with ID {} for scene object '{}' [ID: {}] (entity {})", script->script_object_id, script->object->name, script->object->id, (natural_t)entity);
        return;
      }
    }

    script->script_object_id = script_env->create_object(script->object->name);
    script_env->set_object_owner(script->script_object_id, script->object->id);
    CORE_LOG_DEBUG("Created script object with ID {} for scene object '{}' [ID: {}] (entity {})", script->script_object_id, script->object->name, script->object->id, (natural_t)entity);

    script_object* object = script_env->get_object(script->script_object_id);
    OTHER_ASSERT(object != nullptr, "Failed to retrieve script object after creation for object ID {}", script->script_object_id);

    script_env->attach_dotnet_object(script->script_object_id, "Other.SceneObject", (void*)script->object);
    /// an object made while the scene plays is playing: a behavior it is given begins running
    script_env->set_object_playing(script->script_object_id, playing);
  }

  // void scene::on_update_script_component(const entt::registry&, const entt::entity entity) {
  // }

  void scene::on_destroy_script_component(const entt::registry&, const entt::entity entity) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::on_destroy_script_component");

    auto* script_env = subsystem<scripting_environment>::get();
    OTHER_ASSERT(script_env != nullptr, "Scripting environment is not initialized.");

    script_component& script = storage->registry.get<script_component>(entity);
    if (preserving_script_objects && script.script_object_id >= 0) {
      /// play-stop restore: the managed instance outlives the native rebuild and is handed back
      ///  in on_create_script_component. only an object that existed at capture can be reclaimed;
      ///  a newer generation means the slot was reused by an object created during play
      const scene_object* object = script.object;
      const auto captured = object != nullptr ? play_object_generations.find(object->id) : play_object_generations.end();
      if (captured != play_object_generations.end() && captured->second == object->generation) {
        preserved_script_objects[object->id] = script.script_object_id;
      } else {
        orphaned_script_objects.push_back(script.script_object_id);
      }
      return;
    }
    script_env->destroy_object(script.script_object_id);
  }

  void scene::on_create_physics_component(const entt::registry&, const entt::entity entity) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::on_create_physics_component");

    physics_component& physics_comp = storage->registry.get<physics_component>(entity);
    if (storage->physics == nullptr) {
      return;  /// physics-off profile: the component stays inert data
    }

    object_handle& obj_handle = storage->registry.get<object_handle>(entity);

    physics_comp.body = storage->physics->create_physics_body(effective_body_settings(obj_handle.id, physics_comp), get_world_transform(obj_handle.id));
    OTHER_ASSERT(physics_comp.body != nullptr, "Failed to create physics body for entity {}", (natural_t)entity);
    physics_comp.body->owner_object_id = obj_handle.id;
    physics_comp.body->active = true;
    apply_component_shape(entity, physics_comp);
    /// a body given to what is switched off waits out of the world with it
    if (obj_handle.object != nullptr && !obj_handle.object->active_in_scene) {
      storage->physics->set_body_in_world(physics_comp.body, false);
    }
  }

  // void scene::on_update_physics_component(const entt::registry&, const entt::entity entity) {}

  void scene::on_destroy_physics_component(const entt::registry&, const entt::entity entity) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("scene::on_destroy_physics_component");

    physics_component& physics_comp = storage->registry.get<physics_component>(entity);
    if (storage->physics == nullptr || physics_comp.body == nullptr) {
      return;  /// physics-off profile, or a component that never got a body
    }

    if (physics_comp.shape != nullptr) {
      storage->physics->destroy_physics_shape(physics_comp.shape);
    }
    storage->physics->destroy_physics_body(physics_comp.body);
    physics_comp.shape = nullptr;
    physics_comp.body = nullptr;
  }

}  // namespace other
