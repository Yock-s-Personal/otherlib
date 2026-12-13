/**
 * \file physics_world/physics_world.cpp
 **/
#include "physics_world/physics_world.hpp"

#define GLM_ENABLE_EXPERIMENTAL
#include <glm/glm.hpp>
#include <glm/gtx/quaternion.hpp>

#include "core/engine_stats.hpp"
#include "core/job_system.hpp"
#include "math/matrix.hpp"

#include "physics/physics_environment.hpp"
#include "physics_world/physics_body.hpp"
#include "physics_world/physics_shape.hpp"

namespace other {

  physics_world::physics_world(scope<memory_pool<physics_body>>& physics_bodies, scope<memory_pool<physics_shape>>& physics_shapes)
      : physics_bodies(physics_bodies), physics_shapes(physics_shapes) {
    OTHER_ASSERT(physics_bodies != nullptr, "Physics bodies memory pool is null.");
    OTHER_ASSERT(physics_shapes != nullptr, "Physics shapes memory pool is null.");
  }

  physics_api::physics_render_debug_data physics_world::get_debug_render_data() const {
    PROFILE_SECTION("physics_world::get_debug_render_data");
    return physics_api()->get_debug_render_data(world_id, this);
  }

  void physics_world::initialize(natural_t id, const physics_world_config& config) {
    auto* phys_env = subsystem<physics_environment>::get();
    OTHER_ASSERT(phys_env != nullptr, "Physics environment is not initialized.");

    world_id = id;
    physics_api()->initialize_world(id, this, config);
  }

  void physics_world::shutdown() {
    auto* phys_env = subsystem<physics_environment>::get();
    OTHER_ASSERT(phys_env != nullptr, "Physics environment is not initialized.");

    physics_api()->shutdown_world(this);
  }

  void physics_world::start_simulation() {
    physics_api()->on_scene_start(world_id, this);
  }

  void physics_world::stop_simulation() {
    physics_api()->on_scene_stop(world_id, this);
  }

  void physics_world::step_simulation(double delta_time) {
    PROFILE_SECTION("physics_world::step_simulation");
    begin_step(delta_time);
    end_step();
  }

  void physics_world::begin_step(double delta_time, bool beside) {
    PROFILE_SECTION("physics_world::begin_step");

    auto* phys_env = subsystem<physics_environment>::get();
    OTHER_ASSERT(phys_env != nullptr, "Physics environment is not initialized.");
    OTHER_ASSERT(!step_begun, "Physics world '{}' began a step before the last one was ended.", name);

    ++steps;
    step_begun = true;
    begun_step = delta_time;
    if (beside) {
      awake_at_begin = physics_api()->awake_body_count(world_id, this);
      phys_env->step_beside(world_id, this, delta_time);
      return;
    }
    OTHER_STAT_TIME("physics.step");
    physics_api()->step_simulation(world_id, this, delta_time);
  }

  void physics_world::end_step() {
    if (!step_begun) {
      return;
    }
    PROFILE_SECTION("physics_world::end_step");
    step_begun = false;

    /// pull the post-step poses into the buffer of poses, exactly once per step;
    ///  interpolation between the buffered poses is a pure read and can run per frame
    physics_api()->update_active_transforms(world_id, this, begun_step);

    /// one that was moving and is awake no more has stopped. the step it fell asleep in
    ///  moved it, so its pose is taken once more. it is at rest when every pose a frame
    ///  may be shown between is the one it stopped at
    for (physics_body* body : moving) {
      if (body->posed_at == steps) {
        continue;
      }
      body->older_transform = body->previous_transform;
      body->previous_transform = body->current_transform;
      if (body->in_world) {
        body->current_transform = physics_api()->body_pose(world_id, this, body);
      }
      body->at_rest = body->older_transform == body->previous_transform && body->previous_transform == body->current_transform;
    }
  }

  void physics_world::take_pose(physics_body* body, const glm::mat4& pose) {
    pose_body(body, pose);
    keep_moving(body);
  }

  void physics_world::pose_body(physics_body* body, const glm::mat4& pose) {
    OTHER_ASSERT(body != nullptr, "A pose was given for a body that is not there.");
    body->older_transform = body->previous_transform;
    body->previous_transform = body->current_transform;
    body->current_transform = pose;
    body->posed_at = steps;
    body->at_rest = false;
  }

