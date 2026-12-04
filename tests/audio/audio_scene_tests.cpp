/**
 * \file tests/audio/audio_scene_tests.cpp
 *
 * desired-state reconciliation against a headless scene + pump-mode engine: play/stop,
 *  completion writeback, hot-reload rebinding, entity deletion, scene -> audio manifest edge
 **/
#include <asio/asio.hpp>
#include <gtest/gtest.h>

#include "core/named_values.hpp"
#include "event/event_system.hpp"
#include "serialization/component_codec.hpp"

#include "object/audio_listener_component.hpp"
#include "object/audio_source_component.hpp"
#include "scene/scene.hpp"

#include "driver/systems/audio_system.hpp"

#include "audio/audio_environment.hpp"
#include "audio/audio_test_fixtures.hpp"
#include "other_test.hpp"

namespace other {

  namespace {

    /// tests key the registry directly by asset id - identity mapping
    const asset_hash_fn kIdentityHash = [](natural_t asset_id) -> natural_t {
      return asset_id;
    };

    constexpr natural_t kClipId = 0xC11A;

    audio_config pump_config() {
      audio_config config{};
      config.force_pump_mode = true;
      return config;
    }

  }  // namespace

  class audio_scene_tests : public other_test {
   protected:
    /// scene construction needs the physics/scripting side of the headless profile
    bool script_and_physics() const override { return true; }
  };

  TEST_F(audio_scene_tests, autoplay_source_sounds_only_while_playing) {
    audio_environment env;
    ASSERT_TRUE(env.initialize(pump_config()));
    env.add_clip(kClipId, make_test_clip(0.05f));

    scene s("Audio Reconcile");
    audio_reconcile_state state;
    scene_object& emitter = s.create_object("Emitter");
    audio_source_component source = {};
    source.clip_asset_id = kClipId;
    source.playing = true;
    source.looping = true;
    source.spatial = false;
    s.add_component<audio_source_component>(&emitter, std::move(source));

    /// edit mode: desired state reconciles toward silence
    reconcile_scene_audio(&s, &env, kIdentityHash, 1.0 / 60.0, state);
    EXPECT_EQ(env.live_voice_count(), 0u);

    s.play();
    reconcile_scene_audio(&s, &env, kIdentityHash, 1.0 / 60.0, state);
    EXPECT_EQ(env.live_voice_count(), 1u);
    audio_source_component* live = s.try_get_component<audio_source_component>(emitter.id);
    ASSERT_NE(live, nullptr);
    EXPECT_NE(live->voice, 0u);
    EXPECT_EQ(live->bound_clip_id, kClipId);

    /// stop() tears down and rebuilds from the snapshot; the rebuilt component has
    ///  no voice and the next diff clears the orphan
    s.stop();
    reconcile_scene_audio(&s, &env, kIdentityHash, 1.0 / 60.0, state);
    EXPECT_EQ(env.live_voice_count(), 0u);

    /// the fake asset id cannot survive the snapshot's id->path->id conversion in a
    ///  headless test (no asset system) - reassign it, as an editor edit would
    scene_object* revived = s.find_object(std::string_view{ "Emitter" });
    ASSERT_NE(revived, nullptr);
    audio_source_component* restored = s.try_get_component<audio_source_component>(revived->id);
    ASSERT_NE(restored, nullptr);
    restored->clip_asset_id = kClipId;

    /// play -> stop -> play works because nothing audio-specific entered the snapshot
    s.play();
    reconcile_scene_audio(&s, &env, kIdentityHash, 1.0 / 60.0, state);
    EXPECT_EQ(env.live_voice_count(), 1u);

    s.stop();
    reconcile_scene_audio(&s, &env, kIdentityHash, 1.0 / 60.0, state);
    env.remove_clip(kClipId);
    env.shutdown();
  }

