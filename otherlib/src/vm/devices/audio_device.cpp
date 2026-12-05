/**
 * \file vm/devices/audio_device.cpp
 **/
#include "vm/devices/audio_device.hpp"

#include <glm/glm.hpp>

#include "core/logger.hpp"

#include "object/animation_component.hpp"
#include "object/audio_source_component.hpp"
#include "scene/scene.hpp"

#include "scripting/other_abi.hpp"
#include "scripting/script_audio.hpp"
#include "vm/vm_error.hpp"

namespace other {
  namespace {

    using dk = device_value_kind;
    using ad = audio_device;
    using nd = animation_device;

    /// false, with why in the caller's flag, when the scene has no such object
    bool object_or_fail(device_call& call) {
      const scene* active = abi::oe_scene_or_none();
      if (active == nullptr) {
        call.fail(VM_NO_ACTIVE_SCENE);
        return false;
      }
      if (!active->has_object(call.id(0))) {
        call.fail(VM_STALE_HANDLE);
        return false;
      }
      return true;
    }

    audio_source_component* source_or_fail(device_call& call) {
      if (!object_or_fail(call)) {
        return nullptr;
      }
      audio_source_component* source = script_audio::source_of(call.id(0));
      if (source == nullptr) {
        CORE_LOG_ERROR("[VM] a sound was asked of object {}, which has no audio source", call.id(0));
        call.fail(VM_BAD_ARGUMENT);
      }
      return source;
    }

    animation_component* animation_or_fail(device_call& call) {
      if (!object_or_fail(call)) {
        return nullptr;
      }
      animation_component* animation = script_animation::animation_of(call.id(0));
      if (animation == nullptr) {
        CORE_LOG_ERROR("[VM] an animation was asked of object {}, which has none", call.id(0));
        call.fail(VM_BAD_ARGUMENT);
      }
      return animation;
    }

    void play(command_device&, device_call& call) {
      if (source_or_fail(call) != nullptr) {
        script_audio::play(call.id(0));
      }
    }

    void stop(command_device&, device_call& call) {
      if (source_or_fail(call) != nullptr) {
        script_audio::stop(call.id(0));
      }
    }

    template <bool Paused>
    void set_paused(command_device&, device_call& call) {
      if (source_or_fail(call) != nullptr) {
        script_audio::set_paused(call.id(0), Paused);
      }
    }

    void playing(command_device&, device_call& call) {
      const audio_source_component* source = source_or_fail(call);
      call.give_boolean(source != nullptr && source->playing);
    }

    void paused(command_device&, device_call& call) {
      const audio_source_component* source = source_or_fail(call);
      call.give_boolean(source != nullptr && source->paused);
    }

    void time(command_device&, device_call& call) {
      call.give_decimal(source_or_fail(call) != nullptr ? static_cast<double>(script_audio::seconds(call.id(0))) : 0.0);
    }

    void set_time(command_device&, device_call& call) {
      if (source_or_fail(call) != nullptr && !script_audio::seek(call.id(0), static_cast<float>(call.decimal(1)))) {
        call.fail(VM_BAD_ARGUMENT);
      }
    }

    void length(command_device&, device_call& call) {
      call.give_decimal(source_or_fail(call) != nullptr ? static_cast<double>(script_audio::length(call.id(0))) : 0.0);
    }

    void stop_all(command_device&, device_call&) {
      script_audio::stop_all();
    }

    void play_one_shot(command_device&, device_call& call) {
      const float* at = call.arguments[1].components;
      const script_audio::one_shot sound = {
        .clip = call.id(0),
        .position = { at[0], at[1], at[2] },
        .volume = static_cast<float>(call.decimal(2)),
        .pitch = static_cast<float>(call.decimal(3)),
        .bus = static_cast<uint32_t>(call.integer(4)),
        .ignore_time_scale = call.boolean(5),
      };
      std::string why;
      if (!script_audio::play_one_shot(sound, &why)) {
        CORE_LOG_ERROR("[VM] a sound was not played: {}", why);
        call.fail(VM_BAD_ARGUMENT);
      }
    }

