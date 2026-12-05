/**
 * \file tests/editor/animation_graph_editor_service_tests.cpp
 *
 * an animation graph as the editor changes it: a copy of what its file holds that is the
 * editor's own until it is saved, with an undo of its own, and where its nodes are drawn
 * kept apart from it
 **/
#include <array>
#include <filesystem>
#include <fstream>

#include "object/animation_component.hpp"
#include "object/render_component.hpp"
#include "scene/scene.hpp"

#include "render/animation_graph_declarations.hpp"
#include "render/pipeline_declarations.hpp"

#include "other_test.hpp"
#include "services/animation_graph_editor_service.hpp"

namespace other {
  namespace {

    constexpr std::string_view kWalker = R"(animation-graph walker {
  entry = idle

  parameter pace number 0.0
  parameter jump trigger

  state idle { clip = "Idle" }
  state move {
    blend-by = pace
    blend-clip { at = 0.0  clip = "Walk" }
    blend-clip { at = 4.0  clip = "Run" }
  }

  transition {
    from = idle
    to = move
    condition { parameter = pace  is = greater  value = 0.5 }
  }
  transition {
    to = idle
    condition { parameter = jump  is = triggered }
  }
}
)";

  }  // namespace

  class animation_graph_editor_service_tests : public other_test {
   protected:
    void SetUp() override {
      other_test::SetUp();
      register_declaration_readers();
      const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
      sandbox = std::filesystem::temp_directory_path() / "other-animation-graph-editor-tests" / info->name();
      std::filesystem::remove_all(sandbox);
      std::filesystem::create_directories(sandbox);
      /// a file's time is what the test says it is: two writes in one moment are two times
      service.written_at = [this](const filepath&) -> int64_t {
        return clock;
      };
    }

    void TearDown() override {
      service.close();
      std::error_code ec;
      std::filesystem::remove_all(sandbox, ec);
      other_test::TearDown();
    }

    filepath write_file(const std::string_view name, const std::string_view text) {
      const filepath path = sandbox / name;
      std::ofstream file(path, std::ios::binary | std::ios::trunc);
      file << text;
      ++clock;
      return path;
    }

    static std::string text_of(const filepath& path) {
      std::ifstream file(path, std::ios::binary);
      return std::string{ std::istreambuf_iterator<char>{ file }, std::istreambuf_iterator<char>{} };
    }

    const animation_graph& graph() const { return service.copy(); }

    filepath sandbox;
    animation_graph_editor_service service;
    int64_t clock = 1;
  };

  TEST_F(animation_graph_editor_service_tests, a_graph_is_made_changed_and_saved_as_a_file_the_engine_reads) {
    const filepath file = sandbox / "box-ways.oass";
    ASSERT_EQ(service.create(file), "");
    EXPECT_NE(service.create(file), "") << "a file that is there is not written over";
    EXPECT_NE(service.create(sandbox / "two words.oass"), "");
    ASSERT_EQ(service.open(file), "");
    EXPECT_EQ(graph().name, "box-ways");
    ASSERT_EQ(graph().states.size(), 1u);
    EXPECT_EQ(graph().entry, "idle");
    EXPECT_FALSE(service.dirty());
    EXPECT_TRUE(service.problems().empty());

    ASSERT_EQ(service.rename_state(0, "side"), "");
    ASSERT_EQ(service.set_clip(0, -1, "ArmatureAction", ""), "");
    ASSERT_EQ(service.set_state(0, 0.25f, true), "");
    ASSERT_EQ(service.add_state("front"), "");
    ASSERT_EQ(service.set_clip(1, -1, "", "clips/front.oanim"), "");
    ASSERT_EQ(service.set_state(1, 1.f, false), "");
    ASSERT_EQ(service.add_parameter("pace", graph_parameter::NUMBER), "");
    ASSERT_EQ(service.add_parameter("back", graph_parameter::TRIGGER), "");
    ASSERT_EQ(service.add_transition("side", "front"), "");
    ASSERT_EQ(service.add_condition(0), "");
    ASSERT_EQ(service.set_condition(0, 0, "pace", graph_condition::GREATER, 0.5f), "");
    ASSERT_EQ(service.set_transition(0, 0.25f, 0.4f), "");
    ASSERT_EQ(service.add_transition(animation_graph_editor_service::kAnyState, "side"), "");
    ASSERT_EQ(service.add_condition(1), "");
    ASSERT_EQ(service.set_condition(1, 0, "back", graph_condition::GREATER, 3.f), "");
    EXPECT_TRUE(service.dirty());
    EXPECT_TRUE(service.problems().empty());
    EXPECT_EQ(text_of(file).find("front"), std::string::npos) << "the file is as it was until it is saved";

    ASSERT_EQ(service.save(), "");
    EXPECT_FALSE(service.dirty());
    const animation_graph_parse_result read = read_animation_graph_declarations(file);
    ASSERT_TRUE(read.success()) << read.error << "\n"
                                << text_of(file);
    EXPECT_TRUE(same_animation_graph(*read.graph, graph())) << text_of(file);
    EXPECT_EQ(read.graph->entry, "side");
    ASSERT_EQ(read.graph->states.size(), 2u);
    EXPECT_EQ(read.graph->states[0].clip.name, "ArmatureAction");
    EXPECT_FLOAT_EQ(read.graph->states[0].speed, 0.25f);
    EXPECT_EQ(read.graph->states[1].clip.path, "clips/front.oanim");
    EXPECT_FALSE(read.graph->states[1].looping);
    ASSERT_EQ(read.graph->transitions.size(), 2u);
    EXPECT_FLOAT_EQ(read.graph->transitions[0].exit_time, 0.25f);
    EXPECT_FLOAT_EQ(read.graph->transitions[0].length, 0.4f);
    EXPECT_EQ(read.graph->transitions[1].from, "") << "from any state";
    /// a trigger is only asked for, whatever was given
    EXPECT_EQ(read.graph->transitions[1].conditions[0].how, graph_condition::TRIGGERED);

    /// saved, the steps that led to it are still steps
    EXPECT_TRUE(service.can_undo());
  }

  TEST_F(animation_graph_editor_service_tests, each_change_is_a_step_that_is_undone_and_done_again) {
    ASSERT_EQ(service.open(write_file("walker.oass", kWalker)), "");
    EXPECT_FALSE(service.can_undo());

    ASSERT_EQ(service.add_state("fall"), "");
    ASSERT_EQ(service.set_state(2, 2.f, false), "");
    EXPECT_EQ(service.undo_name(), "Change State");
    service.undo();
    EXPECT_FLOAT_EQ(graph().states[2].speed, 1.f);
    service.undo();
    EXPECT_EQ(graph().states.size(), 2u);
    EXPECT_FALSE(service.can_undo());
    EXPECT_FALSE(service.dirty());
    service.redo();
    service.redo();
    ASSERT_EQ(graph().states.size(), 3u);
    EXPECT_FLOAT_EQ(graph().states[2].speed, 2.f);
    EXPECT_FALSE(service.can_redo());

    /// several changes between a begin and an end are one step
    service.begin_step("Remove States");
    ASSERT_EQ(service.remove_link("idle", "move"), "");
    ASSERT_EQ(service.remove_state(2), "");
    service.end_step();
    EXPECT_EQ(service.undo_name(), "Remove States");
    service.undo();
    EXPECT_EQ(graph().states.size(), 3u);
    EXPECT_EQ(graph().transitions.size(), 2u);

    /// a change that is refused, and one that changes nothing, is no step
    const std::string_view before = service.undo_name();
    EXPECT_NE(service.add_state("fall"), "");
    EXPECT_EQ(service.set_state(2, 2.f, false), "");
    EXPECT_EQ(service.undo_name(), before);
    /// a new change lets go of what was undone
    service.undo();
    EXPECT_TRUE(service.can_redo());
    ASSERT_EQ(service.add_parameter("armed", graph_parameter::FLAG), "");
    EXPECT_FALSE(service.can_redo());
  }

  TEST_F(animation_graph_editor_service_tests, a_new_name_is_given_to_everything_that_reads_the_old) {
    service.data_folder = [this]() -> filepath {
      return sandbox / ".other";
    };
    ASSERT_EQ(service.open(write_file("walker.oass", kWalker)), "");
    service.begin_places();
    service.set_place("idle", { 10.f, 20.f });
    service.end_places("Move State", true);

    ASSERT_EQ(service.rename_state(0, "stand"), "");
    EXPECT_EQ(graph().entry, "stand");
    EXPECT_EQ(graph().transitions[0].from, "stand");
    EXPECT_EQ(graph().transitions[1].to, "stand");
    ASSERT_NE(service.place_of("stand"), nullptr);
    EXPECT_EQ(service.place_of("idle"), nullptr);

    ASSERT_EQ(service.rename_parameter(0, "stride"), "");
    EXPECT_EQ(graph().transitions[0].conditions[0].parameter, "stride");
    EXPECT_EQ(graph().states[1].blend_by, "stride");
    EXPECT_TRUE(service.problems().empty());

    EXPECT_NE(service.rename_state(0, "move"), "") << "another state has the name";
    EXPECT_NE(service.rename_state(0, "two words"), "");
    EXPECT_NE(service.rename_parameter(0, "jump"), "");
    EXPECT_EQ(graph().states[0].name, "stand");
  }

  TEST_F(animation_graph_editor_service_tests, what_would_leave_the_graph_wrong_is_refused_or_said) {
    ASSERT_EQ(service.open(write_file("walker.oass", kWalker)), "");

    /// a parameter that is read stays until nothing reads it
    EXPECT_NE(service.remove_parameter(0), "");
    EXPECT_NE(service.remove_parameter(1), "");
    EXPECT_EQ(graph().parameters.size(), 2u);
    EXPECT_NE(service.set_blend_by(0, "jump"), "") << "clips are mixed along a number";
    EXPECT_NE(service.set_blend_by(0, "nothing"), "");
    EXPECT_NE(service.add_transition("idle", "nowhere"), "");
    EXPECT_NE(service.set_condition(0, 0, "nothing", graph_condition::LESS, 1.f), "");
    EXPECT_NE(service.remove_state(7), "");

    /// a state goes with its transitions, and the entry is a state that is left
    ASSERT_EQ(service.remove_state(0), "");
    ASSERT_EQ(graph().states.size(), 1u);
    EXPECT_EQ(graph().entry, "move");
    EXPECT_TRUE(graph().transitions.empty());
    EXPECT_NE(service.remove_state(0), "") << "the last state is kept";
    EXPECT_TRUE(service.problems().empty());

    /// a parameter made a flag is no number to blend by: said, and not saved
    ASSERT_EQ(service.set_parameter(0, graph_parameter::FLAG, 3.f), "");
    EXPECT_FLOAT_EQ(graph().parameters[0].starts_at, 1.f);
    EXPECT_FALSE(service.problems().empty());
    EXPECT_NE(service.save(), "");
    EXPECT_NE(text_of(service.file()).find("idle"), std::string::npos) << "the file is as it was";
    ASSERT_EQ(service.set_blend_by(0, ""), "");
    EXPECT_TRUE(service.problems().empty());
    EXPECT_EQ(service.save(), "");
    EXPECT_EQ(service.remove_parameter(0), "") << "nothing reads it now";
  }

  TEST_F(animation_graph_editor_service_tests, transitions_are_ordered_and_a_condition_suits_its_parameter) {
    ASSERT_EQ(service.open(write_file("walker.oass", kWalker)), "");
    ASSERT_EQ(service.move_transition(1, -1), "");
    EXPECT_EQ(graph().transitions[0].to, "idle");
    EXPECT_EQ(graph().transitions[1].to, "move");
    ASSERT_EQ(service.move_transition(1, 5), "") << "the last stays the last";
    EXPECT_EQ(graph().transitions[1].to, "move");

    /// the trigger made a number: its condition compares; made a trigger again, it asks
    ASSERT_EQ(service.set_parameter(1, graph_parameter::WHOLE, 2.4f), "");
    EXPECT_FLOAT_EQ(graph().parameters[1].starts_at, 2.f);
    EXPECT_EQ(graph().transitions[0].conditions[0].how, graph_condition::GREATER);
    EXPECT_TRUE(service.problems().empty());
    ASSERT_EQ(service.set_parameter(1, graph_parameter::TRIGGER, 0.f), "");
    EXPECT_EQ(graph().transitions[0].conditions[0].how, graph_condition::TRIGGERED);

    ASSERT_EQ(service.add_condition(1), "");
    ASSERT_EQ(graph().transitions[1].conditions.size(), 2u);
    EXPECT_EQ(graph().transitions[1].conditions[1].parameter, "pace");
    ASSERT_EQ(service.remove_condition(1, 0), "");
    ASSERT_EQ(service.remove_transition(0), "");
    EXPECT_EQ(graph().transitions.size(), 1u);

    /// a blend's clips: added after the last, and in their order once saved
    ASSERT_EQ(service.add_blend_clip(1), "");
    ASSERT_EQ(graph().states[1].blend.size(), 3u);
    EXPECT_FLOAT_EQ(graph().states[1].blend[2].at, 5.f);
    ASSERT_EQ(service.set_clip(1, 2, "Stroll", ""), "");
    ASSERT_EQ(service.set_blend_at(1, 2, 2.f), "");
    ASSERT_EQ(service.save(), "");
    EXPECT_EQ(graph().states[1].blend[1].clip.name, "Stroll");
    EXPECT_FALSE(service.dirty());
    ASSERT_EQ(service.remove_blend_clip(1, 1), "");
    EXPECT_EQ(graph().states[1].blend.size(), 2u);
  }

  TEST_F(animation_graph_editor_service_tests, a_file_written_by_something_else_is_followed_or_said) {
    const filepath file = write_file("walker.oass", kWalker);
    ASSERT_EQ(service.open(file), "");
    EXPECT_FALSE(service.check_disk());

    /// with nothing of the editor's own, the copy is the file's again
    std::string other_text{ kWalker };
    other_text.replace(other_text.find("\"Idle\""), 6, "\"Rest\"");
    write_file("walker.oass", other_text);
    EXPECT_FALSE(service.check_disk());
    EXPECT_EQ(graph().states[0].clip.name, "Rest");
    EXPECT_FALSE(service.dirty());

    /// with changes of its own it is said, and the copy kept until one is chosen
    ASSERT_EQ(service.set_state(0, 3.f, true), "");
    write_file("walker.oass", kWalker);
    EXPECT_TRUE(service.check_disk());
    EXPECT_TRUE(service.changed_on_disk());
    EXPECT_FLOAT_EQ(graph().states[0].speed, 3.f);
    service.keep_copy();
    EXPECT_FALSE(service.changed_on_disk());
    ASSERT_EQ(service.save(), "");
    EXPECT_NE(text_of(file).find("speed = 3"), std::string::npos) << text_of(file);

    ASSERT_EQ(service.set_state(0, 4.f, true), "");
    write_file("walker.oass", kWalker);
    EXPECT_TRUE(service.check_disk());
    ASSERT_EQ(service.reload(), "");
    EXPECT_FLOAT_EQ(graph().states[0].speed, 1.f);
    EXPECT_FALSE(service.changed_on_disk());
    EXPECT_FALSE(service.can_undo());

    /// a file half written is not taken: it is looked at again
    write_file("walker.oass", "animation-graph walker {");
    EXPECT_FALSE(service.check_disk());
    EXPECT_EQ(graph().states.size(), 2u);
  }

  TEST_F(animation_graph_editor_service_tests, where_the_nodes_are_is_kept_for_the_project_and_is_no_change_to_the_graph) {
    service.data_folder = [this]() -> filepath {
      return sandbox / ".other";
    };
    const filepath file = write_file("walker.oass", kWalker);
    ASSERT_EQ(service.open(file), "");
    EXPECT_EQ(service.place_of("idle"), nullptr);

    /// the canvas laying the graph out by itself is kept, and is no step
    service.begin_places();
    service.set_place("idle", { 0.f, 0.f });
    service.set_place("move", { 200.f, 0.f });
    service.set_place(animation_graph_editor_service::kAnyState, { 0.f, 120.f });
    service.end_places("Arrange", false);
    EXPECT_FALSE(service.can_undo());
    EXPECT_FALSE(service.dirty());
    const filepath places = service.places_file();
    ASSERT_TRUE(std::filesystem::exists(places)) << places;
    EXPECT_TRUE(std::filesystem::equivalent(places.parent_path().parent_path(), sandbox / ".other"));

    /// a person's move is a step
    service.begin_places();
    service.set_place("move", { 300.f, 40.f });
    service.end_places("Move State", true);
    EXPECT_EQ(service.undo_name(), "Move State");
    EXPECT_FALSE(service.dirty());
    ASSERT_EQ(service.add_state("fall", glm::vec2{ 500.f, 40.f }), "");

    /// another editor of the same graph finds them where they were left
    animation_graph_editor_service again;
    again.data_folder = service.data_folder;
    ASSERT_EQ(again.open(file), "");
    ASSERT_NE(again.place_of("move"), nullptr);
    EXPECT_EQ(*again.place_of("move"), glm::vec2(300.f, 40.f));
    ASSERT_NE(again.place_of(animation_graph_editor_service::kAnyState), nullptr);
    ASSERT_NE(again.place_of("fall"), nullptr) << "a place is kept as it is made, saved or not";

    service.undo();
    service.undo();
    ASSERT_NE(service.place_of("move"), nullptr);
    EXPECT_EQ(*service.place_of("move"), glm::vec2(200.f, 0.f));

    /// with no folder to keep them in they are kept while the graph is open
    animation_graph_editor_service alone;
    ASSERT_EQ(alone.open(file), "");
    alone.begin_places();
    alone.set_place("idle", { 5.f, 5.f });
    alone.end_places("Move State", true);
    EXPECT_NE(alone.place_of("idle"), nullptr);
    EXPECT_TRUE(alone.places_file().empty());
  }

  TEST_F(animation_graph_editor_service_tests, the_copy_is_played_on_its_own_and_begun_again_when_it_changes) {
    ASSERT_EQ(service.open(write_file("walker.oass", kWalker)), "");

    /// no model is moved here: the states are moved on by a clip a second long that fits
    ///  no joint
    animation_clip second;
    second.name = "Idle";
    second.duration = 1.f;
    const skeleton none;
    pose made;
    const graph_player::clip_finder find = [&second](const graph_clip&) -> const animation_clip* {
      return &second;
    };
    const auto state = [this]() -> std::string {
      const graph_player* player = service.preview_player();
      return player != nullptr && player->state() >= 0 ? player->graph()->states[player->state()].name : std::string{};
    };

    /// held until it is played: at its entry state, and no time passes
    EXPECT_EQ(service.preview_player(), nullptr);
    EXPECT_FALSE(service.preview_playing());
    ASSERT_TRUE(service.preview_advance(0.25f, none, find, made));
    ASSERT_NE(service.preview_player(), nullptr);
    EXPECT_EQ(state(), "idle");
    EXPECT_FLOAT_EQ(service.preview_player()->phase(), 0.f);
    service.preview_play();
    ASSERT_TRUE(service.preview_advance(0.25f, none, find, made));
    EXPECT_GT(service.preview_player()->phase(), 0.f);

    /// a value set by hand takes it where the graph says, and the copy is as it was
    EXPECT_TRUE(service.preview_player()->set("pace", 1.f));
    ASSERT_TRUE(service.preview_advance(0.25f, none, find, made));
    ASSERT_TRUE(service.preview_advance(0.25f, none, find, made));
    EXPECT_EQ(state(), "move");
    EXPECT_FALSE(service.dirty());
    EXPECT_FLOAT_EQ(graph().parameters[0].starts_at, 0.f);

    /// the copy changed, saved or not: it is the changed copy that is played, and the
    ///  values of the names that stayed are kept
    ASSERT_EQ(service.add_state("extra"), "");
    ASSERT_TRUE(service.preview_advance(0.f, none, find, made));
    ASSERT_NE(service.preview_player(), nullptr);
    EXPECT_EQ(service.preview_player()->graph()->states.size(), 3u);
    EXPECT_EQ(service.preview_player()->value("pace"), opt<float>{ 1.f });

    /// begun again by hand: at the entry state, with what the graph says
    service.preview_restart();
    EXPECT_EQ(service.preview_player(), nullptr);
    ASSERT_TRUE(service.preview_advance(0.f, none, find, made));
    EXPECT_EQ(state(), "idle");
    EXPECT_EQ(service.preview_player()->value("pace"), opt<float>{ 0.f });

    /// a copy with something wrong is not played, and is again once it is mended
    ASSERT_EQ(service.set_parameter(0, graph_parameter::FLAG, 0.f), "");
    ASSERT_FALSE(service.problems().empty());
    EXPECT_FALSE(service.preview_advance(0.25f, none, find, made));
    EXPECT_EQ(service.preview_player(), nullptr);
    ASSERT_EQ(service.set_parameter(0, graph_parameter::NUMBER, 0.f), "");
    EXPECT_TRUE(service.preview_advance(0.25f, none, find, made));
    EXPECT_NE(service.preview_player(), nullptr);

    service.preview_pause();
    EXPECT_FALSE(service.preview_playing());
    service.close();
    EXPECT_EQ(service.preview_player(), nullptr);
    EXPECT_FALSE(service.preview_advance(0.25f, none, find, made));
  }

  TEST_F(animation_graph_editor_service_tests, the_model_the_preview_shows_is_kept_for_the_graph_and_is_no_part_of_it) {
    service.data_folder = [this]() -> filepath {
      return sandbox / ".other";
    };
    const filepath file = write_file("walker.oass", kWalker);
    ASSERT_EQ(service.open(file), "");
    EXPECT_TRUE(service.preview_model().empty());

    const uint64_t before = service.revision();
    service.set_preview_model("project://assets/models/walker.glb");
    EXPECT_EQ(service.preview_model(), "project://assets/models/walker.glb");
    EXPECT_GT(service.revision(), before);
    EXPECT_FALSE(service.dirty());
    EXPECT_FALSE(service.can_undo());
    ASSERT_TRUE(std::filesystem::exists(service.preview_file()));
    EXPECT_NE(service.preview_file(), service.places_file());

    /// another editor of the same graph finds it, and another graph has none
    animation_graph_editor_service again;
    again.data_folder = service.data_folder;
    ASSERT_EQ(again.open(file), "");
    EXPECT_EQ(again.preview_model(), "project://assets/models/walker.glb");
    ASSERT_EQ(again.open(write_file("another.oass", kWalker)), "");
    EXPECT_TRUE(again.preview_model().empty());

    /// none again: its file goes
    service.set_preview_model("");
    EXPECT_TRUE(service.preview_model().empty());
    EXPECT_FALSE(std::filesystem::exists(service.preview_file()));

    /// with no folder to keep it in it is kept while the graph is open
    animation_graph_editor_service alone;
    ASSERT_EQ(alone.open(file), "");
    alone.set_preview_model("project://assets/models/walker.glb");
    EXPECT_EQ(alone.preview_model(), "project://assets/models/walker.glb");
    EXPECT_TRUE(alone.preview_file().empty());
  }

  /// a scene that plays wants the profile a game has
  class animation_graph_live_tests : public animation_graph_editor_service_tests {
   protected:
    bool script_and_physics() const override { return true; }
  };

  TEST_F(animation_graph_live_tests, a_selected_object_that_runs_the_open_graph_is_followed_while_a_game_plays) {
    const filepath file = write_file("walker.oass", kWalker);
    const filepath another = write_file("another.oass", kWalker);
    ASSERT_EQ(service.open(file), "");

    /// the engine's own graph of the file, as a component holds one once it is loaded
    animation_graph_parse_result read = read_animation_graph_declarations(file);
    ASSERT_TRUE(read.success());
    const animation_graph running = std::move(*read.graph);

    constexpr natural_t kWalkerAsset = 7;
    constexpr natural_t kAnotherAsset = 8;
    const auto file_of = [&](const natural_t asset) -> opt<filepath> {
      if (asset == kWalkerAsset) {
        return file;
      }
      return asset == kAnotherAsset ? opt<filepath>{ another } : std::nullopt;
    };

    scene s{ "Played" };
    const natural_t bystander = s.create_object(std::string{ "Bystander" }).id;
    scene_object& made = s.create_object(std::string{ "Walker" });
    const natural_t walker = made.id;
    s.add_component<render_component>(&made);
    s.add_component<animation_component>(&made, animation_component{});
    const std::array both = { bystander, walker };
    const std::array other_only = { bystander };

    /// what its tick would do once its graph's asset is loaded
    const auto begin = [&]() -> animation_component& {
      animation_component& animation = *s.try_get_component<animation_component>(walker);
      animation.graph_asset_id = kWalkerAsset;
      animation.graph = &running;
      ostd::vector<graph_notice> told;
      EXPECT_TRUE(animation.player.begin(running, told));
      return animation;
    };

    /// with no game playing nothing is followed
    begin();
    EXPECT_FALSE(service.live(&s, both, file_of).has_value());
    EXPECT_FALSE(service.live(nullptr, both, file_of).has_value());

    s.play();
    animation_component* animation = &begin();
    opt<animation_graph_editor_service::live_graph> live = service.live(&s, both, file_of);
    ASSERT_TRUE(live.has_value());
    EXPECT_EQ(live->object, walker);
    ASSERT_EQ(live->player, &animation->player);
    ASSERT_GE(live->player->state(), 0);
    EXPECT_EQ(running.states[live->player->state()].name, "idle");
    /// a parameter set by hand is set on the object, and the copy is as it was
    EXPECT_TRUE(live->player->set("pace", 2.f));
    EXPECT_EQ(animation->player.value("pace"), opt<float>{ 2.f });
    EXPECT_FALSE(service.dirty());
    EXPECT_FLOAT_EQ(service.copy().parameters[0].starts_at, 0.f);

    /// held, it is still followed
    s.pause();
    EXPECT_TRUE(service.live(&s, both, file_of).has_value());
    s.play();
    animation = &begin();

    /// not when the object is not among those selected, runs another file's graph, or
    ///  has not begun, and not when no graph is open
    EXPECT_FALSE(service.live(&s, other_only, file_of).has_value());
    animation->graph_asset_id = kAnotherAsset;
    EXPECT_FALSE(service.live(&s, both, file_of).has_value());
    animation->graph_asset_id = kWalkerAsset;
    animation->player.end();
    EXPECT_FALSE(service.live(&s, both, file_of).has_value());
    begin();
    EXPECT_TRUE(service.live(&s, both, file_of).has_value());
    service.close();
    EXPECT_FALSE(service.live(&s, both, file_of).has_value());
    s.stop();
  }

}  // namespace other
