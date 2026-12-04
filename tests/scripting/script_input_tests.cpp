/**
 * \file tests/scripting/script_input_tests.cpp
 *
 * the keys, the pointer, the pads and the actions read from C#, from Lua and from the
 * command language in one frame, with SDL's events made by the test, and the three given
 * the same
 **/
#include <filesystem>
#include <fstream>

#include <SDL3/SDL.h>

#include "input/input_system.hpp"

#include "scripting/game_input.hpp"
#include "scripting/script_api_tests.hpp"
#include "vm/devices/input_device.hpp"

namespace other {

  class script_input_tests : public script_api_test {
   protected:
    void SetUp() override {
      script_api_test::SetUp();
      in = subsystem<input_system>::get();
      game_input::end_play();
      in->release_all();
      in->update();
      in->finalize_frame();
    }

    void TearDown() override {
      for (const SDL_JoystickID pad : pads) {
        unplug(pad);
      }
      game_input::end_play();
      in->release_all();
      in->update();
      in->finalize_frame();
      if (!map_folder.empty()) {
        std::error_code ec;
        std::filesystem::remove_all(map_folder, ec);
      }
      script_api_test::TearDown();
    }

    /// a frame as the engine has it: the events are taken, the input is read, the game
    ///  asks, and the frame is ended
    void begin_frame() { in->update(); }
    void end_frame() { in->finalize_frame(); }
    void whole_frame() {
      begin_frame();
      end_frame();
    }

    /// a file of declarations in a folder of this test's own
    filepath map_file(const std::string_view name, const std::string_view text) {
      if (map_folder.empty()) {
        map_folder = std::filesystem::temp_directory_path() / "other-script-input-tests" / ::testing::UnitTest::GetInstance()->current_test_info()->name();
        std::filesystem::remove_all(map_folder);
        std::filesystem::create_directories(map_folder);
      }
      const filepath path = map_folder / name;
      std::ofstream file(path, std::ios::binary | std::ios::trunc);
      file << text;
      return path;
    }

    void key(const SDL_Keycode which, const bool down, const SDL_Keymod held = SDL_KMOD_NONE) {
      SDL_Event event = {};
      event.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
      event.key.key = which;
      event.key.mod = held;
      event.key.down = down;
      in->process_event(&event);
    }

    void typed(const char* text) {
      SDL_Event event = {};
      event.type = SDL_EVENT_TEXT_INPUT;
      event.text.text = text;
      in->process_event(&event);
    }

    void button(const uint8_t which, const bool down) {
      SDL_Event event = {};
      event.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
      event.button.button = which;
      event.button.down = down;
      in->process_event(&event);
    }

    void moved(const float x, const float y, const float by_x, const float by_y) {
      SDL_Event event = {};
      event.type = SDL_EVENT_MOUSE_MOTION;
      event.motion.x = x;
      event.motion.y = y;
      event.motion.xrel = by_x;
      event.motion.yrel = by_y;
      in->process_event(&event);
    }

    void wheel(const float x, const float y) {
      SDL_Event event = {};
      event.type = SDL_EVENT_MOUSE_WHEEL;
      event.wheel.x = x;
      event.wheel.y = y;
      in->process_event(&event);
    }

    /// a pad made in software, which SDL takes for a real one. 0 when SDL would not
    SDL_JoystickID plug(const char* name) {
      SDL_VirtualJoystickDesc described;
      SDL_INIT_INTERFACE(&described);
      described.type = SDL_JOYSTICK_TYPE_GAMEPAD;
      described.naxes = SDL_GAMEPAD_AXIS_COUNT;
      described.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
      described.name = name;
      const SDL_JoystickID pad = SDL_AttachVirtualJoystick(&described);
      if (pad == 0) {
        return 0;
      }
      pads.push_back(pad);
      SDL_Event event = {};
      event.type = SDL_EVENT_GAMEPAD_ADDED;
      event.gdevice.which = pad;
      in->process_event(&event);
      return pad;
    }

    void unplug(const SDL_JoystickID pad) {
      SDL_Event event = {};
      event.type = SDL_EVENT_GAMEPAD_REMOVED;
      event.gdevice.which = pad;
      in->process_event(&event);
      SDL_DetachVirtualJoystick(pad);
      std::erase(pads, pad);
    }

    void pad_button(const SDL_JoystickID pad, const SDL_GamepadButton which, const bool down) {
      SDL_Event event = {};
      event.type = down ? SDL_EVENT_GAMEPAD_BUTTON_DOWN : SDL_EVENT_GAMEPAD_BUTTON_UP;
      event.gbutton.which = pad;
      event.gbutton.button = static_cast<Uint8>(which);
      event.gbutton.down = down;
      in->process_event(&event);
    }

    void pad_axis(const SDL_JoystickID pad, const SDL_GamepadAxis which, const float value) {
      SDL_Event event = {};
      event.type = SDL_EVENT_GAMEPAD_AXIS_MOTION;
      event.gaxis.which = pad;
      event.gaxis.axis = static_cast<Uint8>(which);
      event.gaxis.value = static_cast<Sint16>(value * 32767.f);
      in->process_event(&event);
    }

