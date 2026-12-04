/**
 * \file vm/devices/input_device.cpp
 **/
#include "vm/devices/input_device.hpp"

#include "input/input_state.hpp"

#include "scene/scene.hpp"

#include "scripting/game_input.hpp"
#include "scripting/other_abi.hpp"
#include "vm/vm_error.hpp"

namespace other {
  namespace {

    using dk = device_value_kind;

    key_code key_of(const device_call& call, const size_t index) {
      const int64_t number = call.integer(index);
      return number > 0 && number < static_cast<int64_t>(key_code::NUM_KEY_CODES) ? static_cast<key_code>(number) : key_code::NUM_KEY_CODES;
    }

    /// a number past the end is past the end of every enum here, and the engine refuses it
    template <typename E>
    E enum_of(const device_call& call, const size_t index) {
      const int64_t number = call.integer(index);
      return number >= 0 && number < 255 ? static_cast<E>(number) : static_cast<E>(255);
    }

    int32_t pad_of(const device_call& call, const size_t index) {
      const int64_t number = call.integer(index);
      return number >= -1 && number < static_cast<int64_t>(kMaxGamepads) ? static_cast<int32_t>(number) : static_cast<int32_t>(kMaxGamepads);
    }

    uint8_t part_of(const device_call& call, const size_t index) {
      const int64_t number = call.integer(index);
      return number >= 0 && number < 255 ? static_cast<uint8_t>(number) : uint8_t{ 255 };
    }

    void give_vec2(device_call& call, const glm::vec2& value) {
      call.result = { .kind = dk::VEC2 };
      call.result.components[0] = value.x;
      call.result.components[1] = value.y;
    }

    void done(device_call& call, const bool did) {
      if (!did) {
        call.fail(VM_BAD_ARGUMENT);
      }
    }

    void key_down(command_device&, device_call& call) { call.give_boolean(game_input::key_down(call.host, key_of(call, 0))); }
    void key_pressed(command_device&, device_call& call) { call.give_boolean(game_input::key_pressed(call.host, key_of(call, 0))); }
    void key_released(command_device&, device_call& call) { call.give_boolean(game_input::key_released(call.host, key_of(call, 0))); }

    template <modifier_flags Which>
    void modifier(command_device&, device_call& call) {
      call.give_boolean(game_input::modifier_down(call.host, Which));
    }

    void text(command_device&, device_call& call) { call.give_text(std::string{ game_input::text(call.host) }); }

    void mouse_down(command_device&, device_call& call) { call.give_boolean(game_input::mouse_down(call.host, enum_of<mouse_button>(call, 0))); }
    void mouse_pressed(command_device&, device_call& call) { call.give_boolean(game_input::mouse_pressed(call.host, enum_of<mouse_button>(call, 0))); }
    void mouse_released(command_device&, device_call& call) { call.give_boolean(game_input::mouse_released(call.host, enum_of<mouse_button>(call, 0))); }
    void mouse_position(command_device&, device_call& call) { give_vec2(call, game_input::mouse_position(call.host)); }
    void mouse_delta(command_device&, device_call& call) { give_vec2(call, game_input::mouse_delta(call.host)); }
    void mouse_scroll(command_device&, device_call& call) { give_vec2(call, game_input::mouse_scroll(call.host)); }

