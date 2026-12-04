/**
 * \file tests/scripting/script_audio_tests.cpp
 *
 * sound and animation as a script has them, asked from C#, from Lua and from a program
 * and put beside what the engine holds: a source begun, held, let go and stopped, its
 * place and its clip's length, every sound stopped, a sound played once, a bus, and an
 * animation played from its start, stopped and measured. on the audio's own clock for tests
 **/
#include <charconv>
#include <functional>

#include <glm/glm.hpp>

#include "object/animation_component.hpp"
#include "object/audio_source_component.hpp"
#include "object/render_component.hpp"
#include "scene/asset_hold_tests.hpp"

#include "driver/systems/audio_system.hpp"
#include "scripting/script_assets.hpp"
#include "scripting/script_audio.hpp"

#include "audio/audio_environment.hpp"
#include "audio/audio_test_fixtures.hpp"
#include "script_api_tests.hpp"

namespace other {
  namespace {

    constexpr natural_t kClipId = 0xC11A;
    constexpr float kClipSeconds = 2.f;

    /// the asset a script holds as the sound, which the suite's audio has under kClipId
    natural_t sound_asset = 0;
    natural_t clip_of(const natural_t asset_id) {
      return asset_id != 0 && (asset_id == kClipId || asset_id == sound_asset) ? kClipId : 0;
    }

    constexpr std::string_view kLuaNames =
      "local a, n, o, T, B = Other:Audio(), Other:Animation(), Other:Object(), Other:Tell(), Other.Enums.AudioBus\n"
      "local radio, bell, walker, mark = o:WithTagAt('radio', 0), o:WithTagAt('bell', 0), o:WithTagAt('walker', 0), o:WithTagAt('mark', 0)\n"
      "local sound = Other:Assets():Id('heldassets://walk.oanim')\n";
    constexpr std::string_view kProgramNames =
      "let radio = object.with_tag_at(\"radio\", 0)\n"
      "let bell = object.with_tag_at(\"bell\", 0)\n"
      "let walker = object.with_tag_at(\"walker\", 0)\n"
      "let mark = object.with_tag_at(\"mark\", 0)\n"
      "let sound = asset.id(\"heldassets://walk.oanim\")\n";

  }  // namespace

  class script_audio_tests : public script_api_test {
   protected:
    void SetUp() override {
      script_api_test::SetUp();
      rig.emplace();
      /// a clip of the rig's stands for the sound: a script holds it as it would a sound's
      ///  file, and it is an animation a second long besides
      walk = rig->handler->hold_asset(rig->clip("walk"), asset::ANIMATION);
      ASSERT_TRUE(rig->loaded(walk));
      sound_asset = walk;
      detail::set_assets_for_bindings(rig->handler.get());

      audio_config config{};
      config.force_pump_mode = true;
      ASSERT_TRUE(env.initialize(config));
      env.add_clip(kClipId, make_test_clip(kClipSeconds));
      detail::set_audio_for_bindings(&env, &clip_of);
    }

    void TearDown() override {
      detail::set_audio_for_bindings(nullptr);
      env.stop_all_voices();
      env.remove_clip(kClipId);
      env.shutdown();
      detail::set_assets_for_bindings(nullptr);
      sound_asset = 0;
      rig.reset();
      script_api_test::TearDown();
    }

    /// a "Radio" that loops and a "Bell" that does not, neither begun; a "Walker" with the
    ///  rig's clip as its animation; a "Mark" with neither. each has its name in small
    ///  letters as a tag. the scene plays
    struct sound_scene : bound_scene {
      audio_environment& env;
      audio_reconcile_state state;
      natural_t radio = 0;
      natural_t bell = 0;
      natural_t walker = 0;
      natural_t mark = 0;

