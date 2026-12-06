/**
 * \file scripting/dotnet_bindings/audio_bindings.cpp
 **/
#include "scripting/dotnet_bindings/audio_bindings.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <ranges>
#include <span>
#include <string>
#include <string_view>

#include "core/fnv.hpp"
#include "core/logger.hpp"
#include "core/profiler.hpp"
#include "file/path_helpers.hpp"
#include "serialization/animation_serializer.hpp"

#include "model/animation_clip.hpp"
#include "model/skeleton.hpp"

#include "object/animation_component.hpp"

#include "scripting/main_thread_only.hpp"
#include "scripting/script_assets.hpp"
#include "scripting/script_audio.hpp"

#include "asset/asset.hpp"
#include "asset/asset_handler.hpp"
#include "audio/audio_clip.hpp"
#include "audio/audio_import.hpp"

namespace other {
  namespace bindings {
    namespace {

      std::string_view text_of(const char* text) {
        return text != nullptr ? std::string_view{ text } : std::string_view{};
      }

      /// a sound read for a script, kept until the script has taken its samples
      audio_clip& read_clip() {
        static audio_clip clip;
        return clip;
      }

      /// a joint's place as a script gives and takes it: a position, a rotation as
      ///  x y z w, a scale
      constexpr size_t kPlaceNumbers = 10;
      constexpr int32_t kHeldPosition = 1;
      constexpr int32_t kHeldRotation = 2;
      constexpr int32_t kHeldScale = 4;

      /// the joint of that number in the object's model; null for what is none
      const joint* joint_of(const natural_t object_id, const int32_t bone) {
        const skeleton* skel = script_animation::skeleton_of(object_id);
        return skel != nullptr && bone >= 0 && static_cast<size_t>(bone) < skel->joints.size() ? &skel->joints[bone] : nullptr;
      }

      /// a rotation of no length turns nothing
      glm::quat turn_of(const float x, const float y, const float z, const float w) {
        const glm::quat turn{ w, x, y, z };
        return glm::dot(turn, turn) > 0.f ? glm::normalize(turn) : glm::quat{ 1.f, 0.f, 0.f, 0.f };
      }

    }  // namespace

    const char* native_audio_clip_path(const char* name) {
      const asset_handler* assets = script_assets::handler();
      const std::string_view named = text_of(name);
      return returned_string(assets != nullptr && !named.empty() ? assets->memory_asset_path(asset::AUDIO, named) : std::string{});
    }

    natural_t native_audio_clip_apply(const char* name, const int32_t channels, const int32_t sample_rate, const float* samples, const int32_t frame_count, const float gain, const int32_t loop_start, const int32_t loop_end) {
      ASSERT_MAIN_THREAD();
      PROFILE_SECTION("bindings::native_audio_clip_apply");
      const std::string_view named = text_of(name);
      asset_handler* assets = script_assets::handler();
      if (assets == nullptr || named.empty() || samples == nullptr || channels <= 0 || sample_rate <= 0 || frame_count <= 0) {
        return 0;
      }

      audio_clip clip{};
      clip.channels = static_cast<uint32_t>(channels);
      clip.sample_rate = static_cast<uint32_t>(sample_rate);
      clip.frames = static_cast<uint64_t>(frame_count);
      clip.default_gain = std::max(gain, 0.f);
      /// a loop that is no part of the clip is all of the clip, which is no region at all
      const int32_t start = std::clamp(loop_start, 0, frame_count);
      const int32_t end = loop_end <= 0 ? frame_count : std::min(loop_end, frame_count);
      if (end > start && (start > 0 || end < frame_count)) {
        clip.loop = { .start_frame = static_cast<uint64_t>(start), .end_frame = static_cast<uint64_t>(end) };
      }
      clip.pcm.assign(samples, samples + static_cast<size_t>(frame_count) * static_cast<size_t>(channels));
      return assets->add_audio_asset(std::string{ named }, std::move(clip));
    }

    nbool32 native_audio_clip_read_file(const char* path, int32_t* out_channels, int32_t* out_sample_rate, int32_t* out_frames) {
      ASSERT_MAIN_THREAD();
      PROFILE_SECTION("bindings::native_audio_clip_read_file");
      OTHER_ASSERT(out_channels != nullptr && out_sample_rate != nullptr && out_frames != nullptr, "A sound read for a script is given where its shape goes.");
      *out_channels = 0;
      *out_sample_rate = 0;
      *out_frames = 0;
      const std::string_view asked = text_of(path);
      const asset_path found = find_asset_path(asked);
      if (!found.found()) {
        CORE_LOG_ERROR("No sound was read for a clip: the path '{}' {}", asked, found.problem.empty() ? std::string{ "leads nowhere" } : found.problem);
        return false;
      }

      audio_import_result read = import_audio(found.resolved, true);
      if (!read.success()) {
        CORE_LOG_ERROR("No sound was read for a clip: {}", read.error);
        return false;
      }
      if (read.clip->pcm.size() > static_cast<size_t>(std::numeric_limits<int32_t>::max())) {
        CORE_LOG_ERROR("No sound was read for a clip: '{}' has {} samples, more than a script can hold at once.", asked, read.clip->pcm.size());
        return false;
      }
      read_clip() = std::move(*read.clip);
      *out_channels = static_cast<int32_t>(read_clip().channels);
      *out_sample_rate = static_cast<int32_t>(read_clip().sample_rate);
      *out_frames = static_cast<int32_t>(read_clip().pcm.size() / read_clip().channels);
      return true;
    }

