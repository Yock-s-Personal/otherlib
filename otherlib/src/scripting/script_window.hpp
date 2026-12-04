/**
 * \file scripting/script_window.hpp
 *
 * the window a game has, as its script asks it: its size, full screen, its title, whether
 * it has the keyboard, and the game's end. in the editor a game has the Game View and not
 * the window: what it reads is the view's, and what it sets does nothing and says so
 **/
#ifndef OTHERLIB_SCRIPTING_SCRIPT_WINDOW_HPP
#define OTHERLIB_SCRIPTING_SCRIPT_WINDOW_HPP

#include <string>
#include <string_view>

#include <glm/glm.hpp>

#include "core/defines.hpp"

namespace other {

  class driver;
  class event_system;

  namespace script_window {

    /// the window's picture changed size: 'width' and 'height', whole numbers
    constexpr inline std::string_view kResizedEvent = "window.resized";
    /// the game was given the keyboard or lost it: 'focused', a yes or no
    constexpr inline std::string_view kFocusChangedEvent = "window.focus-changed";

    /// a window that is no window, for where there is none: the test suite. what is read
    ///  is read from it and what is set is set in it
    struct stand_in {
      glm::ivec2 size = { 1280, 720 };
      bool fullscreen = false;
      std::string title = "Game";
      bool keyboard = true;
      /// the game is in a view among the editor's, and not in the window
      bool editor = false;
    };
    /// null gives the engine's window back
    void set_stand_in(stand_in* window);

    /// a game's script sets nothing of the window while this is so
    bool in_editor();

    glm::ivec2 size();
    bool fullscreen();
    std::string title();
    bool has_keyboard();

    /// each is false where it did nothing: in the editor, with why in the log once, where
    ///  there is no window, and for a size that is none
    bool set_size(const glm::ivec2& size);
    bool set_fullscreen(bool fullscreen);
    bool set_title(const std::string_view title);

    /// the game ends: a game closes, with 0, and in the editor the play stops and
    ///  nothing closes. done at the start of the next frame, not under the script
    void quit();
    bool quit_asked();

    /// the two events, raised when what they tell of has changed since they were last asked
    void raise_changes(event_system& events);
    void register_events(event_system& events);
    /// each frame, after the input is read: the events, and a game's end that was asked
    void tick(driver& host);

  }  // namespace script_window
}  // namespace other

#endif  // OTHERLIB_SCRIPTING_SCRIPT_WINDOW_HPP
