/**
 * \file scene/scene.hpp
 **/
#ifndef OTHER_SCENE_SCENE_SCENE_HPP
#define OTHER_SCENE_SCENE_SCENE_HPP

#include <entt/entt.hpp>

#include "core/defines.hpp"
#include "core/profiler.hpp"
#include "serialization/scene_document.hpp"

#include "renderer/debug_draw.hpp"
#include "renderer/renderer.hpp"

#include "object/object_component_registry.hpp"
#include "object/scene_object.hpp"
#include "object/script_component.hpp"
#include "object/transform.hpp"
#include "scene/object_tags.hpp"
#include "scene/scene_storage.hpp"
#include "scene/scene_tree.hpp"

#include "asset/asset_handler.hpp"

namespace other {

  struct udp_handle;
  struct physics_component;
  struct camera_component;
  class graph_player;

  /// a clip that does not loop came to its end
  struct animation_end {
    natural_t object = 0;
    std::string clip;
    /// the state of the object's graph that ended, where a graph played it
    std::string state;
  };

  /// an object's animation graph came to a state, or went from one
  struct animation_state_change {
    natural_t object = 0;
    std::string state;
    bool entered = false;
  };

  /// what happened between two bodies or to a weld, as it is told outside the scene
  struct physics_notice {
    enum kind : uint8_t {
      COLLISION_BEGAN = 0,
      COLLISION_ENDED,
      TRIGGER_ENTERED,
      TRIGGER_LEFT,
      JOINT_BROKEN,
    };
    kind what = COLLISION_BEGAN;
    /// the two objects; for a weld, the one that has it and the one it held to
    natural_t object = 0;
    natural_t other = 0;
    /// where they met, and the way from the first to the second. none for a parting
    glm::vec3 point = {};
    glm::vec3 normal = {};
    /// what broke a weld, in newtons
    float force = 0.f;
  };

  class scene {
   private:
    void scene_first_construction_initialization();
    void do_final_scene_destruction_cleanup();

    void do_scene_binding();
    void do_scene_unbinding();

   public:
    scene();
    scene(const std::string_view name);

    scene(scene&& other);
    scene& operator=(scene&& other);

    scene(const scene&) = delete;
    scene& operator=(const scene&) = delete;

    ~scene();

    void run_script_file();

    /// declarative scene documents, asset loader parses a scene file (any thread) and sets it here
    /// activation instantiates it on the main thread
    void set_pending_document(serialization::scene_document&& doc);
    bool has_pending_document() const { return pending_document.has_value(); }
    void instantiate_pending_document();

    /// binary scene snapshot (same wire format as .oscnb)
    /// primitive backing play/stop restore, editor undo/redo, and state replication
    ostd::vector<uint8_t> capture_snapshot();
    /// out_ids, where given, gets for each id the snapshot's objects had the id of the object made
    void restore_snapshot(std::span<const uint8_t> snapshot_bytes, ostd::map<natural_t, natural_t>* out_ids = nullptr);

    ostd::vector<std::string> get_object_tags(natural_t id) const;

    inline scene_storage& get_storage() {
      OTHER_ASSERT(storage != nullptr, "Scene storage is not initialized.");
      return *storage;
    }

    static scene create_scene(const std::string& name);

    void play();
    void pause();
    void stop();
    void reset();
    bool is_playing() const {
      return playing;
    }
    /// how many fixed steps it has taken while playing, since it was made
    uint64_t fixed_steps_taken() const {
      return fixed_steps;
    }
    /// played and held: it is not running, and stop still has what it was to put back
    bool is_paused() const {
      return !playing && !play_snapshot.empty();
    }

    /// the most a scene's time is quickened by
    constexpr static double kMaxTimeScale = 100.0;
    /// how fast the scene's own time runs beside the real one: 1 as it begins to play, and
    ///  again when it is stopped. everything that is the scene moves by it (what its
    ///  scripts are told has passed, its physics, its animations, its sounds) and nothing
    ///  of the editor does. a number outside 0 to kMaxTimeScale is refused
    double time_scale() const { return scale; }
    bool set_time_scale(double wanted);
    /// a game's pause: the scale taken as 0 while it is held, and what it was kept for
    ///  when it is let go. not the editor's pause: scripts are still called, and are told
    ///  that no time passed
    bool time_paused() const { return held; }
    void set_time_paused(bool paused) { held = paused; }
    /// what the scale comes to
    double time_scale_now() const { return held ? 0.0 : scale; }
    /// what the scene was last told had passed, and all of it since it began to play
    double last_delta() const { return told; }
    double time_played() const { return clock; }

