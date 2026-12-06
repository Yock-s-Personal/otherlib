/**
 * \file physics/physics_api.hpp
 **/
#ifndef OTHER_PHYSICS_PHYSICS_PHYSICS_API_HPP
#define OTHER_PHYSICS_PHYSICS_PHYSICS_API_HPP

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "core/config_table.hpp"

namespace other {

  struct physics_body;
  struct physics_shape;
  struct physics_shape_desc;
  class physics_world;

  /// borrowed geometry spans for hull/mesh shape builds; extracted scene-side from the
  ///   entity's render model - physics never learns about models
  struct shape_geometry {
    std::span<const glm::vec3> positions;
    std::span<const uint32_t> indices;  /// triangle list; may be empty for hull-from-points
  };

  /// one contact transition, queued by the backend's listener (worker threads) and drained
  ///   on the main thread after each step. kEnd carries no point/normal (none exists)
  struct contact_event {
    enum kind : uint32_t {
      kBegin = 0,
      kEnd,
      kTriggerBegin,
      kTriggerEnd,
    };
    kind type = kBegin;
    integer_t body_a = -1;  /// physics_body ids; kEnd events leave the backend carrying backend
    integer_t body_b = -1;  ///   ids and the backend's drain resolves them before returning
    glm::vec3 point = {};   /// first manifold point, world space (begin events only)
    glm::vec3 normal = {};  /// a -> b contact normal (begin events only)
  };

  struct raycast_hit {
    bool hit = false;
    integer_t body_id = -1;
    natural_t owner_object_id = 0;
    glm::vec3 point = {};
    glm::vec3 normal = {};
    float distance = 0.f;
  };

  /// what a query looks at: the layers it asks for, and whether a trigger is a thing to
  ///  find. as it stands it is everything that is a surface
  struct query_filter {
    uint32_t layers = ~0u;
    bool triggers = false;
  };

  /// what is swept along a line, or asked what it is in
  struct query_shape {
    enum kind : uint32_t {
      POINT = 0,
      SPHERE,
      BOX,
      CAPSULE,
    };
    kind shape_kind = SPHERE;
    /// a box's
    glm::vec3 half_extents = glm::vec3(0.5f);
    /// a sphere's and a capsule's
    float radius = 0.5f;
    /// of a capsule's straight part, which lies along its own y
    float half_height = 0.5f;
    /// how a box or a capsule is turned
    glm::quat rotation = glm::quat(1.f, 0.f, 0.f, 0.f);
  };

  /// how a body is put somewhere. as it stands it is put there asleep or awake as it
  ///  was, and stopped
  struct teleport_options {
    bool wake = false;
    bool keep_velocity = false;
  };

  /// what walks, for a backend: an upright capsule that is a body's own, and what it can
  ///  climb. the capsule is the body's; the body is not what is walked, and goes after
  struct character_shape {
    float radius = 0.3f;
    /// of the straight part, as a capsule's is
    float half_height = 0.6f;
    /// the highest thing it goes up as a step
    float max_step = 0.3f;
    /// the steepest ground it stands and walks on, in radians from level
    float max_slope = 0.7853982f;
    /// how far from what it meets it stays
    float skin = 0.02f;

    bool operator==(const character_shape&) const = default;
  };

  /// where a walk of one step ended
  struct character_walk {
    glm::vec3 position = {};
    /// how fast it went, once what was in the way was taken off what it was asked
    glm::vec3 velocity = {};
    bool grounded = false;
    /// the body it stands on; -1 for none
    integer_t ground_body = -1;
    glm::vec3 ground_normal = { 0.f, 1.f, 0.f };
    /// how fast what it stands on moves under it
    glm::vec3 ground_velocity = {};
  };

  /// backend-agnostic per-world creation settings, sourced from [physics] config
  /// backends consume what applies to them and ignore the rest
  struct physics_world_config {
    glm::vec3 gravity = { 0.f, -9.81f, 0.f };
    uint32_t max_bodies = 65536;
    /// room for a pile of as many bodies as a world holds (kDefaultPoolObjects): a body
    ///  deep in one is near eight others and touches four. a step that runs out solves
    ///  no more contacts, and what they held apart goes through each other
    uint32_t max_body_pairs = 131072;
    uint32_t max_contact_constraints = 65536;
  };

