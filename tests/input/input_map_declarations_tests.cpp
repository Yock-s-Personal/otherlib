/**
 * \file tests/input/input_map_declarations_tests.cpp
 *
 * a project's input map as it is declared, read into the engine's own contexts, actions
 * and bindings, and each mistake said
 **/
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

#include <toml++/toml.hpp>

#include "input/input_map_declarations.hpp"

#include "project/project.hpp"
#include "vm/devices/input_device.hpp"

#include "other_test.hpp"

namespace other {
  namespace {

    /// one binding as a line: what it reads, and what of the action it gives
    std::string line_of(const action_binding& bound) {
      const input_source& from = bound.source;
      switch (from.device) {
        case device_type::KEYBOARD: return std::format("key {} x{} part {}", static_cast<int>(from.key), bound.scale, bound.component);
        case device_type::MOUSE: return std::format("mouse {}", static_cast<int>(from.mouse));
        case device_type::GAMEPAD:
          return from.is_axis ? std::format("pad axis {} x{} part {}", static_cast<int>(from.gp_axis), bound.scale, bound.component) : std::format("pad button {}", static_cast<int>(from.gp_btn));
        default: return "?";
      }
    }

    std::vector<std::string> lines_of(const input_action& action) {
      std::vector<std::string> lines;
      for (const action_binding& bound : action.bindings) {
        lines.push_back(line_of(bound));
      }
      return lines;
    }

    std::string key_line(const key_code key, const float scale = 1.f, const int part = 0) {
      return std::format("key {} x{} part {}", static_cast<int>(key), scale, part);
    }

    std::string axis_line(const gamepad_axis axis, const float scale = 1.f, const int part = 0) {
      return std::format("pad axis {} x{} part {}", static_cast<int>(axis), scale, part);
    }

    /// the words of one enum of the engine's kinds, read from the file itself
    std::vector<std::string> words_of_kind(const std::string_view name) {
      std::ifstream file("resources/ocmd/kinds.oass", std::ios::binary);
      std::stringstream held;
      held << file.rdbuf();
      const std::string text = held.str();
      /// the name, then its brace, with whatever lines the enums up between them
      const std::string opening = std::format("enum {} ", name);
      const size_t begins = text.find(opening);
      std::vector<std::string> words;
      if (begins == std::string::npos) {
        return words;
      }
      const size_t brace = text.find('{', begins);
      const size_t ends = text.find('}', begins);
      std::string word;
      for (const char c : text.substr(brace + 1, ends - brace - 1)) {
        if (c == ',' || c == ' ' || c == '\n' || c == '\r' || c == '\t') {
          if (!word.empty()) {
            words.push_back(std::move(word));
            word.clear();
          }
        } else {
          word += c;
        }
      }
      if (!word.empty()) {
        words.push_back(std::move(word));
      }
      std::ranges::sort(words);
      return words;
    }

    /// the names scripts have for the same thing
    std::vector<std::string> words_of_device(const std::string_view name) {
      const input_device device;
      std::vector<std::string> words;
      for (const enum_descriptor& listed : device.enums()) {
        if (listed.name == name) {
          for (const enum_value_descriptor& value : listed.values) {
            words.emplace_back(value.name);
          }
        }
      }
      std::ranges::sort(words);
      return words;
    }

  }  // namespace

  class input_map_declarations_tests : public other_test {
   protected:
    void SetUp() override {
      other_test::SetUp();
      const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
      sandbox = std::filesystem::temp_directory_path() / "other-input-map-tests" / info->name();
      std::filesystem::remove_all(sandbox);
      std::filesystem::create_directories(sandbox);
    }

    void TearDown() override {
      std::error_code ec;
      std::filesystem::remove_all(sandbox, ec);
      other_test::TearDown();
    }

    filepath write_file(const std::string_view name, const std::string_view text) const {
      const filepath path = sandbox / name;
      std::filesystem::create_directories(path.parent_path());
      std::ofstream file(path, std::ios::binary | std::ios::trunc);
      file << text;
      return path;
    }