    void enable_physics_debug_rendering();
    void disable_physics_debug_rendering();
    bool physics_debug_rendering() const { return debug_physics_rendering_enabled; }
    physics_world* physics() { return storage != nullptr ? storage->physics : nullptr; }

    /// while NOT playing, teleport bodies whose entity pose moved (editor authoring against
    ///  the physics debug overlay); no-op while playing
    void sync_edit_mode_physics_poses();

    /// the contact transitions dispatched during the most recent fixed tick
    const ostd::vector<contact_event>& last_contact_events() const { return step_contacts; }

    /// what met, parted or broke, for whoever listens outside the scene's own scripts. kept
    ///  only while asked for: a scene full of contacts that nobody listens to keeps none
    void keep_physics_notices(bool keep);
    /// everything since they were last taken, oldest first
    ostd::vector<physics_notice> take_physics_notices();

    /// the animations that came to their end in the last update
    const ostd::vector<animation_end>& animation_ends() const { return ended_animations; }
    /// the states objects' graphs left and entered in the last update, in the order they did
    const ostd::vector<animation_state_change>& animation_state_changes() const { return changed_animation_states; }
    /// an object's player on its graph, begun here when it was not: a script's word may
    ///  come before the object's first tick. null when the scene does not play or the
    ///  object has no graph that can be played now
    graph_player* running_graph(natural_t object, asset_handler& assets);

    /// one fixed tick (physics step + script FixedUpdate surfaces)
    /// only ever invoked at the configured fixed step (physics_environment::get_fixed_step, 60 Hz default) by update()'s accumulator
    void fixed_update(double delta_time);
    /// a fixed tick in its two halves. the first: what walks and what is pushed, and the
    ///  physics step. the second: the step's poses taken and scripts told of it (contacts,
    ///  a joint that broke, FixedUpdate). update() leaves a frame's last tick begun, its
    ///  step running beside the rest of the frame on a thread of its own (beside), and
    ///  ends it at the next frame's start (physics_environment::steps_beside_frame)
    void begin_fixed_step(double delta_time, bool beside = false);
    void end_fixed_step();
    bool fixed_step_is_begun() const { return step_begun; }

    /// per frame updates called with variable timestep. each is handed the frame's real
    ///  length, and tells what is the scene's that length by the scene's time scale
    /// update needs the asset handler to resolve animation clip assets after the script surfaces run
    void update(double real_delta, scope<asset_handler>& asset_handler);
    void late_update(double real_delta);

    /// per frame draw hook, runs whether or not the scene is playing so scripts can
    ///   submit debug/scene overlay draws while editing. a scene that is not playing has
    ///   no time of its own, and is told the real length
    void render_update(double real_delta);

    scene_object& root_object();

    scene_object& create_object(const std::string& name, scene_object* parent_object = nullptr);
    scene_object& create_object(const std::string& name, const glm::vec3& world_position, scene_object* parent_object = nullptr);

    scene_object& add_object(scene_object* object, const transform& transformation, scene_object* parent_object = nullptr);

    scene_object* get_parent(natural_t id);
    const scene_object* get_parent(natural_t id) const;

    scene_object* get_parent(scene_object* object);
    const scene_object* get_parent(const scene_object* object) const;

    ostd::vector<uint64_t> get_children_ids(natural_t id) const;
    ostd::vector<uint64_t> get_children_ids(const scene_object* object) const;
    ostd::vector<scene_object*> get_children(natural_t id);
    ostd::vector<scene_object*> get_children(const scene_object* object);

    scene_object* find_object_with_tag(const std::string_view tag) const;

    ostd::vector<uint64_t> get_all_object_ids() const;

    bool is_visible(natural_t id) const;
    /// the object's own switch, and whether it and everything above it are on
    bool is_active(natural_t id) const;
    bool is_active_in_scene(natural_t id) const;