      sound_scene(audio_environment& audio, const natural_t clip)
          : env(audio) {
        radio = add("Radio", true);
        bell = add("Bell", false);
        scene_object& walks = s.create_object(std::string{ "Walker" });
        walker = walks.id;
        s.add_component<render_component>(&walks);
        animation_component animation = {};
        animation.animation_asset_id = clip;
        animation.playing = false;
        s.add_component<animation_component>(&walks, std::move(animation));
        EXPECT_TRUE(s.add_object_tag(walker, "walker"));
        mark = s.create_object(std::string{ "Mark" }).id;
        EXPECT_TRUE(s.add_object_tag(mark, "mark"));
        s.play();
        reconcile();
      }
      ~sound_scene() {
        s.stop();
        reconcile();
        env.stop_all_voices();
      }

      natural_t add(const std::string& name, const bool looping) {
        scene_object& made = s.create_object(name);
        audio_source_component source = {};
        source.clip_asset_id = kClipId;
        source.looping = looping;
        source.spatial = false;
        s.add_component<audio_source_component>(&made, std::move(source));
        std::string tag = name;
        std::ranges::transform(tag, tag.begin(), [](const unsigned char c) -> char { return static_cast<char>(std::tolower(c)); });
        EXPECT_TRUE(s.add_object_tag(made.id, tag));
        return made.id;
      }

      void reconcile() {
        reconcile_scene_audio(&s, &env, [](const natural_t asset_id) -> natural_t { return clip_of(asset_id); }, 1.0 / 60.0, state);
      }
      audio_source_component& source(const natural_t object) { return *s.try_get_component<audio_source_component>(object); }
      animation_component& animation() { return *s.try_get_component<animation_component>(walker); }
    };

    std::vector<std::string> lua_says(const std::string_view code) {
      return lua_tells(std::format("{}{}", kLuaNames, code));
    }
    std::vector<std::string> program_says(const std::string_view code) {
      return program_tells(std::format("{}{}", kProgramNames, code));
    }

    enum class by { CSHARP,
                    LUA,
                    PROGRAM };
    constexpr static by kEach[] = { by::CSHARP, by::LUA, by::PROGRAM };
    static std::string_view name_of(const by who) {
      return who == by::CSHARP ? "C#" : who == by::LUA ? "Lua" :
                                                         "a program";
    }

    /// one thing done in one of the three. false when it could not be done at all
    ::testing::AssertionResult done(const by who, const std::function<int32_t()>& in_csharp, const std::string_view in_lua, const std::string_view in_program) {
      switch (who) {
        case by::CSHARP: {
          const int32_t answer = in_csharp();
          return answer == 1 ? ::testing::AssertionSuccess() : ::testing::AssertionFailure() << "C# answered " << answer;
        }

        case by::LUA: {
          const std::string error = lua_error(std::format("{}{}", kLuaNames, in_lua));
          return error.empty() ? ::testing::AssertionSuccess() : ::testing::AssertionFailure() << "Lua raised: " << error;
        }

        case by::PROGRAM: {
          const opt<program_end> end = run_program(std::format("{}{}", kProgramNames, in_program));
          if (!end.has_value()) {
            return ::testing::AssertionFailure() << "the program did not build: " << said;
          }
          if (end->flag != static_cast<uint64_t>(VM_OK)) {
            return ::testing::AssertionFailure() << "the program's last row left " << end->flag;
          }
          return end->stopped ? ::testing::AssertionSuccess() : ::testing::AssertionFailure() << "the program did not come to its end";
        }

        default: return ::testing::AssertionFailure() << "nobody to ask";
      }
    }

    /// one number read in one of the three. a number that is none when it could not be read
    double number(const by who, const std::function<float()>& in_csharp, const std::string_view in_lua, const std::string_view in_program) {
      if (who == by::CSHARP) {
        return static_cast<double>(in_csharp());
      }
      const std::vector<std::string> told = who == by::LUA ? lua_says(std::format("T:Number({})", in_lua)) : program_says(std::format("tell number {}\n", in_program));
      double read = 0.0;
      if (told.size() != 1 || std::from_chars(told[0].data(), told[0].data() + told[0].size(), read).ec != std::errc{}) {
        ADD_FAILURE() << name_of(who) << " told " << (told.empty() ? std::string{ "nothing" } : told[0]);
        return std::numeric_limits<double>::quiet_NaN();
      }
      return read;
    }