    /// what the three say of one yes or no, as "csharp lua program"
    std::string three_say(const int32_t from_csharp, const std::string& lua_call, const std::string& program_call) {
      const std::vector<std::string> from_lua = lua_tells(std::format("Other:Tell():Flag({})", lua_call));
      const std::vector<std::string> from_program = program_tells(std::format("tell flag {}\n", program_call));
      return std::format("{} {} {}", from_csharp == 1 ? "true" : "false", from_lua.size() == 1 ? from_lua[0] : "?", from_program.size() == 1 ? from_program[0] : "? " + said);
    }

    static std::string all(const bool wanted) {
      return wanted ? "true true true" : "false false false";
    }

    std::string key_down_in_three(const int32_t number, const std::string_view name) {
      return three_say(csharp<int32_t>("InputProbe", "KeyDown", number), std::format("Other:Input():KeyDown(Other.Enums.Key.{})", name), std::format("input.key_down(Key.{})", name));
    }

    std::string action_down_in_three(const int32_t place, const std::string_view name) {
      return three_say(csharp<int32_t>("InputProbe", "ActionDown", place), std::format("Other:Input():ActionDown('{}')", name), std::format("input.action_down(\"{}\")", name));
    }

    /// a number of two parts as the three say it, each as text
    struct three {
      std::string csharp;
      std::string lua;
      std::string program;
    };
    three vector_in_three(const float csharp_x, const float csharp_y, const std::string& lua_call, const std::string& program_call) {
      const float parts[2] = { csharp_x, csharp_y };
      const std::vector<std::string> from_lua = lua_tells(std::format("Other:Tell():Vec2({})", lua_call));
      const std::vector<std::string> from_program = program_tells(std::format("tell vec2 {}\n", program_call));
      return { script_api::as_text(parts, 2), from_lua.size() == 1 ? from_lua[0] : "?", from_program.size() == 1 ? from_program[0] : "? " + said };
    }

    static void expect_all(const three& given, const glm::vec2& wanted, const std::string_view what) {
      const std::string text = script_api::as_text(&wanted.x, 2);
      EXPECT_EQ(given.csharp, text) << what << " from C#";
      EXPECT_EQ(given.lua, text) << what << " from Lua";
      EXPECT_EQ(given.program, text) << what << " from a program";
    }

    /// the device's own list of the keys: its names and the engine's numbers
    static std::span<const enum_value_descriptor> keys() {
      const command_device* device = bus().find_device_by_name("input");
      for (const enum_descriptor& described : device->enums()) {
        if (described.name == "Key") {
          return described.values;
        }
      }
      return {};
    }

    /// one of SDL's keys the engine takes for each of its own, found by asking it of all
    ///  of SDL's. 0 for a key of the engine's that no key of SDL's is
    std::vector<SDL_Keycode> sdl_keys() const {
      std::vector<SDL_Keycode> found(static_cast<size_t>(key_code::NUM_KEY_CODES), 0);
      const auto take = [&](const SDL_Keycode candidate) {
        const key_code key = in->key_from_sdl(candidate);
        if (key != key_code::UNKNOWN && found[static_cast<size_t>(key)] == 0) {
          found[static_cast<size_t>(key)] = candidate;
        }
      };
      for (SDL_Keycode candidate = 1; candidate < 128; ++candidate) {
        take(candidate);
      }
      for (uint32_t scancode = 1; scancode < SDL_SCANCODE_COUNT; ++scancode) {
        take(SDL_SCANCODE_TO_KEYCODE(scancode));
      }
      return found;
    }

    input_system* in = nullptr;
    std::vector<SDL_JoystickID> pads;
    filepath map_folder;
  };

  TEST_F(script_input_tests, every_key_has_a_name_in_each_language_and_one_number) {
    const std::span<const enum_value_descriptor> named = keys();
    ASSERT_EQ(named.size() + 1, static_cast<size_t>(key_code::NUM_KEY_CODES));
    const std::vector<SDL_Keycode> from_sdl = sdl_keys();
    for (const enum_value_descriptor& key : named) {
      /// C#'s KeyCode has the number, and a key of SDL's is this key: the numpad's were not
      EXPECT_EQ(csharp<int32_t>("InputProbe", "KeyIsNamed", static_cast<int32_t>(key.value)), 1) << key.name << " is not in C#'s KeyCode";
      EXPECT_NE(from_sdl[key.value], 0u) << key.name << " is no key of SDL's";
    }
    EXPECT_EQ(csharp<int32_t>("InputProbe", "KeyIsNamed", static_cast<int32_t>(key_code::NUM_KEY_CODES)), 0);
  }

