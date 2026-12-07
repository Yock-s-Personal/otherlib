/**
 * \file scripting/script_window.cpp
 **/
#include "scripting/script_window.hpp"

#include <algorithm>
#include <cmath>

#include <SDL3/SDL.h>

#include "core/logger.hpp"
#include "core/named_values.hpp"
#include "core/profiler.hpp"
#include "event/event_system.hpp"

#include "renderer/renderer.hpp"
#include "renderer/renderer_backend.hpp"
#include "renderer/rendering_api.hpp"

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

      rendering_system* views() {
        driver* host = abi::oe_get_registry().get_driver();
        if (host == nullptr || !host->get_kernel().has_core_system<rendering_system>()) {
          return nullptr;
        }
        return &host->get_kernel().get_core_system<rendering_system>();
      }

      rendering_api* api() {
        if (subsystem<renderer_backend>::inert || !subsystem<renderer_backend>::get()->has_backend()) {
          return nullptr;
        }
        return subsystem<renderer_backend>::get()->api().get();
      }

      /// the machine's displays as SDL names them, in the order a script counts them
      ostd::vector<SDL_DisplayID> displays_now() {
        ostd::vector<SDL_DisplayID> found;
        int32_t count = 0;
        SDL_DisplayID* listed = SDL_GetDisplays(&count);
        if (listed != nullptr) {
          found.assign(listed, listed + count);
          SDL_free(listed);
        }
        return found;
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

    vsync_mode vsync() {
      if (state().in_place != nullptr) {
        return static_cast<vsync_mode>(state().in_place->vsync);
      }
      const rendering_api* drawn_by = api();
      return drawn_by != nullptr ? drawn_by->vsync() : vsync_mode::OFF;
    }

    natural_t frame_limit() {
      if (state().in_place != nullptr) {
        return state().in_place->frame_limit;
      }
      const driver* host = abi::oe_get_registry().get_driver();
      return host != nullptr ? host->frame_rate_limit() : 0;
    }

    float render_scale() {
      if (state().in_place != nullptr) {
        return state().in_place->editor ? 1.f : state().in_place->render_scale;
      }
      const rendering_system* shown = views();
      return shown != nullptr ? shown->render_scale() : 1.f;
    }

    natural_t display_count() {
      if (state().in_place != nullptr) {
        return state().in_place->displays;
      }
      return displays_now().size();
    }

    natural_t display() {
      if (state().in_place != nullptr) {
        return state().in_place->display;
      }
      SDL_Window* held = window();
      if (held == nullptr) {
        return 0;
      }
      const ostd::vector<SDL_DisplayID> displays = displays_now();
      const auto on = std::ranges::find(displays, SDL_GetDisplayForWindow(held));
      return on != displays.end() ? static_cast<natural_t>(on - displays.begin()) : 0;
    }

    std::string display_name(const natural_t index) {
      if (state().in_place != nullptr) {
        return index < state().in_place->displays ? std::format("Display {}", index) : std::string{};
      }
      const ostd::vector<SDL_DisplayID> displays = displays_now();
      const char* name = index < displays.size() ? SDL_GetDisplayName(displays[index]) : nullptr;
      return name != nullptr ? std::string{ name } : std::string{};
    }

    ostd::vector<display_mode> display_modes(const natural_t index) {
      if (state().in_place != nullptr) {
        return index < state().in_place->displays ? state().in_place->modes : ostd::vector<display_mode>{};
      }
      ostd::vector<display_mode> modes;
      const ostd::vector<SDL_DisplayID> displays = displays_now();
      if (index >= displays.size()) {
        return modes;
      }
      int32_t count = 0;
      SDL_DisplayMode** listed = SDL_GetFullscreenDisplayModes(displays[index], &count);
      if (listed == nullptr) {
        return modes;
      }
      for (int32_t i = 0; i < count; ++i) {
        /// one for each pixel format and density is listed: a script is told a size and a rate once
        const display_mode mode{ .size = { listed[i]->w, listed[i]->h }, .refresh_rate = listed[i]->refresh_rate };
        if (std::ranges::find(modes, mode) == modes.end()) {
          modes.push_back(mode);
        }
      }
      SDL_free(listed);
      return modes;
    }

    bool set_vsync(const vsync_mode mode) {
      if (refused_in_editor("vsync")) {
        return false;
      }
      if (state().in_place != nullptr) {
        state().in_place->vsync = static_cast<uint8_t>(mode);
        return true;
      }
      rendering_api* drawn_by = api();
      return drawn_by != nullptr && drawn_by->set_vsync(mode) == mode;
    }

    bool set_frame_limit(const natural_t frames_a_second) {
      if (refused_in_editor("frame limit")) {
        return false;
      }
      if (state().in_place != nullptr) {
        state().in_place->frame_limit = frames_a_second;
        return true;
      }
      driver* host = abi::oe_get_registry().get_driver();
      if (host == nullptr) {
        return false;
      }
      host->set_frame_rate_limit(frames_a_second);
      return true;
    }

    bool set_render_scale(const float scale) {
      if (!std::isfinite(scale) || refused_in_editor("render scale")) {
        return false;
      }
      if (state().in_place != nullptr) {
        state().in_place->render_scale = std::clamp(scale, renderer::kLeastRenderScale, 1.f);
        return true;
      }
      rendering_system* shown = views();
      if (shown == nullptr) {
        return false;
      }
      shown->set_render_scale(scale);
      return true;
    }

    bool set_display(const natural_t index) {
      if (refused_in_editor("display")) {
        return false;
      }
      if (state().in_place != nullptr) {
        if (index >= state().in_place->displays) {
          return false;
        }
        state().in_place->display = index;
        return true;
      }
      SDL_Window* held = window();
      const ostd::vector<SDL_DisplayID> displays = displays_now();
      if (held == nullptr || index >= displays.size()) {
        return false;
      }
      const int32_t middle = static_cast<int32_t>(SDL_WINDOWPOS_CENTERED_DISPLAY(displays[index]));
      if (!SDL_SetWindowPosition(held, middle, middle)) {
        CORE_LOG_WARN("The window could not be put on display {}: {}", index, SDL_GetError());
        return false;
      }
      return true;
    }

    bool set_fullscreen_mode(const display_mode& mode) {
      if (mode.size.x < 0 || mode.size.y < 0 || refused_in_editor("full screen mode")) {
        return false;
      }
      const bool desktop = mode.size.x == 0 || mode.size.y == 0;
      if (state().in_place != nullptr) {
        stand_in& stood = *state().in_place;
        if (!desktop && std::ranges::find(stood.modes, mode) == stood.modes.end()) {
          return false;
        }
        stood.fullscreen_mode = desktop ? display_mode{} : mode;
        stood.fullscreen = true;
        return true;
      }
      SDL_Window* held = window();
      if (held == nullptr) {
        return false;
      }
      SDL_DisplayMode nearest = {};
      if (!desktop && !SDL_GetClosestFullscreenDisplayMode(SDL_GetDisplayForWindow(held), mode.size.x, mode.size.y, mode.refresh_rate, false, &nearest)) {
        CORE_LOG_WARN("The window's display has no mode like {}x{} at {} Hz: {}", mode.size.x, mode.size.y, mode.refresh_rate, SDL_GetError());
        return false;
      }
      if (!SDL_SetWindowFullscreenMode(held, desktop ? nullptr : &nearest) || !SDL_SetWindowFullscreen(held, true)) {
        CORE_LOG_WARN("The window could not be made full screen at {}x{}: {}", mode.size.x, mode.size.y, SDL_GetError());
        return false;
      }
      return true;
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
