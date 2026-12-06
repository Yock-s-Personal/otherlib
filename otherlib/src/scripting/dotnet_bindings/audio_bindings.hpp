/**
 * \file scripting/dotnet_bindings/audio_bindings.hpp
 * what C# asks of a source's place in its clip, of every sound at once, of a bus's mark,
 * of a sound made from samples, and of an animation's length (Other.Audio, AudioClip,
 * AudioSourceComponent, AnimationComponent)
 **/
#ifndef OTHERLIB_SCRIPTING_DOTNET_BINDINGS_AUDIO_BINDINGS_HPP
#define OTHERLIB_SCRIPTING_DOTNET_BINDINGS_AUDIO_BINDINGS_HPP

#include "core/defines.hpp"

#include "dotnet/types.hpp"

namespace other {
  namespace bindings {

    /// seconds. 0 for an object with no source, and a length of 0 while its clip is not loaded
    float native_audio_source_time(natural_t object_id);
    void native_audio_source_set_time(natural_t object_id, float seconds);
    float native_audio_source_length(natural_t object_id);

    void native_audio_stop_all();
    /// a clip a script holds, played once at x y z. false when nothing was played
    nbool32 native_audio_play_one_shot_asset(natural_t clip, const float* at, float volume, float pitch, uint32_t bus, nbool32 ignore_time_scale);

    nbool32 native_audio_bus_ignores_time_scale(uint32_t bus);
    void native_audio_set_bus_ignores_time_scale(uint32_t bus, nbool32 ignores);

    /// the path a sound of that name is held under, made or not
    const char* native_audio_clip_path(const char* name);
    /// interleaved floats, frame_count frames of channels each. the loop is in frames, and
    ///  an end of 0 is the clip's. the asset's id; 0 where no sound runs, or it was refused
    natural_t native_audio_clip_apply(const char* name, int32_t channels, int32_t sample_rate, const float* samples, int32_t frame_count, float gain, int32_t loop_start, int32_t loop_end);
    /// decodes a sound file whole, by a path read as any asset path is, and keeps its samples
    ///  for native_audio_clip_take_read. false, with why in the log, when there is no sound there
    nbool32 native_audio_clip_read_file(const char* path, int32_t* out_channels, int32_t* out_sample_rate, int32_t* out_frames);
    /// gives the samples last read and lets them go; nothing is given for another count
    void native_audio_clip_take_read(float* out_samples, int32_t sample_count);
    /// false for an asset that is no sound a script made
    nbool32 native_audio_clip_release(natural_t asset_id);
    /// a loaded clip's seconds, by its path, its load begun. 0 until it is loaded
    float native_audio_clip_length(const char* path);

    float native_animation_length(natural_t object_id);

    /// the joints of an object's model (scripting/script_audio.hpp): how many, one by its
    ///  name, its name and the one it hangs from. 0, -1 and "" where there is none
    int32_t native_animation_bone_count(natural_t object_id);
    int32_t native_animation_find_bone(natural_t object_id, const char* name);
    const char* native_animation_bone_name(natural_t object_id, int32_t bone);
    int32_t native_animation_bone_parent(natural_t object_id, int32_t bone);
    /// a place is ten numbers: a position, a rotation as x y z w, a scale
    nbool32 native_animation_bone_get(natural_t object_id, int32_t bone, nbool32 in_world, float* out_place);
    /// parts is 1 for the position, 2 for the rotation and 4 for the scale, added
    nbool32 native_animation_bone_hold(natural_t object_id, int32_t bone, int32_t parts, const float* place, float weight);
    /// a bone below 0 is all of them
    nbool32 native_animation_bone_release(natural_t object_id, int32_t bone);

    /// a key of a clip a script made, as C# lays it out
    struct raw_clip_key {
      int32_t bone = 0;  /// which of the names given with the keys
      int32_t part = 0;  /// 0 a position, 1 a rotation as x y z w, 2 a scale
      float time = 0.f;
      float value[4] = {};
    };
    static_assert(sizeof(raw_clip_key) == 28, "C# lays a key out as two ints and five floats");

    /// the path a clip of that name is held under, made or not
    const char* native_animation_clip_path(const char* name);
    /// bones are the names the keys count, a line each. a duration of 0 is to the last
    ///  key. the asset's id; 0 with no renderer, and for a clip with no key that counts
    natural_t native_animation_clip_apply(const char* name, float duration, const char* bones, const raw_clip_key* keys, int32_t key_count);
    /// false for an asset that is no clip a script made
    nbool32 native_animation_clip_release(natural_t asset_id);
    /// the clip those keys are, written as a clip's file (.oanim) at a path a script's file
    ///  is written by. nothing is made of it here. empty when it was written; otherwise why not
    const char* native_animation_clip_save(const char* name, float duration, const char* bones, const raw_clip_key* keys, int32_t key_count, const char* path);

    /// an animation's graph (scripting/script_audio.hpp). false, and nothing changed,
    ///  with no graph running or no parameter or state of that name
    nbool32 native_animation_graph_set(natural_t object_id, const char* parameter, float value);
    nbool32 native_animation_graph_value(natural_t object_id, const char* parameter, float* out);
    nbool32 native_animation_graph_go_to(natural_t object_id, const char* state, float seconds);
    /// the state it is in, how far through it from 0 to 1, and whether it is between two
    const char* native_animation_graph_state(natural_t object_id);
    float native_animation_graph_progress(natural_t object_id);
    nbool32 native_animation_graph_in_transition(natural_t object_id);
    /// the graph's path, and "" for none. setting "" takes the graph from the object
    const char* native_animation_graph_get_path(natural_t object_id);
    void native_animation_graph_set_path(natural_t object_id, const char* path);

  }  // namespace bindings
}  // namespace other

#endif  // OTHERLIB_SCRIPTING_DOTNET_BINDINGS_AUDIO_BINDINGS_HPP
