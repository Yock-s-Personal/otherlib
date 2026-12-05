/**
 * \file tests/renderer/animation_graph_tests.cpp
 *
 * contract: a graph's player begins at the entry state, takes the first transition whose
 *  conditions hold, fades one state's pose into the next, mixes a blend's clips in step,
 *  and says what it entered, left and finished. headless: the rig and the clips are made here
 **/
#include <algorithm>
#include <string>

#include <gtest/gtest.h>

#include "core/fnv.hpp"

#include "model/animation_graph.hpp"

#include "other_test.hpp"

namespace other {

  class animation_graph_tests : public other_test {
   protected:
    /// two joints, one under the other, at rest where they are made
    static skeleton make_rig() {
      skeleton skel;
      skel.name = "rig";
      joint& a = skel.joints.emplace_back();
      a.name = "A";
      a.name_hash = FNV("A");
      joint& b = skel.joints.emplace_back();
      b.name = "B";
      b.name_hash = FNV("B");
      b.parent = 0;
      return skel;
    }

    /// moves a joint along one axis by a unit a second, so a pose says which clip it is
    ///  of and how far into it
    static animation_clip make_clip(const std::string& name, const glm::vec3& axis, float duration, const char* joint_name = "A") {
      animation_clip clip;
      clip.name = name;
      clip.duration = duration;
      joint_track& track = clip.joint_tracks.emplace_back();
      track.joint_name = joint_name;
      track.joint_name_hash = FNV(joint_name);
      track.position_keyframes.push_back({ 0.f, glm::vec3(0.f) });
      track.position_keyframes.push_back({ duration, axis * duration });
      return clip;
    }

    void SetUp() override {
      other_test::SetUp();
      its.emplace();
      its->rig = make_rig();
      its->clips.push_back(make_clip("idle", { 1.f, 0.f, 0.f }, 1.f));
      its->clips.push_back(make_clip("walk", { 0.f, 1.f, 0.f }, 2.f));
      its->clips.push_back(make_clip("run", { 0.f, 0.f, 1.f }, 4.f));
      its->clips.push_back(make_clip("jump", { 1.f, 1.f, 0.f }, 0.5f));
      its->clips.push_back(make_clip("other-rig", { 1.f, 0.f, 0.f }, 1.f, "Z"));
      find = [this](const graph_clip& named) -> const animation_clip* {
        const auto found = std::ranges::find(its->clips, named.name, &animation_clip::name);
        return found != its->clips.end() ? &*found : nullptr;
      };
    }

    void TearDown() override {
      its.reset();
      other_test::TearDown();
    }

    static graph_state state_of(const std::string& name, const std::string& clip, bool looping = true) {
      graph_state state;
      state.name = name;
      state.clip.name = clip;
      state.looping = looping;
      return state;
    }

    static graph_transition transition_of(const std::string& from, const std::string& to, float length = 0.f) {
      graph_transition transition;
      transition.from = from;
      transition.to = to;
      transition.length = length;
      return transition;
    }

    static graph_condition condition_of(const std::string& parameter, graph_condition::compare how, float value = 0.f) {
      return { .parameter = parameter, .how = how, .value = value };
    }

    /// idle, walk, run and a jump that does not loop, with a parameter of each kind
    static animation_graph make_graph() {
      animation_graph graph;
      graph.name = "test";
      graph.parameters.push_back({ .name = "speed", .kind = graph_parameter::NUMBER });
      graph.parameters.push_back({ .name = "count", .kind = graph_parameter::WHOLE, .starts_at = 2.f });
      graph.parameters.push_back({ .name = "armed", .kind = graph_parameter::FLAG });
      graph.parameters.push_back({ .name = "jump", .kind = graph_parameter::TRIGGER });
      graph.states.push_back(state_of("idle", "idle"));
      graph.states.push_back(state_of("walk", "walk"));
      graph.states.push_back(state_of("run", "run"));
      graph.states.push_back(state_of("jump", "jump", false));
      graph.entry = "idle";
      return graph;
    }

