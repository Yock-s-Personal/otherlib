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