    void gamepad_count(command_device&, device_call& call) { call.give_integer(game_input::gamepad_count()); }
    void gamepad_connected(command_device&, device_call& call) { call.give_boolean(game_input::gamepad_connected(pad_of(call, 0))); }
    void gamepad_name(command_device&, device_call& call) { call.give_text(std::string{ game_input::gamepad_name(pad_of(call, 0)) }); }
    void gamepad_down(command_device&, device_call& call) { call.give_boolean(game_input::gamepad_down(call.host, enum_of<gamepad_button>(call, 0), pad_of(call, 1))); }
    void gamepad_pressed(command_device&, device_call& call) { call.give_boolean(game_input::gamepad_pressed(call.host, enum_of<gamepad_button>(call, 0), pad_of(call, 1))); }
    void gamepad_released(command_device&, device_call& call) { call.give_boolean(game_input::gamepad_released(call.host, enum_of<gamepad_button>(call, 0), pad_of(call, 1))); }
    void gamepad_axis_row(command_device&, device_call& call) { call.give_decimal(game_input::gamepad_axis_value(call.host, enum_of<gamepad_axis>(call, 0), pad_of(call, 1))); }
    void gamepad_stick(command_device&, device_call& call) { give_vec2(call, game_input::gamepad_stick(call.host, call.integer(0) != 0, pad_of(call, 1))); }
    void dead_zone(command_device&, device_call& call) { call.give_decimal(game_input::dead_zone(enum_of<gamepad_axis>(call, 0), pad_of(call, 1))); }
    void set_dead_zone(command_device&, device_call& call) { done(call, game_input::set_dead_zone(enum_of<gamepad_axis>(call, 0), pad_of(call, 1), static_cast<float>(call.decimal(2)))); }

    void has_action(command_device&, device_call& call) { call.give_boolean(game_input::has_action(call.text(0))); }
    void action_down(command_device&, device_call& call) { call.give_boolean(game_input::action_down(call.host, call.text(0))); }
    void action_pressed(command_device&, device_call& call) { call.give_boolean(game_input::action_pressed(call.host, call.text(0))); }
    void action_released(command_device&, device_call& call) { call.give_boolean(game_input::action_released(call.host, call.text(0))); }
    void action_value(command_device&, device_call& call) { call.give_decimal(game_input::action_value(call.host, call.text(0))); }
    void action_value_2d(command_device&, device_call& call) { give_vec2(call, game_input::action_value_2d(call.host, call.text(0))); }

    void define_action(command_device&, device_call& call) { done(call, game_input::define_action(call.text(0), enum_of<action_value_type>(call, 1))); }
    void define_action_in(command_device&, device_call& call) { done(call, game_input::define_action(call.text(1), enum_of<action_value_type>(call, 2), call.text(0))); }
    void bind_key(command_device&, device_call& call) { done(call, game_input::bind_key(call.text(0), key_of(call, 1))); }
    void bind_key_axis(command_device&, device_call& call) { done(call, game_input::bind_key(call.text(0), key_of(call, 1), static_cast<float>(call.decimal(2)), part_of(call, 3))); }
    void bind_mouse_button(command_device&, device_call& call) { done(call, game_input::bind_mouse_button(call.text(0), enum_of<mouse_button>(call, 1))); }
    void bind_mouse_axis(command_device&, device_call& call) { done(call, game_input::bind_mouse_axis(call.text(0), enum_of<mouse_axis>(call, 1), static_cast<float>(call.decimal(2)), part_of(call, 3))); }
    void bind_gamepad_button(command_device&, device_call& call) { done(call, game_input::bind_gamepad_button(call.text(0), enum_of<gamepad_button>(call, 1), pad_of(call, 2))); }
    void bind_gamepad_axis(command_device&, device_call& call) {
      done(call, game_input::bind_gamepad_axis(call.text(0), enum_of<gamepad_axis>(call, 1), pad_of(call, 2), static_cast<float>(call.decimal(3)), part_of(call, 4)));
    }

    void push_context(command_device&, device_call& call) { done(call, game_input::push_context(call.text(0))); }
    void pop_context(command_device&, device_call& call) { done(call, game_input::pop_context()); }
    void switch_context(command_device&, device_call& call) { done(call, game_input::switch_context(call.text(0))); }
    void context(command_device&, device_call& call) { call.give_text(std::string{ game_input::context() }); }

    void pointer_locked(command_device&, device_call& call) { call.give_boolean(game_input::pointer_locked()); }
    void set_pointer_locked(command_device&, device_call& call) { done(call, game_input::set_pointer_locked(call.host, call.boolean(0))); }
    void pointer_hidden(command_device&, device_call& call) { call.give_boolean(game_input::pointer_hidden()); }
    void set_pointer_hidden(command_device&, device_call& call) { done(call, game_input::set_pointer_hidden(call.host, call.boolean(0))); }