    void native_audio_clip_take_read(float* out_samples, const int32_t sample_count) {
      ASSERT_MAIN_THREAD();
      audio_clip& clip = read_clip();
      if (out_samples != nullptr && sample_count > 0 && static_cast<size_t>(sample_count) == clip.pcm.size()) {
        std::memcpy(out_samples, clip.pcm.data(), clip.pcm.size() * sizeof(float));
      }
      clip = {};
    }

    nbool32 native_audio_clip_release(const natural_t asset_id) {
      ASSERT_MAIN_THREAD();
      asset_handler* assets = script_assets::handler();
      const asset* held = assets != nullptr && asset_id != 0 ? assets->get_asset(asset_id) : nullptr;
      /// a file's sound is let go by what holds it
      if (held == nullptr || held->asset_type != asset::AUDIO || !held->load_path.empty()) {
        return false;
      }
      assets->unload_asset(asset_id);
      return true;
    }

    float native_audio_clip_length(const char* path) {
      ASSERT_MAIN_THREAD();
      const std::string_view asked = text_of(path);
      if (asked.empty()) {
        return 0.f;
      }
      const natural_t clip = script_assets::of_path(asked, asset::AUDIO);
      return clip != 0 ? script_audio::clip_length(clip) : 0.f;
    }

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

    int32_t native_animation_bone_count(const natural_t object_id) {
      ASSERT_MAIN_THREAD();
      const skeleton* skel = script_animation::skeleton_of(object_id);
      return skel != nullptr ? static_cast<int32_t>(skel->joints.size()) : 0;
    }

    int32_t native_animation_find_bone(const natural_t object_id, const char* name) {
      ASSERT_MAIN_THREAD();
      const skeleton* skel = script_animation::skeleton_of(object_id);
      return skel != nullptr ? skel->find_joint(FNV(text_of(name))) : -1;
    }

    const char* native_animation_bone_name(const natural_t object_id, const int32_t bone) {
      ASSERT_MAIN_THREAD();
      const joint* found = joint_of(object_id, bone);
      return returned_string(found != nullptr ? std::string_view{ found->name } : std::string_view{});
    }

    int32_t native_animation_bone_parent(const natural_t object_id, const int32_t bone) {
      ASSERT_MAIN_THREAD();
      const joint* found = joint_of(object_id, bone);
      return found != nullptr ? found->parent : -1;
    }

    nbool32 native_animation_bone_get(const natural_t object_id, const int32_t bone, const nbool32 in_world, float* out_place) {
      ASSERT_MAIN_THREAD();
      OTHER_ASSERT(out_place != nullptr, "A bone's place is given somewhere to go.");
      glm::vec3 position{ 0.f };
      glm::quat rotation{ 1.f, 0.f, 0.f, 0.f };
      glm::vec3 scale{ 1.f };
      const bool found = script_animation::bone_place(object_id, bone, in_world != 0, position, rotation, scale);
      const float place[kPlaceNumbers] = { position.x, position.y, position.z, rotation.x, rotation.y, rotation.z, rotation.w, scale.x, scale.y, scale.z };
      std::copy_n(place, kPlaceNumbers, out_place);
      return found ? 1 : 0;
    }

    nbool32 native_animation_bone_hold(const natural_t object_id, const int32_t bone, const int32_t parts, const float* place, const float weight) {
      ASSERT_MAIN_THREAD();
      /// a number that is none would be in every pose from here on
      if (place == nullptr || (parts & (kHeldPosition | kHeldRotation | kHeldScale)) == 0 || !std::isfinite(weight) || !std::all_of(place, place + kPlaceNumbers, [](const float number) -> bool { return std::isfinite(number); })) {
        return 0;
      }
      const joint_hold held{
        .position_held = (parts & kHeldPosition) != 0,
        .rotation_held = (parts & kHeldRotation) != 0,
        .scale_held = (parts & kHeldScale) != 0,
        .position = { place[0], place[1], place[2] },
        .rotation = turn_of(place[3], place[4], place[5], place[6]),
        .scale = { place[7], place[8], place[9] },
        .weight = weight,
      };
      return script_animation::hold_bone(object_id, bone, held) ? 1 : 0;
    }

