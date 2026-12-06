/**
 * \file scripting/script_audio.hpp
 *
 * the sound and the animation of the scene scripts are in, as a script asks them: a source
 * begun, held, moved to a place in its clip, a sound played once, a bus, a clip played
 * from its start. every script language asks these and nothing of its own
 **/
#ifndef OTHERLIB_SCRIPTING_SCRIPT_AUDIO_HPP
#define OTHERLIB_SCRIPTING_SCRIPT_AUDIO_HPP

#include <string>
#include <string_view>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "core/defines.hpp"

namespace other {

  struct audio_source_component;
  struct animation_component;
  class audio_environment;

  namespace detail {

    /// the sound a script asks of is the engine's, and a clip is found by its asset. where
    ///  no driver runs, which is the test suite, an audio of the test's own and its way
    ///  from an asset to a clip can be put in their place; null gives the engine's back
    void set_audio_for_bindings(audio_environment* env, natural_t (*clip_of_asset)(natural_t) = nullptr);

  }  // namespace detail

  namespace script_audio {

    /// the source of an object of the scene scripts are in. null where there is none
    audio_source_component* source_of(natural_t object);

    /// each is false for an object with no source. a source that is played is not paused,
    ///  and one that is stopped begins at its start when it is played again
    bool play(natural_t object);
    bool stop(natural_t object);
    bool set_paused(natural_t object, bool paused);

    /// where it has got to in its clip, in seconds, and how long the clip is. 0 for an
    ///  object with no source, and a length of 0 while the clip is not loaded
    float seconds(natural_t object);
    bool seek(natural_t object, float seconds);
    float length(natural_t object);
    /// how long a clip is, in seconds, by its asset. 0 while it is not loaded, and where
    ///  no sound runs
    float clip_length(natural_t clip);

    /// the scene's sounds, and never the editor's audition
    void stop_all();

    struct one_shot {
      natural_t clip = 0;
      glm::vec3 position = {};
      float volume = 1.f;
      float pitch = 1.f;
      uint32_t bus = 2;
      bool ignore_time_scale = false;
    };
    /// false with why when nothing was played: no such bus, no such clip, or one not
    ///  loaded yet. where no sound runs at all it is true and nothing is heard
    bool play_one_shot(const one_shot& sound, std::string* why = nullptr);

    bool is_bus(uint32_t bus);
    /// 0 and false for what is no bus
    float bus_volume(uint32_t bus);
    bool set_bus_volume(uint32_t bus, float volume);
    bool bus_ignores_time_scale(uint32_t bus);
    bool set_bus_ignores_time_scale(uint32_t bus, bool ignores);

  }  // namespace script_audio

  class graph_player;
  struct skeleton;
  struct joint_hold;

  namespace script_animation {

    animation_component* animation_of(natural_t object);

    /// a clip inside the object's model, by name, from its start. with no name, the clip
    ///  it has, from its start. false for an object with no animation
    bool play(natural_t object, const std::string_view clip);
    /// it stands where it is. nothing is told to have finished
    bool stop(natural_t object);
    /// how long its clip is, in seconds. 0 while the clip is not known
    float length(natural_t object);

    /// the object's player on its graph, begun if it was not. null for an object with no
    ///  graph, one whose graph is not loaded, and a scene that does not play
    graph_player* graph_of(natural_t object);
    /// the name of the state its graph is in. empty with no graph running
    std::string_view state(natural_t object);
    /// a parameter of its graph set, and a trigger raised by a value that is not 0. false
    ///  with no graph running or no parameter of that name
    bool set_parameter(natural_t object, std::string_view parameter, float value);
    opt<float> parameter(natural_t object, std::string_view parameter);
    /// to a state by its name over some seconds, whatever its transitions say. false with
    ///  no graph running or no state of that name
    bool go_to(natural_t object, std::string_view state, float seconds);

    /// the joints of the object's model. null for an object with no animation, and while
    ///  its model is not there or has none
    const skeleton* skeleton_of(natural_t object);
    /// where a joint is, in its parent's space or in the world: the pose of the last tick,
    ///  and the model's own before any. false for what is no joint of the object
    bool bone_place(natural_t object, int32_t bone, bool in_world, glm::vec3& position, glm::quat& rotation, glm::vec3& scale);
    /// the parts the hold names are put over the joint's clip or graph from the next tick
    ///  until it is let go; a part held before and not named now stays held
    bool hold_bone(natural_t object, int32_t bone, const joint_hold& held);
    /// one joint let go, or all of them with a bone below 0. false when none was held
    bool release_bone(natural_t object, int32_t bone);

  }  // namespace script_animation

}  // namespace other

#endif  // OTHERLIB_SCRIPTING_SCRIPT_AUDIO_HPP
