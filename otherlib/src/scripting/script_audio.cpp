/**
 * \file scripting/script_audio.cpp
 **/
#include "scripting/script_audio.hpp"

#include <algorithm>
#include <format>

#include "core/profiler.hpp"
#include "math/matrix.hpp"

#include "model/animation_clip.hpp"
#include "model/model_source.hpp"
#include "renderer/renderer_backend.hpp"

#include "object/animation_component.hpp"
#include "object/audio_source_component.hpp"
#include "object/render_component.hpp"
#include "scene/scene.hpp"

#include "driver/systems/audio_system.hpp"
#include "scripting/other_abi.hpp"
#include "scripting/script_assets.hpp"

#include "asset/asset_handler.hpp"
#include "audio/audio_environment.hpp"

namespace other {
  namespace detail {
    namespace {

      audio_environment* audio_for_bindings = nullptr;
      natural_t (*clip_of_asset_for_bindings)(natural_t) = nullptr;

    }  // namespace

    void set_audio_for_bindings(audio_environment* env, natural_t (*clip_of_asset)(natural_t)) {
      audio_for_bindings = env;
      clip_of_asset_for_bindings = clip_of_asset;
    }

  }  // namespace detail

  namespace script_audio {
    namespace {

      audio_environment* environment() {
        return detail::audio_for_bindings != nullptr ? detail::audio_for_bindings : scene_audio::environment();
      }

      /// the audio that runs, or none: where the engine has no sound, and before it is started
      audio_environment* running() {
        audio_environment* env = environment();
        return env != nullptr && env->is_initialized() ? env : nullptr;
      }

      natural_t hash_of(const natural_t asset_id) {
        if (detail::clip_of_asset_for_bindings != nullptr) {
          return detail::clip_of_asset_for_bindings(asset_id);
        }
        const asset_handler* assets = script_assets::handler();
        return assets != nullptr && asset_id != 0 ? assets->get_asset_hash(asset_id) : 0;
      }

    }  // namespace

    audio_source_component* source_of(const natural_t object) {
      scene* active = abi::oe_scene_or_none();
      return active != nullptr && active->has_object(object) ? active->try_get_component<audio_source_component>(object) : nullptr;
    }

    bool play(const natural_t object) {
      audio_source_component* source = source_of(object);
      if (source == nullptr) {
        return false;
      }
      source->playing = true;
      source->paused = false;
      return true;
    }

    bool stop(const natural_t object) {
      audio_source_component* source = source_of(object);
      if (source == nullptr) {
        return false;
      }
      source->playing = false;
      source->paused = false;
      source->seek_to = -1.f;
      return true;
    }

    bool set_paused(const natural_t object, const bool paused) {
      audio_source_component* source = source_of(object);
      if (source == nullptr) {
        return false;
      }
      source->paused = paused;
      return true;
    }

    float seconds(const natural_t object) {
      scene* active = abi::oe_scene_or_none();
      return active != nullptr && active->has_object(object) ? scene_audio::seconds_of(*active, object, running()) : 0.f;
    }

    bool seek(const natural_t object, const float seconds) {
      scene* active = abi::oe_scene_or_none();
      return active != nullptr && active->has_object(object) && scene_audio::seek(*active, object, seconds);
    }

    float length(const natural_t object) {
      scene* active = abi::oe_scene_or_none();
      if (active == nullptr || !active->has_object(object)) {
        return 0.f;
      }
      return scene_audio::length_of(*active, object, running(), [](const natural_t asset_id) -> natural_t { return hash_of(asset_id); });
    }

    float clip_length(const natural_t clip) {
      const audio_environment* env = running();
      const natural_t clip_hash = hash_of(clip);
      return env != nullptr && clip_hash != 0 ? env->clip_seconds(clip_hash) : 0.f;
    }

    void stop_all() {
      scene_audio::stop_all(abi::oe_scene_or_none(), running());
    }

    bool is_bus(const uint32_t bus) {
      return bus < static_cast<uint32_t>(audio_bus::NUM_BUSES);
    }