    void destroy_object(natural_t id);
    void destroy_all_non_root_objects();

    /// sets the object's name and the label on its script object; names need not be unique
    void rename_object(natural_t id, const std::string_view name);
    /// no such object: nothing is changed
    void set_object_visible(natural_t id, bool visible);
    /// off, the object and all under it stop: not drawn, not in the game UI, their bodies
    ///  out of the physics world, their sounds stopped, their animations standing, their
    ///  lights dark, none of them the main camera, and their scripts told OnDisable and
    ///  not called until they are on again, when they are told OnEnable. each is told
    ///  after the one above it. a body comes back where its object is, at rest
    void set_object_active(natural_t id, bool active);
    /// goes up whenever what a list of this scene's objects would show changes: an object
    ///  is made, destroyed, renamed, moved under another, hidden, shown or tagged. no two
    ///  scenes hold the same number, so a change of scene is a change of it too
    uint64_t revision() const { return change_revision; }

    /// document id of the record the next create_object call rebuilds; a play-stop restore
    ///  uses it to hand each managed instance back to the object it belonged to
    inline void set_pending_object_source_id(natural_t file_id) { pending_object_source_id = file_id; }

    /// lays a prefab down under a parent (null for the top of the scene): an object for
    ///  each of the prefab's, each remembering which it was made from, and the top naming
    ///  the prefab by the path given. the top; null for a prefab of no object.
    ///  placed, where given, is where the top goes in the world: it is there before any
    ///  script of what was made is told it is awake, and so are the bodies of all of it
    struct placement {
      glm::vec3 position = { 0.f, 0.f, 0.f };
      glm::quat rotation = glm::quat(1.f, 0.f, 0.f, 0.f);
    };
    scene_object* instantiate_prefab(const std::string& prefab_path, const serialization::scene_document& prefab, scene_object* parent = nullptr, const placement* placed = nullptr);
    /// the same, the prefab read by the path through the scene's codec services. null,
    ///  and why in the log, where it cannot be read
    scene_object* instantiate_prefab(const std::string& prefab_path, scene_object* parent = nullptr, const placement* placed = nullptr);
    /// the top of the prefab's instance an object is part of. null for an object of none
    scene_object* prefab_instance_of(natural_t id);
    /// the objects of the instance whose top this is, the top first: those under it that
    ///  were made from its prefab, and not what was added to it since
    ostd::vector<natural_t> prefab_instance_members(natural_t top_id);
    /// the instance an object is part of is of no prefab any more: its objects are plain
    void cut_loose_from_prefab(natural_t id);
    /// an object and what is under it become an instance of a prefab that was made of
    ///  them: prefab_ids says, for each of them, which object of the prefab it is
    void link_to_prefab(natural_t top_id, const std::string& prefab_path, const ostd::map<natural_t, natural_t>& prefab_ids);
    /// a copy of an object and what is under it, beside it under another name. a copy of
    ///  the top of an instance is an instance; of anything else, plain objects. the copy's top
    scene_object* duplicate_object(natural_t id);
    /// the scene as a document has it, in the place of what it is: every object is made
    ///  again, as restore_snapshot does from bytes
    void restore_document(const serialization::scene_document& doc, ostd::map<natural_t, natural_t>* out_ids = nullptr);
    /// a name no object of the scene has: the one given, or it with a number after it.
    ///  one that ends in a number is counted on from: after "Enemy 2" comes "Enemy 3"
    std::string free_object_name(const std::string_view wanted) const;

    /// reconciles authored physics settings/shapes against built bodies (restore, inspector/C# edits,
    ///  replica-role changes); runs on play, per frame while playing, and on replication adopt/release
    void revalidate_physics();

    /// moves the object under a new parent, keeping its world placement; false on
    ///  refused moves (root, self, descendant cycle)
    bool reparent_object(natural_t id, natural_t new_parent_id);
    /// an object's place among its parent's children, which is the order they are saved
    ///  in and, for what is drawn in that order, which is over which. false when it did
    ///  not move: it was at that end already
    bool move_among_siblings(natural_t id, int32_t by);

    bool has_object(const std::string_view name) const;
    bool has_object(natural_t id) const;

    scene_object& get_object(const std::string_view name);
    const scene_object& get_object(const std::string_view name) const;