  TEST_F(audio_scene_tests, finished_voice_writes_playing_back) {
    audio_environment env;
    ASSERT_TRUE(env.initialize(pump_config()));
    env.add_clip(kClipId, make_test_clip(0.1f, 48000));

    scene s("Audio Completion");
    audio_reconcile_state state;
    scene_object& emitter = s.create_object("OneShotEmitter");
    audio_source_component source = {};
    source.clip_asset_id = kClipId;
    source.playing = true;
    source.looping = false;
    source.spatial = false;
    s.add_component<audio_source_component>(&emitter, std::move(source));

    s.play();
    reconcile_scene_audio(&s, &env, kIdentityHash, 1.0 / 60.0, state);
    EXPECT_EQ(env.live_voice_count(), 1u);

    env.pump(0.25);  /// deterministic: run the 0.1s clip out
    reconcile_scene_audio(&s, &env, kIdentityHash, 1.0 / 60.0, state);

    audio_source_component* live = s.try_get_component<audio_source_component>(emitter.id);
    ASSERT_NE(live, nullptr);
    /// the pollable completion signal for scripts
    EXPECT_FALSE(live->playing);
    EXPECT_EQ(live->voice, 0u);
    EXPECT_EQ(env.live_voice_count(), 0u);

    s.stop();
    env.remove_clip(kClipId);
    env.shutdown();
  }

  TEST_F(audio_scene_tests, clip_reload_rebinds_voice_same_tick) {
    audio_environment env;
    ASSERT_TRUE(env.initialize(pump_config()));
    env.add_clip(kClipId, make_test_clip(0.05f));

    scene s("Audio Reload");
    audio_reconcile_state state;
    scene_object& emitter = s.create_object("Emitter");
    audio_source_component source = {};
    source.clip_asset_id = kClipId;
    source.playing = true;
    source.looping = true;
    source.spatial = false;
    s.add_component<audio_source_component>(&emitter, std::move(source));

    s.play();
    reconcile_scene_audio(&s, &env, kIdentityHash, 1.0 / 60.0, state);
    audio_source_component* live = s.try_get_component<audio_source_component>(emitter.id);
    ASSERT_NE(live, nullptr);
    const voice_id first_voice = live->voice;
    ASSERT_NE(first_voice, 0u);
    EXPECT_EQ(live->bound_clip_revision, 1u);

    /// hot reload: unload-then-load bumps the revision; the loader stops voices first
    env.stop_voices_on(kClipId);
    env.remove_clip(kClipId);
    env.add_clip(kClipId, make_test_clip(0.08f));

    reconcile_scene_audio(&s, &env, kIdentityHash, 1.0 / 60.0, state);
    live = s.try_get_component<audio_source_component>(emitter.id);
    ASSERT_NE(live, nullptr);
    EXPECT_NE(live->voice, 0u);
    EXPECT_NE(live->voice, first_voice);
    EXPECT_EQ(live->bound_clip_revision, 2u);
    EXPECT_EQ(env.live_voice_count(), 1u);

    s.stop();
    reconcile_scene_audio(&s, &env, kIdentityHash, 1.0 / 60.0, state);
    env.remove_clip(kClipId);
    env.shutdown();
  }

  TEST_F(audio_scene_tests, destroyed_entity_voice_is_swept) {
    audio_environment env;
    ASSERT_TRUE(env.initialize(pump_config()));
    env.add_clip(kClipId, make_test_clip(0.05f));

    scene s("Audio Deletion");
    audio_reconcile_state state;
    scene_object& emitter = s.create_object("Doomed");
    audio_source_component source = {};
    source.clip_asset_id = kClipId;
    source.playing = true;
    source.looping = true;
    source.spatial = false;
    s.add_component<audio_source_component>(&emitter, std::move(source));

    s.play();
    reconcile_scene_audio(&s, &env, kIdentityHash, 1.0 / 60.0, state);
    audio_source_component* live = s.try_get_component<audio_source_component>(emitter.id);
    ASSERT_NE(live, nullptr);
    const voice_id voice = live->voice;
    ASSERT_NE(voice, 0u);

    /// component removed while the scene still lives, so the diff never sees the source
    ///  again - the voice must not leak past this cleanup
    s.remove_component<audio_source_component>(emitter.id);
    reconcile_scene_audio(&s, &env, kIdentityHash, 1.0 / 60.0, state);
    EXPECT_EQ(env.live_voice_count(), 0u);

    s.stop();
    env.remove_clip(kClipId);
    env.shutdown();
  }