    void ui_hovered(command_device&, device_call& call) {
      scene* active = abi::oe_scene_or_none();
      call.give_object(active != nullptr ? active->canvases().pointing().hovered : 0);
    }

    void ui_pressed(command_device&, device_call& call) {
      scene* active = abi::oe_scene_or_none();
      call.give_object(active != nullptr ? active->canvases().pointing().pressed : 0);
    }

    void ui_focused(command_device&, device_call& call) {
      scene* active = abi::oe_scene_or_none();
      call.give_object(active != nullptr ? active->canvases().pointing().focused : 0);
    }

    void set_ui_focused(command_device&, device_call& call) {
      scene* active = abi::oe_scene_or_none();
      if (active == nullptr) {
        call.fail(VM_NO_ACTIVE_SCENE);
        return;
      }
      active->canvases().focus(call.id(0));
    }

    constexpr value_descriptor kNothing = { dk::NOTHING, "nothing" };
    constexpr value_descriptor kYes = { dk::BOOLEAN, "yes" };
    constexpr value_descriptor kValue = { dk::DECIMAL, "value" };
    constexpr value_descriptor kVector = { dk::VEC2, "value" };
    constexpr value_descriptor kObject = { dk::OBJECT, "button" };

    constexpr value_descriptor kKey[] = { { dk::INTEGER, "key", "Key" } };
    constexpr value_descriptor kButton[] = { { dk::INTEGER, "button", "MouseButton" } };
    constexpr value_descriptor kPad[] = { { dk::INTEGER, "pad" } };
    constexpr value_descriptor kPadButton[] = { { dk::INTEGER, "button", "GamepadButton" }, { dk::INTEGER, "pad" } };
    constexpr value_descriptor kPadAxis[] = { { dk::INTEGER, "axis", "GamepadAxis" }, { dk::INTEGER, "pad" } };
    constexpr value_descriptor kPadStick[] = { { dk::INTEGER, "stick", "Stick" }, { dk::INTEGER, "pad" } };
    constexpr value_descriptor kSetDeadZone[] = { { dk::INTEGER, "axis", "GamepadAxis" }, { dk::INTEGER, "pad" }, { dk::DECIMAL, "zone" } };
    constexpr value_descriptor kName[] = { { dk::TEXT, "name" } };
    constexpr value_descriptor kDefine[] = { { dk::TEXT, "name" }, { dk::INTEGER, "kind", "ActionKind" } };
    constexpr value_descriptor kDefineIn[] = { { dk::TEXT, "context" }, { dk::TEXT, "name" }, { dk::INTEGER, "kind", "ActionKind" } };
    constexpr value_descriptor kBindKey[] = { { dk::TEXT, "action" }, { dk::INTEGER, "key", "Key" } };
    constexpr value_descriptor kBindKeyAxis[] = { { dk::TEXT, "action" }, { dk::INTEGER, "key", "Key" }, { dk::DECIMAL, "scale" }, { dk::INTEGER, "part" } };
    constexpr value_descriptor kBindMouseButton[] = { { dk::TEXT, "action" }, { dk::INTEGER, "button", "MouseButton" } };
    constexpr value_descriptor kBindMouseAxis[] = { { dk::TEXT, "action" }, { dk::INTEGER, "axis", "MouseAxis" }, { dk::DECIMAL, "scale" }, { dk::INTEGER, "part" } };
    constexpr value_descriptor kBindPadButton[] = { { dk::TEXT, "action" }, { dk::INTEGER, "button", "GamepadButton" }, { dk::INTEGER, "pad" } };
    constexpr value_descriptor kBindPadAxis[] = {
      { dk::TEXT, "action" }, { dk::INTEGER, "axis", "GamepadAxis" }, { dk::INTEGER, "pad" }, { dk::DECIMAL, "scale" }, { dk::INTEGER, "part" }
    };
    constexpr value_descriptor kFlag[] = { { dk::BOOLEAN, "on" } };
    constexpr value_descriptor kFocus[] = { { dk::OBJECT, "button" } };