  TEST_F(script_input_tests, every_key_is_down_pressed_for_one_frame_and_released_for_one_in_each_language) {
    const std::span<const enum_value_descriptor> named = keys();
    const std::vector<SDL_Keycode> from_sdl = sdl_keys();

    /// one script and one program ask of every key
    std::string lua_asks;
    std::string program_asks;
    for (const enum_value_descriptor& key : named) {
      lua_asks += std::format("Other:Tell():Whole((Other:Input():KeyDown(Other.Enums.Key.{0}) and 1 or 0) + (Other:Input():KeyPressed(Other.Enums.Key.{0}) and 2 or 0) + (Other:Input():KeyReleased(Other.Enums.Key.{0}) and 4 or 0))\n", key.name);
      program_asks += std::format("let k{1} = 0\nif (input.key_down(Key.{0})) {{ k{1} = k{1} + 1 }}\nif (input.key_pressed(Key.{0})) {{ k{1} = k{1} + 2 }}\nif (input.key_released(Key.{0})) {{ k{1} = k{1} + 4 }}\ntell whole k{1}\n", key.name, key.value);
    }

    /// down 1, pressed 2, released 4
    const auto expect_every_key = [&](const int32_t wanted, const std::string_view when) {
      const std::vector<std::string> from_lua = lua_tells(lua_asks);
      const std::vector<std::string> from_program = program_tells(program_asks);
      ASSERT_EQ(from_lua.size(), named.size()) << when << ": " << (from_lua.empty() ? "" : from_lua[0]);
      ASSERT_EQ(from_program.size(), named.size()) << when << ": " << (from_program.empty() ? "" : from_program[0]);
      for (size_t i = 0; i < named.size(); ++i) {
        const int32_t number = static_cast<int32_t>(named[i].value);
        const int32_t from_csharp = csharp<int32_t>("InputProbe", "KeyDown", number) + 2 * csharp<int32_t>("InputProbe", "KeyPressed", number) + 4 * csharp<int32_t>("InputProbe", "KeyReleased", number);
        EXPECT_EQ(from_csharp, wanted) << named[i].name << " from C#, " << when;
        EXPECT_EQ(from_lua[i], std::to_string(wanted)) << named[i].name << " from Lua, " << when;
        EXPECT_EQ(from_program[i], std::to_string(wanted)) << named[i].name << " from a program, " << when;
      }
    };

    for (const enum_value_descriptor& key : named) {
      this->key(from_sdl[key.value], true);
    }
    begin_frame();
    expect_every_key(1 + 2, "the frame it went down");
    end_frame();

    begin_frame();
    expect_every_key(1, "the frame after");
    end_frame();

    for (const enum_value_descriptor& key : named) {
      this->key(from_sdl[key.value], false);
    }
    begin_frame();
    expect_every_key(4, "the frame it came up");
    end_frame();

    begin_frame();
    expect_every_key(0, "the frame after that");
    end_frame();
  }

  TEST_F(script_input_tests, the_modifiers_and_the_text_typed_are_the_same_in_each_language) {
    key(SDLK_LSHIFT, true, static_cast<SDL_Keymod>(SDL_KMOD_LSHIFT | SDL_KMOD_LALT));
    typed("h\xC3\xA9");
    typed("!");
    begin_frame();
    EXPECT_EQ(csharp<int32_t>("InputProbe", "Modifiers"), 1 | 4);
    EXPECT_EQ(lua_tells("local i = Other:Input()\nOther:Tell():Flag(i:Shift())\nOther:Tell():Flag(i:Ctrl())\nOther:Tell():Flag(i:Alt())\nOther:Tell():Flag(i:Super())"), (std::vector<std::string>{ "true", "false", "true", "false" }));
    EXPECT_EQ(program_tells("tell flag input.shift()\ntell flag input.ctrl()\ntell flag input.alt()\ntell flag input.super()\n"), (std::vector<std::string>{ "true", "false", "true", "false" }));

    EXPECT_EQ(csharp<int32_t>("InputProbe", "TextIs", 1), 1);
    EXPECT_EQ(lua_tells("Other:Tell():Text(Other:Input():Text())"), std::vector<std::string>{ "h\xC3\xA9!" });
    EXPECT_EQ(program_tells("tell text input.text()\n"), std::vector<std::string>{ "h\xC3\xA9!" });
    end_frame();

    /// what was typed is one frame's
    key(SDLK_LSHIFT, false);
    begin_frame();
    EXPECT_EQ(csharp<int32_t>("InputProbe", "Modifiers"), 0);
    EXPECT_EQ(csharp<int32_t>("InputProbe", "TextIs", 0), 1);
    EXPECT_EQ(program_tells("tell text input.text()\n"), std::vector<std::string>{ "" });
    end_frame();
  }

