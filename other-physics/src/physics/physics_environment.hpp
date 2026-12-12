/**
 * \file physics/physics_environment.hpp
 **/
#ifndef OTHER_PHYSICS_PHYSICS_PHYSICS_ENVIRONMENT_HPP
#define OTHER_PHYSICS_PHYSICS_PHYSICS_ENVIRONMENT_HPP

#include "core/config_table.hpp"
#include "core/scope.hpp"
#include "core/subsystem.hpp"

#include "physics/physics_api.hpp"
#include "physics/physics_layers.hpp"
#include "physics/step_thread.hpp"
#include "physics_world/physics_world.hpp"

namespace other {

  constexpr inline float kDefaultFixedStep = 1.f / 60.f;

  class physics_environment : public subsystem<physics_environment> {
   public:
    physics_environment() = default;
    virtual ~physics_environment() = default;

    /// a step that runs on the thread that steps has the backend to itself, every world's:
    ///  its scratch memory and its workers are one. whoever asks for it waits for the step
    scope<physics_api>& api() {
      stepper.wait();
      return physics_backend;
    }
    bool has_api() const { return physics_backend != nullptr; }
    float get_fixed_step() const { return fixed_step; }
    /// a frame's last step is left to run beside the rest of the frame and is met at the
    ///  next frame's start: bodies are shown a step later, and what a script is told of a
    ///  step comes then (physics.step-beside-frame, on as it comes)
    bool steps_beside_frame() const { return step_beside_frame; }
    void set_step_beside_frame(bool beside) { step_beside_frame = beside; }
    /// a world's step, run on the thread that steps: this comes back at once
    void step_beside(natural_t world_id, physics_world* world, double delta_time);
    void wait_for_step() const { stepper.wait(); }
    bool step_is_running() const { return stepper.running(); }
    const physics_world_config& world_defaults() const { return default_world_config; }

    /// the layers the open project names; one, default, while none does
    const physics_layers& layers() const { return project_layers; }
    /// every body of every world has its layers worked out again
    void set_layers(const physics_layers& layers);

    void load_backend(const config_table& config);
    void unload_backend();

    void initialize_physics_environment(const config_table& configuration);
    void shutdown_physics_environment();

    physics_world* create_world(natural_t id);
    void destroy_world(natural_t id);

   private:
#ifdef OTHER_TEST_ENVIRONMENT
    friend class step_beside_frame_tests;
#endif
    ostd::map<natural_t, physics_world*> worlds;
    scope<physics_api> physics_backend = nullptr;

    scope<memory_pool<physics_body>> physics_bodies = nullptr;
    scope<memory_pool<physics_shape>> physics_shapes = nullptr;

    float fixed_step = kDefaultFixedStep;
    bool step_beside_frame = true;
    step_thread stepper;
    physics_world_config default_world_config;
    physics_layers project_layers;

    void set_physics_api(scope<physics_api> api, const config_table& config);
  };

}  // namespace other

OTHER_DEPENDENT_SUBSYSTEM(
  other::physics_environment,
  subsystem_profile::kArena,
  subsystem_profile::kLogger);

#endif  // OTHER_PHYSICS_PHYSICS_PHYSICS_ENVIRONMENT_HPP