    /// a tick's notices, as "entered:walk"
    ostd::vector<std::string> tick(const animation_graph& graph, float seconds) {
      ostd::vector<graph_notice> told;
      its->player.advance(seconds, its->rig, find, its->made, told);
      return named(graph, told);
    }

    static ostd::vector<std::string> named(const animation_graph& graph, const ostd::vector<graph_notice>& told) {
      static constexpr const char* kWhat[] = { "left", "entered", "finished" };
      ostd::vector<std::string> out;
      for (const graph_notice& notice : told) {
        out.push_back(std::string(kWhat[notice.what]) + ":" + graph.states[notice.state].name);
      }
      return out;
    }

    static void expect_near(const glm::vec3& actual, const glm::vec3& expected) {
      EXPECT_NEAR(actual.x, expected.x, 1e-4f);
      EXPECT_NEAR(actual.y, expected.y, 1e-4f);
      EXPECT_NEAR(actual.z, expected.z, 1e-4f);
    }

    struct parts {
      skeleton rig;
      ostd::vector<animation_clip> clips;
      graph_player player;
      pose made;
    };

    /// made in SetUp: their containers are the arena's, which is not there before it
    opt<parts> its;
    graph_player::clip_finder find;
  };

  TEST_F(animation_graph_tests, link_says_what_a_graph_names_that_it_has_not) {
    animation_graph good = make_graph();
    EXPECT_TRUE(good.link().empty());
    EXPECT_TRUE(good.linked);
    EXPECT_EQ(good.entry_index, 0);

    animation_graph bad = make_graph();
    bad.entry = "nowhere";
    bad.transitions.push_back(transition_of("idle", "gone"));
    bad.transitions.push_back(transition_of("idle", "walk"));
    bad.transitions.back().conditions.push_back(condition_of("missing", graph_condition::GREATER));
    /// a trigger is asked for, and a number is not
    bad.transitions.back().conditions.push_back(condition_of("jump", graph_condition::GREATER));
    bad.transitions.back().conditions.push_back(condition_of("speed", graph_condition::TRIGGERED));
    bad.states[1].blend_by = "armed";
    EXPECT_EQ(bad.link().size(), 7u);
    EXPECT_FALSE(bad.linked);

    ostd::vector<graph_notice> told;
    EXPECT_FALSE(its->player.begin(bad, told));
    EXPECT_TRUE(told.empty());
    EXPECT_EQ(its->player.graph(), nullptr);
  }

  TEST_F(animation_graph_tests, a_play_begins_at_the_entry_state_with_the_parameters_the_graph_gives) {
    animation_graph graph = make_graph();
    ASSERT_TRUE(graph.link().empty());

    ostd::vector<graph_notice> told;
    ASSERT_TRUE(its->player.begin(graph, told));
    EXPECT_EQ(named(graph, told), ostd::vector<std::string>{ "entered:idle" });
    EXPECT_TRUE(its->player.runs(&graph));
    EXPECT_EQ(its->player.state(), 0);
    EXPECT_FALSE(its->player.in_transition());
    EXPECT_EQ(its->player.value("count"), opt<float>(2.f));
    EXPECT_EQ(its->player.value("speed"), opt<float>(0.f));
    EXPECT_FALSE(its->player.value("nothing").has_value());

    /// a whole number is rounded, a flag is up or down, and a name it has not is refused
    EXPECT_TRUE(its->player.set("count", 2.6f));
    EXPECT_EQ(its->player.value("count"), opt<float>(3.f));
    EXPECT_TRUE(its->player.set("armed", 7.f));
    EXPECT_EQ(its->player.value("armed"), opt<float>(1.f));
    EXPECT_FALSE(its->player.set("nothing", 1.f));

    /// idle moves its joint a unit a second along x, and goes round
    EXPECT_TRUE(tick(graph, 0.25f).empty());
    expect_near(its->made.positions[0], { 0.25f, 0.f, 0.f });
    EXPECT_TRUE(tick(graph, 1.f).empty());
    expect_near(its->made.positions[0], { 0.25f, 0.f, 0.f });
    EXPECT_NEAR(its->player.phase(), 0.25f, 1e-4f);
  }

