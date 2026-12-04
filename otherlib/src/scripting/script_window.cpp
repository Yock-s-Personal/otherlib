/**
 * \file scripting/script_window.cpp
 **/
#include "scripting/script_window.hpp"

#include <SDL3/SDL.h>

#include "core/logger.hpp"
#include "core/named_values.hpp"
#include "core/profiler.hpp"
#include "event/event_system.hpp"

#include "renderer/renderer_backend.hpp"

#include "driver/driver.hpp"
#include "driver/systems/rendering_system.hpp"
#include "scripting/other_abi.hpp"

namespace other {
  namespace script_window {
    namespace {

      struct window_state {
        stand_in* in_place = nullptr;
        bool quit_wanted = false;
        /// said once in the log for each play that tries
        bool refusal_said = false;
        /// what the events last told, to tell a change from
        opt<glm::ivec2> told_size = std::nullopt;
        opt<bool> told_keyboard = std::nullopt;
      };

      window_state& state() {
        static window_state kept;
        return kept;
      }

      const rendering_system* views() {
        driver* host = abi::oe_get_registry().get_driver();
        if (host == nullptr || !host->get_kernel().has_core_system<rendering_system>()) {
          return nullptr;
        }
        return &host->get_kernel().get_core_system<rendering_system>();
      }

      SDL_Window* window() {
        if (subsystem<renderer_backend>::inert || !subsystem<renderer_backend>::get()->has_backend()) {
          return nullptr;
        }
        return subsystem<renderer_backend>::get()->get_main_window();
      }

      /// true where the game is in the editor, having said so the first time
      bool refused_in_editor(const std::string_view what) {
        if (!in_editor()) {
          return false;
        }
        if (!state().refusal_said) {
          state().refusal_said = true;
          CORE_LOG_INFO("A script set the window's {}: in the editor the game has the Game View and not the window, so nothing was changed. In a game it is.", what);
        }
        return true;
      }

    }  // namespace

    void set_stand_in(stand_in* window) {
      state() = {};
      state().in_place = window;
    }

    bool in_editor() {
      if (state().in_place != nullptr) {
        return state().in_place->editor;
      }
      const rendering_system* shown = views();
      return shown != nullptr && shown->has_views();
    }

    glm::ivec2 size() {
      if (state().in_place != nullptr) {
        return state().in_place->size;
      }
      const rendering_system* shown = views();
      if (shown == nullptr) {
        return { 0, 0 };
      }
      if (shown->has_views()) {
        return glm::ivec2(shown->game_picture_size().value_or(glm::vec2{ 0.f, 0.f }));
      }
      SDL_Window* held = window();
      glm::ivec2 read = { 0, 0 };
      if (held != nullptr) {
        SDL_GetWindowSize(held, &read.x, &read.y);
      }
      return read;
    }

    bool fullscreen() {
      if (state().in_place != nullptr) {
        return !state().in_place->editor && state().in_place->fullscreen;
      }
      SDL_Window* held = window();
      return held != nullptr && !in_editor() && (SDL_GetWindowFlags(held) & SDL_WINDOW_FULLSCREEN) != 0;
    }

    std::string title() {
      if (state().in_place != nullptr) {
        return state().in_place->title;
      }
      /// in the editor the window's title is the editor's: the game's own is its project's name
      if (in_editor()) {
        const driver* host = abi::oe_get_registry().get_driver();
        return host != nullptr ? host->get_project_name() : std::string{};
      }
      SDL_Window* held = window();
      const char* read = held != nullptr ? SDL_GetWindowTitle(held) : nullptr;
      return read != nullptr ? std::string{ read } : std::string{};
    }

    bool has_keyboard() {
      if (state().in_place != nullptr) {
        return state().in_place->keyboard;
      }
      const rendering_system* shown = views();
      if (shown != nullptr && shown->has_views()) {
        return shown->game_has_keyboard();
      }
      SDL_Window* held = window();
      return held != nullptr && (SDL_GetWindowFlags(held) & SDL_WINDOW_INPUT_FOCUS) != 0;
    }

    bool set_size(const glm::ivec2& size) {
      if (size.x < 1 || size.y < 1 || refused_in_editor("size")) {
        return false;
      }
      if (state().in_place != nullptr) {
        state().in_place->size = size;
        return true;
      }
      SDL_Window* held = window();
      if (held == nullptr || !SDL_SetWindowSize(held, size.x, size.y)) {
        CORE_LOG_WARN("The window's size could not be set: {}", held != nullptr ? SDL_GetError() : "there is no window");
        return false;
      }
      return true;
    }

    bool set_fullscreen(const bool fullscreen) {
      if (refused_in_editor("full screen")) {
        return false;
      }
      if (state().in_place != nullptr) {
        state().in_place->fullscreen = fullscreen;
        return true;
      }
      SDL_Window* held = window();
      if (held == nullptr || !SDL_SetWindowFullscreen(held, fullscreen)) {
        CORE_LOG_WARN("The window could not be made {}: {}", fullscreen ? "full screen" : "a window again", held != nullptr ? SDL_GetError() : "there is no window");
        return false;
      }
      return true;
    }

    bool set_title(const std::string_view title) {
      if (refused_in_editor("title")) {
        return false;
      }
      if (state().in_place != nullptr) {
        state().in_place->title = title;
        return true;
      }
      SDL_Window* held = window();
      const std::string ended{ title };
      if (held == nullptr || !SDL_SetWindowTitle(held, ended.c_str())) {
        CORE_LOG_WARN("The window's title could not be set: {}", held != nullptr ? SDL_GetError() : "there is no window");
        return false;
      }
      return true;
    }

    void quit() {
      state().quit_wanted = true;
    }

    bool quit_asked() {
      return state().quit_wanted;
    }

    void register_events(event_system& events) {
      events.register_event(kResizedEvent);
      events.register_event(kFocusChangedEvent);
    }

    void raise_changes(event_system& events) {
      PROFILE_SECTION_VERBOSE("script_window::raise_changes");
      const glm::ivec2 now = size();
      const bool keyboard = has_keyboard();
      /// the first asking tells nothing: there is no change to tell of yet
      const bool resized = state().told_size.has_value() && *state().told_size != now;
      const bool refocused = state().told_keyboard.has_value() && *state().told_keyboard != keyboard;
      state().told_size = now;
      state().told_keyboard = keyboard;
      if (resized) {
        named_values told;
        told.integer("width", now.x).integer("height", now.y);
        events.trigger_event(kResizedEvent, told);
      }
      if (refocused) {
        named_values told;
        told.boolean("focused", keyboard);
        events.trigger_event(kFocusChangedEvent, told);
      }
    }

    void tick(driver& host) {
      PROFILE_SECTION_VERBOSE("script_window::tick");
      raise_changes(*host.get_event_system());
      /// a play that is over may try again and be told again
      const scene* active = host.get_active_scene();
      if (active == nullptr || !active->is_playing()) {
        state().refusal_said = false;
      }
      if (!state().quit_wanted) {
        return;
      }
      state().quit_wanted = false;
      if (in_editor()) {
        /// the road the editor's own Stop takes
        host.get_event_system()->trigger_event("scene.playback-command", value{ std::string{ "stop" } });
      } else {
        host.request_shutdown();
      }
    }

  }  // namespace script_window
}  // namespace other