  TEST_F(script_input_tests, the_mouse_its_buttons_its_place_and_both_wheels_are_the_same_in_each_language) {
    moved(100.f, 50.f, 0.f, 0.f);
    whole_frame();

    button(SDL_BUTTON_RIGHT, true);
    moved(130.f, 45.f, 30.f, -5.f);
    wheel(-2.f, 3.f);
    begin_frame();
    EXPECT_EQ(three_say(csharp<int32_t>("InputProbe", "MouseDown", 1), "Other:Input():MouseDown(Other.Enums.MouseButton.RIGHT)", "input.mouse_down(MouseButton.RIGHT)"), all(true));
    EXPECT_EQ(three_say(csharp<int32_t>("InputProbe", "MouseClicked", 1), "Other:Input():MousePressed(Other.Enums.MouseButton.RIGHT)", "input.mouse_pressed(MouseButton.RIGHT)"), all(true));
    EXPECT_EQ(three_say(csharp<int32_t>("InputProbe", "MouseDown", 0), "Other:Input():MouseDown(Other.Enums.MouseButton.LEFT)", "input.mouse_down(MouseButton.LEFT)"), all(false));
    expect_all(vector_in_three(csharp<float>("InputProbe", "MousePositionPart", 0), csharp<float>("InputProbe", "MousePositionPart", 1), "Other:Input():MousePosition()", "input.mouse_position()"), { 130.f, 45.f },
               "the pointer's place");
    expect_all(vector_in_three(csharp<float>("InputProbe", "MouseDeltaPart", 0), csharp<float>("InputProbe", "MouseDeltaPart", 1), "Other:Input():MouseDelta()", "input.mouse_delta()"), { 30.f, -5.f }, "the pointer's move");
    expect_all(vector_in_three(csharp<float>("InputProbe", "MouseScrollPart", 0), csharp<float>("InputProbe", "MouseScrollPart", 1), "Other:Input():MouseScroll()", "input.mouse_scroll()"), { -2.f, 3.f }, "the wheels");
    /// the one C# had is the wheel that turns up and down
    EXPECT_FLOAT_EQ(csharp<float>("InputProbe", "MouseWheel"), 3.f);
    end_frame();

    button(SDL_BUTTON_RIGHT, false);
    begin_frame();
    EXPECT_EQ(three_say(csharp<int32_t>("InputProbe", "MouseReleased", 1), "Other:Input():MouseReleased(Other.Enums.MouseButton.RIGHT)", "input.mouse_released(MouseButton.RIGHT)"), all(true));
    EXPECT_EQ(three_say(csharp<int32_t>("InputProbe", "MouseClicked", 1), "Other:Input():MousePressed(Other.Enums.MouseButton.RIGHT)", "input.mouse_pressed(MouseButton.RIGHT)"), all(false));
    /// a wheel's turn is one frame's
    expect_all(vector_in_three(csharp<float>("InputProbe", "MouseScrollPart", 0), csharp<float>("InputProbe", "MouseScrollPart", 1), "Other:Input():MouseScroll()", "input.mouse_scroll()"), { 0.f, 0.f }, "the wheels a frame on");
    end_frame();
  }