  TEST_F(animation_graph_tests, the_first_transition_that_holds_is_taken_and_its_trigger_is_put_down) {
    animation_graph graph = make_graph();
    graph.transitions.push_back(transition_of("", "jump"));
    graph.transitions.back().conditions.push_back(condition_of("jump", graph_condition::TRIGGERED));
    graph.transitions.push_back(transition_of("idle", "walk"));
    graph.transitions.back().conditions.push_back(condition_of("speed", graph_condition::GREATER, 0.5f));
    graph.transitions.back().conditions.push_back(condition_of("count", graph_condition::EQUAL, 2.f));
    graph.transitions.push_back(transition_of("idle", "run"));
    graph.transitions.back().conditions.push_back(condition_of("speed", graph_condition::GREATER, 2.f));
    ASSERT_TRUE(graph.link().empty());

    ostd::vector<graph_notice> told;
    ASSERT_TRUE(its->player.begin(graph, told));
    EXPECT_TRUE(tick(graph, 0.1f).empty());

    /// both of its conditions have to hold
    ASSERT_TRUE(its->player.set("speed", 1.f));
    ASSERT_TRUE(its->player.set("count", 3.f));
    EXPECT_TRUE(tick(graph, 0.1f).empty());

    /// the state's own go before those from any state, in the order they are listed:
    ///  walk and not run, and the jump waits with its trigger still up
    ASSERT_TRUE(its->player.set("speed", 3.f));
    ASSERT_TRUE(its->player.set("count", 2.f));
    ASSERT_TRUE(its->player.set("jump", 1.f));
    const ostd::vector<std::string> to_walk = { "left:idle", "entered:walk" };
    EXPECT_EQ(tick(graph, 0.1f), to_walk);
    EXPECT_EQ(its->player.value("jump"), opt<float>(1.f));

    const ostd::vector<std::string> to_jump = { "left:walk", "entered:jump" };
    EXPECT_EQ(tick(graph, 0.1f), to_jump);
    EXPECT_EQ(its->player.value("jump"), opt<float>(0.f));

    /// one from any state to the state it is in is not taken again
    ASSERT_TRUE(its->player.set("jump", 1.f));
    EXPECT_TRUE(tick(graph, 0.1f).empty());
    EXPECT_EQ(its->player.value("jump"), opt<float>(1.f));
  }

  TEST_F(animation_graph_tests, a_transition_fades_one_state_into_the_next_and_is_not_broken) {
    animation_graph graph = make_graph();
    graph.transitions.push_back(transition_of("idle", "walk", 1.f));
    graph.transitions.back().conditions.push_back(condition_of("armed", graph_condition::EQUAL, 1.f));
    graph.transitions.push_back(transition_of("", "run"));
    graph.transitions.back().conditions.push_back(condition_of("speed", graph_condition::GREATER, 0.5f));
    ASSERT_TRUE(graph.link().empty());

    ostd::vector<graph_notice> told;
    ASSERT_TRUE(its->player.begin(graph, told));
    ASSERT_TRUE(its->player.set("armed", 1.f));

    /// taken, and still the state it leaves: nothing is told until it is over
    EXPECT_TRUE(tick(graph, 0.25f).empty());
    EXPECT_EQ(its->player.state(), 0);
    EXPECT_EQ(its->player.entering(), 1);
    EXPECT_TRUE(its->player.in_transition());
    expect_near(its->made.positions[0], { 0.25f, 0.f, 0.f });

    /// half way: both states have gone on, and the pose is half of each. what would
    ///  take it elsewhere waits
    ASSERT_TRUE(its->player.set("speed", 1.f));
    EXPECT_TRUE(tick(graph, 0.5f).empty());
    EXPECT_NEAR(its->player.faded(), 0.5f, 1e-4f);
    EXPECT_EQ(its->player.entering(), 1);
    expect_near(its->made.positions[0], { 0.375f, 0.25f, 0.f });

    const ostd::vector<std::string> over = { "left:idle", "entered:walk" };
    EXPECT_EQ(tick(graph, 0.5f), over);
    EXPECT_EQ(its->player.state(), 1);
    EXPECT_FALSE(its->player.in_transition());
    expect_near(its->made.positions[0], { 0.f, 1.f, 0.f });

    /// and now what waited is tried
    const ostd::vector<std::string> to_run = { "left:walk", "entered:run" };
    EXPECT_EQ(tick(graph, 0.1f), to_run);
  }