    bool play_one_shot(const one_shot& sound, std::string* why) {
      PROFILE_SECTION("script_audio::play_one_shot");
      const auto refused = [why](std::string said) -> bool {
        if (why != nullptr) {
          *why = std::move(said);
        }
        return false;
      };
      if (!is_bus(sound.bus)) {
        return refused(std::format("{} is no bus", sound.bus));
      }
      const natural_t clip_hash = hash_of(sound.clip);
      if (clip_hash == 0) {
        return refused(std::format("{} is no asset", sound.clip));
      }
      audio_environment* env = running();
      if (env == nullptr) {
        return true;
      }
      if (env->get_clip(clip_hash) == nullptr) {
        return refused("the clip is not loaded yet, or is no sound");
      }

      voice_params params{};
      params.clip_hash = clip_hash;
      params.volume = sound.volume;
      params.pitch = sound.pitch;
      params.bus = static_cast<audio_bus>(sound.bus);
      params.spatial = true;
      params.position = sound.position;
      params.ignore_time_scale = sound.ignore_time_scale;
      env->play_one_shot(params);
      return true;
    }

    float bus_volume(const uint32_t bus) {
      const audio_environment* env = environment();
      return env != nullptr && is_bus(bus) ? env->bus_volume(static_cast<audio_bus>(bus)) : 0.f;
    }

    bool set_bus_volume(const uint32_t bus, const float volume) {
      audio_environment* env = environment();
      if (env == nullptr || !is_bus(bus)) {
        return false;
      }
      env->set_bus_volume(static_cast<audio_bus>(bus), volume);
      return true;
    }

    bool bus_ignores_time_scale(const uint32_t bus) {
      const audio_environment* env = environment();
      return env != nullptr && is_bus(bus) && env->bus_outside_time_scale(static_cast<audio_bus>(bus));
    }

    bool set_bus_ignores_time_scale(const uint32_t bus, const bool ignores) {
      audio_environment* env = environment();
      if (env == nullptr || !is_bus(bus)) {
        return false;
      }
      env->set_bus_outside_time_scale(static_cast<audio_bus>(bus), ignores);
      return true;
    }

  }  // namespace script_audio

  namespace script_animation {

    animation_component* animation_of(const natural_t object) {
      scene* active = abi::oe_scene_or_none();
      return active != nullptr && active->has_object(object) ? active->try_get_component<animation_component>(object) : nullptr;
    }

    bool play(const natural_t object, const std::string_view clip) {
      animation_component* animation = animation_of(object);
      if (animation == nullptr) {
        return false;
      }
      if (!clip.empty()) {
        animation->animation_asset_id = 0;
        animation->clip_name = clip;
      }
      animation->time = 0.f;
      animation->playing = true;
      return true;
    }

    bool stop(const natural_t object) {
      animation_component* animation = animation_of(object);
      if (animation == nullptr) {
        return false;
      }
      animation->playing = false;
      return true;
    }

    float length(const natural_t object) {
      const animation_component* animation = animation_of(object);
      if (animation == nullptr) {
        return 0.f;
      }
      /// the tick finds the clip; before the first one, and for a clip named since, it is
      ///  found here the same way
      if (animation->animation_asset_id != 0) {
        const asset_handler* assets = script_assets::handler();
        if (assets == nullptr || !assets->asset_exists(animation->animation_asset_id) || subsystem<renderer_backend>::inert) {
          return 0.f;
        }
        const animation_clip* clip = subsystem<renderer_backend>::get()->get_animation(assets->get_asset_hash(animation->animation_asset_id));
        return clip != nullptr ? clip->duration : 0.f;
      }
      const render_component* render = abi::oe_scene_or_none()->try_get_component<render_component>(object);
      if (render == nullptr || render->obj_model.source == nullptr || animation->clip_name.empty()) {
        return 0.f;
      }
      const animation_clip* clip = render->obj_model.source->find_clip(animation->clip_name);
      return clip != nullptr ? clip->duration : 0.f;
    }

    graph_player* graph_of(const natural_t object) {
      scene* active = abi::oe_scene_or_none();
      asset_handler* assets = script_assets::handler();
      return active != nullptr && assets != nullptr ? active->running_graph(object, *assets) : nullptr;
    }

