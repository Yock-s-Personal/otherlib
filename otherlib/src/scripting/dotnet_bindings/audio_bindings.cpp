/**
 * \file scripting/dotnet_bindings/audio_bindings.cpp
 **/
#include "scripting/dotnet_bindings/audio_bindings.hpp"

#include <string>

#include "core/logger.hpp"

#include "object/animation_component.hpp"

#include "scripting/main_thread_only.hpp"
#include "scripting/script_assets.hpp"
#include "scripting/script_audio.hpp"

#include "asset/asset.hpp"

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

    nbool32 native_animation_graph_set(const natural_t object_id, const char* parameter, const float value) {
      ASSERT_MAIN_THREAD();
      return parameter != nullptr && script_animation::set_parameter(object_id, parameter, value) ? 1 : 0;
    }

    nbool32 native_animation_graph_value(const natural_t object_id, const char* parameter, float* out) {
      ASSERT_MAIN_THREAD();
      const opt<float> value = parameter != nullptr ? script_animation::parameter(object_id, parameter) : std::nullopt;
      if (out != nullptr) {
        *out = value.value_or(0.f);
      }
      return value.has_value() ? 1 : 0;
    }

    nbool32 native_animation_graph_go_to(const natural_t object_id, const char* state, const float seconds) {
      ASSERT_MAIN_THREAD();
      return state != nullptr && script_animation::go_to(object_id, state, seconds) ? 1 : 0;
    }

    const char* native_animation_graph_state(const natural_t object_id) {
      ASSERT_MAIN_THREAD();
      return returned_string(std::string{ script_animation::state(object_id) });
    }

    float native_animation_graph_progress(const natural_t object_id) {
      ASSERT_MAIN_THREAD();
      const graph_player* player = script_animation::graph_of(object_id);
      return player != nullptr ? player->phase() : 0.f;
    }

    nbool32 native_animation_graph_in_transition(const natural_t object_id) {
      ASSERT_MAIN_THREAD();
      const graph_player* player = script_animation::graph_of(object_id);
      return player != nullptr && player->in_transition() ? 1 : 0;
    }

    const char* native_animation_graph_get_path(const natural_t object_id) {
      ASSERT_MAIN_THREAD();
      const animation_component* animation = script_animation::animation_of(object_id);
      return returned_string(animation != nullptr ? script_assets::path(animation->graph_asset_id) : std::string{});
    }

    void native_animation_graph_set_path(const natural_t object_id, const char* path) {
      ASSERT_MAIN_THREAD();
      animation_component* animation = script_animation::animation_of(object_id);
      if (animation == nullptr) {
        CORE_LOG_ERROR("Object with ID {} does not have an animation component, cannot set its graph.", object_id);
        return;
      }
      const std::string_view asked = path != nullptr ? std::string_view{ path } : std::string_view{};
      if (asked.empty()) {
        animation->graph_asset_id = 0;
        return;
      }
      const natural_t graph_id = script_assets::of_path(asked, asset::ANIMATION_GRAPH);
      if (graph_id == 0) {
        CORE_LOG_ERROR("Animation graph '{}' could not begin loading for object ID {}.", asked, object_id);
        return;
      }
      animation->graph_asset_id = graph_id;
    }

  }  // namespace bindings
}  // namespace other