  TEST_F(animation_graph_tests, an_exit_time_waits_for_the_state_to_have_played_that_part) {
    animation_graph graph = make_graph();
    graph.transitions.push_back(transition_of("idle", "walk"));
    graph.transitions.back().exit_time = 0.5f;
    ASSERT_TRUE(graph.link().empty());

    ostd::vector<graph_notice> told;
    ASSERT_TRUE(its->player.begin(graph, told));
    EXPECT_TRUE(tick(graph, 0.3f).empty());
    EXPECT_EQ(its->player.state(), 0);
    const ostd::vector<std::string> to_walk = { "left:idle", "entered:walk" };
    EXPECT_EQ(tick(graph, 0.3f), to_walk);
  }

  TEST_F(animation_graph_tests, a_blend_mixes_the_two_clips_nearest_its_parameter_in_step) {
    animation_graph graph = make_graph();
    graph_state move;
    move.name = "move";
    move.blend_by = "speed";
    /// listed out of order: link sorts them
    move.blend.push_back({ .clip = { .name = "run" }, .at = 1.f });
    move.blend.push_back({ .clip = { .name = "walk" }, .at = 0.f });
    graph.states.push_back(move);
    graph.entry = "move";
    ASSERT_TRUE(graph.link().empty());

    ostd::vector<graph_notice> told;
    ASSERT_TRUE(its->player.begin(graph, told));

    /// half way between a walk of 2 s and a run of 4 s the state is 3 s long: 1.5 s is
    ///  half of it, and each clip is at its own half
    ASSERT_TRUE(its->player.set("speed", 0.5f));
    EXPECT_TRUE(tick(graph, 1.5f).empty());
    EXPECT_NEAR(its->player.phase(), 0.5f, 1e-4f);
    expect_near(its->made.positions[0], { 0.f, 0.5f, 1.f });

    /// at a clip's own value, and past the last, the pose is that clip's alone
    ASSERT_TRUE(its->player.set("speed", 0.f));
    EXPECT_TRUE(tick(graph, 0.f).empty());
    expect_near(its->made.positions[0], { 0.f, 1.f, 0.f });
    ASSERT_TRUE(its->player.set("speed", 5.f));
    EXPECT_TRUE(tick(graph, 0.f).empty());
    expect_near(its->made.positions[0], { 0.f, 0.f, 2.f });
  }

  TEST_F(animation_graph_tests, a_state_that_does_not_loop_stops_at_its_end_and_is_finished_once) {
    animation_graph graph = make_graph();
    graph.entry = "jump";
    ASSERT_TRUE(graph.link().empty());

    ostd::vector<graph_notice> told;
    ASSERT_TRUE(its->player.begin(graph, told));
    EXPECT_TRUE(tick(graph, 0.4f).empty());
    EXPECT_EQ(tick(graph, 0.4f), ostd::vector<std::string>{ "finished:jump" });
    EXPECT_FLOAT_EQ(its->player.phase(), 1.f);
    expect_near(its->made.positions[0], { 0.5f, 0.5f, 0.f });
    EXPECT_TRUE(tick(graph, 0.4f).empty());
    expect_near(its->made.positions[0], { 0.5f, 0.5f, 0.f });
  }

  TEST_F(animation_graph_tests, a_script_goes_to_a_state_whatever_the_transitions_say) {
    animation_graph graph = make_graph();
    ASSERT_TRUE(graph.link().empty());

    ostd::vector<graph_notice> told;
    ASSERT_TRUE(its->player.begin(graph, told));
    EXPECT_FALSE(its->player.go_to("nowhere", 0.5f));
    ASSERT_TRUE(its->player.go_to("walk", 0.5f));
    EXPECT_TRUE(tick(graph, 0.1f).empty());
    EXPECT_EQ(its->player.entering(), 1);

    /// asked again while that is under way: it is over at once, and the new one begins
    ASSERT_TRUE(its->player.go_to("run", 0.f));
    const ostd::vector<std::string> both = { "left:idle", "entered:walk", "left:walk", "entered:run" };
    EXPECT_EQ(tick(graph, 0.1f), both);
    EXPECT_EQ(its->player.state(), 2);
  }