  void physics_world::keep_moving(physics_body* body) {
    if (body->moving_at < 0) {
      body->moving_at = static_cast<integer_t>(moving.size());
      moving.push_back(body);
    }
  }

  void physics_world::forget_moving(physics_body* body) {
    if (body->moving_at < 0) {
      return;
    }
    /// the last one takes its place
    const size_t at = static_cast<size_t>(body->moving_at);
    moving[at] = moving.back();
    moving[at]->moving_at = static_cast<integer_t>(at);
    moving.pop_back();
    body->moving_at = -1;
    body->at_rest = false;
  }

  void physics_world::release_rested() {
    for (size_t i = 0; i < moving.size();) {
      if (moving[i]->at_rest) {
        forget_moving(moving[i]);  /// and the one put in its place is looked at next
      } else {
        ++i;
      }
    }
  }

  void physics_world::drain_contacts(ostd::vector<contact_event>& out) {
    PROFILE_SECTION("physics_world::drain_contacts");
    physics_api()->drain_contacts(world_id, this, out);
    for (contact_event& ev : out) {
      if (ev.type != contact_event::kEnd) {
        continue;
      }
      /// the backend cannot distinguish sensor separations; re-flag from the engine bodies
      physics_body* a = body_by_id(ev.body_a);
      physics_body* b = body_by_id(ev.body_b);
      if ((a != nullptr && a->applied_settings.is_trigger) || (b != nullptr && b->applied_settings.is_trigger)) {
        ev.type = contact_event::kTriggerEnd;
      }
    }
  }

  namespace {

    /// a query along a line needs one: a length, and a direction to go in
    bool is_a_line(const glm::vec3& direction, const float max_distance) {
      return max_distance > 0.f && glm::dot(direction, direction) > 0.f;
    }

  }  // namespace

  void physics_world::name_owners(std::span<raycast_hit> hits) {
    for (raycast_hit& hit : hits) {
      const physics_body* body = hit.hit ? body_by_id(hit.body_id) : nullptr;
      hit.owner_object_id = body != nullptr ? body->owner_object_id : 0;
    }
  }

  raycast_hit physics_world::cast_ray(const glm::vec3& origin, const glm::vec3& direction, float max_distance, const query_filter& filter) {
    PROFILE_SECTION("physics_world::cast_ray");
    if (!is_a_line(direction, max_distance)) {
      return {};
    }
    raycast_hit hit = physics_api()->cast_ray(world_id, this, origin, direction, max_distance, filter);
    name_owners({ &hit, 1 });
    return hit;
  }

  void physics_world::cast_ray_all(const glm::vec3& origin, const glm::vec3& direction, float max_distance, const query_filter& filter,
                                   ostd::vector<raycast_hit>& out) {
    PROFILE_SECTION("physics_world::cast_ray_all");
    out.clear();
    if (!is_a_line(direction, max_distance)) {
      return;
    }
    physics_api()->cast_ray_all(world_id, this, origin, direction, max_distance, filter, out);
    name_owners(out);
  }

  raycast_hit physics_world::cast_shape(const query_shape& shape, const glm::vec3& origin, const glm::vec3& direction, float max_distance,
                                        const query_filter& filter) {
    PROFILE_SECTION("physics_world::cast_shape");
    if (!is_a_line(direction, max_distance)) {
      return {};
    }
    /// a point swept along a line is a ray
    raycast_hit hit = shape.shape_kind == query_shape::POINT ?
      physics_api()->cast_ray(world_id, this, origin, direction, max_distance, filter) :
      physics_api()->cast_shape(world_id, this, shape, origin, direction, max_distance, filter);
    name_owners({ &hit, 1 });
    return hit;
  }

  void physics_world::cast_shape_all(const query_shape& shape, const glm::vec3& origin, const glm::vec3& direction, float max_distance,
                                     const query_filter& filter, ostd::vector<raycast_hit>& out) {
    PROFILE_SECTION("physics_world::cast_shape_all");
    out.clear();
    if (!is_a_line(direction, max_distance)) {
      return;
    }
    if (shape.shape_kind == query_shape::POINT) {
      physics_api()->cast_ray_all(world_id, this, origin, direction, max_distance, filter, out);
    } else {
      physics_api()->cast_shape_all(world_id, this, shape, origin, direction, max_distance, filter, out);
    }
    name_owners(out);
  }