    using id = input_device;
    constexpr uint8_t kReads = VM_SE_READS_HOST;
    constexpr uint8_t kWrites = VM_SE_WRITES_HOST;

    // clang-format off
    constexpr function_descriptor kFunctions[] = {
      { id::KEY_DOWN,            "key_down",            kKey,       kYes, &key_down,            kReads },
      { id::KEY_PRESSED,         "key_pressed",         kKey,       kYes, &key_pressed,         kReads },
      { id::KEY_RELEASED,        "key_released",        kKey,       kYes, &key_released,        kReads },
      { id::SHIFT,               "shift",               {},         kYes, &modifier<modifier_flags::SHIFT>, kReads },
      { id::CTRL,                "ctrl",                {},         kYes, &modifier<modifier_flags::CTRL>,  kReads },
      { id::ALT,                 "alt",                 {},         kYes, &modifier<modifier_flags::ALT>,   kReads },
      { id::SUPER,               "super",               {},         kYes, &modifier<modifier_flags::SUPER>, kReads },
      { id::TEXT,                "text",                {},         { dk::TEXT, "typed" }, &text,       kReads },
      { id::MOUSE_DOWN,          "mouse_down",          kButton,    kYes, &mouse_down,          kReads },
      { id::MOUSE_PRESSED,       "mouse_pressed",       kButton,    kYes, &mouse_pressed,       kReads },
      { id::MOUSE_RELEASED,      "mouse_released",      kButton,    kYes, &mouse_released,      kReads },
      { id::MOUSE_POSITION,      "mouse_position",      {},         kVector, &mouse_position,   kReads },
      { id::MOUSE_DELTA,         "mouse_delta",         {},         kVector, &mouse_delta,      kReads },
      { id::MOUSE_SCROLL,        "mouse_scroll",        {},         kVector, &mouse_scroll,     kReads },
      { id::GAMEPAD_COUNT,       "gamepad_count",       {},         { dk::INTEGER, "count" }, &gamepad_count, kReads },
      { id::GAMEPAD_CONNECTED,   "gamepad_connected",   kPad,       kYes, &gamepad_connected,   kReads },
      { id::GAMEPAD_NAME,        "gamepad_name",        kPad,       { dk::TEXT, "name" }, &gamepad_name, kReads },
      { id::GAMEPAD_DOWN,        "gamepad_down",        kPadButton, kYes, &gamepad_down,        kReads },
      { id::GAMEPAD_PRESSED,     "gamepad_pressed",     kPadButton, kYes, &gamepad_pressed,     kReads },
      { id::GAMEPAD_RELEASED,    "gamepad_released",    kPadButton, kYes, &gamepad_released,    kReads },
      { id::GAMEPAD_AXIS,        "gamepad_axis",        kPadAxis,   kValue, &gamepad_axis_row,  kReads },
      { id::GAMEPAD_STICK,       "gamepad_stick",       kPadStick,  kVector, &gamepad_stick,    kReads },
      { id::DEAD_ZONE,           "dead_zone",           kPadAxis,   kValue, &dead_zone,         kReads },
      { id::SET_DEAD_ZONE,       "set_dead_zone",       kSetDeadZone, kNothing, &set_dead_zone, kWrites },
      { id::HAS_ACTION,          "has_action",          kName,      kYes, &has_action,          kReads },
      { id::ACTION_DOWN,         "action_down",         kName,      kYes, &action_down,         kReads },
      { id::ACTION_PRESSED,      "action_pressed",      kName,      kYes, &action_pressed,      kReads },
      { id::ACTION_RELEASED,     "action_released",     kName,      kYes, &action_released,     kReads },
      { id::ACTION_VALUE,        "action_value",        kName,      kValue, &action_value,      kReads },
      { id::ACTION_VALUE_2D,     "action_value_2d",     kName,      kVector, &action_value_2d,  kReads },
      { id::DEFINE_ACTION,       "define_action",       kDefine,    kNothing, &define_action,   kWrites },
      { id::DEFINE_ACTION_IN,    "define_action_in",    kDefineIn,  kNothing, &define_action_in, kWrites },
      { id::BIND_KEY,            "bind_key",            kBindKey,   kNothing, &bind_key,        kWrites },
      { id::BIND_KEY_AXIS,       "bind_key_axis",       kBindKeyAxis, kNothing, &bind_key_axis, kWrites },
      { id::BIND_MOUSE_BUTTON,   "bind_mouse_button",   kBindMouseButton, kNothing, &bind_mouse_button, kWrites },
      { id::BIND_MOUSE_AXIS,     "bind_mouse_axis",     kBindMouseAxis, kNothing, &bind_mouse_axis, kWrites },
      { id::BIND_GAMEPAD_BUTTON, "bind_gamepad_button", kBindPadButton, kNothing, &bind_gamepad_button, kWrites },
      { id::BIND_GAMEPAD_AXIS,   "bind_gamepad_axis",   kBindPadAxis, kNothing, &bind_gamepad_axis, kWrites },
      { id::PUSH_CONTEXT,        "push_context",        kName,      kNothing, &push_context,    kWrites },
      { id::POP_CONTEXT,         "pop_context",         {},         kNothing, &pop_context,     kWrites },
      { id::SWITCH_CONTEXT,      "switch_context",      kName,      kNothing, &switch_context,  kWrites },
      { id::CONTEXT,             "context",             {},         { dk::TEXT, "name" }, &context, kReads },
      { id::POINTER_LOCKED,      "pointer_locked",      {},         kYes, &pointer_locked,      kReads },
      { id::SET_POINTER_LOCKED,  "set_pointer_locked",  kFlag,      kNothing, &set_pointer_locked, kWrites },
      { id::POINTER_HIDDEN,      "pointer_hidden",      {},         kYes, &pointer_hidden,      kReads },
      { id::SET_POINTER_HIDDEN,  "set_pointer_hidden",  kFlag,      kNothing, &set_pointer_hidden, kWrites },
      { id::UI_HOVERED,          "ui_hovered",          {},         kObject, &ui_hovered,       kReads },
      { id::UI_PRESSED,          "ui_pressed",          {},         kObject, &ui_pressed,       kReads },
      { id::UI_FOCUSED,          "ui_focused",          {},         kObject, &ui_focused,       kReads },
      { id::SET_UI_FOCUSED,      "set_ui_focused",      kFocus,     kNothing, &set_ui_focused,  kWrites },
    };