  TEST_F(script_input_tests, a_pad_made_in_software_is_read_in_each_language_and_goes_when_it_is_taken_away) {
    const int32_t before = game_input::gamepad_count();
    const SDL_JoystickID first = plug("Other Test Pad One");
    ASSERT_NE(first, 0u) << "SDL made no pad in software: " << SDL_GetError();
    const SDL_JoystickID second = plug("Other Test Pad Two");
    ASSERT_NE(second, 0u) << SDL_GetError();
    whole_frame();
    ASSERT_EQ(game_input::gamepad_count(), before + 2) << "SDL's pad in software was not opened as a gamepad";

    /// which places they were given: the first two that were free
    int32_t one = -1;
    int32_t two = -1;
    for (int32_t pad = 0; pad < static_cast<int32_t>(kMaxGamepads); ++pad) {
      if (game_input::gamepad_name(pad) == "Other Test Pad One") {
        one = pad;
      }
      if (game_input::gamepad_name(pad) == "Other Test Pad Two") {
        two = pad;
      }
    }
    ASSERT_GE(one, 0);
    ASSERT_GE(two, 0);
    EXPECT_EQ(csharp<int32_t>("InputProbe", "PadCount"), before + 2);
    EXPECT_EQ(three_say(csharp<int32_t>("InputProbe", "PadConnected", two), std::format("Other:Input():GamepadConnected({})", two), std::format("input.gamepad_connected({})", two)), all(true));
    EXPECT_EQ(csharp<int32_t>("InputProbe", "PadNameLength", two), 18);
    EXPECT_EQ(lua_tells(std::format("Other:Tell():Text(Other:Input():GamepadName({}))", two)), std::vector<std::string>{ "Other Test Pad Two" });
    EXPECT_EQ(program_tells(std::format("tell text input.gamepad_name({})\n", two)), std::vector<std::string>{ "Other Test Pad Two" });

    /// the second pad's button, and not the first's
    pad_button(second, SDL_GAMEPAD_BUTTON_EAST, true);
    pad_axis(second, SDL_GAMEPAD_AXIS_LEFTX, 1.f);
    pad_axis(second, SDL_GAMEPAD_AXIS_LEFTY, -1.f);
    pad_axis(second, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 0.02f);
    begin_frame();
    const auto east = [&](const std::string_view what, const std::string_view row, const int32_t pad) -> std::string {
      return three_say(csharp<int32_t>("InputProbe", what, 1, pad), std::format("Other:Input():Gamepad{}(Other.Enums.GamepadButton.EAST, {})", what.substr(3), pad),
                       std::format("input.gamepad_{}(GamepadButton.EAST, {})", row, pad));
    };
    EXPECT_EQ(east("PadDown", "down", two), all(true));
    EXPECT_EQ(east("PadPressed", "pressed", two), all(true));
    EXPECT_EQ(east("PadDown", "down", one), all(false));
    expect_all(vector_in_three(csharp<float>("InputProbe", "PadStickPart", 0, two, 0), csharp<float>("InputProbe", "PadStickPart", 0, two, 1), std::format("Other:Input():GamepadStick(Other.Enums.Stick.LEFT, {})", two),
                               std::format("input.gamepad_stick(Stick.LEFT, {})", two)),
               { 1.f, -1.f }, "the stick pushed all the way");
    /// a trigger inside its dead zone reads nothing
    EXPECT_FLOAT_EQ(csharp<float>("InputProbe", "PadAxis", 5, two), 0.f);
    end_frame();

    /// a pad's dead zone is its own
    EXPECT_EQ(csharp<int32_t>("InputProbe", "SetDeadZone", 0, two, 0.5f), 1);
    EXPECT_FLOAT_EQ(csharp<float>("InputProbe", "DeadZone", 0, two), 0.5f);
    EXPECT_FLOAT_EQ(csharp<float>("InputProbe", "DeadZone", 0, one), 0.15f);
    EXPECT_EQ(lua_tells(std::format("Other:Tell():Number(Other:Input():DeadZone(Other.Enums.GamepadAxis.LEFT_STICK_X, {}))", two)), std::vector<std::string>{ text_of(0.5) });
    EXPECT_EQ(program_tells(std::format("tell number input.dead_zone(GamepadAxis.LEFT_STICK_X, {})\n", two)), std::vector<std::string>{ text_of(0.5) });
    EXPECT_EQ(csharp<int32_t>("InputProbe", "SetDeadZone", 0, two, 2.f), 0);
    pad_axis(second, SDL_GAMEPAD_AXIS_LEFTX, 0.75f);
    pad_axis(first, SDL_GAMEPAD_AXIS_LEFTX, 0.75f);
    begin_frame();
    /// what is left past the dead zone, spread over the rest of the way
    EXPECT_NEAR(csharp<float>("InputProbe", "PadAxis", 0, two), 0.5f, 1e-3f);
    EXPECT_NEAR(csharp<float>("InputProbe", "PadAxis", 0, one), (0.75f - 0.15f) / 0.85f, 1e-3f);
    EXPECT_EQ(lua_tells(std::format("Other:Tell():Number(Other:Input():GamepadAxis(Other.Enums.GamepadAxis.LEFT_STICK_X, {}))", two)), std::vector<std::string>{ text_of(csharp<float>("InputProbe", "PadAxis", 0, two)) });
    EXPECT_EQ(program_tells(std::format("tell number input.gamepad_axis(GamepadAxis.LEFT_STICK_X, {})\n", two)), std::vector<std::string>{ text_of(csharp<float>("InputProbe", "PadAxis", 0, two)) });
    end_frame();

    pad_button(second, SDL_GAMEPAD_BUTTON_EAST, false);
    begin_frame();
    EXPECT_EQ(east("PadReleased", "released", two), all(true));
    end_frame();

    unplug(second);
    whole_frame();
    EXPECT_EQ(game_input::gamepad_count(), before + 1);
    EXPECT_EQ(three_say(csharp<int32_t>("InputProbe", "PadConnected", two), std::format("Other:Input():GamepadConnected({})", two), std::format("input.gamepad_connected({})", two)), all(false));
    EXPECT_EQ(three_say(csharp<int32_t>("InputProbe", "PadConnected", one), std::format("Other:Input():GamepadConnected({})", one), std::format("input.gamepad_connected({})", one)), all(true));
  }

  TEST_F(script_input_tests, actions_a_csharp_script_makes_are_read_in_each_language) {
    ASSERT_EQ(csharp<int32_t>("InputProbe", "MakeActions"), 1);
    ASSERT_EQ(csharp<int32_t>("InputProbe", "Refusals"), 1);
    EXPECT_EQ(three_say(csharp<int32_t>("InputProbe", "HasAction", 0), "Other:Input():HasAction('jump')", "input.has_action(\"jump\")"), all(true));
    /// an action is there from when it is made, and not from the first frame it is read in
    EXPECT_EQ(three_say(csharp<int32_t>("InputProbe", "HasAction", 4), "Other:Input():HasAction('menu-back')", "input.has_action(\"menu-back\")"), all(true));
    EXPECT_EQ(three_say(0, "Other:Input():HasAction('no-such-action')", "input.has_action(\"no-such-action\")"), all(false));
    EXPECT_EQ(csharp<int32_t>("InputProbe", "ContextIs", 1), 1);

    /// where the pointer is before it moves: free, its move is how far its place changed
    moved(2.f, 14.f, 0.f, 0.f);
    whole_frame();

    /// a key: down, pressed for the frame, a value of 1
    key(SDLK_SPACE, true);
    key(SDLK_D, true);
    key(SDLK_S, true);
    moved(10.f, 10.f, 8.f, -4.f);
    begin_frame();
    EXPECT_EQ(action_down_in_three(0, "jump"), all(true));
    EXPECT_EQ(three_say(csharp<int32_t>("InputProbe", "ActionPressed", 0), "Other:Input():ActionPressed('jump')", "input.action_pressed(\"jump\")"), all(true));
    EXPECT_EQ(action_down_in_three(3, "fire"), all(false));
    expect_all(vector_in_three(csharp<float>("InputProbe", "ActionValuePart", 1, 0), csharp<float>("InputProbe", "ActionValuePart", 1, 1), "Other:Input():ActionValue2d('move')", "input.action_value_2d(\"move\")"), { 1.f, -1.f },
               "two keys of an action of two axes");
    /// the mouse's move by the binding's scale, and not held to 1
    expect_all(vector_in_three(csharp<float>("InputProbe", "ActionValuePart", 2, 0), csharp<float>("InputProbe", "ActionValuePart", 2, 1), "Other:Input():ActionValue2d('look')", "input.action_value_2d(\"look\")"), { 4.f, -2.f },
               "a mouse axis bound to an action");
    EXPECT_EQ(lua_tells("Other:Tell():Number(Other:Input():ActionValue('jump'))"), std::vector<std::string>{ text_of(1.0) });
    EXPECT_EQ(program_tells("tell number input.action_value(\"jump\")\n"), std::vector<std::string>{ text_of(1.0) });
    end_frame();

    begin_frame();
    EXPECT_EQ(three_say(csharp<int32_t>("InputProbe", "ActionPressed", 0), "Other:Input():ActionPressed('jump')", "input.action_pressed(\"jump\")"), all(false));
    EXPECT_EQ(action_down_in_three(0, "jump"), all(true));
    end_frame();

    key(SDLK_SPACE, false);
    key(SDLK_D, false);
    key(SDLK_S, false);
    button(SDL_BUTTON_LEFT, true);
    begin_frame();
    EXPECT_EQ(three_say(csharp<int32_t>("InputProbe", "ActionReleased", 0), "Other:Input():ActionReleased('jump')", "input.action_released(\"jump\")"), all(true));
    EXPECT_EQ(action_down_in_three(3, "fire"), all(true));
    end_frame();
    button(SDL_BUTTON_LEFT, false);
    whole_frame();
  }