    scene_object& get_object(natural_t id);
    const scene_object& get_object(natural_t id) const;

    scene_object* find_object(const std::string_view name) const;
    scene_object* find_object(natural_t id) const;
    /// the object that has the id in the scene's file (scene_object::file_id); null for none
    scene_object* find_object_by_file_id(natural_t file_id) const;
    /// gives an object the file id a document has for it, when no other object of the scene
    ///  has it. false when one does: the object keeps the new id it was made with, as a
    ///  duplicate or a second instance of a prefab does
    bool keep_object_file_id(natural_t id, natural_t wanted);

    size_t get_object_count() const;

    camera* get_primary_camera();
    const camera* get_primary_camera() const;
    /// the object the scene is drawn from, 0 for none; and another made it: the tag is
    ///  taken off every other object and put on this one. false for an object the scene
    ///  has not, or one with no camera
    natural_t main_camera() const;
    bool set_main_camera(natural_t object_id);
    /// the cameras of active objects that draw into a texture (target_asset_id)
    ostd::vector<camera_component*> target_cameras();

    /// a message to the object's scripts: each of its behaviours that is running is asked
    ///  at once, and how many took it comes back. 0 for an object with none, and for one
    ///  the scene has not
    size_t send_message(natural_t object_id, const behavior_message& message);

    transform& get_transform(scene_object* object);
    const transform& get_transform(const scene_object* object) const;
    void set_transform(scene_object* object, const transform& t);

    glm::mat4 get_world_transform(scene_object* obj) const;
    glm::mat4 get_world_transform(natural_t id) const;

    glm::mat4 get_local_transform(scene_object* obj) const;
    glm::mat4 get_local_transform(natural_t id) const;

    glm::mat4 get_local_to_world_matrix(scene_object* obj) const;
    glm::mat4 get_local_to_world_matrix(natural_t id) const;

    transform& get_transform(natural_t id);
    const transform& get_transform(natural_t id) const;
    void set_transform(natural_t id, const transform& t);

    bounding_box get_bounding_box(scene_object* object) const;
    bounding_box get_bounding_box(natural_t id) const;

    bounding_box get_bounding_box(std::span<scene_object*> objects) const;
    bounding_box get_bounding_box(std::span<const natural_t> ids) const;

    bounding_box get_bounding_box() const;
    bounding_box get_bounding_box_from_camera_frustum(const camera& cam) const;

    render_data prepare_render_data(scope<asset_handler>& asset_handler) const;

    bool object_has_tag(natural_t id, const std::string_view tag) const;
    /// whether the tag can be put on the object, by the tag's rule (scene/object_tags.hpp):
    ///  the object has what the tag needs, and fewer objects have it than can
    tag_answer can_tag_object(natural_t id, const std::string_view tag) const;
    /// the same as a sentence for whoever asked. empty when it can
    std::string why_not_tag(natural_t id, const std::string_view tag) const;
    /// puts the tag on the object where its rule lets it. false, and why in the log,
    ///  where it does not; true for a tag the object has already
    bool add_object_tag(natural_t id, const std::string_view tag);
    /// puts the tag on the object with no rule asked: for a scene that is read as it was
    ///  saved, whose objects do not have their components yet
    void restore_object_tag(natural_t id, const std::string_view tag);
    void remove_object_tag(natural_t id, const std::string_view tag);
    /// for when what an object has is not what it had (a component was added or taken
    ///  off by a script or the editor): a tag on it that it no longer fits is taken off,
    ///  and a tag that is given by itself, which it fits and no object has, is given
    void settle_object_tags(natural_t id);
    /// how many objects have the tag
    size_t count_objects_with_tag(const std::string_view tag) const;
    /// every tag an object of the scene has, each once, in the order they are met
    ostd::vector<std::string> tags_in_use() const;

    inline lua_sandbox& get_sandbox() {
      OTHER_ASSERT(storage != nullptr, "Scene storage is null.");
      return *storage->sandbox;
    }

    template <typename T>
    void register_component(scene_object* object, T& comp) {
      OTHER_ASSERT(object != nullptr, "Cannot register component to a null scene object.");

      auto* comp_reg = get_component<object_component_registry>(object);
      OTHER_ASSERT(comp_reg != nullptr, "Component registry not found for object with ID {}", object->id);

      comp_reg->register_component(comp);
    }

