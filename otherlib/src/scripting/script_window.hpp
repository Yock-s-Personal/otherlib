/**
 * \file scripting/script_window.hpp
 *
 * the window a game has, as its script asks it: its size, full screen, its title, whether
 * it has the keyboard, how its frames are paced and how large the scene is drawn, the
 * displays it can be on, and the game's end. in the editor a game has the Game View and
 * not the window: what it reads is the view's or the editor's, and what it sets does
 * nothing and says so
 **/
#ifndef OTHERLIB_SCRIPTING_SCRIPT_WINDOW_HPP
#define OTHERLIB_SCRIPTING_SCRIPT_WINDOW_HPP

#include <string>
#include <string_view>

#include <glm/glm.hpp>

#include "core/defines.hpp"
#include "data-structures/std_container.hpp"

namespace other {

  class driver;
  class event_system;
  enum class vsync_mode : uint8_t;

  namespace script_window {

    /// the window's picture changed size: 'width' and 'height', whole numbers
    constexpr inline std::string_view kResizedEvent = "window.resized";
    /// the game was given the keyboard or lost it: 'focused', a yes or no
    constexpr inline std::string_view kFocusChangedEvent = "window.focus-changed";

    /// what a display can be set to for a window that is the whole of it. no size is the
    ///  desktop's own
    struct display_mode {
      glm::ivec2 size = { 0, 0 };
      float refresh_rate = 0.f;

      bool operator==(const display_mode&) const = default;
    };

    /// a window that is no window, for where there is none: the test suite. what is read
    ///  is read from it and what is set is set in it
    struct stand_in {
      glm::ivec2 size = { 1280, 720 };
      bool fullscreen = false;
      std::string title = "Game";
      bool keyboard = true;
      /// the game is in a view among the editor's, and not in the window
      bool editor = false;
      /// a vsync_mode, kept as its number so this header needs nothing of the renderer's
      uint8_t vsync = 0;
      float render_scale = 1.f;
      natural_t frame_limit = 120;
      /// how many displays there are, which it is on, and the modes each of them has
      natural_t displays = 1;
      natural_t display = 0;
      ostd::vector<display_mode> modes;
      display_mode fullscreen_mode;
    };
    /// null gives the engine's window back
    void set_stand_in(stand_in* window);

    /// a game's script sets nothing of the window while this is so
    bool in_editor();

    glm::ivec2 size();
    bool fullscreen();
    std::string title();
    bool has_keyboard();

    /// how a frame waits for the display, and how many frames a second the loop is held
    ///  to: 0 is no limit
    vsync_mode vsync();
    natural_t frame_limit();
    /// the scene's share of the window's size, 0.25 to 1. in the editor, 1
    float render_scale();
    /// the displays of the machine, counted from 0, and which the window is on
    natural_t display_count();
    natural_t display();
    std::string display_name(natural_t index);
    ostd::vector<display_mode> display_modes(natural_t index);

    /// each is false where it did nothing: in the editor, with why in the log once, where
    ///  there is no window, and for a size that is none
    bool set_size(const glm::ivec2& size);
    bool set_fullscreen(bool fullscreen);
    bool set_title(const std::string_view title);
    /// false too where the driver has no adaptive and the frames wait as for ON instead
    bool set_vsync(vsync_mode mode);
    bool set_frame_limit(natural_t frames_a_second);
    /// a scale outside 0.25 to 1 is brought inside it
    bool set_render_scale(float scale);
    /// the window goes to the middle of that display
    bool set_display(natural_t index);
    /// full screen at the mode of the window's display nearest to this one, or at the
    ///  desktop's own for a mode of no size
    bool set_fullscreen_mode(const display_mode& mode);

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
