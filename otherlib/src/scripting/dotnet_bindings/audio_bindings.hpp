/**
 * \file scripting/dotnet_bindings/audio_bindings.hpp
 * what C# asks of a source's place in its clip, of every sound at once, of a bus's mark,
 * and of an animation's length (Other.Audio, AudioSourceComponent, AnimationComponent)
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