    template <typename T>
    T& add_component(scene_object* object) {
      OTHER_ASSERT(object != nullptr, "Cannot add component to a null scene object.");
      PROFILE_SECTION("scene::add_component");
      entt::entity entity = entt::entity(object->registry_id);
      auto& comp = storage->registry.emplace<T>(entity);
      register_component<T>(object, comp);
      return comp;
    }

    template <typename T>
    T& add_component(natural_t id) {
      scene_tree::node* node = storage->tree.node_at(id);
      OTHER_ASSERT(node != nullptr, "Node with the given ID does not exist in the scene storage->tree.");
      return add_component<T>(node->object);
    }

    template <typename T, typename... Args>
      requires std::constructible_from<T, Args...>
    T& add_component(scene_object* object, Args&&... args) {
      OTHER_ASSERT(object != nullptr, "Cannot add component to a null scene object.");
      PROFILE_SECTION("scene::add_component");
      entt::entity entity = entt::entity(object->registry_id);
      auto& comp = storage->registry.emplace<T>(entity, std::forward<Args>(args)...);
      register_component<T>(object, comp);
      return comp;
    }

    template <typename T, typename... Args>
      requires std::constructible_from<T, Args...>
    T& add_component(natural_t id, Args&&... args) {
      scene_tree::node* node = storage->tree.node_at(id);
      OTHER_ASSERT(node != nullptr, "Node with the given ID does not exist in the scene storage->tree.");
      return add_component<T>(node->object, std::forward<Args>(args)...);
    }

    template <typename T>
    T* try_get_component(natural_t id) {
      scene_tree::node* node = storage->tree.node_at(id);
      OTHER_ASSERT(node != nullptr, "Node with the given ID does not exist in the scene storage->tree.");
      if (has_component<T>(node->object)) {
        return get_component<T>(node->object);
      } else {
        return nullptr;
      }
    }

    template <typename T>
    T* get_component(scene_object* object) {
      OTHER_ASSERT(object != nullptr, "Cannot get component from a null scene object.");
      entt::entity entity = entt::entity(object->registry_id);
      return storage->registry.try_get<T>(entity);
    }

    template <typename T>
    T* get_component(natural_t id) {
      scene_tree::node* node = storage->tree.node_at(id);
      OTHER_ASSERT(node != nullptr, "Node with the given ID does not exist in the scene storage->tree.");
      return get_component<T>(node->object);
    }

    template <typename T>
    const T* get_component(const scene_object* object) const {
      OTHER_ASSERT(object != nullptr, "Cannot get component from a null scene object.");
      entt::entity entity = entt::entity(object->registry_id);
      return storage->registry.try_get<T>(entity);
    }

    template <typename T>
    const T* get_component(natural_t id) const {
      const scene_tree::node* node = storage->tree.node_at(id);
      OTHER_ASSERT(node != nullptr, "Node with the given ID does not exist in the scene storage->tree.");
      return get_component<T>(node->object);
    }

    template <typename T>
    void remove_component(scene_object* object) {
      OTHER_ASSERT(object != nullptr, "Cannot remove component from a null scene object.");
      PROFILE_SECTION("scene::remove_component");
      entt::entity entity = entt::entity(object->registry_id);

      auto* comp_reg = get_component<object_component_registry>(object);
      OTHER_ASSERT(comp_reg != nullptr, "Component registry not found for object with ID {}", object->id);

      comp_reg->template remove_component<T>();
      comp_reg = nullptr;

      storage->registry.remove<T>(entity);
    }

    template <typename T>
    void remove_component(natural_t id) {
      scene_tree::node* node = storage->tree.node_at(id);
      OTHER_ASSERT(node != nullptr, "Node with the given ID does not exist in the scene storage->tree.");
      remove_component<T>(node->object);
    }

    template <typename T>
    bool has_component(scene_object* object) const {
      OTHER_ASSERT(object != nullptr, "Cannot check component on a null scene object.");
      return get_component<T>(object) != nullptr;
    }
    template <typename T>
    bool has_component(natural_t id) const {
      const scene_tree::node* node = storage->tree.node_at(id);
      OTHER_ASSERT(node != nullptr, "Node with the given ID does not exist in the scene storage->tree.");
      return has_component<T>(node->object);
    }