    /// what is wrong with a map that is refused; the test fails when it is taken
    std::vector<std::string> faults_of(const std::string_view text) const {
      ostd::vector<std::string> faults;
      const ostd::vector<declared_input_map> maps = read_input_map_declarations(write_file("faulty.oass", text), &faults);
      EXPECT_TRUE(maps.empty()) << "a map with a mistake was taken";
      return { faults.begin(), faults.end() };
    }

    filepath sandbox;
  };

  TEST_F(input_map_declarations_tests, a_map_with_each_kind_of_action_and_binding_is_read_into_the_engines_own) {
    const filepath file = write_file("player.oass", R"(
input-map player {
  stick-dead-zone = 0.2
  trigger-dead-zone = 0.1

  context walking {
    active = true
    action jump {
      key = SPACE
      buttons = [SOUTH, NORTH]
      mouse = RIGHT
    }
    action fire {
      keys = [F, ENTER]
      trigger = RIGHT
    }
    action move {
      type = AXIS_2D
      keys = [W, A, S, D]
      stick = LEFT
    }
    action lean {
      type = AXIS
      keys = [Q, E]
      stick = RIGHT
    }
    action throttle {
      type = AXIS
      trigger = LEFT
    }
  }

  context menu {
    transparent = false
    action back {
      key = ESCAPE
      button = EAST
    }
  }
}
)");
    ostd::vector<std::string> faults;
    const ostd::vector<declared_input_map> maps = read_input_map_declarations(file, &faults);
    ASSERT_EQ(maps.size(), 1u) << (faults.empty() ? "" : faults.front());
    const declared_input_map& read = maps.front();
    EXPECT_EQ(read.map.name, "player");
    ASSERT_TRUE(read.stick_dead_zone.has_value());
    ASSERT_TRUE(read.trigger_dead_zone.has_value());
    EXPECT_FLOAT_EQ(*read.stick_dead_zone, 0.2f);
    EXPECT_FLOAT_EQ(*read.trigger_dead_zone, 0.1f);

    ASSERT_EQ(read.map.contexts.size(), 2u);
    const input_context& walking = read.map.contexts[0];
    const input_context& menu = read.map.contexts[1];
    EXPECT_EQ(walking.name, "walking");
    EXPECT_TRUE(walking.starts_active);
    EXPECT_TRUE(walking.transparent);
    EXPECT_EQ(menu.name, "menu");
    EXPECT_FALSE(menu.starts_active);
    EXPECT_FALSE(menu.transparent);

    ASSERT_EQ(walking.actions.size(), 5u);
    const input_action& jump = walking.actions[0];
    EXPECT_EQ(jump.name, "jump");
    EXPECT_EQ(jump.value_type, action_value_type::DIGITAL);
    EXPECT_EQ(lines_of(jump), (std::vector<std::string>{
                                key_line(key_code::SPACE),
                                std::format("mouse {}", static_cast<int>(mouse_button::RIGHT)),
                                std::format("pad button {}", static_cast<int>(gamepad_button::FACE_DOWN)),
                                std::format("pad button {}", static_cast<int>(gamepad_button::FACE_UP)),
                              }));

    const input_action& fire = walking.actions[1];
    EXPECT_EQ(fire.value_type, action_value_type::DIGITAL);
    EXPECT_EQ(lines_of(fire), (std::vector<std::string>{ key_line(key_code::F), key_line(key_code::ENTER), axis_line(gamepad_axis::RIGHT_TRIGGER) }));

    /// up, left, down, right: up and right are the greater of their axes, and a stick
    ///  pushed away, which reads below zero, is up
    const input_action& move = walking.actions[2];
    EXPECT_EQ(move.value_type, action_value_type::AXIS_2D);
    EXPECT_EQ(lines_of(move), (std::vector<std::string>{
                                key_line(key_code::W, 1.f, 1),
                                key_line(key_code::A, -1.f, 0),
                                key_line(key_code::S, -1.f, 1),
                                key_line(key_code::D, 1.f, 0),
                                axis_line(gamepad_axis::LEFT_STICK_X, 1.f, 0),
                                axis_line(gamepad_axis::LEFT_STICK_Y, -1.f, 1),
                              }));

    const input_action& lean = walking.actions[3];
    EXPECT_EQ(lean.value_type, action_value_type::AXIS_1D);
    EXPECT_EQ(lines_of(lean), (std::vector<std::string>{ key_line(key_code::Q, -1.f), key_line(key_code::E, 1.f), axis_line(gamepad_axis::RIGHT_STICK_X) }));

    const input_action& throttle = walking.actions[4];
    EXPECT_EQ(throttle.value_type, action_value_type::AXIS_1D);
    EXPECT_EQ(lines_of(throttle), (std::vector<std::string>{ axis_line(gamepad_axis::LEFT_TRIGGER) }));

    ASSERT_EQ(menu.actions.size(), 1u);
    EXPECT_EQ(lines_of(menu.actions[0]), (std::vector<std::string>{ key_line(key_code::ESCAPE), std::format("pad button {}", static_cast<int>(gamepad_button::FACE_RIGHT)) }));
  }