  TEST_F(script_input_tests, an_action_bound_to_the_second_pads_button_reads_that_pad_and_no_other) {
    const SDL_JoystickID first = plug("Other Test Pad One");
    ASSERT_NE(first, 0u) << SDL_GetError();
    const SDL_JoystickID second = plug("Other Test Pad Two");
    ASSERT_NE(second, 0u) << SDL_GetError();
    whole_frame();
    int32_t one = -1;
    int32_t two = -1;
    for (int32_t pad = 0; pad < static_cast<int32_t>(kMaxGamepads); ++pad) {
      one = game_input::gamepad_name(pad) == "Other Test Pad One" ? pad : one;
      two = game_input::gamepad_name(pad) == "Other Test Pad Two" ? pad : two;
    }
    ASSERT_GE(one, 0);
    ASSERT_GE(two, 0);

    ASSERT_TRUE(game_input::define_action("second-pad", action_value_type::DIGITAL));
    ASSERT_TRUE(game_input::bind_gamepad_button("second-pad", gamepad_button::FACE_DOWN, two));
    ASSERT_TRUE(game_input::define_action("any-pad", action_value_type::AXIS_1D));
    ASSERT_TRUE(game_input::bind_gamepad_axis("any-pad", gamepad_axis::LEFT_STICK_X));

    pad_button(first, SDL_GAMEPAD_BUTTON_SOUTH, true);
    begin_frame();
    EXPECT_FALSE(game_input::action_down(nullptr, "second-pad"));
    end_frame();

    pad_button(second, SDL_GAMEPAD_BUTTON_SOUTH, true);
    pad_axis(first, SDL_GAMEPAD_AXIS_LEFTX, 1.f);
    begin_frame();
    EXPECT_TRUE(game_input::action_down(nullptr, "second-pad"));
    EXPECT_EQ(lua_tells("Other:Tell():Flag(Other:Input():ActionDown('second-pad'))"), std::vector<std::string>{ "true" });
    EXPECT_EQ(program_tells("tell flag input.action_down(\"second-pad\")\n"), std::vector<std::string>{ "true" });
    /// bound to no pad by its number, it reads the first there is
    EXPECT_FLOAT_EQ(game_input::action_value(nullptr, "any-pad"), 1.f);
    end_frame();
    pad_button(first, SDL_GAMEPAD_BUTTON_SOUTH, false);
    pad_button(second, SDL_GAMEPAD_BUTTON_SOUTH, false);
    whole_frame();
  }