  void physics_world::overlap_shape(const query_shape& shape, const glm::vec3& at, const query_filter& filter, ostd::vector<natural_t>& out) {
    PROFILE_SECTION("physics_world::overlap_shape");
    out.clear();
    ostd::vector<integer_t> bodies;
    physics_api()->overlap_shape(world_id, this, shape, at, filter, bodies);
    for (const integer_t id : bodies) {
      const physics_body* body = body_by_id(id);
      if (body != nullptr && body->owner_object_id != 0 && !std::ranges::contains(out, body->owner_object_id)) {
        out.push_back(body->owner_object_id);
      }
    }
  }

  void physics_world::resolve_layers(physics_body* body) const {
    const physics_layers& layers = subsystem<physics_environment>::get()->layers();
    const physics_body::settings& authored = body->applied_settings;
    body->layers_in = authored.layers;
    body->layers_collide = authored.own_collides_with ? authored.collides_with : layers.collides_of(authored.layers);
  }

  void physics_world::apply_settings(physics_body* body, const physics_body::settings& settings) {
    OTHER_ASSERT(body != nullptr, "Cannot give settings to a null physics body.");
    OTHER_ASSERT(static_cast<physics_body::type>(settings.body_type) == body->body_type, "A physics body of another type is made again, and not given settings.");
    PROFILE_SECTION("physics_world::apply_settings");
    body->applied_settings = settings;
    body->mass = settings.mass;
    resolve_layers(body);
    give_settings(body);
  }

  void physics_world::give_settings(physics_body* body) {
    if (physics_api()->apply_body_settings(world_id, this, body)) {
      return;
    }
    /// the never-built mark: whoever keeps the shape as it is authored sets it again
    if (physics_shape* shape = live_objects[static_cast<size_t>(body->id)].shape; shape != nullptr) {
      shape->applied.shape_kind = NUM_PHYSICS_SHAPE_KINDS;
    }
  }

  void physics_world::refresh_layers() {
    PROFILE_SECTION("physics_world::refresh_layers");
    for (live_body& live : live_objects) {
      if (live.object == nullptr) {
        continue;
      }
      const uint32_t in = live.object->layers_in;
      const uint32_t collide = live.object->layers_collide;
      resolve_layers(live.object);
      if (in != live.object->layers_in || collide != live.object->layers_collide) {
        give_settings(live.object);
      }
    }
  }

  void physics_world::set_gravity(const glm::vec3& gravity) {
    physics_api()->set_gravity(world_id, this, gravity);
  }

  glm::vec3 physics_world::get_gravity() const {
    return physics_api()->get_gravity(world_id, this);
  }

  size_t physics_world::awake_body_count() const {
    /// asked every frame, for what is shown of the engine: not worth the wait for a step
    if (step_begun && subsystem<physics_environment>::get()->step_is_running()) {
      return awake_at_begin;
    }
    return physics_api()->awake_body_count(world_id, this);
  }

  void physics_world::hear_contacts_of(physics_body* body, const bool heard) {
    OTHER_ASSERT(body != nullptr, "A body that is not there cannot be heard.");
    if (body->contacts_heard == heard) {
      return;
    }
    body->contacts_heard = heard;
    physics_api()->set_body_heard(world_id, this, body, heard);
  }

  void physics_world::hear_every_contact(const bool every) {
    if (every_contact_heard == every) {
      return;
    }
    every_contact_heard = every;
    physics_api()->hear_every_contact(world_id, this, every);
  }

  integer_t physics_world::create_fixed_joint(physics_body* body_a, physics_body* body_b) {
    OTHER_ASSERT(body_a != nullptr && body_b != nullptr, "Cannot weld a null physics body.");
    return physics_api()->create_fixed_joint(world_id, this, body_a, body_b);
  }

  void physics_world::destroy_joint(integer_t joint_id) {
    physics_api()->destroy_joint(world_id, this, joint_id);
  }

  float physics_world::joint_reaction_force(integer_t joint_id, double step) {
    return physics_api()->joint_reaction_force(world_id, this, joint_id, step);
  }

  void physics_world::set_linear_velocity(physics_body* body, const glm::vec3& velocity) {
    OTHER_ASSERT(body != nullptr, "Cannot set velocity on a null physics body.");
    if (!body->in_world) {
      return;
    }
    physics_api()->set_linear_velocity(world_id, this, body, velocity);
  }

