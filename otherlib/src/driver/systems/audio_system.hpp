/**
 * \file driver/systems/audio_system.hpp
 **/
#ifndef OTHERLIB_DRIVER_SYSTEMS_AUDIO_SYSTEM_HPP
#define OTHERLIB_DRIVER_SYSTEMS_AUDIO_SYSTEM_HPP

#include <functional>

#include "driver/systems/core_system.hpp"

namespace other {

  class scene;
  class audio_environment;
  class event_system;

  /// raised once when a sound that does not loop runs to its end: the object. not
  ///  raised for one a script stopped
  constexpr inline std::string_view kAudioFinishedEvent = "audio.finished";

  /// asset id -> registry hash (path_hash); injected so headless tests can
  ///  reconcile against clips keyed however they like (identity fn)
  using asset_hash_fn = std::function<natural_t(natural_t)>;

  /// per-tick voice ownership map; sweeping it stops voices whose owning entity
  ///  was destroyed (tree ids are high-water, so id reuse is rare)
  struct audio_reconcile_state {
    ostd::map<natural_t, voice_id> bound;
    /// the objects whose sound ran to its end in the last reconcile, for whoever raises
    ///  the event. cleared at the start of each
    ostd::vector<natural_t> finished;
    /// a scene was playing at the last reconcile
    bool was_playing = false;
  };

  /// diffs desired component audio state against live voices; play/stop, hot-reload,
  ///  deletion, and failed loads share this path. silent while scene isn't playing.
  ///  dt is the frame's real length: a voice is given its source's pitch by the scene's
  ///  time scale and held when that is 0 or its source is paused, but for a source that is
  ///  outside the scale, by its own mark or its bus's
  void reconcile_scene_audio(scene* active_scene, audio_environment* env, const asset_hash_fn& hash_of_asset, double dt, audio_reconcile_state& state);
  /// tells the sounds that ran to their end in the last reconcile
  void raise_finished_sounds(event_system& events, const audio_reconcile_state& state);

  /// ticks after scene system so voices read final world transforms; owns pump-mode
  ///  timing + reconciliation. audio_environment owns the device/engine state
  class OTHER_CLASS audio_system : public core_system<audio_system> {
   public:
    audio_system(driver* driver_instance)
        : core_system(driver_instance, driver_system_type::AUDIO_DRIVER_SYSTEM) {}
    virtual ~audio_system() = default;

    std::string name() const override { return "Audio System"; }

    void initialize(driver_kernel* kernel) override;
    void tick(driver_kernel* kernel, double dt) override;
    void shutdown(driver_kernel* kernel) override;

   private:
    audio_reconcile_state reconcile_state;
  };

  namespace scene_audio {

    /// the scene's voices and the sounds played once, and never the editor's audition.
    ///  every source is left not playing. nothing is told to have finished
    void stop_all(scene* active_scene, audio_environment* env);

    /// where an object's sound has got to, in seconds, and where it is asked to go on
    ///  from. a source with no voice yet keeps what it is asked until it has one
    float seconds_of(scene& in, natural_t object_id, const audio_environment* env);
    bool seek(scene& in, natural_t object_id, float seconds);
    /// how long its clip is, in seconds. 0 while the clip is not loaded
    float length_of(scene& in, natural_t object_id, const audio_environment* env, const asset_hash_fn& hash_of_asset);
    /// the engine's audio, or none where it does not run
    audio_environment* environment();

  }  // namespace scene_audio

}  // namespace other

#endif  // OTHERLIB_DRIVER_SYSTEMS_AUDIO_SYSTEM_HPP