    /// one yes or no read in one of the three
    ::testing::AssertionResult flag(const by who, const std::function<float()>& in_csharp, const std::string_view in_lua, const std::string_view in_program) {
      if (who == by::CSHARP) {
        return in_csharp() != 0.f ? ::testing::AssertionSuccess() : ::testing::AssertionFailure() << "C# says no";
      }
      const std::vector<std::string> told = who == by::LUA ? lua_says(std::format("T:Flag({})", in_lua)) : program_says(std::format("tell flag {}\n", in_program));
      if (told.size() == 1 && told[0] == "true") {
        return ::testing::AssertionSuccess();
      }
      return ::testing::AssertionFailure() << name_of(who) << " told " << (told.empty() ? std::string{ "nothing" } : told[0]);
    }

    int32_t probe_do(const int32_t what, const int32_t which, const float value = 0.f) { return csharp<int32_t>("AudioProbe", "Do", what, which, value); }
    float probe_read(const int32_t what, const int32_t which) { return csharp<float>("AudioProbe", "Read", what, which); }

    opt<asset_rig> rig;
    audio_environment env;
    natural_t walk = 0;
  };

  TEST_F(script_audio_tests, a_sound_is_begun_held_let_go_and_stopped_by_each) {
    for (const by who : kEach) {
      sound_scene at{ env, walk };
      audio_source_component& radio = at.source(at.radio);
      ASSERT_EQ(env.live_voice_count(), 0u);
      EXPECT_FALSE(flag(who, [&] { return probe_read(0, 0); }, "a:Playing(radio)", "audio.playing(radio)")) << name_of(who);

      ASSERT_TRUE(done(who, [&] { return probe_do(0, 0); }, "a:Play(radio)", "audio play radio\n")) << name_of(who);
      at.reconcile();
      EXPECT_TRUE(radio.playing) << name_of(who);
      ASSERT_NE(radio.voice, 0u) << name_of(who);
      EXPECT_TRUE(flag(who, [&] { return probe_read(0, 0); }, "a:Playing(radio)", "audio.playing(radio)")) << name_of(who);
      EXPECT_FALSE(flag(who, [&] { return probe_read(1, 0); }, "a:Paused(radio)", "audio.paused(radio)")) << name_of(who);

      /// held, it is where it was however long it is held
      env.pump(0.2);
      ASSERT_TRUE(done(who, [&] { return probe_do(1, 0); }, "a:Pause(radio)", "audio pause radio\n")) << name_of(who);
      at.reconcile();
      EXPECT_TRUE(env.voice_held(radio.voice)) << name_of(who);
      EXPECT_TRUE(flag(who, [&] { return probe_read(1, 0); }, "a:Paused(radio)", "audio.paused(radio)")) << name_of(who);
      EXPECT_TRUE(radio.playing) << name_of(who) << ": paused is not stopped";
      const double held_at = number(who, [&] { return probe_read(2, 0); }, "a:Time(radio)", "audio.time(radio)");
      EXPECT_NEAR(held_at, 0.2, 0.02) << name_of(who);
      env.pump(0.3);
      at.reconcile();
      EXPECT_NEAR(number(who, [&] { return probe_read(2, 0); }, "a:Time(radio)", "audio.time(radio)"), held_at, 1e-3) << name_of(who);

      ASSERT_TRUE(done(who, [&] { return probe_do(2, 0); }, "a:Resume(radio)", "audio resume radio\n")) << name_of(who);
      at.reconcile();
      EXPECT_FALSE(env.voice_held(radio.voice)) << name_of(who);
      env.pump(0.1);
      EXPECT_NEAR(number(who, [&] { return probe_read(2, 0); }, "a:Time(radio)", "audio.time(radio)"), held_at + 0.1, 0.02) << name_of(who);

      /// stopped, it has no voice, and played again it begins at its start and is not paused
      radio.paused = true;
      ASSERT_TRUE(done(who, [&] { return probe_do(3, 0); }, "a:Stop(radio)", "audio stop radio\n")) << name_of(who);
      at.reconcile();
      EXPECT_FALSE(radio.playing) << name_of(who);
      EXPECT_FALSE(radio.paused) << name_of(who);
      EXPECT_EQ(radio.voice, 0u) << name_of(who);
      EXPECT_EQ(env.live_voice_count(), 0u) << name_of(who);
      radio.paused = true;
      ASSERT_TRUE(done(who, [&] { return probe_do(0, 0); }, "a:Play(radio)", "audio play radio\n")) << name_of(who);
      at.reconcile();
      EXPECT_FALSE(radio.paused) << name_of(who);
      EXPECT_LT(number(who, [&] { return probe_read(2, 0); }, "a:Time(radio)", "audio.time(radio)"), 0.05) << name_of(who);
    }
  }

