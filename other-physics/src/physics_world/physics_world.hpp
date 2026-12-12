/**
 * \file physics_world/physics_world.hpp
 **/
#ifndef OTHER_PHYSICS_PHYSICS_WORLD_PHYSICS_WORLD_HPP
#define OTHER_PHYSICS_PHYSICS_WORLD_PHYSICS_WORLD_HPP

#include <string>

#include "core/defines.hpp"
#include "core/memory_pool.hpp"
#include "core/scope.hpp"

#include "physics/physics_api.hpp"
#include "physics_world/physics_body.hpp"

#include "physics_shape.hpp"

namespace other {

  class physics_world {
   private:
    struct live_body {
      size_t id = 0;
      physics_body* object = nullptr;
      physics_shape* shape = nullptr;
    };

   public:
    physics_world(scope<memory_pool<physics_body>>& physics_bodies, scope<memory_pool<physics_shape>>& physics_shapes);
    ~physics_world() = default;

    physics_api::physics_render_debug_data get_debug_render_data() const;

    void initialize(natural_t id, const physics_world_config& config);
    void shutdown();

    void start_simulation();
    void stop_simulation();

    void step_simulation(double delta_time);
    /// a step in its two halves: the backend's step, and its poses taken. between the two
    ///  the bodies' poses are still those of the step before
    /// beside: the step runs on the thread that steps and this comes back at once.
    ///  whatever then reaches the backend waits for it, and end_step is the first to
    void begin_step(double delta_time, bool beside = false);
    void end_step();
    bool step_is_begun() const { return step_begun; }

    /// hard-set a body's pose. as the options stand: zero velocities, and not woken
    void teleport_body(physics_body* body, const glm::mat4& world_transform, const teleport_options& how = {});
    /// sweep a kinematic body toward the target pose over one fixed step
    void move_kinematic(physics_body* body, const glm::mat4& world_transform, double step);
    /// a_step_later: between the two steps before the one that is begun, which a frame
    ///  can be shown from without waiting for it
    void interpolate_active_transforms(double alpha, bool a_step_later = false);

    /// the backend, each step, for a body that is awake: where it is now
    void take_pose(physics_body* body, const glm::mat4& pose);
    /// take_pose in its two halves, for a backend that poses its bodies over the workers:
    ///  the first writes the body alone, the second the world's list and is one thread's
    void pose_body(physics_body* body, const glm::mat4& pose);
    void keep_moving(physics_body* body);
    /// the bodies whose pose changed in the last steps. one that stopped stays until a
    ///  frame has shown it where it stopped, and release_rested is that frame's last word
    const ostd::vector<physics_body*>& moving_bodies() const { return moving; }
    void release_rested();

    physics_body* create_physics_body(const physics_body::settings& settings, const glm::mat4& world_transform);
    void destroy_physics_body(physics_body* body);
    /// a body out of the world meets nothing and does not move, and is not asked to: a
    ///  force, a speed or a sweep given to it meanwhile is dropped
    void set_body_in_world(physics_body* body, bool in_world);

    /// new settings for a live body, which keeps its speed: everything but its type and its
    ///  shape, which are whoever asks to see to (the body is made again for the first)
    void apply_settings(physics_body* body, const physics_body::settings& settings);
    /// the project's layers changed: every body's are worked out again
    void refresh_layers();

    void set_gravity(const glm::vec3& gravity);
    glm::vec3 get_gravity() const;
    size_t awake_body_count() const;
    /// the bodies there are, in a world or taken out of one
    size_t body_count() const { return physics_bodies->object_count(); }

    /// rebuilds the body's collider from its authored desc; geometry required for hull/mesh,
    ///  fit_bounds for fit_render_bounds. a build that can't proceed leaves `applied` untouched for retry
    physics_shape* apply_shape(physics_body* body, const physics_shape_desc& desc,
                               const glm::vec3& world_scale, const shape_geometry* geometry = nullptr,
                               const bounding_box* fit_bounds = nullptr);
    void destroy_physics_shape(physics_shape* shape);