    /// every key the engine has, by the names of key_code, in its order: the number of a
    ///  name here is the engine's own, and C#'s KeyCode has the same
    constexpr enum_value_descriptor kKeys[] = {
      { "A", 1 }, { "B", 2 }, { "C", 3 }, { "D", 4 }, { "E", 5 }, { "F", 6 }, { "G", 7 }, { "H", 8 }, { "I", 9 }, { "J", 10 }, { "K", 11 }, { "L", 12 }, { "M", 13 },
      { "N", 14 }, { "O", 15 }, { "P", 16 }, { "Q", 17 }, { "R", 18 }, { "S", 19 }, { "T", 20 }, { "U", 21 }, { "V", 22 }, { "W", 23 }, { "X", 24 }, { "Y", 25 }, { "Z", 26 },
      { "NUM_0", 27 }, { "NUM_1", 28 }, { "NUM_2", 29 }, { "NUM_3", 30 }, { "NUM_4", 31 }, { "NUM_5", 32 }, { "NUM_6", 33 }, { "NUM_7", 34 }, { "NUM_8", 35 }, { "NUM_9", 36 },
      { "F1", 37 }, { "F2", 38 }, { "F3", 39 }, { "F4", 40 }, { "F5", 41 }, { "F6", 42 }, { "F7", 43 }, { "F8", 44 }, { "F9", 45 }, { "F10", 46 }, { "F11", 47 }, { "F12", 48 },
      { "ESCAPE", 49 }, { "TAB", 50 }, { "CAPS_LOCK", 51 }, { "SPACE", 52 }, { "ENTER", 53 }, { "BACKSPACE", 54 }, { "DELETE", 55 }, { "INSERT", 56 },
      { "HOME", 57 }, { "END", 58 }, { "PAGE_UP", 59 }, { "PAGE_DOWN", 60 }, { "UP", 61 }, { "DOWN", 62 }, { "LEFT", 63 }, { "RIGHT", 64 },
      { "LEFT_SHIFT", 65 }, { "RIGHT_SHIFT", 66 }, { "LEFT_CTRL", 67 }, { "RIGHT_CTRL", 68 }, { "LEFT_ALT", 69 }, { "RIGHT_ALT", 70 }, { "LEFT_SUPER", 71 }, { "RIGHT_SUPER", 72 },
      { "GRAVE_ACCENT", 73 }, { "MINUS", 74 }, { "EQUALS", 75 }, { "LEFT_BRACKET", 76 }, { "RIGHT_BRACKET", 77 }, { "BACKSLASH", 78 },
      { "SEMICOLON", 79 }, { "APOSTROPHE", 80 }, { "COMMA", 81 }, { "PERIOD", 82 }, { "SLASH", 83 },
      { "NUMPAD_0", 84 }, { "NUMPAD_1", 85 }, { "NUMPAD_2", 86 }, { "NUMPAD_3", 87 }, { "NUMPAD_4", 88 }, { "NUMPAD_5", 89 }, { "NUMPAD_6", 90 }, { "NUMPAD_7", 91 },
      { "NUMPAD_8", 92 }, { "NUMPAD_9", 93 }, { "NUMPAD_ENTER", 94 }, { "NUMPAD_PLUS", 95 }, { "NUMPAD_MINUS", 96 }, { "NUMPAD_MULTIPLY", 97 }, { "NUMPAD_DIVIDE", 98 },
      { "NUMPAD_DECIMAL", 99 }, { "NUM_LOCK", 100 },
      { "PRINT_SCREEN", 101 }, { "SCROLL_LOCK", 102 }, { "PAUSE", 103 }, { "MENU", 104 },
    };
    // clang-format on
    static_assert(std::size(kKeys) + 1 == static_cast<size_t>(key_code::NUM_KEY_CODES), "a key was added to key_code and not named here");
    static_assert(static_cast<uint64_t>(key_code::A) == 1 && static_cast<uint64_t>(key_code::NUM_0) == 27 && static_cast<uint64_t>(key_code::F1) == 37);
    static_assert(static_cast<uint64_t>(key_code::ESCAPE) == 49 && static_cast<uint64_t>(key_code::SPACE) == 52 && static_cast<uint64_t>(key_code::ARROW_RIGHT) == 64);
    static_assert(static_cast<uint64_t>(key_code::LEFT_SHIFT) == 65 && static_cast<uint64_t>(key_code::GRAVE_ACCENT) == 73 && static_cast<uint64_t>(key_code::SLASH) == 83);
    static_assert(static_cast<uint64_t>(key_code::NUMPAD_0) == 84 && static_cast<uint64_t>(key_code::NUM_LOCK) == 100 && static_cast<uint64_t>(key_code::MENU) == 104);