  TEST_F(script_audio_tests, a_sounds_place_is_set_and_read_and_its_length_by_each) {
    for (const by who : kEach) {
      sound_scene at{ env, walk };
      EXPECT_NEAR(number(who, [&] { return probe_read(3, 0); }, "a:Length(radio)", "audio.length(radio)"), static_cast<double>(kClipSeconds), 1e-3) << name_of(who);

      /// set before it plays, it is where it begins
      ASSERT_TRUE(done(who, [&] { return probe_do(4, 0, 1.25f); }, "a:SetTime(radio, 1.25)", "audio set_time radio 1.25\n")) << name_of(who);
      EXPECT_NEAR(number(who, [&] { return probe_read(2, 0); }, "a:Time(radio)", "audio.time(radio)"), 1.25, 1e-3) << name_of(who);
      at.source(at.radio).playing = true;
      at.reconcile();
      EXPECT_NEAR(number(who, [&] { return probe_read(2, 0); }, "a:Time(radio)", "audio.time(radio)"), 1.25, 0.01) << name_of(who);

      /// and one that plays is moved
      ASSERT_TRUE(done(who, [&] { return probe_do(4, 0, 0.5f); }, "a:SetTime(radio, 0.5)", "audio set_time radio 0.5\n")) << name_of(who);
      at.reconcile();
      EXPECT_NEAR(scene_audio::seconds_of(at.s, at.radio, &env), 0.5f, 0.01f) << name_of(who);
    }

    /// a place before the start is no place
    sound_scene at{ env, walk };
    EXPECT_EQ(lua_says("local done, why = a:SetTime(radio, -1)\nT:Flag(why ~= nil)"), std::vector<std::string>{ "true" });
    const opt<program_end> end = run_program(std::format("{}let before = 0.0 - 1.0\naudio set_time radio before\n", kProgramNames));
    ASSERT_TRUE(end.has_value()) << said;
    EXPECT_EQ(end->flag, static_cast<uint64_t>(VM_BAD_ARGUMENT));
    EXPECT_LT(at.source(at.radio).seek_to, 0.f);
  }

  TEST_F(script_audio_tests, every_sound_is_stopped_by_each) {
    for (const by who : kEach) {
      sound_scene at{ env, walk };
      at.source(at.radio).playing = true;
      at.source(at.bell).playing = true;
      at.source(at.bell).paused = true;
      at.reconcile();
      voice_params once = {};
      once.clip_hash = kClipId;
      once.spatial = false;
      env.play_one_shot(once);
      ASSERT_EQ(env.live_voice_count(), 3u);

      ASSERT_TRUE(done(who, [&] { return csharp<int32_t>("AudioProbe", "All", 0, 0.f); }, "a:StopAll()", "audio stop_all\n")) << name_of(who);
      EXPECT_EQ(env.live_voice_count(), 0u) << name_of(who);
      EXPECT_FALSE(at.source(at.radio).playing) << name_of(who);
      EXPECT_FALSE(at.source(at.bell).playing) << name_of(who);
      EXPECT_FALSE(at.source(at.bell).paused) << name_of(who);
      at.reconcile();
      EXPECT_TRUE(at.state.finished.empty()) << name_of(who) << ": what was stopped has not finished";
    }
  }