    /// direct pool-index lookup; nullptr for freed/out-of-range ids
    physics_body* body_by_id(integer_t id) {
      if (id < 0 || static_cast<size_t>(id) >= kMaxPhysicsBodies) {
        return nullptr;
      }
      return live_objects[static_cast<size_t>(id)].object;
    }

    /// pull the last step's contact transitions; sensor end events are re-flagged here
    void drain_contacts(ostd::vector<contact_event>& out);
    /// whose contacts those are: the ones with a heard body, or all of them while every
    ///  one is heard. one that begins to be heard while it touches is told of the parting
    ///  and not of the meeting it was not there for
    void hear_contacts_of(physics_body* body, bool heard);
    void hear_every_contact(bool every);
    /// how many bodies it has made since it was: a new one is heard by nobody yet
    uint64_t bodies_made_count() const { return bodies_made; }

    /// the queries (physics_api has what each gives). a line of no length or direction
    ///  meets nothing
    raycast_hit cast_ray(const glm::vec3& origin, const glm::vec3& direction, float max_distance, const query_filter& filter = {});
    void cast_ray_all(const glm::vec3& origin, const glm::vec3& direction, float max_distance, const query_filter& filter,
                      ostd::vector<raycast_hit>& out);
    raycast_hit cast_shape(const query_shape& shape, const glm::vec3& origin, const glm::vec3& direction, float max_distance,
                           const query_filter& filter = {});
    void cast_shape_all(const query_shape& shape, const glm::vec3& origin, const glm::vec3& direction, float max_distance,
                        const query_filter& filter, ostd::vector<raycast_hit>& out);
    /// the objects whose bodies a shape at a place is in
    void overlap_shape(const query_shape& shape, const glm::vec3& at, const query_filter& filter, ostd::vector<natural_t>& out);

    /// walks a kinematic body's capsule for one step (physics_api::walk_character)
    character_walk walk_character(physics_body* body, const character_shape& shape, const glm::vec3& from, const glm::vec3& velocity, double step);

    integer_t create_fixed_joint(physics_body* body_a, physics_body* body_b);
    void destroy_joint(integer_t joint_id);
    float joint_reaction_force(integer_t joint_id, double step);

    void set_linear_velocity(physics_body* body, const glm::vec3& velocity);
    glm::vec3 get_linear_velocity(physics_body* body);
    void set_angular_velocity(physics_body* body, const glm::vec3& velocity);
    glm::vec3 get_angular_velocity(physics_body* body);
    void add_force(physics_body* body, const glm::vec3& force);
    void add_impulse(physics_body* body, const glm::vec3& impulse);
    void add_torque(physics_body* body, const glm::vec3& torque);

    template <typename Fn>
      requires std::is_invocable_r_v<bool, Fn, physics_body*>
    physics_body* find_if(Fn&& predicate) {
      for (auto& live_obj : live_objects) {
        if (live_obj.object != nullptr && predicate(live_obj.object)) {
          return live_obj.object;
        }
      }
      return nullptr;
    }

    std::string name = "Physics-World";
    natural_t world_id = 0;
    bool every_contact_heard = false;
    uint64_t bodies_made = 0;
    uint64_t steps = 0;
    bool step_begun = false;
    double begun_step = 0.0;
    /// how many were awake when a step was begun beside the frame: the answer while it runs
    size_t awake_at_begin = 0;
    ostd::vector<physics_body*> moving;

    void forget_moving(physics_body* body);

   private:
    scope<class physics_api>& physics_api();
    const scope<class physics_api>& physics_api() const;

    scope<memory_pool<physics_body>>& physics_bodies;
    scope<memory_pool<physics_shape>>& physics_shapes;

    constexpr static inline size_t kMaxPhysicsBodies = memory_pool<physics_body>::kMaxObjects;
    std::array<live_body, kMaxPhysicsBodies> live_objects = {};

    glm::mat4 interpolate_transform(const glm::mat4& previous, const glm::mat4& current, double alpha) const;

    /// a body's layers from its settings and the project's table
    void resolve_layers(physics_body* body) const;
    void give_settings(physics_body* body);
    void name_owners(std::span<raycast_hit> hits);
  };

}  // namespace other

#endif  // OTHER_PHYSICS_PHYSICS_WORLD_PHYSICS_WORLD_HPP