  glm::vec3 physics_world::get_linear_velocity(physics_body* body) {
    OTHER_ASSERT(body != nullptr, "Cannot read velocity from a null physics body.");
    return physics_api()->get_linear_velocity(world_id, this, body);
  }

  void physics_world::set_angular_velocity(physics_body* body, const glm::vec3& velocity) {
    OTHER_ASSERT(body != nullptr, "Cannot set velocity on a null physics body.");
    if (!body->in_world) {
      return;
    }
    physics_api()->set_angular_velocity(world_id, this, body, velocity);
  }

  glm::vec3 physics_world::get_angular_velocity(physics_body* body) {
    OTHER_ASSERT(body != nullptr, "Cannot read velocity from a null physics body.");
    return physics_api()->get_angular_velocity(world_id, this, body);
  }

  void physics_world::add_force(physics_body* body, const glm::vec3& force) {
    OTHER_ASSERT(body != nullptr, "Cannot apply force to a null physics body.");
    if (!body->in_world) {
      return;
    }
    physics_api()->add_force(world_id, this, body, force);
  }

  void physics_world::add_impulse(physics_body* body, const glm::vec3& impulse) {
    OTHER_ASSERT(body != nullptr, "Cannot apply impulse to a null physics body.");
    if (!body->in_world) {
      return;
    }
    physics_api()->add_impulse(world_id, this, body, impulse);
  }

  void physics_world::add_torque(physics_body* body, const glm::vec3& torque) {
    OTHER_ASSERT(body != nullptr, "Cannot apply torque to a null physics body.");
    if (!body->in_world) {
      return;
    }
    physics_api()->add_torque(world_id, this, body, torque);
  }

  character_walk physics_world::walk_character(physics_body* body, const character_shape& shape, const glm::vec3& from, const glm::vec3& velocity, double step) {
    OTHER_ASSERT(body != nullptr, "Cannot walk a null physics body.");
    OTHER_ASSERT(step > 0.0, "A walk is over a step that takes time.");
    return physics_api()->walk_character(world_id, this, body, shape, from, velocity, step);
  }

  void physics_world::teleport_body(physics_body* body, const glm::mat4& world_transform, const teleport_options& how) {
    OTHER_ASSERT(body != nullptr, "Cannot teleport a null physics body.");
    physics_api()->teleport_body(world_id, this, body, world_transform, how);
    /// one put somewhere while it rests is shown there by the next frame all the same
    if (body->moving_at < 0) {
      body->moving_at = static_cast<integer_t>(moving.size());
      moving.push_back(body);
      body->at_rest = true;
    }
  }

  void physics_world::move_kinematic(physics_body* body, const glm::mat4& world_transform, double step) {
    OTHER_ASSERT(body != nullptr, "Cannot move a null physics body.");
    OTHER_ASSERT(body->body_type == physics_body::KINEMATIC, "move_kinematic requires a KINEMATIC body.");
    if (!body->in_world) {
      return;
    }
    physics_api()->move_kinematic(world_id, this, body, world_transform, step);
  }

  void physics_world::interpolate_active_transforms(double alpha, bool a_step_later) {
    PROFILE_SECTION("physics_world::interpolate_active_transforms");
    /// the poses of a step that is begun are not taken yet, so the last two there are lie
    ///  before it already. with none begun, a step later is the two before the last
    const bool from_older = a_step_later && !step_begun;
    /// one at rest is shown where it stopped already. each is its own: over the workers
    constexpr static size_t kBodiesAPiece = 256;
    parallel_for(moving.size(), kBodiesAPiece, [this, alpha, from_older](const size_t first, const size_t last, uint32_t) {
      for (size_t i = first; i < last; ++i) {
        physics_body* body = moving[i];
        if (!body->active) {
          continue;
        }
        body->interpolated_transform = from_older ? interpolate_transform(body->older_transform, body->previous_transform, alpha) : interpolate_transform(body->previous_transform, body->current_transform, alpha);
      }
    });
  }