    /// what is no bus is told so, whichever row was asked
    bool bus_or_fail(device_call& call) {
      if (call.integer(0) >= 0 && script_audio::is_bus(static_cast<uint32_t>(call.integer(0)))) {
        return true;
      }
      CORE_LOG_ERROR("[VM] {} is no audio bus", call.integer(0));
      call.fail(VM_BAD_ARGUMENT);
      return false;
    }

    void bus_volume(command_device&, device_call& call) {
      call.give_decimal(bus_or_fail(call) ? static_cast<double>(script_audio::bus_volume(static_cast<uint32_t>(call.integer(0)))) : 0.0);
    }

    void set_bus_volume(command_device&, device_call& call) {
      if (bus_or_fail(call) && !script_audio::set_bus_volume(static_cast<uint32_t>(call.integer(0)), static_cast<float>(call.decimal(1)))) {
        call.fail(VM_DEVICE_UNAVAILABLE);
      }
    }

    void bus_ignores_time_scale(command_device&, device_call& call) {
      call.give_boolean(bus_or_fail(call) && script_audio::bus_ignores_time_scale(static_cast<uint32_t>(call.integer(0))));
    }

    void set_bus_ignores_time_scale(command_device&, device_call& call) {
      if (bus_or_fail(call) && !script_audio::set_bus_ignores_time_scale(static_cast<uint32_t>(call.integer(0)), call.boolean(1))) {
        call.fail(VM_DEVICE_UNAVAILABLE);
      }
    }

    void play_clip(command_device&, device_call& call) {
      if (animation_or_fail(call) != nullptr) {
        script_animation::play(call.id(0), call.text(1));
      }
    }

    void stop_clip(command_device&, device_call& call) {
      if (animation_or_fail(call) != nullptr) {
        script_animation::stop(call.id(0));
      }
    }

    void clip_playing(command_device&, device_call& call) {
      const animation_component* animation = animation_or_fail(call);
      call.give_boolean(animation != nullptr && animation->playing);
    }

    void clip_time(command_device&, device_call& call) {
      const animation_component* animation = animation_or_fail(call);
      call.give_decimal(animation != nullptr ? static_cast<double>(animation->time) : 0.0);
    }

    void set_clip_time(command_device&, device_call& call) {
      if (animation_component* animation = animation_or_fail(call); animation != nullptr) {
        animation->time = static_cast<float>(call.decimal(1));
      }
    }

    void clip_length(command_device&, device_call& call) {
      call.give_decimal(animation_or_fail(call) != nullptr ? static_cast<double>(script_animation::length(call.id(0))) : 0.0);
    }

    /// a parameter of the object's graph set. said and failed with no graph running or
    ///  no parameter of that name
    void set_graph_value(device_call& call, const float value) {
      if (animation_or_fail(call) == nullptr) {
        return;
      }
      if (!script_animation::set_parameter(call.id(0), call.text(1), value)) {
        CORE_LOG_ERROR("[VM] the parameter '{}' was set on object {}, whose animation has no graph running with a parameter of that name", call.text(1), call.id(0));
        call.fail(VM_BAD_ARGUMENT);
      }
    }

    opt<float> graph_value(device_call& call) {
      if (animation_or_fail(call) == nullptr) {
        return std::nullopt;
      }
      const opt<float> value = script_animation::parameter(call.id(0), call.text(1));
      if (!value.has_value()) {
        CORE_LOG_ERROR("[VM] the parameter '{}' was read from object {}, whose animation has no graph running with a parameter of that name", call.text(1), call.id(0));
        call.fail(VM_BAD_ARGUMENT);
      }
      return value;
    }

    void set_graph_number(command_device&, device_call& call) {
      set_graph_value(call, static_cast<float>(call.decimal(2)));
    }

    void graph_number(command_device&, device_call& call) {
      call.give_decimal(static_cast<double>(graph_value(call).value_or(0.f)));
    }

    void set_graph_flag(command_device&, device_call& call) {
      set_graph_value(call, call.boolean(2) ? 1.f : 0.f);
    }

    void graph_flag(command_device&, device_call& call) {
      call.give_boolean(graph_value(call).value_or(0.f) != 0.f);
    }

    void raise_graph_trigger(command_device&, device_call& call) {
      set_graph_value(call, 1.f);
    }

