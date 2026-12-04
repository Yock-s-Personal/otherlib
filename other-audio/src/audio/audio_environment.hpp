/**
 * \file audio/audio_environment.hpp
 *
 * inert-gated audio capability + state owner: miniaudio engine, clip registry, voice pool, bus set.
 * main-thread only (device callback thread never touches engine state); miniaudio pimpl'd out of this header.
 **/
#ifndef OTHER_AUDIO_AUDIO_AUDIO_ENVIRONMENT_HPP
#define OTHER_AUDIO_AUDIO_AUDIO_ENVIRONMENT_HPP

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "core/defines.hpp"
#include "core/subsystem.hpp"
#include "data-structures/std_container.hpp"

#include "audio/audio_clip.hpp"

namespace other {

  /// components + one-shots + nothing else; the preview slot lives outside this cap
  constexpr inline size_t kMaxVoices = 64;

  enum class audio_bus : uint8_t {
    MASTER = 0,
    MUSIC,
    SFX,
    UI,

    NUM_BUSES,
  };
  constexpr inline size_t kNumAudioBuses = static_cast<size_t>(audio_bus::NUM_BUSES);

  struct audio_config {
    uint32_t sample_rate = 48000;
    bool force_pump_mode = false;  /// config key audio.force-pump - headless/CI/tests
  };

  struct voice_params {
    natural_t clip_hash = 0;
    float volume = 1.f;  /// multiplied with the clip's default_gain at start
    float pitch = 1.f;
    bool looping = false;
    audio_bus bus = audio_bus::SFX;

    bool spatial = true;
    float min_distance = 1.f;
    float max_distance = 500.f;
    float doppler_factor = 1.f;
    glm::vec3 position{ 0.f };
    /// a one-shot's own: it is not slowed, quickened or held with the scene's time
    bool ignore_time_scale = false;
  };

  struct voice_dynamics {
    glm::vec3 position{ 0.f };
    glm::vec3 velocity{ 0.f };
    float volume = 1.f;  /// same clip-gain multiplication as voice_params::volume
    float pitch = 1.f;
  };

  class audio_environment : public subsystem<audio_environment> {
   public:
    audio_environment() = default;
    virtual ~audio_environment();

    /// device open; any failure (or force/invalid config) falls back to pump mode
    ///  and warns once - the environment is always usable after this returns true
    bool initialize(const audio_config& config);
    void shutdown();

    bool is_initialized() const { return initialized; }
    bool pump_mode() const { return pump_active; }
    /// pump mode only: advance the engine by dt worth of frames into a discard
    ///  buffer - deterministic time for CI/tests; called by audio_system per tick
    void pump(double dt);

    /// clip registry keyed by path_hash; add asserts duplicate keys, remove asserts no live
    ///  voices still reference the clip; revisions survive remove so consumers detect hot reloads
    void add_clip(natural_t path_hash, audio_clip&& clip);
    const audio_clip* get_clip(natural_t path_hash) const;
    uint32_t clip_revision(natural_t path_hash) const;
    void remove_clip(natural_t path_hash);

    /// voice ids encode slot+generation; 0 == pool exhausted (warn, not assert), any other
    ///  misuse asserts. streamed clips open from their source file through the resource manager
    voice_id start_voice(const voice_params& params);
    void stop_voice(voice_id id);
    void update_voice(voice_id id, const voice_dynamics& dynamics);
    bool voice_finished(voice_id id) const;
    /// non-asserting: false for handles invalidated under their holder
    ///  (stop_voices_on during a clip reload/unload) - probe before stop/query
    bool voice_alive(voice_id id) const;
    void stop_voices_on(natural_t clip_hash);
    void stop_all_voices();
    /// every voice but the editor's audition, which is no scene's
    void stop_scene_voices();
    size_t live_voice_count() const;

    /// a voice stopped where it is, and started again from there: the library keeps the
    ///  place of a sound that is stopped. a held voice is never finished. this is a pause,
    ///  and a scene whose time stands still, since the library refuses a pitch of 0
    void hold_voice(voice_id id);
    void release_voice(voice_id id);
    bool voice_held(voice_id id) const;
    /// what the library plays a voice at, and each one-shot: for a test or a proof, which
    ///  reads what it cannot hear
    float voice_pitch(voice_id id) const;
    ostd::vector<float> one_shot_pitches() const;
    size_t held_voice_count() const;
    /// where a voice has got to in its clip, in seconds
    float voice_seconds(voice_id id) const;
    void seek_voice(voice_id id, float seconds);
    /// how long a clip is, in seconds. 0 for no such clip
    float clip_seconds(natural_t path_hash) const;

    /// the scene's time scale, for the one-shots, which nothing else looks after: each is
    ///  given its own pitch by the scale, and held at 0. a one-shot outside the scale, by
    ///  its own mark or its bus's, is left as it is. called by the audio system each tick
    void set_time_scale(float scale);
    /// a bus whose sounds are outside the scene's time scale. UI is as it stands, as the
    ///  game UI is outside it. kept for as long as a scene plays
    void set_bus_outside_time_scale(audio_bus bus, bool outside);
    bool bus_outside_time_scale(audio_bus bus) const;
    void reset_buses_outside_time_scale();

    /// fire-and-forget: same pool, no handle returned; slots recycle once finished
    ///  (recycle_finished_one_shots, called by the audio system each tick)
    void play_one_shot(const voice_params& params);
    void recycle_finished_one_shots();

    void set_listener(const glm::vec3& position, const glm::quat& rotation, const glm::vec3& velocity);

    void set_bus_volume(audio_bus bus, float volume);
    float bus_volume(audio_bus bus) const;

    /// edit-mode audition (editor transport): one reserved slot outside kMaxVoices,
    ///  decoded synchronously from the file, ignored by scene reconciliation
    void preview_play(const filepath& absolute, float volume = 1.f, opt<loop_region> loop = std::nullopt);
    void preview_stop();
    bool preview_playing() const;

   private:
    struct impl;
    impl* state = nullptr;

    bool initialized = false;
    bool pump_active = false;
    uint32_t engine_sample_rate = 48000;

    ostd::map<natural_t, audio_clip> clips;
    ostd::map<natural_t, uint32_t> clip_revisions;
    float bus_volumes[kNumAudioBuses] = { 1.f, 1.f, 1.f, 1.f };
    bool buses_outside_scale[kNumAudioBuses] = { false, false, false, true };
    float time_scale = 1.f;
  };

}  // namespace other

OTHER_DEPENDENT_SUBSYSTEM(
  other::audio_environment,
  subsystem_profile::kArena,
  subsystem_profile::kLogger);

#endif  // OTHER_AUDIO_AUDIO_AUDIO_ENVIRONMENT_HPP
