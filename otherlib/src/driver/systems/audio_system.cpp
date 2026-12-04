/**
 * \file driver/systems/audio_system.cpp
 **/
#include "driver/systems/audio_system.hpp"

#include <glm/gtc/quaternion.hpp>

#include "core/named_values.hpp"

#include "object/audio_listener_component.hpp"
#include "object/audio_source_component.hpp"
#include "scene/scene.hpp"

#include "driver/driver.hpp"
#include "driver/systems/asset_system.hpp"
#include "driver/systems/scene_system.hpp"

#include "audio/audio_environment.hpp"

namespace other {

  namespace {

    /// explicit active listener -> "main-camera" tagged object -> origin. dt is the
    ///  scene's own time, as its sounds' is
    void resolve_listener(scene* active_scene, audio_environment* env, double dt) {
      PROFILE_SECTION("resolve_listener");
      if (active_scene != nullptr) {
        bool found = false;
        active_scene->each_component<audio_listener_component>([&](const scene::object_handle& handle, audio_listener_component& listener) {
          if (found || !listener.active) {
            return;
          }
          found = true;

          const glm::mat4 world = active_scene->get_world_transform(handle.id);
          const glm::vec3 position = glm::vec3(world[3]);
          const glm::quat rotation = glm::quat_cast(glm::mat3(world));
          const glm::vec3 velocity = dt > 0.0 ? (position - listener.prev_position) / static_cast<float>(dt) : glm::vec3(0.f);
          listener.prev_position = position;
          env->set_listener(position, rotation, velocity);
        });
        if (found) {
          return;
        }

        if (const camera* primary = active_scene->get_primary_camera(); primary != nullptr) {
          const glm::vec3 direction = glm::normalize(primary->direction);
          env->set_listener(primary->position, glm::quatLookAt(direction, primary->up()), glm::vec3(0.f));
          return;
        }
      }
      env->set_listener(glm::vec3(0.f), glm::quat(1.f, 0.f, 0.f, 0.f), glm::vec3(0.f));
    }

  }  // namespace