    /// with no graph running these three are no error: it is in no state
    void graph_state(command_device&, device_call& call) {
      call.give_text(animation_or_fail(call) != nullptr ? std::string{ script_animation::state(call.id(0)) } : std::string{});
    }

    void graph_state_progress(command_device&, device_call& call) {
      const graph_player* player = animation_or_fail(call) != nullptr ? script_animation::graph_of(call.id(0)) : nullptr;
      call.give_decimal(player != nullptr ? static_cast<double>(player->phase()) : 0.0);
    }

    void graph_in_transition(command_device&, device_call& call) {
      const graph_player* player = animation_or_fail(call) != nullptr ? script_animation::graph_of(call.id(0)) : nullptr;
      call.give_boolean(player != nullptr && player->in_transition());
    }

    void graph_go_to(command_device&, device_call& call) {
      if (animation_or_fail(call) == nullptr) {
        return;
      }
      if (!script_animation::go_to(call.id(0), call.text(1), static_cast<float>(call.decimal(2)))) {
        CORE_LOG_ERROR("[VM] object {} was sent to the state '{}', and its animation has no graph running with a state of that name", call.id(0), call.text(1));
        call.fail(VM_BAD_ARGUMENT);
      }
    }

    constexpr value_descriptor kNothing = { dk::NOTHING, "nothing" };
    constexpr value_descriptor kSeconds = { dk::DECIMAL, "seconds" };
    constexpr value_descriptor kNumber = { dk::DECIMAL, "number" };
    constexpr value_descriptor kPart = { dk::DECIMAL, "part" };
    constexpr value_descriptor kStateName = { dk::TEXT, "state" };
    constexpr value_descriptor kFlag = { dk::BOOLEAN, "flag" };
    constexpr value_descriptor kVolume = { dk::DECIMAL, "volume" };

    constexpr value_descriptor kObject[] = { { dk::OBJECT, "object" } };
    constexpr value_descriptor kObjectSeconds[] = { { dk::OBJECT, "object" }, { dk::DECIMAL, "seconds" } };
    constexpr value_descriptor kObjectClip[] = { { dk::OBJECT, "object" }, { dk::TEXT, "clip" } };
    constexpr value_descriptor kObjectParameter[] = { { dk::OBJECT, "object" }, { dk::TEXT, "parameter" } };
    constexpr value_descriptor kObjectParameterNumber[] = { { dk::OBJECT, "object" }, { dk::TEXT, "parameter" }, { dk::DECIMAL, "number" } };
    constexpr value_descriptor kObjectParameterFlag[] = { { dk::OBJECT, "object" }, { dk::TEXT, "parameter" }, { dk::BOOLEAN, "flag" } };
    constexpr value_descriptor kObjectStateSeconds[] = { { dk::OBJECT, "object" }, { dk::TEXT, "state" }, { dk::DECIMAL, "seconds" } };
    constexpr value_descriptor kBus[] = { { dk::INTEGER, "bus", "AudioBus" } };
    constexpr value_descriptor kBusVolume[] = { { dk::INTEGER, "bus", "AudioBus" }, { dk::DECIMAL, "volume" } };
    constexpr value_descriptor kBusIgnores[] = { { dk::INTEGER, "bus", "AudioBus" }, { dk::BOOLEAN, "ignores" } };
    constexpr value_descriptor kOneShot[] = {
      { dk::ASSET, "clip" },
      { dk::VEC3, "position" },
      { dk::DECIMAL, "volume" },
      { dk::DECIMAL, "pitch" },
      { dk::INTEGER, "bus", "AudioBus" },
      { dk::BOOLEAN, "ignore_time_scale" },
    };