    template <typename... Ts, typename Fn>
    void each_component(Fn&& fn) {
      PROFILE_SECTION("scene::each_component");
      storage->registry.view<object_handle, Ts...>().each(std::forward<Fn>(fn));
    }

    inline size_t get_num_objects() const {
      return storage != nullptr ? storage->tree.num_objects : 0;
    }

    static std::string as_string(const scene& s);

    /// the scene's game UI: walked once a frame by whoever draws it
    gui::scene_canvases& canvases() { return get_storage().canvases; }
    /// an object's place in the tree, with its children in the order the scene keeps
    ///  them. for whoever walks a part of the tree every frame and can ask for no lists
    const scene_tree::node* node_of(const scene_object* object) const {
      return object != nullptr ? storage->tree.node_at(object->id) : nullptr;
    }

    /// the scene's net-identity registry + replication role
    scene_network_context& network() { return get_storage().network; }
    const scene_network_context& network() const { return storage->network; }

    std::string name = "Untitled Scene";
    natural_t id = 0;
    natural_t asset_id = 0;

    /// \todo clean this up, this is really fragile
    integer_t kNoStreamBinding = -1;
    integer_t update_stream_id = kNoStreamBinding;

    /// the scene document file backing this scene (.oscn / .oscnb), when file-backed
    opt<filepath> source_path = std::nullopt;
    /// behavior-hooks lua script resolved from the document's `script` entry
    opt<filepath> script_path = std::nullopt;
    /// the document's `script` source (scene-file-relative) for round-trip saves
    std::string script_source = "";
    bool script_loaded = false;

    bool activate_on_load = false;
    bool synchronized = true;
    bool debug_physics_rendering_enabled = false;

   private:
    friend class scene_tree;
    struct object_handle {
      natural_t id = 0;
      scene_object* object = nullptr;

      operator scene_object*() const;
      bool operator==(const object_handle& other) const;
    };
    struct synchronization_state {
    };

    scene_object* from_registry_id(entt::entity entity);

    void register_object(scene_object* object, const std::string& name, const glm::vec3& world_position);
    void register_object(scene_object* object, const std::string& name, const transform& transformation);
    void unregister_object(scene_object* object);

    void on_create_render_component(const entt::registry&, const entt::entity entity);
    void on_update_render_component(const entt::registry&, const entt::entity entity);
    void on_destroy_render_component(const entt::registry&, const entt::entity entity);

    void on_create_script_component(const entt::registry&, const entt::entity entity);
    // void on_update_script_component(const entt::registry&, const entt::entity entity);
    void on_destroy_script_component(const entt::registry&, const entt::entity entity);

    void on_create_physics_component(const entt::registry&, const entt::entity entity);
    // void on_update_physics_component(const entt::registry&, const entt::entity entity);
    void on_destroy_physics_component(const entt::registry&, const entt::entity entity);

    /// blend the buffered fixed-step poses by alpha and write them into entity transforms;
    ///  runs once per rendered frame after the fixed-step loop
    void sync_physics_transforms(float alpha);

    /// a character controller's body is kinematic and its capsule: put back where it is not
    void fit_character_bodies();
    /// each character controller goes one step: what was asked of it and its fall, through
    ///  what is in its way. its object is put where it ended, before the bodies are pushed
    void walk_characters(double step);

    /// re-seed every body pose from its entity (play start; edits happened while frozen)
    void seed_physics_poses();
    /// hand kinematic bodies their entity pose as this step's sweep target
    void push_kinematic_targets(double step);

    /// authored settings filtered through runtime replication role (replica
    ///  dynamics build kinematic); the revalidation dirty-check compares this
    physics_body::settings effective_body_settings(natural_t object_id, const physics_component& phys_comp) const;
    void rebuild_physics_body(entt::entity entity, physics_component& phys_comp);
    void apply_component_shape(entt::entity entity, physics_component& phys_comp);

    void dispatch_contact_events(const ostd::vector<contact_event>& events);
    /// tells the physics whose contacts anyone wants, before a step gathers them
    void hear_contacts();
    void find_stage_listeners();
    void dispatch_physics_event_to(natural_t object_id, behavior_callback callback, natural_t other_id,
                                   const glm::vec3& point, const glm::vec3& normal);