  TEST_F(audio_scene_tests, listener_and_one_shots_smoke) {
    audio_environment env;
    ASSERT_TRUE(env.initialize(pump_config()));
    env.add_clip(kClipId, make_test_clip(0.05f));

    scene s("Audio Listener");
    audio_reconcile_state state;
    scene_object& ears = s.create_object("Ears");
    s.add_component<audio_listener_component>(&ears);

    s.play();
    /// explicit listener resolves without incident; fallback paths (main-camera,
    ///  origin) are exercised by every other test in this file
    reconcile_scene_audio(&s, &env, kIdentityHash, 1.0 / 60.0, state);

    voice_params one_shot{};
    one_shot.clip_hash = kClipId;
    one_shot.spatial = true;
    one_shot.position = { 1.f, 0.f, 0.f };
    env.play_one_shot(one_shot);
    EXPECT_EQ(env.live_voice_count(), 1u);

    env.pump(0.2);  /// run it out
    env.recycle_finished_one_shots();
    EXPECT_EQ(env.live_voice_count(), 0u);

    s.stop();
    env.remove_clip(kClipId);
    env.shutdown();
  }

  /// a looping source that plays in a playing scene, and the voice it was given
  struct sounding {
    audio_environment env;
    scene s{ "Audio Time" };
    audio_reconcile_state state;
    natural_t emitter = 0;

    explicit sounding(const float clip_seconds = 1.f, const bool looping = true) {
      EXPECT_TRUE(env.initialize(pump_config()));
      env.add_clip(kClipId, make_test_clip(clip_seconds));
      scene_object& made = s.create_object("Emitter");
      emitter = made.id;
      audio_source_component source = {};
      source.clip_asset_id = kClipId;
      source.playing = true;
      source.looping = looping;
      source.spatial = false;
      source.pitch = 1.5f;
      s.add_component<audio_source_component>(&made, std::move(source));
      s.play();
      reconcile();
    }

    ~sounding() {
      s.stop();
      reconcile();
      env.stop_all_voices();
      env.remove_clip(kClipId);
      env.shutdown();
    }

    void reconcile() { reconcile_scene_audio(&s, &env, kIdentityHash, 1.0 / 60.0, state); }
    audio_source_component& source() { return *s.try_get_component<audio_source_component>(emitter); }
    voice_id voice() { return source().voice; }
  };

  TEST_F(audio_scene_tests, a_voice_is_given_its_sources_pitch_by_the_scenes_time_scale) {
    sounding at;
    ASSERT_NE(at.voice(), 0u);
    EXPECT_FLOAT_EQ(at.env.voice_pitch(at.voice()), 1.5f);

    ASSERT_TRUE(at.s.set_time_scale(0.5));
    at.reconcile();
    EXPECT_FLOAT_EQ(at.env.voice_pitch(at.voice()), 0.75f);
    EXPECT_FALSE(at.env.voice_held(at.voice()));

    ASSERT_TRUE(at.s.set_time_scale(4.0));
    at.reconcile();
    EXPECT_FLOAT_EQ(at.env.voice_pitch(at.voice()), 6.f);
  }

  TEST_F(audio_scene_tests, a_scene_whose_time_stands_holds_its_voices_where_they_are) {
    sounding at;
    at.env.pump(0.2);
    at.reconcile();
    ASSERT_TRUE(at.s.set_time_scale(0.0));
    at.reconcile();
    ASSERT_TRUE(at.env.voice_alive(at.voice()));
    EXPECT_TRUE(at.env.voice_held(at.voice()));
    const float held_at = at.env.voice_seconds(at.voice());
    EXPECT_GT(held_at, 0.f);

    /// time goes by and the sound does not
    at.env.pump(0.3);
    at.reconcile();
    EXPECT_FLOAT_EQ(at.env.voice_seconds(at.voice()), held_at);
    EXPECT_TRUE(at.source().playing);

    /// let go, it goes on from where it stood, at its own pitch again
    ASSERT_TRUE(at.s.set_time_scale(1.0));
    at.reconcile();
    EXPECT_FALSE(at.env.voice_held(at.voice()));
    EXPECT_FLOAT_EQ(at.env.voice_pitch(at.voice()), 1.5f);
    at.env.pump(0.1);
    EXPECT_GT(at.env.voice_seconds(at.voice()), held_at);
  }

  TEST_F(audio_scene_tests, a_games_pause_holds_the_scenes_voices) {
    sounding at;
    at.s.set_time_paused(true);
    at.reconcile();
    EXPECT_TRUE(at.env.voice_held(at.voice()));
    at.s.set_time_paused(false);
    at.reconcile();
    EXPECT_FALSE(at.env.voice_held(at.voice()));
  }