  void reconcile_scene_audio(scene* active_scene, audio_environment* env, const asset_hash_fn& hash_of_asset, double dt, audio_reconcile_state& state) {
    OTHER_ASSERT(env != nullptr, "reconcile_scene_audio requires an audio environment");
    PROFILE_SECTION("reconcile_scene_audio");
    if (!env->is_initialized()) {
      state.bound.clear();
      return;
    }

    state.finished.clear();
    const bool gameplay_on = active_scene != nullptr && active_scene->is_playing();
    /// a script's marks of the buses last as long as the play they were made in
    if (state.was_playing && !gameplay_on) {
      env->reset_buses_outside_time_scale();
    }
    state.was_playing = gameplay_on;
    const float scale = gameplay_on ? static_cast<float>(active_scene->time_scale_now()) : 1.f;
    const double scene_dt = dt * static_cast<double>(scale);

    env->set_time_scale(scale);
    env->recycle_finished_one_shots();
    resolve_listener(active_scene, env, scene_dt);

    if (active_scene == nullptr) {
      /// scene gone: stop only live voices - shutdown clip unloads may have killed some
      for (const auto& [id, voice] : state.bound) {
        if (env->voice_alive(voice)) {
          env->stop_voice(voice);
        }
      }
      state.bound.clear();
      return;
    }

    ostd::map<natural_t, bool> seen;

    active_scene->each_component<audio_source_component>([&](const scene::object_handle& handle, audio_source_component& source) {
      seen[handle.id] = true;

      /// tree-id reuse guard (high-water pool wrap): a stale entry under this id
      ///  belongs to a destroyed owner - end its voice before this component binds
      if (const auto it = state.bound.find(handle.id); it != state.bound.end() && it->second != source.voice) {
        if (env->voice_alive(it->second)) {
          env->stop_voice(it->second);
        }
        state.bound.erase(it);
        source.voice = 0;
      }

      /// handles die under their holders when a clip reload/unload runs
      ///  stop_voices_on - cleanse before treating the source as bound
      if (source.voice != 0 && !env->voice_alive(source.voice)) {
        state.bound.erase(handle.id);
        source.voice = 0;
      }

      const natural_t clip_hash = source.clip_asset_id != 0 ? hash_of_asset(source.clip_asset_id) : 0;
      const audio_clip* clip = clip_hash != 0 ? env->get_clip(clip_hash) : nullptr;
      /// the sound of what is switched off is stopped, and begins again when it is on
      const bool desired = gameplay_on && source.playing && clip != nullptr && active_scene->is_active_in_scene(handle.id);
      const bool bound = source.voice != 0;

      const audio_bus bus = static_cast<audio_bus>(std::min<uint32_t>(source.bus, static_cast<uint32_t>(audio_bus::NUM_BUSES) - 1));
      /// how fast it runs beside the real time, and whether it stands still
      const float speed = source.ignore_time_scale || env->bus_outside_time_scale(bus) ? 1.f : scale;
      const bool hold = source.paused || speed <= 0.f;
      const float pitch = speed > 0.f ? source.pitch * speed : source.pitch;

      /// hot reload / clip swap detection: identity is the asset id + registry revision
      const bool identity_changed =
        bound && (source.bound_clip_id != source.clip_asset_id || source.bound_clip_revision != env->clip_revision(hash_of_asset(source.bound_clip_id)));

      if (bound && (!desired || identity_changed)) {
        env->stop_voice(source.voice);
        state.bound.erase(handle.id);
        source.voice = 0;
      }

      if (source.voice == 0 && desired) {
        const glm::mat4 world = active_scene->get_world_transform(handle.id);
        const glm::vec3 position = glm::vec3(world[3]);

        voice_params params{};
        params.clip_hash = clip_hash;
        params.volume = source.volume;
        params.pitch = pitch;
        params.looping = source.looping;
        params.bus = bus;
        params.spatial = source.spatial;
        params.min_distance = source.min_distance;
        params.max_distance = source.max_distance;
        params.doppler_factor = source.doppler_factor;
        params.position = position;

        source.voice = env->start_voice(params);
        if (source.voice != 0) {
          source.bound_clip_id = source.clip_asset_id;
          source.bound_clip_revision = env->clip_revision(clip_hash);
          source.prev_position = position;
          state.bound[handle.id] = source.voice;
          if (source.seek_to >= 0.f) {
            env->seek_voice(source.voice, source.seek_to);
            source.seek_to = -1.f;
          }
          if (hold) {
            env->hold_voice(source.voice);
          }
        }
        return;
      }

      if (source.voice != 0) {
        if (env->voice_finished(source.voice)) {
          /// non-looping voice ran out: free the slot and flip the desired state
          ///  back - this writeback is the pollable completion signal for scripts
          env->stop_voice(source.voice);
          state.bound.erase(handle.id);
          source.voice = 0;
          source.playing = false;
          state.finished.push_back(handle.id);
          return;
        }

        if (source.seek_to >= 0.f) {
          env->seek_voice(source.voice, source.seek_to);
          source.seek_to = -1.f;
        }
        if (hold) {
          env->hold_voice(source.voice);
        } else {
          env->release_voice(source.voice);
        }

        const glm::mat4 world = active_scene->get_world_transform(handle.id);
        const glm::vec3 position = glm::vec3(world[3]);

        voice_dynamics dynamics{};
        dynamics.position = position;
        /// its speed is its move in the time its sound runs by
        const double own_dt = dt * static_cast<double>(speed);
        dynamics.velocity = own_dt > 0.0 ? (position - source.prev_position) / static_cast<float>(own_dt) : glm::vec3(0.f);
        dynamics.volume = source.volume;
        dynamics.pitch = pitch;
        source.prev_position = position;
        env->update_voice(source.voice, dynamics);
      }
    });

    /// sweep: owners that vanished since last tick (entity destroyed, component
    ///  removed, play/stop teardown-rebuild) leave entries no component claimed
    for (auto it = state.bound.begin(); it != state.bound.end();) {
      if (seen.find(it->first) == seen.end()) {
        if (env->voice_alive(it->second)) {
          env->stop_voice(it->second);
        }
        it = state.bound.erase(it);
      } else {
        ++it;
      }
    }
  }