  TEST_F(script_audio_tests, a_sound_is_played_once_by_each) {
    ASSERT_EQ(csharp<int32_t>("AudioProbe", "All", 1, 0.f), 1);
    for (const by who : kEach) {
      sound_scene at{ env, walk };
      ASSERT_TRUE(done(who, [&] { return csharp<int32_t>("AudioProbe", "All", 2, 1.5f); }, "a:PlayOneShot(sound, Vec3.new(1, 2, 3), 0.5, 1.5, B.SFX, false)", "audio play_one_shot sound [1.0, 2.0, 3.0] 0.5 1.5 AudioBus.SFX false\n")) << name_of(who);
      ASSERT_EQ(env.live_voice_count(), 1u) << name_of(who);
      ASSERT_EQ(env.one_shot_pitches().size(), 1u) << name_of(who);
      EXPECT_FLOAT_EQ(env.one_shot_pitches()[0], 1.5f) << name_of(who);

      /// in a scene at half speed it is at half its pitch, but for one outside the scale
      at.s.set_time_scale(0.5);
      ASSERT_TRUE(done(who, [&] { return csharp<int32_t>("AudioProbe", "All", 3, 1.5f); }, "a:PlayOneShot(sound, Vec3.new(1, 2, 3), 0.5, 1.5, B.SFX, true)", "audio play_one_shot sound [1.0, 2.0, 3.0] 0.5 1.5 AudioBus.SFX true\n")) << name_of(who);
      at.reconcile();
      ostd::vector<float> pitches = env.one_shot_pitches();
      std::ranges::sort(pitches);
      ASSERT_EQ(pitches.size(), 2u) << name_of(who);
      EXPECT_FLOAT_EQ(pitches[0], 0.75f) << name_of(who);
      EXPECT_FLOAT_EQ(pitches[1], 1.5f) << name_of(who);
      at.s.set_time_scale(1.0);
    }

    /// a bus there is none of and a clip that is none play nothing, and say so
    sound_scene at{ env, walk };
    EXPECT_EQ(csharp<int32_t>("AudioProbe", "All", 4, 1.f), 0);
    EXPECT_EQ(csharp<int32_t>("AudioProbe", "All", 5, 1.f), 0);
    EXPECT_EQ(lua_says("local done, why = a:PlayOneShot(sound, Vec3.new(0, 0, 0), 1, 1, 9, false)\nT:Flag(why ~= nil)"), std::vector<std::string>{ "true" });
    opt<program_end> end = run_program(std::format("{}audio play_one_shot sound [0.0, 0.0, 0.0] 1.0 1.0 9 false\n", kProgramNames));
    ASSERT_TRUE(end.has_value()) << said;
    EXPECT_EQ(end->flag, static_cast<uint64_t>(VM_BAD_ARGUMENT));
    end = run_program(std::format("{}let none = asset.id(\"heldassets://nothing.oanim\")\naudio play_one_shot none [0.0, 0.0, 0.0] 1.0 1.0 AudioBus.SFX false\n", kProgramNames));
    ASSERT_TRUE(end.has_value()) << said;
    EXPECT_EQ(end->flag, static_cast<uint64_t>(VM_BAD_ARGUMENT));
    EXPECT_EQ(env.live_voice_count(), 0u);
  }

