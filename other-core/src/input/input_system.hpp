/**
 * \file input/input_system.hpp
 **/
#ifndef OTHER_CORE_INPUT_INPUT_SYSTEM_HPP
#define OTHER_CORE_INPUT_INPUT_SYSTEM_HPP

#include <cstdint>

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_gamepad.h>

#include "core/subsystem.hpp"
#include "input/input_action.hpp"
#include "input/input_state.hpp"
#include "input/input_types.hpp"

struct SDL_Gamepad;

namespace other {

  /// Fired when a gamepad is connected or disconnected.
  struct gamepad_connection_event {
    int32_t pad_index = -1;
    bool connected = false;
    uint32_t instance_id = 0;
    gamepad_type type = gamepad_type::UNKNOWN;
    std::string name{};
  };
  using gamepad_connection_callback = std::function<void(const gamepad_connection_event&)>;

  /// triggered by input system when context-level action is 'just_pressed' or 'just_released'. Useful for one-shot reactions (e.g. `:` opening the console).
  struct input_state_change_event {
    natural_t action_id = 0;
    std::string action_name{};
    // true = just pressed, false = just released
    bool pressed = false;
  };
  using input_state_change_callback = std::function<void(const input_state_change_event&)>;

  class OTHER_CLASS input_system : public subsystem<input_system> {
   public:
    virtual ~input_system() = default;

    void initialize();
    void shutdown();

    void process_event(const SDL_Event* event);

    void update();
    void finalize_frame();

    void load_input_map(input_map&& map);

    void push_context(const std::string_view name);
    void pop_context();

    /// replace the topmost context
    /// equivalent to pop + push but avoids a frame with no context.
    void switch_context(const std::string_view name);

    const input_context* active_context() const;

    bool is_key_down(key_code key) const;
    bool is_key_pressed(key_code key) const;   // was up, now down
    bool is_key_released(key_code key) const;  // was down, now up
    modifier_flags get_active_modifiers() const;

    const std::string& get_text_input() const;

    bool is_mouse_down(mouse_button btn) const;
    bool is_mouse_pressed(mouse_button btn) const;
    bool is_mouse_released(mouse_button btn) const;
    glm::vec2 get_mouse_position() const;
    /// how far the pointer moved this frame. while it is held (set_pointer_relative) it
    ///  is the move the mouse made, since the pointer itself goes nowhere
    glm::vec2 get_mouse_delta() const;
    glm::vec2 get_mouse_scroll() const;
    /// the pointer is held where it is and only its move is told. whoever holds it in
    ///  the window (SDL's relative mode) says so here
    void set_pointer_relative(bool held);
    bool pointer_relative() const { return staging.mouse.relative_mode; }

    /// a pad's own dead zone, for its sticks or for its triggers by which the axis is.
    ///  a pad that was given none has the input map's
    void set_deadzone(gamepad_axis axis, float dead_zone, int32_t pad_index = 0);
    float get_deadzone(gamepad_axis axis, int32_t pad_index = 0) const;
    /// every pad has the input map's dead zones again
    void clear_pad_deadzones();
    size_t gamepad_count() const;
    std::string_view get_gamepad_name(int32_t pad_index = 0) const;
    /// a stick's two axes with the dead zone taken off
    glm::vec2 get_gamepad_stick(bool right, int32_t pad_index = 0) const;
    bool is_gamepad_connected(int32_t index = 0) const;
    bool is_gamepad_button_down(gamepad_button btn, int32_t pad_index = 0) const;
    bool is_gamepad_button_pressed(gamepad_button btn, int32_t pad_index = 0) const;
    bool is_gamepad_button_released(gamepad_button btn, int32_t pad_index = 0) const;
    float get_gamepad_axis(gamepad_axis axis, int32_t pad_index = 0) const;
    gamepad_type get_gamepad_type(int32_t pad_index = 0) const;

    action_state get_action_state(const std::string_view action_name) const;
    action_state get_action_state(natural_t action_id) const;

    /// whether the input map in use has an action of that name
    bool has_action(const std::string_view name) const;
    bool is_action_pressed(const std::string_view name) const;
    bool is_action_just_pressed(const std::string_view name) const;
    bool is_action_just_released(const std::string_view name) const;