  class physics_api {
   public:
    struct line {
      glm::vec3 start;
      glm::vec3 end;
    };
    struct triangle {
      glm::vec3 v0;
      glm::vec3 v1;
      glm::vec3 v2;
    };
    struct physics_render_debug_data {
      ostd::vector<line> debug_lines;
      ostd::vector<glm::vec4> debug_line_colors;
      ostd::vector<triangle> debug_triangles;
      ostd::vector<glm::vec4> debug_triangle_colors;
    };

    physics_api() = default;
    virtual ~physics_api() = default;

    void initialize(const config_table& configuration);
    void shutdown();

    /// the backend's own profiler writes its chart into the working folder after the next
    ///  step. false when the backend has none or it is off
    virtual bool write_profile_chart() { return false; }

    virtual physics_render_debug_data get_debug_render_data(natural_t id, const physics_world* world) const = 0;

    virtual void initialize_world(natural_t id, physics_world* world, const physics_world_config& config) = 0;
    virtual void shutdown_world(physics_world* world) = 0;

    virtual void on_scene_start(natural_t world_id, physics_world* world) {}
    virtual void on_scene_stop(natural_t world_id, physics_world* world) {}

    virtual void register_physics_body(natural_t world_id, physics_world* world, physics_body* body) = 0;
    virtual void unregister_physics_body(natural_t world_id, physics_world* world, physics_body* body) = 0;

    /// out of the world a body is still there and meets nothing, is met by nothing and
    ///  does not move; what rested on it is woken. put back, it is where it was left
    virtual void set_body_in_world(natural_t world_id, physics_world* world, physics_body* body, bool in_world) = 0;

    /// hard-set a body's pose. as the options stand its velocities are zeroed and it is
    ///  not woken (edit-mode moves, play-time reseeding, restores)
    virtual void teleport_body(natural_t world_id, physics_world* world, physics_body* body, const glm::mat4& world_transform,
                               const teleport_options& how) = 0;

    /// what a live body takes without being made again, from its applied settings: friction,
    ///  restitution, the dampings, the gravity factor, mass, trigger, continuous detection
    ///  and its layers. its speed is as it was, and it is woken. false: the backend takes
    ///  some of it only when the shape is set, so the shape is to be set again
    virtual bool apply_body_settings(natural_t world_id, physics_world* world, physics_body* body) = 0;

    /// what is asleep is woken: it may have somewhere to fall now
    virtual void set_gravity(natural_t world_id, physics_world* world, const glm::vec3& gravity) = 0;
    virtual glm::vec3 get_gravity(natural_t world_id, const physics_world* world) const = 0;

    /// the bodies the next step will move: what is asleep costs a step next to nothing
    virtual size_t awake_body_count(natural_t world_id, const physics_world* world) const = 0;

    /// a contact is gathered when one of its bodies is heard, or while every one is: a
    ///  pile of thousands that nobody listens to queues nothing. between steps only
    virtual void set_body_heard(natural_t world_id, physics_world* world, physics_body* body, bool heard) = 0;
    virtual void hear_every_contact(natural_t world_id, physics_world* world, bool every) = 0;

    /// sweep a kinematic body toward the target pose over one fixed step, with contact response
    virtual void move_kinematic(natural_t world_id, physics_world* world, physics_body* body, const glm::mat4& world_transform, double step) = 0;

    /// builds the described shape (world scale baked in) and attaches it to the body; geometry
    ///   required for hull/mesh. false = build failed, body keeps its previous shape (never asserts)
    virtual bool set_body_shape(natural_t world_id, physics_world* world, physics_body* body,
                                const physics_shape_desc& desc, const glm::vec3& world_scale,
                                const shape_geometry* geometry) = 0;