  TEST_F(audio_scene_tests, a_source_outside_the_time_scale_keeps_its_pitch_and_is_not_held) {
    sounding at;
    at.source().ignore_time_scale = true;
    ASSERT_TRUE(at.s.set_time_scale(0.25));
    at.reconcile();
    EXPECT_FLOAT_EQ(at.env.voice_pitch(at.voice()), 1.5f);

    ASSERT_TRUE(at.s.set_time_scale(0.0));
    at.reconcile();
    EXPECT_FALSE(at.env.voice_held(at.voice()));
    EXPECT_FLOAT_EQ(at.env.voice_pitch(at.voice()), 1.5f);
  }

  TEST_F(audio_scene_tests, the_ui_bus_is_outside_the_time_scale_and_a_script_may_mark_another) {
    sounding at;
    EXPECT_TRUE(at.env.bus_outside_time_scale(audio_bus::UI));
    EXPECT_FALSE(at.env.bus_outside_time_scale(audio_bus::SFX));
    EXPECT_FALSE(at.env.bus_outside_time_scale(audio_bus::MUSIC));

    at.source().bus = static_cast<uint32_t>(audio_bus::MUSIC);
    ASSERT_TRUE(at.s.set_time_scale(0.5));
    at.reconcile();
    EXPECT_FLOAT_EQ(at.env.voice_pitch(at.voice()), 0.75f);

    at.env.set_bus_outside_time_scale(audio_bus::MUSIC, true);
    at.reconcile();
    EXPECT_FLOAT_EQ(at.env.voice_pitch(at.voice()), 1.5f);

    /// the mark lasts as long as the play it was made in
    at.s.stop();
    at.reconcile();
    EXPECT_FALSE(at.env.bus_outside_time_scale(audio_bus::MUSIC));
    EXPECT_TRUE(at.env.bus_outside_time_scale(audio_bus::UI));
  }

  TEST_F(audio_scene_tests, a_paused_source_is_held_and_goes_on_from_where_it_was) {
    sounding at;
    at.env.pump(0.2);
    at.source().paused = true;
    at.reconcile();
    EXPECT_TRUE(at.env.voice_held(at.voice()));
    const float held_at = scene_audio::seconds_of(at.s, at.emitter, &at.env);
    EXPECT_GT(held_at, 0.f);
    at.env.pump(0.2);
    at.reconcile();
    EXPECT_FLOAT_EQ(scene_audio::seconds_of(at.s, at.emitter, &at.env), held_at);
    /// paused is not stopped: it is still playing, and has its voice
    EXPECT_TRUE(at.source().playing);

    at.source().paused = false;
    at.reconcile();
    EXPECT_FALSE(at.env.voice_held(at.voice()));
  }

  TEST_F(audio_scene_tests, a_sound_is_moved_to_a_place_in_its_clip_and_says_how_long_it_is) {
    sounding at(2.f);
    EXPECT_FLOAT_EQ(scene_audio::length_of(at.s, at.emitter, &at.env, kIdentityHash), 2.f);

    ASSERT_TRUE(scene_audio::seek(at.s, at.emitter, 1.25f));
    /// what was asked is what it says until the voice has been moved
    EXPECT_FLOAT_EQ(scene_audio::seconds_of(at.s, at.emitter, &at.env), 1.25f);
    at.reconcile();
    EXPECT_NEAR(scene_audio::seconds_of(at.s, at.emitter, &at.env), 1.25f, 0.01f);

    /// past its end is its end, and below nothing is refused
    ASSERT_TRUE(scene_audio::seek(at.s, at.emitter, 50.f));
    at.reconcile();
    EXPECT_LE(scene_audio::seconds_of(at.s, at.emitter, &at.env), 2.f);
    EXPECT_FALSE(scene_audio::seek(at.s, at.emitter, -1.f));
  }