  TEST_F(input_map_declarations_tests, a_map_that_says_no_dead_zone_has_none_and_a_file_may_hold_two_maps) {
    const filepath file = write_file("two.oass", R"(
input-map on-foot {
  context walking {
    action jump { key = SPACE }
  }
}

input-map fishing {
  context fishing {
    action reel { key = R }
  }
}
)");
    const ostd::vector<declared_input_map> maps = read_input_map_declarations(file);
    ASSERT_EQ(maps.size(), 2u);
    EXPECT_FALSE(maps[0].stick_dead_zone.has_value());
    EXPECT_FALSE(maps[0].trigger_dead_zone.has_value());
    EXPECT_EQ(maps[0].map.name, "on-foot");
    EXPECT_EQ(maps[1].map.name, "fishing");
    /// a context that does not say is seen through and is not on when play begins
    EXPECT_TRUE(maps[0].map.contexts[0].transparent);
    EXPECT_FALSE(maps[0].map.contexts[0].starts_active);
  }

  TEST_F(input_map_declarations_tests, each_mistake_is_said_with_its_action_and_the_map_is_not_taken) {
    const auto one = [&](const std::string_view action_body) -> std::string {
      const std::vector<std::string> faults = faults_of(std::format("input-map m {{\n  context c {{\n    action a {{\n{}\n    }}\n  }}\n}}\n", action_body));
      return faults.size() == 1 ? faults.front() : std::format("{} faults", faults.size());
    };
    EXPECT_EQ(one(""), "action 'a' of context 'c' has nothing bound to it");
    EXPECT_EQ(one("      key = SPACE\n      stick = LEFT"), "action 'a' of context 'c': a stick is for an AXIS or an AXIS_2D action; a DIGITAL one takes keys, buttons, a mouse button and a trigger");
    EXPECT_EQ(one("      type = AXIS\n      keys = [Q]"), "action 'a' of context 'c': an AXIS action's keys are two, 'keys = [lesser, greater]'");
    EXPECT_EQ(one("      type = AXIS\n      key = Q"), "action 'a' of context 'c': an AXIS action's keys are two, 'keys = [lesser, greater]'");
    EXPECT_EQ(one("      type = AXIS_2D\n      keys = [W, A, S]"), "action 'a' of context 'c': an AXIS_2D action's keys are four, 'keys = [up, left, down, right]'");
    EXPECT_EQ(one("      type = AXIS\n      keys = [Q, E]\n      button = SOUTH"), "action 'a' of context 'c': buttons are for a DIGITAL action; an axis takes keys, a stick or a trigger");
    EXPECT_EQ(one("      type = AXIS_2D\n      keys = [W, A, S, D]\n      mouse = LEFT"), "action 'a' of context 'c': buttons are for a DIGITAL action; an axis takes keys, a stick or a trigger");
    EXPECT_EQ(one("      type = AXIS_2D\n      trigger = LEFT"), "action 'a' of context 'c': a trigger gives one value, and an AXIS_2D action takes keys or a stick");

    /// every fault of a map is said in one go
    const std::vector<std::string> several = faults_of(R"(
input-map m {
  stick-dead-zone = 1.5
  context c {
    action a { }
    action b { key = ENTER }
  }
  context d {
    action e {
      type = AXIS
      keys = [Q]
    }
  }
}
)");
    EXPECT_EQ(several, (std::vector<std::string>{
                         "a dead zone is 0 to 0.95, not 1.5",
                         "action 'a' of context 'c' has nothing bound to it",
                         "action 'e' of context 'd': an AXIS action's keys are two, 'keys = [lesser, greater]'",
                       }));

    /// two of one name in a map never reach the map's reader: the file is refused as it is read
    ostd::vector<std::string> none;
    EXPECT_TRUE(read_input_map_declarations(write_file("twice.oass", "input-map m {\n  context c {\n    action a { key = SPACE }\n    action a { key = ENTER }\n  }\n}\n"), &none).empty());
    EXPECT_TRUE(none.empty());

    EXPECT_EQ(faults_of("input-map m {\n}\n"), (std::vector<std::string>{ "it has no context, and an action is in one" }));
  }