  TEST_F(script_audio_tests, a_bus_is_read_and_set_by_each) {
    for (const by who : kEach) {
      sound_scene at{ env, walk };
      env.set_bus_volume(audio_bus::MUSIC, 1.f);
      env.reset_buses_outside_time_scale();

      ASSERT_TRUE(done(who, [&] { return csharp<int32_t>("AudioProbe", "Bus", 0, 0.25f); }, "a:SetBusVolume(B.MUSIC, 0.25)", "audio set_bus_volume AudioBus.MUSIC 0.25\n")) << name_of(who);
      EXPECT_FLOAT_EQ(env.bus_volume(audio_bus::MUSIC), 0.25f) << name_of(who);
      EXPECT_NEAR(number(who, [&] { return csharp<float>("AudioProbe", "BusRead", 0); }, "a:BusVolume(B.MUSIC)", "audio.bus_volume(AudioBus.MUSIC)"), 0.25, 1e-4) << name_of(who);

      /// the UI bus is outside the scene's time scale as it stands, and music is put there
      EXPECT_TRUE(flag(who, [&] { return csharp<float>("AudioProbe", "BusRead", 2); }, "a:BusIgnoresTimeScale(B.UI)", "audio.bus_ignores_time_scale(AudioBus.UI)")) << name_of(who);
      EXPECT_FALSE(flag(who, [&] { return csharp<float>("AudioProbe", "BusRead", 1); }, "a:BusIgnoresTimeScale(B.MUSIC)", "audio.bus_ignores_time_scale(AudioBus.MUSIC)")) << name_of(who);
      ASSERT_TRUE(done(who, [&] { return csharp<int32_t>("AudioProbe", "Bus", 1, 1.f); }, "a:SetBusIgnoresTimeScale(B.MUSIC, true)", "audio set_bus_ignores_time_scale AudioBus.MUSIC true\n")) << name_of(who);
      EXPECT_TRUE(env.bus_outside_time_scale(audio_bus::MUSIC)) << name_of(who);
      EXPECT_TRUE(flag(who, [&] { return csharp<float>("AudioProbe", "BusRead", 1); }, "a:BusIgnoresTimeScale(B.MUSIC)", "audio.bus_ignores_time_scale(AudioBus.MUSIC)")) << name_of(who);
      ASSERT_TRUE(done(who, [&] { return csharp<int32_t>("AudioProbe", "Bus", 1, 0.f); }, "a:SetBusIgnoresTimeScale(B.MUSIC, false)", "audio set_bus_ignores_time_scale AudioBus.MUSIC false\n")) << name_of(who);
      EXPECT_FALSE(env.bus_outside_time_scale(audio_bus::MUSIC)) << name_of(who);
    }
    env.set_bus_volume(audio_bus::MUSIC, 1.f);

    /// the four are named, and a fifth is none
    EXPECT_EQ(lua_says("T:Whole(B.MASTER)\nT:Whole(B.MUSIC)\nT:Whole(B.SFX)\nT:Whole(B.UI)"), (std::vector<std::string>{ "0", "1", "2", "3" }));
    EXPECT_EQ(lua_says("local volume, why = a:BusVolume(9)\nT:Flag(why ~= nil)"), std::vector<std::string>{ "true" });
    const opt<program_end> end = run_program("let volume = audio.bus_volume(9)\n");
    ASSERT_TRUE(end.has_value()) << said;
    EXPECT_EQ(end->flag, static_cast<uint64_t>(VM_BAD_ARGUMENT));
  }