  TEST_F(audio_scene_tests, a_sound_that_ran_to_its_end_is_in_the_reconcilers_list_once) {
    sounding at(0.1f, false);
    EXPECT_TRUE(at.state.finished.empty());
    at.env.pump(0.25);
    at.reconcile();
    ASSERT_EQ(at.state.finished.size(), 1u);
    EXPECT_EQ(at.state.finished[0], at.emitter);
    EXPECT_FALSE(at.source().playing);
    at.reconcile();
    EXPECT_TRUE(at.state.finished.empty());
  }

  TEST_F(audio_scene_tests, a_held_sound_is_never_finished) {
    sounding at(0.1f, false);
    at.source().paused = true;
    at.reconcile();
    at.env.pump(0.5);
    at.reconcile();
    EXPECT_TRUE(at.state.finished.empty());
    EXPECT_TRUE(at.source().playing);
  }

  TEST_F(audio_scene_tests, a_one_shot_follows_the_scale_but_for_one_outside_it) {
    sounding at;
    voice_params inside = {};
    inside.clip_hash = kClipId;
    inside.spatial = false;
    inside.pitch = 2.f;
    voice_params outside = inside;
    outside.ignore_time_scale = true;
    voice_params click = inside;
    click.bus = audio_bus::UI;

    ASSERT_TRUE(at.s.set_time_scale(0.5));
    at.reconcile();
    at.env.play_one_shot(inside);
    at.env.play_one_shot(outside);
    at.env.play_one_shot(click);
    /// begun in a slowed scene, it is slowed from its first sample
    ostd::vector<float> pitches = at.env.one_shot_pitches();
    ASSERT_EQ(pitches.size(), 3u);
    EXPECT_FLOAT_EQ(pitches[0], 1.f);
    EXPECT_FLOAT_EQ(pitches[1], 2.f);
    EXPECT_FLOAT_EQ(pitches[2], 2.f);

    ASSERT_TRUE(at.s.set_time_scale(0.25));
    at.reconcile();
    pitches = at.env.one_shot_pitches();
    ASSERT_EQ(pitches.size(), 3u);
    EXPECT_FLOAT_EQ(pitches[0], 0.5f);
    EXPECT_FLOAT_EQ(pitches[1], 2.f);

    /// at nothing, the one inside is held with the source's voice, and the two outside are not
    ASSERT_TRUE(at.s.set_time_scale(0.0));
    at.reconcile();
    EXPECT_EQ(at.env.held_voice_count(), 2u);
    at.env.pump(2.0);
    at.reconcile();
    /// the held one was not run out and thrown away; the others were
    EXPECT_EQ(at.env.one_shot_pitches().size(), 1u);

    ASSERT_TRUE(at.s.set_time_scale(1.0));
    at.reconcile();
    EXPECT_EQ(at.env.held_voice_count(), 0u);
    pitches = at.env.one_shot_pitches();
    ASSERT_EQ(pitches.size(), 1u);
    EXPECT_FLOAT_EQ(pitches[0], 2.f);
  }

  TEST_F(audio_scene_tests, stopping_the_scenes_voices_leaves_the_editors_audition) {
    sounding at;
    const filepath wav_path = std::filesystem::temp_directory_path() / "other-audio-scene-audition.wav";
    ASSERT_TRUE(write_test_wav(wav_path, 0.5f, 8000, 1));
    at.env.preview_play(wav_path, 0.8f);
    ASSERT_TRUE(at.env.preview_playing());
    ASSERT_EQ(at.env.live_voice_count(), 1u);

    at.env.stop_scene_voices();
    EXPECT_EQ(at.env.live_voice_count(), 0u);
    EXPECT_TRUE(at.env.preview_playing());

    at.env.preview_stop();
    /// the source's voice is gone under it: it is made anew at the next reconcile
    at.source().voice = 0;
    at.state.bound.clear();
    std::error_code ec;
    std::filesystem::remove(wav_path, ec);
  }