  TEST_F(script_input_tests, actions_made_from_lua_and_from_a_program_are_read_by_the_others) {
    EXPECT_EQ(lua_tells("local i = Other:Input()\nOther:Tell():Flag(i:DefineAction('crouch', Other.Enums.ActionKind.DIGITAL))\nOther:Tell():Flag(i:BindKey('crouch', Other.Enums.Key.C))\n"
                        "Other:Tell():Flag(i:DefineAction('steer', Other.Enums.ActionKind.AXIS))\nOther:Tell():Flag(i:BindKeyAxis('steer', Other.Enums.Key.LEFT, -1, 0))"),
              (std::vector<std::string>{ "true", "true", "true", "true" }));
    ASSERT_TRUE(run_program("input define_action \"dash\" ActionKind.DIGITAL\ninput bind_key \"dash\" Key.LEFT_SHIFT\ninput bind_mouse_button \"dash\" MouseButton.MIDDLE\n").has_value()) << said;
    EXPECT_TRUE(game_input::has_action("crouch"));
    EXPECT_TRUE(game_input::has_action("steer"));
    EXPECT_TRUE(game_input::has_action("dash"));

    key(SDLK_C, true);
    key(SDLK_LEFT, true);
    button(SDL_BUTTON_MIDDLE, true);
    begin_frame();
    EXPECT_EQ(lua_tells("Other:Tell():Flag(Other:Input():ActionDown('dash'))\nOther:Tell():Number(Other:Input():ActionValue('steer'))"), (std::vector<std::string>{ "true", text_of(-1.0) }));
    EXPECT_EQ(program_tells("tell flag input.action_down(\"crouch\")\ntell number input.action_value(\"steer\")\n"), (std::vector<std::string>{ "true", text_of(-1.0) }));
    end_frame();
    key(SDLK_C, false);
    key(SDLK_LEFT, false);
    button(SDL_BUTTON_MIDDLE, false);
    whole_frame();

    /// what is refused says so to each: Lua is told no, and a program's '&&' would skip
    EXPECT_EQ(lua_tells("local done = Other:Input():DefineAction('crouch', Other.Enums.ActionKind.DIGITAL)\nOther:Tell():Flag(done)"), std::vector<std::string>{ "false" });
    EXPECT_EQ(lua_tells("local done = Other:Input():BindKey('no-such-action', Other.Enums.Key.C)\nOther:Tell():Flag(done)"), std::vector<std::string>{ "false" });
  }

  TEST_F(script_input_tests, a_context_a_script_made_is_pushed_and_popped_and_the_engines_own_are_left) {
    ASSERT_EQ(csharp<int32_t>("InputProbe", "MakeActions"), 1);
    const input_context* under = nullptr;
    /// the context under the game's is whatever was on top before it
    EXPECT_EQ(game_input::context(), "game");

    /// an action of a context that is not pushed is not read
    key(SDLK_ESCAPE, true);
    begin_frame();
    EXPECT_EQ(action_down_in_three(4, "menu-back"), all(false));
    end_frame();

    EXPECT_EQ(csharp<int32_t>("InputProbe", "PushMenu"), 1);
    EXPECT_EQ(csharp<int32_t>("InputProbe", "ContextIs", 2), 1);
    EXPECT_EQ(lua_tells("Other:Tell():Text(Other:Input():Context())"), std::vector<std::string>{ "menu" });
    EXPECT_EQ(program_tells("tell text input.context()\n"), std::vector<std::string>{ "menu" });
    key(SDLK_SPACE, true);
    begin_frame();
    EXPECT_EQ(action_down_in_three(4, "menu-back"), all(true));
    /// a script's context is seen through: the game's own actions are read under it
    EXPECT_EQ(action_down_in_three(0, "jump"), all(true));
    end_frame();

    /// popped from Lua, pushed again by a program, switched from Lua
    EXPECT_EQ(lua_tells("local done = Other:Input():PopContext()\nOther:Tell():Flag(done)"), std::vector<std::string>{ "true" });
    EXPECT_EQ(game_input::context(), "game");
    ASSERT_TRUE(run_program("input push_context \"menu\"\n").has_value()) << said;
    EXPECT_EQ(game_input::context(), "menu");
    EXPECT_EQ(lua_tells("local done = Other:Input():SwitchContext('game')\nOther:Tell():Flag(done)"), std::vector<std::string>{ "true" });
    EXPECT_EQ(game_input::context(), "game");

    /// with the game's own popped, the next is the engine's, and a script does not pop that
    EXPECT_EQ(csharp<int32_t>("InputProbe", "PopContext"), 1);
    EXPECT_EQ(csharp<int32_t>("InputProbe", "PopContext"), 1);
    under = in->active_context();
    EXPECT_EQ(csharp<int32_t>("InputProbe", "ContextIs", 0), 1);
    EXPECT_EQ(csharp<int32_t>("InputProbe", "PopContext"), 0);
    EXPECT_EQ(in->active_context(), under);

    key(SDLK_ESCAPE, false);
    key(SDLK_SPACE, false);
    whole_frame();
  }

  TEST_F(script_input_tests, what_a_plays_scripts_made_is_gone_when_the_play_ends) {
    ASSERT_EQ(csharp<int32_t>("InputProbe", "MakeActions"), 1);
    EXPECT_EQ(csharp<int32_t>("InputProbe", "SetPointerLocked", 1), 1);
    EXPECT_EQ(csharp<int32_t>("InputProbe", "SetPointerHidden", 1), 1);
    EXPECT_TRUE(in->pointer_relative());
    EXPECT_EQ(lua_tells("Other:Tell():Flag(Other:Input():PointerLocked())\nOther:Tell():Flag(Other:Input():PointerHidden())"), (std::vector<std::string>{ "true", "true" }));
    EXPECT_EQ(program_tells("tell flag input.pointer_locked()\ntell flag input.pointer_hidden()\n"), (std::vector<std::string>{ "true", "true" }));

    game_input::end_play();
    EXPECT_FALSE(game_input::has_action("jump"));
    EXPECT_FALSE(game_input::has_action("menu-back"));
    EXPECT_EQ(game_input::context(), "");
    EXPECT_FALSE(game_input::pointer_locked());
    EXPECT_FALSE(game_input::pointer_hidden());
    EXPECT_FALSE(in->pointer_relative());
    /// and the next play makes them again
    EXPECT_EQ(csharp<int32_t>("InputProbe", "MakeActions"), 1);
  }