    nbool32 native_animation_bone_release(const natural_t object_id, const int32_t bone) {
      ASSERT_MAIN_THREAD();
      return script_animation::release_bone(object_id, bone) ? 1 : 0;
    }

    const char* native_animation_clip_path(const char* name) {
      const asset_handler* assets = script_assets::handler();
      const std::string_view named = text_of(name);
      return returned_string(assets != nullptr && !named.empty() ? assets->memory_asset_path(asset::ANIMATION, named) : std::string{});
    }

    namespace {

      /// the clip a script's keys are. none, with why in the log, when no key is one a
      ///  bone can be given
      opt<animation_clip> clip_of_keys(const std::string_view named, const float duration, const char* bones, const raw_clip_key* keys, const int32_t key_count) {
        animation_clip clip{};
        for (const auto line : std::views::split(text_of(bones), '\n')) {
          const std::string_view bone{ line.begin(), line.end() };
          clip.joint_tracks.push_back({ .joint_name_hash = FNV(bone), .joint_name = std::string{ bone } });
        }

        float last = 0.f;
        size_t taken = 0;
        for (const raw_clip_key& key : std::span<const raw_clip_key>{ keys, static_cast<size_t>(key_count) }) {
          const bool numbers = std::isfinite(key.time) && std::ranges::all_of(key.value, [](const float number) -> bool { return std::isfinite(number); });
          if (!numbers || key.time < 0.f || key.bone < 0 || static_cast<size_t>(key.bone) >= clip.joint_tracks.size()) {
            continue;
          }
          joint_track& track = clip.joint_tracks[key.bone];
          switch (key.part) {
            case 0: track.position_keyframes.push_back({ key.time, glm::vec3{ key.value[0], key.value[1], key.value[2] } }); break;
            case 1: track.rotation_keyframes.push_back({ key.time, turn_of(key.value[0], key.value[1], key.value[2], key.value[3]) }); break;
            case 2: track.scale_keyframes.push_back({ key.time, glm::vec3{ key.value[0], key.value[1], key.value[2] } }); break;
            default: continue;
          }
          last = std::max(last, key.time);
          ++taken;
        }
        if (taken == 0) {
          CORE_LOG_ERROR("Animation clip '{}' is not made: none of its {} keys is one a bone can be given.", named, key_count);
          return std::nullopt;
        }
        /// a clip is sampled between the keys either side of a time: a script may add them in any order
        for (joint_track& track : clip.joint_tracks) {
          std::ranges::stable_sort(track.position_keyframes, {}, &keyframe<glm::vec3>::t);
          std::ranges::stable_sort(track.rotation_keyframes, {}, &keyframe<glm::quat>::t);
          std::ranges::stable_sort(track.scale_keyframes, {}, &keyframe<glm::vec3>::t);
        }
        clip.duration = std::isfinite(duration) && duration > 0.f ? duration : last;
        return clip;
      }

    }  // namespace

    natural_t native_animation_clip_apply(const char* name, const float duration, const char* bones, const raw_clip_key* keys, const int32_t key_count) {
      ASSERT_MAIN_THREAD();
      PROFILE_SECTION("bindings::native_animation_clip_apply");
      const std::string_view named = text_of(name);
      asset_handler* assets = script_assets::handler();
      if (assets == nullptr || named.empty() || keys == nullptr || key_count <= 0) {
        return 0;
      }
      opt<animation_clip> clip = clip_of_keys(named, duration, bones, keys, key_count);
      return clip.has_value() ? assets->add_animation_asset(std::string{ named }, std::move(*clip)) : 0;
    }

    const char* native_animation_clip_save(const char* name, const float duration, const char* bones, const raw_clip_key* keys, const int32_t key_count, const char* path) {
      ASSERT_MAIN_THREAD();
      PROFILE_SECTION("bindings::native_animation_clip_save");
      const std::string_view named = text_of(name);
      if (named.empty() || keys == nullptr || key_count <= 0) {
        return returned_string("The clip has no keys.");
      }
      opt<animation_clip> clip = clip_of_keys(named, duration, bones, keys, key_count);
      if (!clip.has_value()) {
        return returned_string("None of the clip's keys is one a bone can be given.");
      }
      clip->name = std::string{ named };
      const ostd::vector<uint8_t> bytes = serialization::serialize_animation_clip(*clip);
      return returned_string(script_assets::write_file(text_of(path), bytes));
    }

    nbool32 native_animation_clip_release(const natural_t asset_id) {
      ASSERT_MAIN_THREAD();
      asset_handler* assets = script_assets::handler();
      const asset* held = assets != nullptr && asset_id != 0 ? assets->get_asset(asset_id) : nullptr;
      /// a file's clip is let go by what holds it
      if (held == nullptr || held->asset_type != asset::ANIMATION || !held->load_path.empty()) {
        return false;
      }
      assets->unload_asset(asset_id);
      return true;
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