    constexpr enum_value_descriptor kMouseButtons[] = {
      { "LEFT", static_cast<uint64_t>(mouse_button::LEFT) },
      { "RIGHT", static_cast<uint64_t>(mouse_button::RIGHT) },
      { "MIDDLE", static_cast<uint64_t>(mouse_button::MIDDLE) },
      { "EXTRA_1", static_cast<uint64_t>(mouse_button::EXTRA_1) },
      { "EXTRA_2", static_cast<uint64_t>(mouse_button::EXTRA_2) },
    };
    constexpr enum_value_descriptor kMouseAxes[] = {
      { "MOVE_X", static_cast<uint64_t>(mouse_axis::MOVE_X) },
      { "MOVE_Y", static_cast<uint64_t>(mouse_axis::MOVE_Y) },
      { "SCROLL_X", static_cast<uint64_t>(mouse_axis::SCROLL_X) },
      { "SCROLL_Y", static_cast<uint64_t>(mouse_axis::SCROLL_Y) },
    };
    /// by where a button is, as SDL names them: SOUTH is Xbox's A and PlayStation's cross
    constexpr enum_value_descriptor kPadButtons[] = {
      { "SOUTH", static_cast<uint64_t>(gamepad_button::FACE_DOWN) },
      { "EAST", static_cast<uint64_t>(gamepad_button::FACE_RIGHT) },
      { "WEST", static_cast<uint64_t>(gamepad_button::FACE_LEFT) },
      { "NORTH", static_cast<uint64_t>(gamepad_button::FACE_UP) },
      { "LEFT_BUMPER", static_cast<uint64_t>(gamepad_button::LEFT_BUMPER) },
      { "RIGHT_BUMPER", static_cast<uint64_t>(gamepad_button::RIGHT_BUMPER) },
      { "BACK", static_cast<uint64_t>(gamepad_button::BACK) },
      { "START", static_cast<uint64_t>(gamepad_button::START) },
      { "GUIDE", static_cast<uint64_t>(gamepad_button::GUIDE) },
      { "LEFT_STICK", static_cast<uint64_t>(gamepad_button::LEFT_STICK) },
      { "RIGHT_STICK", static_cast<uint64_t>(gamepad_button::RIGHT_STICK) },
      { "DPAD_UP", static_cast<uint64_t>(gamepad_button::DPAD_UP) },
      { "DPAD_DOWN", static_cast<uint64_t>(gamepad_button::DPAD_DOWN) },
      { "DPAD_LEFT", static_cast<uint64_t>(gamepad_button::DPAD_LEFT) },
      { "DPAD_RIGHT", static_cast<uint64_t>(gamepad_button::DPAD_RIGHT) },
      { "MISC_1", static_cast<uint64_t>(gamepad_button::MISC_1) },
    };
    constexpr enum_value_descriptor kPadAxes[] = {
      { "LEFT_STICK_X", static_cast<uint64_t>(gamepad_axis::LEFT_STICK_X) },
      { "LEFT_STICK_Y", static_cast<uint64_t>(gamepad_axis::LEFT_STICK_Y) },
      { "RIGHT_STICK_X", static_cast<uint64_t>(gamepad_axis::RIGHT_STICK_X) },
      { "RIGHT_STICK_Y", static_cast<uint64_t>(gamepad_axis::RIGHT_STICK_Y) },
      { "LEFT_TRIGGER", static_cast<uint64_t>(gamepad_axis::LEFT_TRIGGER) },
      { "RIGHT_TRIGGER", static_cast<uint64_t>(gamepad_axis::RIGHT_TRIGGER) },
    };
    constexpr enum_value_descriptor kSticks[] = { { "LEFT", 0 }, { "RIGHT", 1 } };
    constexpr enum_value_descriptor kActionKinds[] = {
      { "DIGITAL", static_cast<uint64_t>(action_value_type::DIGITAL) },
      { "AXIS", static_cast<uint64_t>(action_value_type::AXIS_1D) },
      { "AXIS_2D", static_cast<uint64_t>(action_value_type::AXIS_2D) },
    };

    constexpr enum_descriptor kEnums[] = {
      { "Key", kKeys },
      { "MouseButton", kMouseButtons },
      { "MouseAxis", kMouseAxes },
      { "GamepadButton", kPadButtons },
      { "GamepadAxis", kPadAxes },
      { "Stick", kSticks },
      { "ActionKind", kActionKinds },
    };

  }  // namespace

  std::span<const function_descriptor> input_device::functions() const {
    return kFunctions;
  }

  std::span<const enum_descriptor> input_device::enums() const {
    return kEnums;
  }

}  // namespace other