  void raise_finished_sounds(event_system& events, const audio_reconcile_state& state) {
    for (const natural_t object : state.finished) {
      named_values told;
      told.object("object", object);
      events.trigger_event(kAudioFinishedEvent, told);
    }
  }

  void audio_system::initialize(driver_kernel* kernel) {
    CORE_LOG_DEBUG("Audio system initialized (environment {})",
                   subsystem<audio_environment>::inert ? "inert" : "active");
  }

  void audio_system::tick(driver_kernel* kernel, double dt) {
    PROFILE_SECTION("audio_system::tick");
    if (subsystem<audio_environment>::inert) {
      return;
    }
    audio_environment* env = subsystem<audio_environment>::get();
    if (env == nullptr || !env->is_initialized()) {
      return;
    }

    scene* active_scene = nullptr;
    if (has_sibling<scene_system>(*kernel)) {
      active_scene = sibling<scene_system>(*kernel).get_active_scene();
    }

    asset_hash_fn hash_of_asset = [](natural_t) -> natural_t {
      return 0;
    };
    if (has_sibling<asset_system>(*kernel)) {
      asset_system& assets = sibling<asset_system>(*kernel);
      hash_of_asset = [&assets](natural_t asset_id) {
        return assets.get_asset_hash(asset_id);
      };
    }

    reconcile_scene_audio(active_scene, env, hash_of_asset, dt, reconcile_state);
    raise_finished_sounds(*get_driver().get_event_system(), reconcile_state);

    /// after the diff so voices started this frame advance this frame
    if (env->pump_mode()) {
      PROFILE_SECTION("audio_system::tick--pump");
      env->pump(dt);
    }
  }

  namespace scene_audio {

    void stop_all(scene* active_scene, audio_environment* env) {
      PROFILE_SECTION("scene_audio::stop_all");
      if (active_scene != nullptr) {
        /// the reconciler finds each source with no voice and lets go of what it had for it
        active_scene->each_component<audio_source_component>([](const scene::object_handle&, audio_source_component& source) {
          source.playing = false;
          source.paused = false;
          source.seek_to = -1.f;
          source.voice = 0;
        });
      }
      if (env != nullptr && env->is_initialized()) {
        env->stop_scene_voices();
      }
    }

    audio_environment* environment() {
      return subsystem<audio_environment>::inert ? nullptr : subsystem<audio_environment>::get();
    }

    float seconds_of(scene& in, const natural_t object_id, const audio_environment* env) {
      const audio_source_component* source = in.try_get_component<audio_source_component>(object_id);
      if (source == nullptr) {
        return 0.f;
      }
      if (source->seek_to >= 0.f) {
        return source->seek_to;
      }
      if (env == nullptr || source->voice == 0 || !env->voice_alive(source->voice)) {
        return 0.f;
      }
      return env->voice_seconds(source->voice);
    }

    bool seek(scene& in, const natural_t object_id, const float seconds) {
      audio_source_component* source = in.try_get_component<audio_source_component>(object_id);
      if (source == nullptr || !(seconds >= 0.f)) {
        return false;
      }
      source->seek_to = seconds;
      return true;
    }

    float length_of(scene& in, const natural_t object_id, const audio_environment* env, const asset_hash_fn& hash_of_asset) {
      const audio_source_component* source = in.try_get_component<audio_source_component>(object_id);
      if (source == nullptr || env == nullptr || source->clip_asset_id == 0) {
        return 0.f;
      }
      return env->clip_seconds(hash_of_asset(source->clip_asset_id));
    }

  }  // namespace scene_audio

  void audio_system::shutdown(driver_kernel* kernel) {
    PROFILE_SECTION("audio_system::shutdown");
    if (subsystem<audio_environment>::inert) {
      return;
    }
    audio_environment* env = subsystem<audio_environment>::get();
    if (env == nullptr || !env->is_initialized()) {
      return;
    }

    /// voices die here, while clips are still registered; the device itself closes
    ///  later in subsystem_registry::shutdown_all (reverse dependency order)
    env->stop_all_voices();
  }

}  // namespace other
