/**
 * \file scripting/game_time.cpp
 **/
#include "scripting/game_time.hpp"

#include "core/logger.hpp"

#include "physics/physics_environment.hpp"

#include "scene/scene.hpp"

#include "driver/driver.hpp"

namespace other {
  namespace game_time {

    double real_delta(const driver* host) {
      return host != nullptr ? host->frame_seconds() : 0.0;
    }

    double delta(const driver* host, const scene* active) {
      const double real = real_delta(host);
      return active != nullptr && active->is_playing() ? real * active->time_scale_now() : real;
    }

    double fixed_step() {
      if (subsystem<physics_environment>::inert) {
        return 0.0;
      }
      const physics_environment* physics = subsystem<physics_environment>::get();
      return physics != nullptr ? physics->get_fixed_step() : 0.0;
    }

    double scene_time(const scene* active) {
      return active != nullptr ? active->time_played() : 0.0;
    }

    double elapsed(const driver* host) {
      return host != nullptr ? host->elapsed_seconds() : 0.0;
    }

    uint64_t frame_count(const driver* host) {
      return host != nullptr ? host->frame_number() : 0;
    }

    double scale(const scene* active) {
      return active != nullptr ? active->time_scale() : 1.0;
    }

    bool set_scale(scene* active, const double wanted) {
      if (active == nullptr || !active->is_playing()) {
        CORE_LOG_ERROR("a time scale of {} was asked for with no scene playing; the scale is the playing scene's", wanted);
        return false;
      }
      return active->set_time_scale(wanted);
    }

    bool paused(const scene* active) {
      return active != nullptr && active->time_paused();
    }

    bool set_paused(scene* active, const bool held) {
      if (active == nullptr || !active->is_playing()) {
        CORE_LOG_ERROR("a pause was asked for with no scene playing; it is the playing scene's time that is held");
        return false;
      }
      active->set_time_paused(held);
      return true;
    }

  }  // namespace game_time
}  // namespace other