  TEST_F(script_audio_tests, an_animation_is_played_from_its_start_stopped_and_measured_by_each) {
    for (const by who : kEach) {
      sound_scene at{ env, walk };
      animation_component& animation = at.animation();
      /// the rig's clip is a second long
      EXPECT_NEAR(number(who, [&] { return csharp<float>("AudioProbe", "Animation", 0); }, "n:Length(walker)", "animation.length(walker)"), 1.0, 1e-4) << name_of(who);

      ASSERT_TRUE(done(who, [&] { return csharp<int32_t>("AudioProbe", "Animate", 3, 0.4f); }, "n:SetTime(walker, 0.4)", "animation set_time walker 0.4\n")) << name_of(who);
      EXPECT_FLOAT_EQ(animation.time, 0.4f) << name_of(who);
      EXPECT_NEAR(number(who, [&] { return csharp<float>("AudioProbe", "Animation", 1); }, "n:Time(walker)", "animation.time(walker)"), 0.4, 1e-4) << name_of(who);
      EXPECT_FALSE(flag(who, [&] { return csharp<float>("AudioProbe", "Animation", 2); }, "n:Playing(walker)", "animation.playing(walker)")) << name_of(who);

      /// played with no name it is the clip it has, from its start
      ASSERT_TRUE(done(who, [&] { return csharp<int32_t>("AudioProbe", "Animate", 0, 0.f); }, "n:Play(walker, '')", "animation play walker \"\"\n")) << name_of(who);
      EXPECT_FLOAT_EQ(animation.time, 0.f) << name_of(who);
      EXPECT_TRUE(animation.playing) << name_of(who);
      EXPECT_EQ(animation.animation_asset_id, walk) << name_of(who);
      EXPECT_TRUE(flag(who, [&] { return csharp<float>("AudioProbe", "Animation", 2); }, "n:Playing(walker)", "animation.playing(walker)")) << name_of(who);

      ASSERT_TRUE(done(who, [&] { return csharp<int32_t>("AudioProbe", "Animate", 2, 0.f); }, "n:Stop(walker)", "animation stop walker\n")) << name_of(who);
      EXPECT_FALSE(animation.playing) << name_of(who);

      /// played by name it is that clip of its model, from its start
      animation.time = 0.7f;
      ASSERT_TRUE(done(who, [&] { return csharp<int32_t>("AudioProbe", "Animate", 1, 0.f); }, "n:Play(walker, 'Run')", "animation play walker \"Run\"\n")) << name_of(who);
      EXPECT_EQ(animation.clip_name, "Run") << name_of(who);
      EXPECT_EQ(animation.animation_asset_id, 0u) << name_of(who);
      EXPECT_FLOAT_EQ(animation.time, 0.f) << name_of(who);
      EXPECT_TRUE(animation.playing) << name_of(who);
      /// a clip its model has not is no length
      EXPECT_NEAR(number(who, [&] { return csharp<float>("AudioProbe", "Animation", 0); }, "n:Length(walker)", "animation.length(walker)"), 0.0, 1e-4) << name_of(who);
    }
  }

  TEST_F(script_audio_tests, what_has_no_sound_or_no_animation_says_so) {
    sound_scene at{ env, walk };
    using told = std::vector<std::string>;
    EXPECT_EQ(lua_says("local done, why = a:Play(mark)\nT:Flag(why ~= nil)"), told{ "true" });
    EXPECT_EQ(lua_says("local seconds, why = a:Length(mark)\nT:Number(seconds)\nT:Flag(why ~= nil)"), (told{ text_of(0.0), "true" }));
    EXPECT_EQ(lua_says("local done, why = n:Play(mark, '')\nT:Flag(why ~= nil)"), told{ "true" });
    EXPECT_EQ(lua_says("local done, why = a:Pause(987654)\nT:Flag(why ~= nil)"), told{ "true" });

    const auto flag_of = [&](const std::string_view row) -> uint64_t {
      const opt<program_end> end = run_program(std::format("{}{}\n", kProgramNames, row));
      EXPECT_TRUE(end.has_value()) << said;
      return end.has_value() ? end->flag : 0;
    };
    EXPECT_EQ(flag_of("audio play mark"), static_cast<uint64_t>(VM_BAD_ARGUMENT));
    EXPECT_EQ(flag_of("audio set_time mark 1.0"), static_cast<uint64_t>(VM_BAD_ARGUMENT));
    EXPECT_EQ(flag_of("let seconds = audio.time(mark)"), static_cast<uint64_t>(VM_BAD_ARGUMENT));
    EXPECT_EQ(flag_of("animation stop mark"), static_cast<uint64_t>(VM_BAD_ARGUMENT));
    EXPECT_EQ(flag_of("let seconds = animation.length(radio)"), static_cast<uint64_t>(VM_BAD_ARGUMENT));
    EXPECT_EQ(flag_of("audio stop radio"), static_cast<uint64_t>(VM_OK));
  }

}  // namespace other