    /// name-resolved breakable welds: created on play, torn down on stop, checked per fixed tick
    void create_scene_joints();
    void destroy_scene_joints();
    void check_joint_breaks(double step);
    void dispatch_joint_break_to(natural_t object_id, float force);
    /// a begun tick is ended with nobody told: its scene is stopping
    void drop_begun_step();

    ostd::vector<contact_event> step_contacts = {};
    ostd::vector<physics_notice> physics_notices = {};
    bool keeps_physics_notices = false;
    ostd::vector<animation_end> ended_animations = {};
    ostd::vector<animation_state_change> changed_animation_states = {};
    /// the states entered by players a script began, told with the next update's
    ostd::vector<animation_state_change> early_animation_states = {};

    double fixed_accumulator = 0.0;
    uint64_t fixed_steps = 0;
    /// a tick whose second half is still owed, and its length
    bool step_begun = false;
    double begun_step = 0.0;
    /// the behaviours and the bodies as they were when the bodies were last told who hears
    uint64_t heard_behaviors_at = ~0ull;
    uint64_t heard_bodies_at = ~0ull;
    /// who each stage of the frame is told to: the script objects with a behaviour that
    ///  hears it. every object has a script component and few have such a behaviour, so
    ///  they are found once a frame, in update before any is told, and a stage goes to them
    struct stage_listeners {
      ostd::vector<integer_t> fixed_update = {};
      ostd::vector<integer_t> update = {};
      ostd::vector<integer_t> late_update = {};
      /// with the scene object's id: one switched off draws nothing
      struct shown {
        integer_t script_object_id = -1;
        natural_t object_id = 0;
      };
      ostd::vector<shown> render = {};
      /// from update until the frame's render: a stage asked for on its own finds them itself
      bool found = false;
    };
    stage_listeners listeners = {};
    /// the top object's matrix when the bodies were last shown: while it is the same, an
    ///  object right under it is where it was put
    glm::mat4 shown_top = glm::mat4(0.f);
    /// get_world_transform for a loop split over the workers: it only reads, and is any
    ///  thread's while no object's place is written
    glm::mat4 world_transform_of(natural_t id) const;

    bool playing = false;

    double scale = 1.0;
    bool held = false;
    double told = 0.0;
    double clock = 0.0;
    /// as a scene that begins to play, and one that is stopped, has it
    void reset_time();

    void mark_changed();
    uint64_t change_revision = 0;

    /// works out, for an object and what is under it, whether each is on and shown given
    ///  what is above it, and does what that means for each that went on or off
    void settle_branch(natural_t id);
    void apply_active(scene_object& object);

    /// the object that had the main camera's tag when it was last looked for. it is asked
    ///  for every frame, and looked for among every object only when this one no longer
    ///  has the tag
    mutable natural_t main_camera_object = 0;
    scene_object* find_main_camera_object() const;
    scope<scene_storage> storage = nullptr;

    opt<serialization::scene_document> pending_document = std::nullopt;
    /// state captured by play() and restored by reset() when the scene stops
    ostd::vector<uint8_t> play_snapshot = {};
    /// generation of each object slot when play_snapshot was captured; a slot reused during
    ///  play holds a newer generation, so its object is not the one the snapshot recorded
    ostd::unordered_map<natural_t, uint32_t> play_object_generations = {};

    /// stop is a disable, not a remove: managed script instances survive the rebuild. each is held
    ///  under the runtime id its object had at capture (the id the snapshot stores) and handed
    ///  back to the object rebuilt from that record, so same-named objects never trade instances
    bool preserving_script_objects = false;
    ostd::unordered_map<natural_t, integer_t> preserved_script_objects = {};
    /// script objects of objects created during play; swept after the rebuild as real removals
    ostd::vector<integer_t> orphaned_script_objects = {};
    natural_t pending_object_source_id = 0;

    /// which object has which file id, and one more than the highest that is in use
    ostd::unordered_map<natural_t, natural_t> objects_by_file_id = {};
    natural_t next_file_id = 1;
  };

}  // namespace other

#endif  // OTHER_SCENE_SCENE_SCENE_HPP