  TEST_F(input_map_declarations_tests, a_word_that_is_no_key_is_refused_as_the_file_is_read) {
    /// the kinds know the keys, so a key that is none never reaches the map's reader
    const filepath file = write_file("no-key.oass", "input-map m {\n  context c {\n    action a { key = SPACEBAR }\n  }\n}\n");
    ostd::vector<std::string> faults;
    EXPECT_TRUE(read_input_map_declarations(file, &faults).empty());
    const filepath not_there = sandbox / "not-there.oass";
    EXPECT_TRUE(read_input_map_declarations(not_there).empty());
  }

  TEST_F(input_map_declarations_tests, the_kinds_and_the_input_device_have_the_same_names_for_keys_and_buttons) {
    const std::pair<std::string_view, std::string_view> pairs[] = {
      { "key", "Key" },
      { "mouse-button", "MouseButton" },
      { "pad-button", "GamepadButton" },
      { "side", "Stick" },
      { "action-kind", "ActionKind" },
    };
    for (const auto& [kind, device] : pairs) {
      SCOPED_TRACE(kind);
      const std::vector<std::string> of_kind = words_of_kind(kind);
      EXPECT_FALSE(of_kind.empty());
      EXPECT_EQ(of_kind, words_of_device(device));
    }
  }

  TEST_F(input_map_declarations_tests, the_files_that_declare_a_map_are_found_under_a_folder_in_the_order_of_their_names) {
    const std::string_view map = "input-map {} {{\n  context {} {{\n    action go {{ key = G }}\n  }}\n}}\n";
    write_file("assets/input/player.oass", std::vformat(map, std::make_format_args("player", "walking")));
    write_file("assets/fishing/fishing-input.oass", std::vformat(map, std::make_format_args("fishing", "fishing")));
    /// declarations of another kind, a map in a comment, and what a build left behind
    write_file("assets/gold.oass", "material gold {\n  shader = \"default\"\n}\n");
    write_file("assets/notes.oass", "# input-map nothing {\n# }\n");
    write_file("bin/Debug/copied.oass", std::vformat(map, std::make_format_args("copied", "copied")));
    write_file(".cache/hidden.oass", std::vformat(map, std::make_format_args("hidden", "hidden")));
    write_file("assets/input/player.txt", std::vformat(map, std::make_format_args("text", "text")));

    const ostd::vector<filepath> found = find_input_map_files(sandbox);
    ASSERT_EQ(found.size(), 2u);
    EXPECT_EQ(found[0].lexically_relative(sandbox).generic_string(), "assets/fishing/fishing-input.oass");
    EXPECT_EQ(found[1].lexically_relative(sandbox).generic_string(), "assets/input/player.oass");
    EXPECT_TRUE(find_input_map_files(sandbox / "no-such-folder").empty());
  }

  TEST_F(input_map_declarations_tests, a_packaged_project_file_names_its_maps_and_a_project_in_work_names_none) {
    const toml::table packaged = toml::parse("[input]\nmaps = [ 'game/assets/input/player.oass', 'game/assets/minigame/minigame.oass', 7, '' ]\n");
    const ostd::vector<filepath> maps = read_project_input_maps(packaged);
    ASSERT_EQ(maps.size(), 2u);
    EXPECT_EQ(maps[0].generic_string(), "game/assets/input/player.oass");
    EXPECT_EQ(maps[1].generic_string(), "game/assets/minigame/minigame.oass");
    EXPECT_TRUE(read_project_input_maps(toml::parse("[scripting]\ncs_project = 'game/Game.csproj'\n")).empty());
  }

}  // namespace other