    std::string_view state(const natural_t object) {
      const graph_player* player = graph_of(object);
      return player != nullptr && player->state() >= 0 ? std::string_view{ player->graph()->states[player->state()].name } : std::string_view{};
    }

    bool set_parameter(const natural_t object, const std::string_view parameter, const float value) {
      graph_player* player = graph_of(object);
      return player != nullptr && player->set(parameter, value);
    }

    opt<float> parameter(const natural_t object, const std::string_view parameter) {
      const graph_player* player = graph_of(object);
      return player != nullptr ? player->value(parameter) : std::nullopt;
    }

    bool go_to(const natural_t object, const std::string_view state, const float seconds) {
      graph_player* player = graph_of(object);
      return player != nullptr && player->go_to(state, seconds);
    }

    const skeleton* skeleton_of(const natural_t object) {
      if (animation_of(object) == nullptr) {
        return nullptr;
      }
      const render_component* render = abi::oe_scene_or_none()->try_get_component<render_component>(object);
      if (render == nullptr || render->obj_model.source == nullptr) {
        return nullptr;
      }
      const skeleton& skel = render->obj_model.source->source_data().skel;
      return skel.empty() ? nullptr : &skel;
    }

    bool bone_place(const natural_t object, const int32_t bone, const bool in_world, glm::vec3& position, glm::quat& rotation, glm::vec3& scale) {
      const skeleton* skel = skeleton_of(object);
      if (skel == nullptr || bone < 0 || static_cast<size_t>(bone) >= skel->joints.size()) {
        return false;
      }
      /// no tick has posed this model yet: it stands as it was made
      pose bind;
      const pose* posed = &animation_of(object)->working_pose;
      if (posed->size() != skel->joints.size()) {
        bind.reset_to_bind(*skel);
        posed = &bind;
      }
      if (!in_world) {
        position = posed->positions[bone];
        rotation = posed->rotations[bone];
        scale = posed->scales[bone];
        return true;
      }
      /// a model is drawn by its object's transform alone
      const glm::mat4 world = multiply_affine(abi::oe_scene_or_none()->get_world_transform(object), joint_model_transform(*skel, *posed, static_cast<size_t>(bone)));
      decompose_mat4(world, position, rotation, scale);
      return true;
    }

    bool hold_bone(const natural_t object, const int32_t bone, const joint_hold& held) {
      const skeleton* skel = skeleton_of(object);
      if (skel == nullptr || bone < 0 || static_cast<size_t>(bone) >= skel->joints.size()) {
        return false;
      }
      ostd::vector<joint_hold>& holds = animation_of(object)->held_joints;
      const natural_t joint = skel->joints[bone].name_hash;
      auto kept = std::ranges::find(holds, joint, &joint_hold::joint_name_hash);
      if (kept == holds.end()) {
        holds.push_back({ .joint_name_hash = joint });
        kept = holds.end() - 1;
      }
      if (held.position_held) {
        kept->position_held = true;
        kept->position = held.position;
      }
      if (held.rotation_held) {
        kept->rotation_held = true;
        kept->rotation = held.rotation;
      }
      if (held.scale_held) {
        kept->scale_held = true;
        kept->scale = held.scale;
      }
      kept->weight = held.weight;
      return true;
    }

    bool release_bone(const natural_t object, const int32_t bone) {
      animation_component* animation = animation_of(object);
      if (animation == nullptr) {
        return false;
      }
      if (bone < 0) {
        const bool any = !animation->held_joints.empty();
        animation->held_joints.clear();
        return any;
      }
      const skeleton* skel = skeleton_of(object);
      if (skel == nullptr || static_cast<size_t>(bone) >= skel->joints.size()) {
        return false;
      }
      const natural_t joint = skel->joints[bone].name_hash;
      return std::erase_if(animation->held_joints, [joint](const joint_hold& held) -> bool { return held.joint_name_hash == joint; }) > 0;
    }

  }  // namespace script_animation
}  // namespace other