  physics_body* physics_world::create_physics_body(const physics_body::settings& settings, const glm::mat4& world_transform) {
    OTHER_ASSERT(physics_bodies != nullptr, "Physics body memory pool is not initialized.");
    PROFILE_SECTION("physics_world::create_physics_body");
    if (physics_bodies->full()) {
      CORE_LOG_ERROR("Physics body pool is full ({} bodies), cannot create another.", kMaxPhysicsBodies);
      return nullptr;
    }
    auto [body, idx] = physics_bodies->emplace();
    ++bodies_made;

    live_body& live_obj = live_objects[idx];
    OTHER_ASSERT(live_obj.object == nullptr, "Physics body at index {} is already allocated.", idx);

    live_obj.id = idx;
    live_obj.object = &body;
    live_obj.object->id = static_cast<integer_t>(idx);
    live_obj.object->body_type = static_cast<physics_body::type>(settings.body_type);
    live_obj.object->mass = settings.mass;
    live_obj.object->applied_settings = settings;
    live_obj.object->in_world = true;
    resolve_layers(live_obj.object);

    live_obj.object->older_transform = world_transform;
    live_obj.object->previous_transform = world_transform;
    live_obj.object->current_transform = world_transform;
    live_obj.object->interpolated_transform = world_transform;

    physics_api()->register_physics_body(world_id, this, live_obj.object);

    CORE_LOG_DEBUG("Created physics body [{}:{}] with ID {}", name, idx, idx);
    return live_obj.object;
  }

  void physics_world::set_body_in_world(physics_body* body, const bool in_world) {
    OTHER_ASSERT(body != nullptr, "Cannot take a null physics body out of the world.");
    PROFILE_SECTION("physics_world::set_body_in_world");
    if (body->in_world == in_world) {
      return;
    }
    physics_api()->set_body_in_world(world_id, this, body, in_world);
    body->in_world = in_world;
  }

  void physics_world::destroy_physics_body(physics_body* body) {
    OTHER_ASSERT(body != nullptr, "Cannot destroy a null physics body.");
    PROFILE_SECTION("physics_world::destroy_physics_body");
    size_t idx = static_cast<size_t>(body->id);
    OTHER_ASSERT(idx < kMaxPhysicsBodies, "Physics body ID {} is out of bounds.", body->id);

    live_body& live_obj = live_objects[idx];
    OTHER_ASSERT(live_obj.object == body, "Physics body at index {} does not match the provided body.", idx);

    forget_moving(body);
    physics_api()->unregister_physics_body(world_id, this, live_obj.object);

    physics_bodies->free(idx);
    live_obj.id = 0;
    live_obj.object = nullptr;

    CORE_LOG_DEBUG("Destroyed physics body [{}:{}] with ID {}", name, idx, idx);
  }

  namespace {

    bounding_box scaled_geometry_bounds(const shape_geometry& geometry, const glm::vec3& world_scale) {
      PROFILE_SECTION("scaled_geometry_bounds");
      bounding_box bounds = bounding_box::empty;
      for (const glm::vec3& p : geometry.positions) {
        glm::vec3 sp = p * world_scale;
        bounds.min = glm::min(bounds.min, sp);
        bounds.max = glm::max(bounds.max, sp);
      }
      return bounds;
    }

  }  // namespace

  physics_shape* physics_world::apply_shape(physics_body* body, const physics_shape_desc& desc,
                                            const glm::vec3& world_scale, const shape_geometry* geometry,
                                            const bounding_box* fit_bounds) {
    OTHER_ASSERT(body != nullptr, "Cannot apply a shape to a null physics body.");
    PROFILE_SECTION("physics_world::apply_shape");

    live_body& live_obj = live_objects[static_cast<size_t>(body->id)];
    OTHER_ASSERT(live_obj.object == body, "Physics body at index {} does not match the provided body.", body->id);

    if (live_obj.shape == nullptr) {
      auto [shape, idx] = physics_shapes->emplace();
      shape.id = static_cast<integer_t>(idx);
      shape.body_id = body->id;
      shape.applied.shape_kind = NUM_PHYSICS_SHAPE_KINDS;  /// never-built sentinel: first pass always builds
      body->shape_id = shape.id;
      live_obj.shape = &shape;
      CORE_LOG_DEBUG("Created physics shape [{}:{}] with ID {} for body ID {}", name, idx, idx, body->id);
    }
    physics_shape* shape = live_obj.shape;

    physics_shape_desc build_desc = desc;
    if (build_desc.shape_kind == PHYSICS_SHAPE_TRIANGLE_MESH && body->body_type != physics_body::STATIC) {
      CORE_LOG_DEBUG("Physics body {} is not static, downgrading triangle-mesh collider to a convex hull.", body->id);
      build_desc.shape_kind = PHYSICS_SHAPE_CONVEX_HULL;
    }
    if (build_desc.fit_render_bounds) {
      if (fit_bounds == nullptr) {
        return shape;  /// model bounds not available yet - revalidation retries
      }
      /// symmetric fit around the model origin; exact off-center boxes need compound shapes
      build_desc.half_extents = glm::max(glm::abs(fit_bounds->min), glm::abs(fit_bounds->max));
    }

    if (!physics_api()->set_body_shape(world_id, this, body, build_desc, world_scale, geometry)) {
      return shape;  /// build failed or deferred: applied untouched so revalidation retries
    }

    /// record the AUTHORED desc (even when the build downgraded) so the dirty-check settles
    shape->applied = desc;
    shape->applied_scale = world_scale;
    switch (build_desc.shape_kind) {
      case PHYSICS_SHAPE_CONVEX_HULL:
      case PHYSICS_SHAPE_TRIANGLE_MESH:
        OTHER_ASSERT(geometry != nullptr, "Geometry-backed shape built without geometry.");
        shape->local_bounds = scaled_geometry_bounds(*geometry, world_scale);
        break;
      default:
        shape->local_bounds = bounding_box::empty;  /// analytic kinds compute bounds on demand
        break;
    }
    return shape;
  }

