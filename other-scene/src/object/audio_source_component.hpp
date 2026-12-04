/**
 * \file object/audio_source_component.hpp
 **/
#ifndef OTHER_SCENE_OBJECT_AUDIO_SOURCE_COMPONENT_HPP
#define OTHER_SCENE_OBJECT_AUDIO_SOURCE_COMPONENT_HPP

#include <glm/glm.hpp>

#include "core/defines.hpp"
#include "serialization/reflection.hpp"

#include "asset/asset.hpp"

namespace other {

  /// the bus's enum, which is the audio library's. only named here, so that this header
  ///  takes in none of that library: whoever asks for the enum's names includes it
  enum class audio_bus : uint8_t;

  /// describes what should be audible on this object; the audio system reconciles
  ///  desired state against live voices every tick - components never own voices
  struct audio_source_component {
    natural_t clip_asset_id = 0;  /// AUDIO asset; portable path in .oscn via the codec

    bool playing = false;  /// desired state; true == autoplay on scene play; flipped back to false
                           ///  when a non-looping voice finishes (pollable completion signal for scripts)
    /// held where it is and not heard, and goes on from there when this is taken off
    bool paused = false;
    bool looping = false;
    float volume = 1.f;  /// multiplier over the clip's sidecar default gain
    float pitch = 1.f;
    uint32_t bus = 2;  /// an audio_bus, SFX as it stands. 32 bits wide where the enum is 8:
                       ///  a script reads it as 32 and every saved scene holds it so, and
                       ///  it is said to be the enum where it is described

    bool spatial = true;  /// false => 2D (ui/music) - no attenuation or positioning
    float min_distance = 1.f;
    float max_distance = 500.f;
    float doppler_factor = 1.f;  /// 0 disables
    /// it is not slowed, quickened or held with the scene's time: music, a menu's click
    bool ignore_time_scale = false;

    /// where a script asked it to go on from, in seconds, until the reconciler has moved
    ///  the voice there. below 0 for nothing asked
    float seek_to = -1.f;
    /// runtime state, never reflected: rebuilt by the reconciler whenever identity changes, so
    ///  codec restores/hot reloads need no ceremony; voice_id is a core alias (no audio include here)
    voice_id voice = 0;
    natural_t bound_clip_id = 0;
    uint32_t bound_clip_revision = 0;
    glm::vec3 prev_position{ 0.f };  /// finite-difference velocity; reseeded on bind
  };

}  // namespace other

OTHER_REFLECT(
  other::audio_source_component,
  field(clip_asset_id, other::attr::serializable("Clip"),
        other::attr::asset_identifier_field(other::asset::AUDIO)),
  field(playing, other::attr::serializable("Playing"), other::attr::tooltip("On: it plays when the scene starts. It goes off by itself when a sound that does not loop ends.")),
  field(paused, other::attr::serializable("Paused"), other::attr::tooltip("On: it is held where it is, and goes on from there when this is taken off.")),
  field(looping, other::attr::serializable("Looping")),
  field(volume, other::attr::serializable("Volume"), other::attr::tooltip("Multiplies the clip's own loudness.")),
  field(pitch, other::attr::serializable("Pitch"), other::attr::tooltip("1 is the clip as it was recorded.")),
  field(bus, other::attr::serializable("Bus"), other::attr::enum_of<other::audio_bus>(), other::attr::tooltip("Which of the mixer's volumes it is under.")),
  field(spatial, other::attr::serializable("Spatial"), other::attr::tooltip("On: it is heard from where its object is. Off: it is the same everywhere, as music and a menu's sounds are.")),
  field(min_distance, other::attr::serializable("Min Distance"), other::attr::tooltip("Nearer than this it gets no louder.")),
  field(max_distance, other::attr::serializable("Max Distance"), other::attr::tooltip("Farther than this it gets no quieter.")),
  field(doppler_factor, other::attr::serializable("Doppler"), other::attr::tooltip("How much its pitch bends as it and the listener move. 0 is not at all.")),
  field(ignore_time_scale, other::attr::serializable("Ignore Time Scale"),
        other::attr::tooltip("On: it plays at its own speed whatever the scene's time scale is, and is not held when the scene's time stands still. For music and a menu's sounds.")))

#endif  // OTHER_SCENE_OBJECT_AUDIO_SOURCE_COMPONENT_HPP