  TEST_F(script_input_tests, a_projects_input_maps_are_made_at_play_and_their_actions_read_in_each_language) {
    const filepath player = map_file("a-player.oass", "input-map player {\n  context walking {\n    active = true\n    action jump { key = SPACE }\n  }\n}\n");
    const filepath fishing = map_file("b-fishing.oass", "input-map fishing {\n  context fishing {\n    action menu-back { key = ESCAPE }\n  }\n}\n");
    game_input::make_input_maps({ player, fishing });

    /// both maps' actions are there, and only the context its file marks is on
    EXPECT_EQ(three_say(csharp<int32_t>("InputProbe", "HasAction", 0), "Other:Input():HasAction('jump')", "input.has_action(\"jump\")"), all(true));
    EXPECT_EQ(three_say(csharp<int32_t>("InputProbe", "HasAction", 4), "Other:Input():HasAction('menu-back')", "input.has_action(\"menu-back\")"), all(true));
    EXPECT_EQ(game_input::context(), "walking");

    key(SDLK_SPACE, true);
    key(SDLK_ESCAPE, true);
    begin_frame();
    EXPECT_EQ(action_down_in_three(0, "jump"), all(true));
    EXPECT_EQ(action_down_in_three(4, "menu-back"), all(false));
    end_frame();

    /// a script pushes the other map's context by its name, and the first is read under it
    ASSERT_TRUE(run_program("input push_context \"fishing\"\n").has_value()) << said;
    EXPECT_EQ(game_input::context(), "fishing");
    begin_frame();
    EXPECT_EQ(action_down_in_three(4, "menu-back"), all(true));
    EXPECT_EQ(action_down_in_three(0, "jump"), all(true));
    end_frame();

    /// they go with the play, and the next play makes them again
    game_input::end_play();
    EXPECT_FALSE(game_input::has_action("jump"));
    EXPECT_FALSE(game_input::has_action("menu-back"));
    EXPECT_EQ(game_input::context(), "");
    game_input::make_input_maps({ player, fishing });
    EXPECT_TRUE(game_input::has_action("jump"));
    EXPECT_EQ(game_input::context(), "walking");

    key(SDLK_SPACE, false);
    key(SDLK_ESCAPE, false);
    whole_frame();
  }

  TEST_F(script_input_tests, two_contexts_of_one_name_in_a_projects_maps_are_neither_made) {
    const filepath first = map_file("a.oass", "input-map first {\n  context walking {\n    active = true\n    action jump { key = SPACE }\n  }\n}\n");
    const filepath second = map_file("b.oass", "input-map second {\n  context walking {\n    active = true\n    action fire { key = F }\n  }\n  context menu {\n    active = true\n    action menu-back { key = ESCAPE }\n  }\n}\n");
    /// a map with a mistake fails nothing but itself
    const filepath faulty = map_file("c.oass", "input-map third {\n  context swimming {\n    action dive { }\n  }\n}\n");
    game_input::make_input_maps({ first, second, faulty });
    EXPECT_FALSE(game_input::has_action("jump"));
    EXPECT_FALSE(game_input::has_action("fire"));
    EXPECT_FALSE(game_input::has_action("dive"));
    /// the second file's other context is its own and is made
    EXPECT_TRUE(game_input::has_action("menu-back"));
    EXPECT_EQ(game_input::context(), "menu");
  }

  TEST_F(script_input_tests, a_locked_pointer_tells_the_mouses_move_and_the_editors_hold_is_the_same_hold) {
    moved(200.f, 200.f, 0.f, 0.f);
    whole_frame();

    ASSERT_TRUE(run_program("input set_pointer_locked true\n").has_value()) << said;
    EXPECT_TRUE(game_input::pointer_locked());
    EXPECT_TRUE(in->pointer_relative());
    /// held, the pointer goes nowhere and the mouse's own move is what is told
    moved(200.f, 200.f, 12.f, 7.f);
    moved(200.f, 200.f, 3.f, 0.f);
    begin_frame();
    expect_all(vector_in_three(csharp<float>("InputProbe", "MouseDeltaPart", 0), csharp<float>("InputProbe", "MouseDeltaPart", 1), "Other:Input():MouseDelta()", "input.mouse_delta()"), { 15.f, 7.f }, "the mouse's move while it is locked");
    end_frame();

    /// the editor's camera takes a hold too, and lets go: the game's lock is still there
    game_input::set_editor_pointer_held(true);
    game_input::set_editor_pointer_held(false);
    EXPECT_TRUE(in->pointer_relative());
    EXPECT_EQ(lua_tells("local done = Other:Input():SetPointerLocked(false)\nOther:Tell():Flag(done)"), std::vector<std::string>{ "true" });
    EXPECT_FALSE(in->pointer_relative());
    game_input::set_editor_pointer_held(true);
    EXPECT_TRUE(in->pointer_relative());
    EXPECT_FALSE(game_input::pointer_locked());
    game_input::set_editor_pointer_held(false);
    EXPECT_FALSE(in->pointer_relative());
  }

}  // namespace other