  TEST_F(animation_graph_tests, a_state_with_no_clip_that_fits_the_rig_stays_in_its_bind_pose) {
    animation_graph graph = make_graph();
    graph.states.push_back(state_of("missing", "no-such-clip"));
    graph.states.push_back(state_of("other", "other-rig"));
    graph.entry = "missing";
    ASSERT_TRUE(graph.link().empty());
    its->rig.joints[0].bind_position = { 3.f, 2.f, 1.f };

    ostd::vector<graph_notice> told;
    ASSERT_TRUE(its->player.begin(graph, told));
    EXPECT_TRUE(tick(graph, 0.2f).empty());
    ASSERT_EQ(its->made.size(), 2u);
    expect_near(its->made.positions[0], { 3.f, 2.f, 1.f });

    /// a clip that moves none of this rig's joints
    ASSERT_TRUE(its->player.go_to("other", 0.f));
    tick(graph, 0.2f);
    EXPECT_EQ(its->player.state(), 5);
    tick(graph, 0.2f);
    expect_near(its->made.positions[0], { 3.f, 2.f, 1.f });
  }

  TEST_F(animation_graph_tests, a_player_whose_graph_took_other_contents_is_begun_again_with_its_values) {
    animation_graph graph = make_graph();
    ASSERT_TRUE(graph.link().empty());
    graph.serial = 1;

    ostd::vector<graph_notice> told;
    ASSERT_TRUE(its->player.begin(graph, told));
    ASSERT_TRUE(its->player.runs(&graph));
    ASSERT_TRUE(its->player.set("speed", 3.f));
    ASSERT_TRUE(its->player.set("armed", 1.f));
    ASSERT_TRUE(its->player.go_to("walk", 0.f));
    tick(graph, 0.1f);
    ASSERT_EQ(its->player.state(), 1);

    /// other contents where it is, as what holds a graph gives them: a parameter gone, a
    ///  new one, and one kept under its name
    animation_graph next;
    next.name = "test";
    next.parameters.push_back({ .name = "lean", .kind = graph_parameter::NUMBER, .starts_at = 0.5f });
    next.parameters.push_back({ .name = "speed", .kind = graph_parameter::NUMBER });
    next.states.push_back(state_of("run", "run"));
    next.entry = "run";
    ASSERT_TRUE(next.link().empty());
    next.replaced = graph.serial;
    for (const graph_parameter& parameter : graph.parameters) {
      next.replaced_parameters.push_back(parameter.name);
    }
    next.serial = 2;
    graph = std::move(next);

    /// it is on none of this: it is asked nothing, and is not run as it stands
    EXPECT_FALSE(its->player.runs(&graph));
    EXPECT_FALSE(its->player.set("speed", 9.f));
    EXPECT_FALSE(its->player.value("speed").has_value());
    EXPECT_FALSE(its->player.go_to("run", 0.f));

    told.clear();
    ASSERT_TRUE(its->player.begin(graph, told));
    EXPECT_EQ(named(graph, told), (ostd::vector<std::string>{ "entered:run" }));
    EXPECT_TRUE(its->player.runs(&graph));
    ASSERT_TRUE(its->player.value("speed").has_value());
    EXPECT_FLOAT_EQ(*its->player.value("speed"), 3.f);
    ASSERT_TRUE(its->player.value("lean").has_value());
    EXPECT_FLOAT_EQ(*its->player.value("lean"), 0.5f);
    EXPECT_FALSE(its->player.value("armed").has_value());

    /// ended and begun from nothing, it has what the graph says
    its->player.end();
    told.clear();
    ASSERT_TRUE(its->player.begin(graph, told));
    EXPECT_FLOAT_EQ(*its->player.value("speed"), 0.f);
  }

}  // namespace other