    float get_action_value(const std::string_view name) const;
    glm::vec2 get_action_value_2d(const std::string_view name) const;

    /// what a game's script makes while it plays (a project's own map will be loaded the
    ///  same way). a context is made the first time an action is put in it, and is see-
    ///  through: the driver's own actions go on under it. false, with why in the log, for
    ///  a name the driver's map has or an action there is already
    bool define_script_action(const std::string_view context, const std::string_view name, action_value_type type);
    bool bind_script_action(const std::string_view name, const input_source& source, float scale = 1.f, uint8_t component = 0);
    /// a whole context of a project's map, with its actions bound: a game's as a script's
    ///  is, and gone with them. false, with why in the log, for a name there is already
    bool add_script_context(input_context context);
    /// only a context a script made is pushed, popped or switched to by one: the
    ///  driver's own stay under whatever a game does
    bool push_script_context(const std::string_view name);
    bool pop_script_context();
    bool switch_script_context(const std::string_view name);
    /// "" when the context on top is not a script's
    std::string_view script_context() const;
    bool context_on_stack(const std::string_view name) const;
    /// every context a script made, off the stack and out of the map: a play has ended
    void clear_script_contexts();

    void on_gamepad_connection(gamepad_connection_callback cb);
    void on_input_change_state(input_state_change_callback cb);

    /// every key and button up and the pointer at rest, as when the window has lost the
    ///  keyboard. the pads stay as they are
    void release_all();

    /// the engine's key for one of SDL's, by what the key is and not where it is
    key_code key_from_sdl(uint32_t sdl_key) const { return translate_sdl_keycode(sdl_key); }

    bool imgui_wants_keyboard() const;
    bool imgui_wants_mouse() const;

    inline const input_frame_state& current_state() const { return current; }
    inline const input_frame_state& previous_state() const { return previous; }
    inline const input_map& get_input_map() const { return map; }

   private:
    input_frame_state staging;  // written during process_event
    input_frame_state current;  // read-only during the frame
    input_frame_state previous;

    ostd::unordered_map<natural_t, action_state> action_cache;
    ostd::unordered_map<natural_t, action_state> prev_action_cache;

    input_map map;

    /// back = top (active)
    ostd::vector<natural_t> context_stack;

    struct sdl_gamepad_entry {
      SDL_Gamepad* handle = nullptr;
      uint32_t instance_id = 0;
      int32_t our_index = -1;
    };
    ostd::vector<sdl_gamepad_entry> sdl_gamepads;

    /// below 0: the input map's
    std::array<float, kMaxGamepads> pad_stick_dead_zones{ -1.f, -1.f, -1.f, -1.f };
    std::array<float, kMaxGamepads> pad_trigger_dead_zones{ -1.f, -1.f, -1.f, -1.f };

    input_action* find_script_action(natural_t action_id);
    const single_gamepad_state* pad_of(const input_source& source) const;

    ostd::vector<gamepad_connection_callback> gamepad_connection_callbacks;
    ostd::vector<input_state_change_callback> action_edge_callbacks;

    key_code translate_sdl_keycode(uint32_t sdl_key) const;
    modifier_flags translate_sdl_modifiers(uint16_t sdl_mod) const;
    mouse_button translate_sdl_mouse_button(uint8_t sdl_button) const;
    gamepad_button translate_sdl_gamepad_button(SDL_GamepadButton sdl_btn) const;
    gamepad_axis translate_sdl_gamepad_axis(SDL_GamepadAxis sdl_axis) const;

    void handle_gamepad_added(uint32_t id);
    void handle_gamepad_removed(uint32_t id);
    gamepad_type detect_gamepad_type(SDL_Gamepad* pad) const;

    float apply_dead_zone(float raw, float dead_zone) const;
    void evaluate_actions();
    float evaluate_binding(const action_binding& binding) const;
  };

}  // namespace other

OTHER_DEPENDENT_SUBSYSTEM(
  other::input_system,
  subsystem_profile::kArena,
  subsystem_profile::kLogger);

#endif  // OTHER_CORE_INPUT_INPUT_SYSTEM_HPP