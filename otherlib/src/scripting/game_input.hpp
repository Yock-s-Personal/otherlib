/**
 * \file scripting/game_input.hpp
 * the keys, the pointer, the pads and the actions as a game's script reads them. C#'s
 * Input and the 'input' device both ask here, and here is where a game in the editor is
 * given only what the Game View has
 **/
#ifndef OTHERLIB_SCRIPTING_GAME_INPUT_HPP
#define OTHERLIB_SCRIPTING_GAME_INPUT_HPP

#include <string>
#include <string_view>

#include <glm/glm.hpp>

#include "core/defines.hpp"
#include "data-structures/std_container.hpp"
#include "input/input_action.hpp"
#include "input/input_types.hpp"

namespace other {

  class driver;

  namespace game_input {

    /// the context a script's action goes in when it names none. pushed when it is made
    constexpr inline std::string_view kGameContext = "game";

    /// what a game is given this frame. all of it where the game has the window to
    ///  itself; in the editor the keys while its view was the last thing clicked and no
    ///  field is typed into, and the pointer while it is over the view or held for the game
    struct given {
      bool keys = true;
      bool pointer = true;
    };
    given what_is_given(const driver* host);

    bool key_down(const driver* host, key_code key);
    bool key_pressed(const driver* host, key_code key);
    bool key_released(const driver* host, key_code key);
    bool modifier_down(const driver* host, modifier_flags which);
    /// what was typed this frame
    std::string_view text(const driver* host);

    bool mouse_down(const driver* host, mouse_button button);
    bool mouse_pressed(const driver* host, mouse_button button);
    bool mouse_released(const driver* host, mouse_button button);
    /// in the game's own picture: the window's in a game, the Game View's in the editor
    glm::vec2 mouse_position(const driver* host);
    glm::vec2 mouse_delta(const driver* host);
    glm::vec2 mouse_scroll(const driver* host);

    int32_t gamepad_count();
    bool gamepad_connected(int32_t pad);
    std::string_view gamepad_name(int32_t pad);
    bool gamepad_down(const driver* host, gamepad_button button, int32_t pad);
    bool gamepad_pressed(const driver* host, gamepad_button button, int32_t pad);
    bool gamepad_released(const driver* host, gamepad_button button, int32_t pad);
    float gamepad_axis_value(const driver* host, gamepad_axis axis, int32_t pad);
    glm::vec2 gamepad_stick(const driver* host, bool right, int32_t pad);
    float dead_zone(gamepad_axis axis, int32_t pad);
    /// false for a pad there is no place for, or a zone outside 0 to 0.95
    bool set_dead_zone(gamepad_axis axis, int32_t pad, float zone);

    bool has_action(std::string_view name);
    bool action_down(const driver* host, std::string_view name);
    bool action_pressed(const driver* host, std::string_view name);
    bool action_released(const driver* host, std::string_view name);
    float action_value(const driver* host, std::string_view name);
    glm::vec2 action_value_2d(const driver* host, std::string_view name);

    /// an action a script makes. context "" is kGameContext, which is pushed as it is
    ///  made; any other is pushed by the script. false with why in the log
    bool define_action(std::string_view name, action_value_type kind, std::string_view context = {});
    bool bind_key(std::string_view action, key_code key, float scale = 1.f, uint8_t component = 0);
    bool bind_mouse_button(std::string_view action, mouse_button button);
    bool bind_mouse_axis(std::string_view action, mouse_axis axis, float scale = 1.f, uint8_t component = 0);
    /// pad below 0 is the first pad there is
    bool bind_gamepad_button(std::string_view action, gamepad_button button, int32_t pad = -1);
    bool bind_gamepad_axis(std::string_view action, gamepad_axis axis, int32_t pad = -1, float scale = 1.f, uint8_t component = 0);

    bool push_context(std::string_view name);
    bool pop_context();
    bool switch_context(std::string_view name);
    /// the script's context on top, "" for none
    std::string_view context();

    /// held where it is and hidden, with only its move told; and hidden alone. the lock
    ///  is the playing game's: a game that is not playing is refused
    bool pointer_locked();
    bool set_pointer_locked(const driver* host, bool locked);
    bool pointer_hidden();
    bool set_pointer_hidden(const driver* host, bool hidden);
    /// the editor's own hold of the pointer, for its camera. it and the game's lock are
    ///  one hold of the window's
    void set_editor_pointer_held(bool held);
    /// whether the pointer is to be drawn this frame: not while a game hides it and has it
    bool pointer_hidden_now(const driver* host);

    /// as a play begins: every context of the project's input maps is made as a script's
    ///  is, and those their file marks active are pushed, in the order of the files' names
    void begin_play(driver& host);
    /// what begin_play does with the project's files, for any files
    void make_input_maps(const ostd::vector<filepath>& files);
    /// each frame, after the input is read: Escape gives a locked pointer back to the
    ///  editor, and a play that ended is cleaned up after
    void tick(driver& host);
    /// a play has ended: what its scripts made is gone and the pointer is let go
    void end_play();

  }  // namespace game_input
}  // namespace other

#endif  // OTHERLIB_SCRIPTING_GAME_INPUT_HPP