  void physics_world::destroy_physics_shape(physics_shape* shape) {
    OTHER_ASSERT(shape != nullptr, "Cannot destroy a null physics shape.");

    size_t idx = static_cast<size_t>(shape->id);
    size_t bidx = static_cast<size_t>(shape->body_id);
    OTHER_ASSERT(idx < physics_shapes->kMaxSize, "Physics shape ID {} is out of bounds.", shape->id);
    OTHER_ASSERT(bidx < kMaxPhysicsBodies, "Physics body ID {} is out of bounds.", shape->body_id);

    live_body& live_obj = live_objects[bidx];
    OTHER_ASSERT(live_obj.shape == shape, "Physics shape at index {} does not match the provided shape.", idx);

    physics_shapes->free(idx);
    live_obj.shape = nullptr;
    live_obj.object->shape_id = -1;

    CORE_LOG_DEBUG("Destroyed physics shape [{}:{}] with ID {}", name, idx, idx);
  }

  scope<physics_api>& physics_world::physics_api() {
    auto* phys_env = subsystem<physics_environment>::get();
    OTHER_ASSERT(phys_env != nullptr, "Physics environment is not initialized.");
    return phys_env->api();
  }

  const scope<class physics_api>& physics_world::physics_api() const {
    auto* phys_env = subsystem<physics_environment>::get();
    OTHER_ASSERT(phys_env != nullptr, "Physics environment is not initialized.");
    return phys_env->api();
  }

  glm::mat4 physics_world::interpolate_transform(const glm::mat4& previous, const glm::mat4& current, double alpha) const {
    const float falpha = static_cast<float>(alpha);
    glm::vec3 inter_pos = glm::mix(glm::vec3(previous[3]), glm::vec3(current[3]), falpha);

    glm::vec3 prev_scale = glm::vec3(
      glm::length(glm::vec3(previous[0])),
      glm::length(glm::vec3(previous[1])),
      glm::length(glm::vec3(previous[2])));
    glm::vec3 curr_scale = glm::vec3(
      glm::length(glm::vec3(current[0])),
      glm::length(glm::vec3(current[1])),
      glm::length(glm::vec3(current[2])));
    glm::vec3 inter_scale = glm::mix(prev_scale, curr_scale, falpha);

    /// the rotation is read off the axes with their lengths taken out. read off a matrix
    ///  that still has a scale in it, it is some other rotation: a pose a body is given
    ///  carries its object's scale until the first step, and a scaled body was drawn
    ///  half-turned for the frames before it
    const auto rotation_of = [](const glm::mat4& pose, const glm::vec3& scale) -> glm::quat {
      glm::mat3 axes{ pose };
      for (glm::length_t i = 0; i < 3; ++i) {
        if (scale[i] > 0.f) {
          axes[i] /= scale[i];
        }
      }
      return glm::quat_cast(axes);
    };
    glm::quat inter_rot = glm::slerp(rotation_of(previous, prev_scale), rotation_of(current, curr_scale), falpha);

    return compose_mat4(inter_pos, inter_rot, inter_scale);
  }

}  // namespace other