    virtual void step_simulation(natural_t world_id, physics_world* world, double delta_time) = 0;
    /// gives the world the pose of every body that is awake (physics_world::take_pose).
    ///  one asleep or static is where it was, and is not gone through
    virtual void update_active_transforms(natural_t world_id, physics_world* world, double delta_time) = 0;
    /// where a body is now, awake or not
    virtual glm::mat4 body_pose(natural_t world_id, const physics_world* world, const physics_body* body) const = 0;

    /// pull the contact transitions recorded during the last step; engine body ids on return
    virtual void drain_contacts(natural_t world_id, physics_world* world, ostd::vector<contact_event>& out) = 0;

    /// closest-hit ray query; a sensor is hit only when the filter asks for triggers
    virtual raycast_hit cast_ray(natural_t world_id, physics_world* world, const glm::vec3& origin,
                                 const glm::vec3& direction, float max_distance, const query_filter& filter) = 0;
    /// every body the ray goes through, once each, nearest first
    virtual void cast_ray_all(natural_t world_id, physics_world* world, const glm::vec3& origin, const glm::vec3& direction,
                              float max_distance, const query_filter& filter, ostd::vector<raycast_hit>& out) = 0;

    /// a shape moved along a line from a place: the first thing it meets. the point is on
    ///  what was met, the normal points back at the shape, and the distance is how far the
    ///  shape's middle went. what it is in where it starts is met at no distance
    virtual raycast_hit cast_shape(natural_t world_id, physics_world* world, const query_shape& shape, const glm::vec3& origin,
                                   const glm::vec3& direction, float max_distance, const query_filter& filter) = 0;
    /// everything it meets on the way, once each, nearest first
    virtual void cast_shape_all(natural_t world_id, physics_world* world, const query_shape& shape, const glm::vec3& origin,
                                const glm::vec3& direction, float max_distance, const query_filter& filter,
                                ostd::vector<raycast_hit>& out) = 0;

    /// the bodies a shape at a place is in, once each, lowest id first
    virtual void overlap_shape(natural_t world_id, physics_world* world, const query_shape& shape, const glm::vec3& at,
                               const query_filter& filter, ostd::vector<integer_t>& out) = 0;

    /// walks a kinematic body's capsule from a place at a speed for one step: it stops at
    ///  what is in its way and slides along it, goes up a step and a slope it can, keeps to
    ///  a floor going down, and is not stopped by its own body or by a sensor. the body is
    ///  not moved: whoever asked puts it where the walk ended
    virtual character_walk walk_character(natural_t world_id, physics_world* world, physics_body* body, const character_shape& shape,
                                          const glm::vec3& from, const glm::vec3& velocity, double step) = 0;

    /// weld two bodies rigidly; returns a backend joint id, -1 on failure
    virtual integer_t create_fixed_joint(natural_t world_id, physics_world* world, physics_body* body_a, physics_body* body_b) = 0;
    virtual void destroy_joint(natural_t world_id, physics_world* world, integer_t joint_id) = 0;
    /// force the weld sustained through the last step, newtons
    virtual float joint_reaction_force(natural_t world_id, physics_world* world, integer_t joint_id, double step) = 0;

    virtual void set_linear_velocity(natural_t world_id, physics_world* world, physics_body* body, const glm::vec3& velocity) = 0;
    virtual glm::vec3 get_linear_velocity(natural_t world_id, physics_world* world, physics_body* body) = 0;
    virtual void set_angular_velocity(natural_t world_id, physics_world* world, physics_body* body, const glm::vec3& velocity) = 0;
    virtual glm::vec3 get_angular_velocity(natural_t world_id, physics_world* world, physics_body* body) = 0;
    virtual void add_force(natural_t world_id, physics_world* world, physics_body* body, const glm::vec3& force) = 0;
    virtual void add_impulse(natural_t world_id, physics_world* world, physics_body* body, const glm::vec3& impulse) = 0;
    virtual void add_torque(natural_t world_id, physics_world* world, physics_body* body, const glm::vec3& torque) = 0;

   protected:
    virtual void on_initialize(const config_table& configuration) = 0;
    virtual void on_shutdown() = 0;
  };

}  // namespace other

#endif  // OTHER_PHYSICS_PHYSICS_PHYSICS_API_HPP