    // clang-format off
    constexpr function_descriptor kAudioFunctions[] = {
      { ad::PLAY,                       "play",                       kObject,        kNothing, &play,                       VM_SE_WRITES_HOST },
      { ad::STOP,                       "stop",                       kObject,        kNothing, &stop,                       VM_SE_WRITES_HOST },
      { ad::PAUSE,                      "pause",                      kObject,        kNothing, &set_paused<true>,           VM_SE_WRITES_HOST },
      { ad::RESUME,                     "resume",                     kObject,        kNothing, &set_paused<false>,          VM_SE_WRITES_HOST },
      { ad::PLAYING,                    "playing",                    kObject,        kFlag,    &playing,                    VM_SE_READS_HOST },
      { ad::PAUSED,                     "paused",                     kObject,        kFlag,    &paused,                     VM_SE_READS_HOST },
      { ad::TIME,                       "time",                       kObject,        kSeconds, &time,                       VM_SE_READS_HOST },
      { ad::SET_TIME,                   "set_time",                   kObjectSeconds, kNothing, &set_time,                   VM_SE_WRITES_HOST },
      { ad::LENGTH,                     "length",                     kObject,        kSeconds, &length,                     VM_SE_READS_HOST },
      { ad::STOP_ALL,                   "stop_all",                   {},             kNothing, &stop_all,                   VM_SE_WRITES_HOST },
      { ad::PLAY_ONE_SHOT,              "play_one_shot",              kOneShot,       kNothing, &play_one_shot,              VM_SE_WRITES_HOST },
      { ad::BUS_VOLUME,                 "bus_volume",                 kBus,           kVolume,  &bus_volume,                 VM_SE_READS_HOST },
      { ad::SET_BUS_VOLUME,             "set_bus_volume",             kBusVolume,     kNothing, &set_bus_volume,             VM_SE_WRITES_HOST },
      { ad::BUS_IGNORES_TIME_SCALE,     "bus_ignores_time_scale",     kBus,           kFlag,    &bus_ignores_time_scale,     VM_SE_READS_HOST },
      { ad::SET_BUS_IGNORES_TIME_SCALE, "set_bus_ignores_time_scale", kBusIgnores,    kNothing, &set_bus_ignores_time_scale, VM_SE_WRITES_HOST },
    };

    constexpr function_descriptor kAnimationFunctions[] = {
      { nd::PLAY,     "play",     kObjectClip,    kNothing, &play_clip,     VM_SE_WRITES_HOST },
      { nd::STOP,     "stop",     kObject,        kNothing, &stop_clip,     VM_SE_WRITES_HOST },
      { nd::PLAYING,  "playing",  kObject,        kFlag,    &clip_playing,  VM_SE_READS_HOST },
      { nd::TIME,     "time",     kObject,        kSeconds, &clip_time,     VM_SE_READS_HOST },
      { nd::SET_TIME, "set_time", kObjectSeconds, kNothing, &set_clip_time, VM_SE_WRITES_HOST },
      { nd::LENGTH,   "length",   kObject,        kSeconds, &clip_length,   VM_SE_READS_HOST },
      { nd::SET_NUMBER,     "set_number",     kObjectParameterNumber, kNothing,   &set_graph_number,     VM_SE_WRITES_HOST },
      { nd::NUMBER,         "number",         kObjectParameter,       kNumber,    &graph_number,         VM_SE_READS_HOST },
      { nd::SET_FLAG,       "set_flag",       kObjectParameterFlag,   kNothing,   &set_graph_flag,       VM_SE_WRITES_HOST },
      { nd::FLAG,           "flag",           kObjectParameter,       kFlag,      &graph_flag,           VM_SE_READS_HOST },
      { nd::TRIGGER,        "trigger",        kObjectParameter,       kNothing,   &raise_graph_trigger,  VM_SE_WRITES_HOST },
      { nd::STATE,          "state",          kObject,                kStateName, &graph_state,          VM_SE_READS_HOST },
      { nd::STATE_PROGRESS, "state_progress", kObject,                kPart,      &graph_state_progress, VM_SE_READS_HOST },
      { nd::IN_TRANSITION,  "in_transition",  kObject,                kFlag,      &graph_in_transition,  VM_SE_READS_HOST },
      { nd::GO_TO,          "go_to",          kObjectStateSeconds,    kNothing,   &graph_go_to,          VM_SE_WRITES_HOST },
    };
    // clang-format on

  }  // namespace

  std::span<const function_descriptor> audio_device::functions() const {
    return kAudioFunctions;
  }

  std::span<const function_descriptor> animation_device::functions() const {
    return kAnimationFunctions;
  }

}  // namespace other
