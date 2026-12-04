/**
 * \file scripting/dotnet_bindings/audio_bindings.cpp
 **/
#include "scripting/dotnet_bindings/audio_bindings.hpp"

#include <string>

#include "core/logger.hpp"

#include "scripting/main_thread_only.hpp"
#include "scripting/script_audio.hpp"

namespace other {
  namespace bindings {

    float native_audio_source_time(const natural_t object_id) {
      ASSERT_MAIN_THREAD();
      return script_audio::seconds(object_id);
    }

    void native_audio_source_set_time(const natural_t object_id, const float seconds) {
      ASSERT_MAIN_THREAD();
      if (!script_audio::seek(object_id, seconds)) {
        CORE_LOG_ERROR("The sound of object {} was not moved to {} seconds: it has no audio source, or that is no place in a clip.", object_id, seconds);
      }
    }

    float native_audio_source_length(const natural_t object_id) {
      ASSERT_MAIN_THREAD();
      return script_audio::length(object_id);
    }

    void native_audio_stop_all() {
      ASSERT_MAIN_THREAD();
      script_audio::stop_all();
    }

    nbool32 native_audio_play_one_shot_asset(const natural_t clip, const float* at, const float volume, const float pitch, const uint32_t bus, const nbool32 ignore_time_scale) {
      ASSERT_MAIN_THREAD();
      OTHER_ASSERT(at != nullptr, "A sound played once is given where.");
      std::string why;
      const bool played = script_audio::play_one_shot({ .clip = clip, .position = { at[0], at[1], at[2] }, .volume = volume, .pitch = pitch, .bus = bus, .ignore_time_scale = ignore_time_scale != 0 },
                                                      &why);
      if (!played) {
        CORE_LOG_ERROR("A sound was not played: {}.", why);
      }
      return played ? 1 : 0;
    }

    nbool32 native_audio_bus_ignores_time_scale(const uint32_t bus) {
      ASSERT_MAIN_THREAD();
      return script_audio::bus_ignores_time_scale(bus) ? 1 : 0;
    }

    void native_audio_set_bus_ignores_time_scale(const uint32_t bus, const nbool32 ignores) {
      ASSERT_MAIN_THREAD();
      if (!script_audio::is_bus(bus)) {
        CORE_LOG_ERROR("{} is no audio bus.", bus);
        return;
      }
      script_audio::set_bus_ignores_time_scale(bus, ignores != 0);
    }

    float native_animation_length(const natural_t object_id) {
      ASSERT_MAIN_THREAD();
      return script_animation::length(object_id);
    }

  }  // namespace bindings
}  // namespace other
