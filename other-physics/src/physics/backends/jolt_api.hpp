/**
 * \file physics/backends/jolt_api.hpp
 **/
#ifndef OTHER_PHYSICS_PHYSICS_BACKENDS_JOLT_API_HPP
#define OTHER_PHYSICS_PHYSICS_BACKENDS_JOLT_API_HPP

#include "physics/physics_api.hpp"

namespace JPH {
  class TempAllocator;
  class JobSystemThreadPool;
}  // namespace JPH

namespace other {

  class BPLayerInterfaceImpl;
  class ObjectVsBroadPhaseLayerFilterImpl;
  class ObjectLayerPairFilterImpl;
  class jolt_layer_table;

  /// per-world backend state (system + listener + this world's body map); defined in the .cpp
  struct jolt_world;
  /// jolt's own profiler and what is read out of it; defined in the .cpp
  struct jolt_profile;

  class jolt_api : public physics_api {
   public:
    jolt_api() = default;
    virtual ~jolt_api() = default;

    physics_render_debug_data get_debug_render_data(natural_t id, const physics_world* world) const override;

    void initialize_world(natural_t id, physics_world* world, const physics_world_config& config) override;
    void shutdown_world(physics_world* world) override;

    void on_scene_start(natural_t world_id, physics_world* world) override;
    // void on_scene_stop(natural_t world_id, physics_world* world) override;

    void register_physics_body(natural_t world_id, physics_world* world, physics_body* body) override;
    void unregister_physics_body(natural_t world_id, physics_world* world, physics_body* body) override;
    void set_body_in_world(natural_t world_id, physics_world* world, physics_body* body, bool in_world) override;

    void teleport_body(natural_t world_id, physics_world* world, physics_body* body, const glm::mat4& world_transform,
                       const teleport_options& how) override;
    bool apply_body_settings(natural_t world_id, physics_world* world, physics_body* body) override;
    void set_gravity(natural_t world_id, physics_world* world, const glm::vec3& gravity) override;
    glm::vec3 get_gravity(natural_t world_id, const physics_world* world) const override;
    size_t awake_body_count(natural_t world_id, const physics_world* world) const override;
    void set_body_heard(natural_t world_id, physics_world* world, physics_body* body, bool heard) override;
    void hear_every_contact(natural_t world_id, physics_world* world, bool every) override;
    void move_kinematic(natural_t world_id, physics_world* world, physics_body* body, const glm::mat4& world_transform, double step) override;

    bool set_body_shape(natural_t world_id, physics_world* world, physics_body* body,
                        const physics_shape_desc& desc, const glm::vec3& world_scale,
                        const shape_geometry* geometry) override;

    void step_simulation(natural_t world_id, physics_world* world, double delta_time) override;
    void update_active_transforms(natural_t world_id, physics_world* world, double delta_time) override;
    glm::mat4 body_pose(natural_t world_id, const physics_world* world, const physics_body* body) const override;

    void drain_contacts(natural_t world_id, physics_world* world, ostd::vector<contact_event>& out) override;

    raycast_hit cast_ray(natural_t world_id, physics_world* world, const glm::vec3& origin,
                         const glm::vec3& direction, float max_distance, const query_filter& filter) override;
    void cast_ray_all(natural_t world_id, physics_world* world, const glm::vec3& origin, const glm::vec3& direction,
                      float max_distance, const query_filter& filter, ostd::vector<raycast_hit>& out) override;
    raycast_hit cast_shape(natural_t world_id, physics_world* world, const query_shape& shape, const glm::vec3& origin,
                           const glm::vec3& direction, float max_distance, const query_filter& filter) override;
    void cast_shape_all(natural_t world_id, physics_world* world, const query_shape& shape, const glm::vec3& origin,
                        const glm::vec3& direction, float max_distance, const query_filter& filter,
                        ostd::vector<raycast_hit>& out) override;
    void overlap_shape(natural_t world_id, physics_world* world, const query_shape& shape, const glm::vec3& at,
                       const query_filter& filter, ostd::vector<integer_t>& out) override;

    character_walk walk_character(natural_t world_id, physics_world* world, physics_body* body, const character_shape& shape,
                                  const glm::vec3& from, const glm::vec3& velocity, double step) override;

    integer_t create_fixed_joint(natural_t world_id, physics_world* world, physics_body* body_a, physics_body* body_b) override;
    void destroy_joint(natural_t world_id, physics_world* world, integer_t joint_id) override;
    float joint_reaction_force(natural_t world_id, physics_world* world, integer_t joint_id, double step) override;

    void set_linear_velocity(natural_t world_id, physics_world* world, physics_body* body, const glm::vec3& velocity) override;
    glm::vec3 get_linear_velocity(natural_t world_id, physics_world* world, physics_body* body) override;
    void set_angular_velocity(natural_t world_id, physics_world* world, physics_body* body, const glm::vec3& velocity) override;
    glm::vec3 get_angular_velocity(natural_t world_id, physics_world* world, physics_body* body) override;
    void add_force(natural_t world_id, physics_world* world, physics_body* body, const glm::vec3& force) override;
    void add_impulse(natural_t world_id, physics_world* world, physics_body* body, const glm::vec3& impulse) override;
    void add_torque(natural_t world_id, physics_world* world, physics_body* body, const glm::vec3& torque) override;

    /// jolt's chart, profile_chart_jolt.html, of the step after this
    bool write_profile_chart() override;

   private:
    JPH::TempAllocator* temp_allocator = nullptr;
    JPH::JobSystemThreadPool* job_system = nullptr;
    /// there only when physics.jolt-profiler is set
    jolt_profile* profile = nullptr;

    /// what each of jolt's layer numbers stands for; the three filters below read it
    jolt_layer_table* layer_table = nullptr;
    BPLayerInterfaceImpl* bp_layer_interface = nullptr;
    ObjectVsBroadPhaseLayerFilterImpl* object_vs_broadphase_layer_filter = nullptr;
    ObjectLayerPairFilterImpl* object_layer_pair_filter = nullptr;

    /// raw-owned: jolt_world is cpp-local (JPH kept out of headers) and map values must be complete
    ostd::map<natural_t, jolt_world*> jolt_worlds;

    /// main-thread scratch for per-step contact drains
    ostd::vector<contact_event> scratch_events;

    jolt_world& world_state(natural_t world_id);
    const jolt_world& world_state(natural_t world_id) const;

    void on_initialize(const config_table& configuration) override;
    void on_shutdown() override;
  };

}  // namespace other

#endif  // OTHER_PHYSICS_PHYSICS_BACKENDS_JOLT_API_HPP