  TEST_F(audio_scene_tests, a_sound_at_its_end_is_told_once_and_not_one_that_was_stopped_or_loops) {
    asio::io_context io;
    event_system events{ io };
    events.register_event(kAudioFinishedEvent);
    std::vector<natural_t> told;
    events.add_listener(kAudioFinishedEvent, [&told](const value& data) {
      const named_values& values = data;
      const named_value* object = values.find("object");
      told.push_back(object != nullptr && object->kind == value_type::ENTITY ? static_cast<natural_t>(object->integer) : 0);
      EXPECT_EQ(values.count(), 1u);
    });

    {
      sounding at(0.1f, false);
      raise_finished_sounds(events, at.state);
      EXPECT_TRUE(told.empty());
      at.env.pump(0.25);
      at.reconcile();
      raise_finished_sounds(events, at.state);
      ASSERT_EQ(told, std::vector<natural_t>{ at.emitter });
      at.reconcile();
      raise_finished_sounds(events, at.state);
      EXPECT_EQ(told.size(), 1u) << "once";
    }
    told.clear();
    {
      /// one a script stopped before its end
      sounding at(0.1f, false);
      at.source().playing = false;
      at.reconcile();
      raise_finished_sounds(events, at.state);
      at.env.pump(0.25);
      at.reconcile();
      raise_finished_sounds(events, at.state);
      EXPECT_TRUE(told.empty());
    }
    {
      /// one that loops goes round its end
      sounding at(0.1f, true);
      at.env.pump(0.35);
      at.reconcile();
      raise_finished_sounds(events, at.state);
      EXPECT_TRUE(told.empty());
      EXPECT_TRUE(at.source().playing);
    }
    {
      /// and one stopped with every other
      sounding at(0.1f, false);
      scene_audio::stop_all(&at.s, &at.env);
      at.reconcile();
      at.env.pump(0.25);
      at.reconcile();
      raise_finished_sounds(events, at.state);
      EXPECT_TRUE(told.empty());
    }
  }

  TEST_F(audio_scene_tests, stopping_every_sound_leaves_each_source_not_playing_and_the_audition_as_it_was) {
    sounding at(1.f, true);
    at.source().paused = true;
    at.reconcile();
    voice_params once = {};
    once.clip_hash = kClipId;
    once.spatial = false;
    at.env.play_one_shot(once);
    const filepath wav_path = std::filesystem::temp_directory_path() / "other-audio-scene-stop-all.wav";
    ASSERT_TRUE(write_test_wav(wav_path, 0.5f, 8000, 1));
    at.env.preview_play(wav_path, 0.8f);
    ASSERT_EQ(at.env.live_voice_count(), 2u);

    scene_audio::stop_all(&at.s, &at.env);
    EXPECT_EQ(at.env.live_voice_count(), 0u);
    EXPECT_TRUE(at.env.preview_playing());
    EXPECT_FALSE(at.source().playing);
    EXPECT_FALSE(at.source().paused);
    EXPECT_EQ(at.source().voice, 0u);

    /// the reconciler lets go of what it had for the source, and a source played again
    ///  begins at its start
    at.reconcile();
    EXPECT_EQ(at.env.live_voice_count(), 0u);
    at.source().playing = true;
    at.reconcile();
    EXPECT_EQ(at.env.live_voice_count(), 1u);
    EXPECT_LT(scene_audio::seconds_of(at.s, at.emitter, &at.env), 0.05f);

    /// with no scene and no audio there is nothing to stop, and nothing breaks
    scene_audio::stop_all(nullptr, nullptr);

    at.env.preview_stop();
    std::error_code ec;
    std::filesystem::remove(wav_path, ec);
  }

  TEST_F(audio_scene_tests, scene_manifest_collects_audio_clip_refs) {
    /// document-level, engine-free: an authored audio-source table produces an
    ///  AUDIO edge for the resolver's scene manifest
    const serialization::component_codec* codec = serialization::find_component_codec(FNV("audio-source"));
    ASSERT_NE(codec, nullptr);
    ASSERT_NE(codec->payload_from_toml, nullptr);
    ASSERT_NE(codec->collect_asset_refs, nullptr);

    toml::table table = toml::parse(R"(
clip_asset_id = "assets/audio/thruster_loop.wav"
playing = true
looping = true
)");
    ostd::vector<std::string> warnings;
    const ostd::vector<uint8_t> payload = codec->payload_from_toml(table, warnings);
    EXPECT_TRUE(warnings.empty());
    ASSERT_FALSE(payload.empty());

    ostd::vector<serialization::component_asset_ref> refs;
    codec->collect_asset_refs(payload, refs);
    ASSERT_EQ(refs.size(), 1u);
    EXPECT_EQ(refs[0].path, "assets/audio/thruster_loop.wav");
    EXPECT_EQ(refs[0].type, asset::AUDIO);
  }

}  // namespace other
