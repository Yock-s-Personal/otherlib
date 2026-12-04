/**
 * \file scripting/game_input.cpp
 **/
#include "scripting/game_input.hpp"

#include <SDL3/SDL.h>

#include "core/logger.hpp"
#include "core/profiler.hpp"
#include "input/input_map_declarations.hpp"
#include "input/input_system.hpp"

#include "renderer/renderer_backend.hpp"

#include "scene/scene.hpp"

#include "driver/driver.hpp"
#include "driver/systems/project_system.hpp"
#include "driver/systems/rendering_system.hpp"
#include "project/project.hpp"

namespace other {
  namespace game_input {
    namespace {

      struct pointer_hold {
        bool game_locked = false;
        bool game_hidden = false;
        bool editor_held = false;
        /// what the window was last told
        bool window_held = false;
        bool was_playing = false;
        /// the project's maps are made once a play, however many scenes it crosses
        bool maps_made = false;
      };

      pointer_hold& pointer() {
        static pointer_hold kept;
        return kept;
      }

      input_system* input() {
        return subsystem<input_system>::inert ? nullptr : subsystem<input_system>::get();
      }

      const rendering_system* views_of(const driver* host) {
        /// asking a driver for its systems is not const, and nothing here changes one
        driver* asked = const_cast<driver*>(host);
        if (asked == nullptr || !asked->get_kernel().has_core_system<rendering_system>()) {
          return nullptr;
        }
        return &asked->get_kernel().get_core_system<rendering_system>();
      }

      /// the window is told when what is wanted of it changes, and the input system is
      ///  told so that it gives the mouse's move and not the pointer's
      void apply_hold() {
        pointer_hold& hold = pointer();
        const bool wanted = hold.game_locked || hold.editor_held;
        if (wanted == hold.window_held) {
          return;
        }
        hold.window_held = wanted;
        if (input_system* in = input(); in != nullptr) {
          in->set_pointer_relative(wanted);
        }
        if (subsystem<renderer_backend>::inert || !subsystem<renderer_backend>::get()->has_backend()) {
          return;
        }
        if (SDL_Window* window = subsystem<renderer_backend>::get()->get_main_window(); window != nullptr) {
          if (!SDL_SetWindowRelativeMouseMode(window, wanted)) {
            CORE_LOG_WARN("The pointer could not be {}: {}", wanted ? "held" : "let go", SDL_GetError());
          }
        }
      }

      bool playing(const driver* host) {
        if (host == nullptr) {
          return true;
        }
        const scene* active = const_cast<driver*>(host)->get_active_scene();
        return active != nullptr && active->is_playing();
      }

    }  // namespace

    given what_is_given(const driver* host) {
      const rendering_system* views = views_of(host);
      if (views == nullptr) {
        return {};
      }
      return { .keys = views->game_has_keyboard(), .pointer = views->game_has_pointer() || pointer().game_locked };
    }

    bool key_down(const driver* host, const key_code key) {
      const input_system* in = input();
      return in != nullptr && key < key_code::NUM_KEY_CODES && what_is_given(host).keys && in->is_key_down(key);
    }

    bool key_pressed(const driver* host, const key_code key) {
      const input_system* in = input();
      return in != nullptr && key < key_code::NUM_KEY_CODES && what_is_given(host).keys && in->is_key_pressed(key);
    }

    bool key_released(const driver* host, const key_code key) {
      const input_system* in = input();
      return in != nullptr && key < key_code::NUM_KEY_CODES && what_is_given(host).keys && in->is_key_released(key);
    }

    bool modifier_down(const driver* host, const modifier_flags which) {
      const input_system* in = input();
      return in != nullptr && what_is_given(host).keys && has_flag(in->get_active_modifiers(), which);
    }

    std::string_view text(const driver* host) {
      const input_system* in = input();
      return in != nullptr && what_is_given(host).keys ? std::string_view{ in->get_text_input() } : std::string_view{};
    }

    bool mouse_down(const driver* host, const mouse_button button) {
      const input_system* in = input();
      return in != nullptr && button < mouse_button::NUM_MOUSE_BUTTONS && what_is_given(host).pointer && in->is_mouse_down(button);
    }

    bool mouse_pressed(const driver* host, const mouse_button button) {
      const input_system* in = input();
      return in != nullptr && button < mouse_button::NUM_MOUSE_BUTTONS && what_is_given(host).pointer && in->is_mouse_pressed(button);
    }

    bool mouse_released(const driver* host, const mouse_button button) {
      const input_system* in = input();
      return in != nullptr && button < mouse_button::NUM_MOUSE_BUTTONS && what_is_given(host).pointer && in->is_mouse_released(button);
    }

    glm::vec2 mouse_position(const driver* host) {
      const input_system* in = input();
      if (in == nullptr) {
        return { 0.f, 0.f };
      }
      const rendering_system* views = views_of(host);
      return views != nullptr ? views->game_pointer_position() : in->get_mouse_position();
    }

    glm::vec2 mouse_delta(const driver* host) {
      const input_system* in = input();
      return in != nullptr && what_is_given(host).pointer ? in->get_mouse_delta() : glm::vec2{ 0.f, 0.f };
    }

    glm::vec2 mouse_scroll(const driver* host) {
      const input_system* in = input();
      return in != nullptr && what_is_given(host).pointer ? in->get_mouse_scroll() : glm::vec2{ 0.f, 0.f };
    }

    int32_t gamepad_count() {
      const input_system* in = input();
      return in != nullptr ? static_cast<int32_t>(in->gamepad_count()) : 0;
    }

    bool gamepad_connected(const int32_t pad) {
      const input_system* in = input();
      return in != nullptr && in->is_gamepad_connected(pad);
    }

    std::string_view gamepad_name(const int32_t pad) {
      const input_system* in = input();
      return in != nullptr ? in->get_gamepad_name(pad) : std::string_view{};
    }

    bool gamepad_down(const driver* host, const gamepad_button button, const int32_t pad) {
      const input_system* in = input();
      return in != nullptr && button < gamepad_button::NUM_GAMEPAD_BUTTONS && what_is_given(host).keys && in->is_gamepad_button_down(button, pad);
    }

    bool gamepad_pressed(const driver* host, const gamepad_button button, const int32_t pad) {
      const input_system* in = input();
      return in != nullptr && button < gamepad_button::NUM_GAMEPAD_BUTTONS && what_is_given(host).keys && in->is_gamepad_button_pressed(button, pad);
    }

    bool gamepad_released(const driver* host, const gamepad_button button, const int32_t pad) {
      const input_system* in = input();
      return in != nullptr && button < gamepad_button::NUM_GAMEPAD_BUTTONS && what_is_given(host).keys && in->is_gamepad_button_released(button, pad);
    }

    float gamepad_axis_value(const driver* host, const gamepad_axis axis, const int32_t pad) {
      const input_system* in = input();
      return in != nullptr && axis < gamepad_axis::NUM_GAMEPAD_AXES && what_is_given(host).keys ? in->get_gamepad_axis(axis, pad) : 0.f;
    }

    glm::vec2 gamepad_stick(const driver* host, const bool right, const int32_t pad) {
      const input_system* in = input();
      return in != nullptr && what_is_given(host).keys ? in->get_gamepad_stick(right, pad) : glm::vec2{ 0.f, 0.f };
    }

    float dead_zone(const gamepad_axis axis, const int32_t pad) {
      const input_system* in = input();
      return in != nullptr && axis < gamepad_axis::NUM_GAMEPAD_AXES ? in->get_deadzone(axis, pad) : 0.f;
    }

    bool set_dead_zone(const gamepad_axis axis, const int32_t pad, const float zone) {
      input_system* in = input();
      if (in == nullptr || axis >= gamepad_axis::NUM_GAMEPAD_AXES || pad < 0 || pad >= static_cast<int32_t>(kMaxGamepads) || !(zone >= 0.f && zone <= 0.95f)) {
        CORE_LOG_ERROR("A dead zone of {} for pad {} was refused: a pad is 0 to {} and a dead zone 0 to 0.95.", zone, pad, kMaxGamepads - 1);
        return false;
      }
      in->set_deadzone(axis, zone, pad);
      return true;
    }

    bool has_action(const std::string_view name) {
      const input_system* in = input();
      return in != nullptr && in->has_action(name);
    }

    bool action_down(const driver* host, const std::string_view name) {
      const input_system* in = input();
      return in != nullptr && what_is_given(host).keys && in->is_action_pressed(name);
    }

    bool action_pressed(const driver* host, const std::string_view name) {
      const input_system* in = input();
      return in != nullptr && what_is_given(host).keys && in->is_action_just_pressed(name);
    }

    bool action_released(const driver* host, const std::string_view name) {
      const input_system* in = input();
      return in != nullptr && what_is_given(host).keys && in->is_action_just_released(name);
    }

    float action_value(const driver* host, const std::string_view name) {
      const input_system* in = input();
      return in != nullptr && what_is_given(host).keys ? in->get_action_value(name) : 0.f;
    }

    glm::vec2 action_value_2d(const driver* host, const std::string_view name) {
      const input_system* in = input();
      return in != nullptr && what_is_given(host).keys ? in->get_action_value_2d(name) : glm::vec2{ 0.f, 0.f };
    }

    bool define_action(const std::string_view name, const action_value_type kind, const std::string_view context) {
      PROFILE_SECTION("game_input::define_action");
      input_system* in = input();
      if (in == nullptr || kind > action_value_type::AXIS_2D) {
        return false;
      }
      const std::string_view into = context.empty() ? kGameContext : context;
      if (!in->define_script_action(into, name, kind)) {
        return false;
      }
      /// the game's own context is under whatever a script pushes afterwards
      if (into == kGameContext && !in->context_on_stack(kGameContext)) {
        in->push_script_context(kGameContext);
      }
      return true;
    }

    bool bind_key(const std::string_view action, const key_code key, const float scale, const uint8_t component) {
      input_system* in = input();
      if (in == nullptr || key == key_code::UNKNOWN || key >= key_code::NUM_KEY_CODES) {
        CORE_LOG_ERROR("A key that is no key was not bound to the input action '{}'.", action);
        return false;
      }
      return in->bind_script_action(action, key_source(key), scale, component);
    }

    bool bind_mouse_button(const std::string_view action, const mouse_button button) {
      input_system* in = input();
      if (in == nullptr || button >= mouse_button::NUM_MOUSE_BUTTONS) {
        CORE_LOG_ERROR("A mouse button that is none was not bound to the input action '{}'.", action);
        return false;
      }
      return in->bind_script_action(action, mouse_btn_source(button));
    }

    bool bind_mouse_axis(const std::string_view action, const mouse_axis axis, const float scale, const uint8_t component) {
      input_system* in = input();
      if (in == nullptr || axis >= mouse_axis::NUM_MOUSE_AXES) {
        CORE_LOG_ERROR("A mouse axis that is none was not bound to the input action '{}'.", action);
        return false;
      }
      return in->bind_script_action(action, mouse_axis_source(axis), scale, component);
    }

    bool bind_gamepad_button(const std::string_view action, const gamepad_button button, const int32_t pad) {
      input_system* in = input();
      if (in == nullptr || button >= gamepad_button::NUM_GAMEPAD_BUTTONS || pad >= static_cast<int32_t>(kMaxGamepads)) {
        CORE_LOG_ERROR("A pad's button that is none, or pad {} of {}, was not bound to the input action '{}'.", pad, kMaxGamepads, action);
        return false;
      }
      return in->bind_script_action(action, gamepad_btn_source(button, static_cast<int8_t>(pad < 0 ? -1 : pad)));
    }

    bool bind_gamepad_axis(const std::string_view action, const gamepad_axis axis, const int32_t pad, const float scale, const uint8_t component) {
      input_system* in = input();
      if (in == nullptr || axis >= gamepad_axis::NUM_GAMEPAD_AXES || pad >= static_cast<int32_t>(kMaxGamepads)) {
        CORE_LOG_ERROR("A pad's axis that is none, or pad {} of {}, was not bound to the input action '{}'.", pad, kMaxGamepads, action);
        return false;
      }
      return in->bind_script_action(action, gamepad_axis_source(axis, 0.5f, static_cast<int8_t>(pad < 0 ? -1 : pad)), scale, component);
    }

    bool push_context(const std::string_view name) {
      input_system* in = input();
      return in != nullptr && in->push_script_context(name);
    }

    bool pop_context() {
      input_system* in = input();
      return in != nullptr && in->pop_script_context();
    }

    bool switch_context(const std::string_view name) {
      input_system* in = input();
      return in != nullptr && in->switch_script_context(name);
    }

    std::string_view context() {
      const input_system* in = input();
      return in != nullptr ? in->script_context() : std::string_view{};
    }

    bool pointer_locked() {
      return pointer().game_locked;
    }

    bool set_pointer_locked(const driver* host, const bool locked) {
      if (locked && !playing(host)) {
        CORE_LOG_ERROR("The pointer was not locked: it is a playing game that locks it.");
        return false;
      }
      pointer().game_locked = locked;
      apply_hold();
      return true;
    }

    bool pointer_hidden() {
      return pointer().game_hidden;
    }

    bool set_pointer_hidden(const driver* host, const bool hidden) {
      if (hidden && !playing(host)) {
        CORE_LOG_ERROR("The pointer was not hidden: it is a playing game that hides it.");
        return false;
      }
      pointer().game_hidden = hidden;
      return true;
    }

    void set_editor_pointer_held(const bool held) {
      pointer().editor_held = held;
      apply_hold();
    }

    bool pointer_hidden_now(const driver* host) {
      const pointer_hold& hold = pointer();
      if (!hold.game_hidden && !hold.game_locked) {
        return false;
      }
      const rendering_system* views = views_of(host);
      return hold.game_locked || views == nullptr || views->game_has_pointer();
    }

    void tick(driver& host) {
      PROFILE_SECTION_VERBOSE("game_input::tick");
      pointer_hold& hold = pointer();
      const scene* active = host.get_active_scene();
      const bool now_playing = active != nullptr && active->is_playing();
      if (hold.was_playing && !now_playing && (active == nullptr || !active->is_paused())) {
        end_play();
      }
      hold.was_playing = now_playing;

      /// where the game is one view among the editor's, Escape gives the pointer back
      const rendering_system* views = views_of(&host);
      const input_system* in = input();
      if (hold.game_locked && views != nullptr && views->has_views() && in != nullptr && in->is_key_pressed(key_code::ESCAPE)) {
        CORE_LOG_INFO("Escape: the pointer the game had locked is the editor's again.");
        hold.game_locked = false;
        apply_hold();
      }
    }

    void begin_play(driver& host) {
      PROFILE_SECTION("game_input::begin_play");
      input_system* in = input();
      driver_kernel& held = host.get_kernel();
      if (in == nullptr || pointer().maps_made || !held.has_core_system<project_system>() || !held.get_core_system<project_system>().has_project()) {
        return;
      }
      pointer().maps_made = true;
      make_input_maps(held.get_core_system<project_system>().get_project().input_map_files());
    }

    void make_input_maps(const ostd::vector<filepath>& files) {
      PROFILE_SECTION("game_input::make_input_maps");
      input_system* in = input();
      if (in == nullptr) {
        return;
      }
      struct from_file {
        filepath file;
        declared_input_map declared;
      };
      ostd::vector<from_file> maps;
      for (const filepath& file : files) {
        for (declared_input_map& declared : read_input_map_declarations(file)) {
          maps.push_back({ .file = file, .declared = std::move(declared) });
        }
      }

      /// a context is pushed by its name alone, so two of one name in a project are a
      ///  fault of both files and neither is made
      ostd::unordered_map<std::string, filepath> first_in;
      ostd::unordered_set<std::string> twice;
      for (const from_file& map : maps) {
        for (const input_context& context : map.declared.map.contexts) {
          const auto [at, is_new] = first_in.try_emplace(context.name, map.file);
          if (!is_new) {
            CORE_LOG_ERROR("[INPUT] : the input context '{}' is declared in '{}' and in '{}'; a project has one context of a name, and neither is used.", context.name, at->second.generic_string(), map.file.generic_string());
            twice.insert(context.name);
          }
        }
      }

      size_t made = 0;
      std::string on;
      for (from_file& map : maps) {
        /// where two maps say a dead zone, the later file's is the one kept
        for (int32_t pad = 0; pad < static_cast<int32_t>(kMaxGamepads); ++pad) {
          if (map.declared.stick_dead_zone.has_value()) {
            in->set_deadzone(gamepad_axis::LEFT_STICK_X, *map.declared.stick_dead_zone, pad);
          }
          if (map.declared.trigger_dead_zone.has_value()) {
            in->set_deadzone(gamepad_axis::LEFT_TRIGGER, *map.declared.trigger_dead_zone, pad);
          }
        }
        for (input_context& context : map.declared.map.contexts) {
          if (twice.contains(context.name)) {
            continue;
          }
          const std::string name = context.name;
          const bool starts = context.starts_active;
          if (!in->add_script_context(std::move(context))) {
            continue;
          }
          ++made;
          if (starts && in->push_script_context(name)) {
            on += on.empty() ? name : ", " + name;
          }
        }
      }
      if (!maps.empty()) {
        CORE_LOG_INFO("[INPUT] : {} input contexts of {} input maps made for this play; on: {}.", made, maps.size(), on.empty() ? "none" : on);
      }
    }

    void end_play() {
      PROFILE_SECTION("game_input::end_play");
      pointer_hold& hold = pointer();
      hold.maps_made = false;
      hold.game_locked = false;
      hold.game_hidden = false;
      apply_hold();
      if (input_system* in = input(); in != nullptr) {
        in->clear_script_contexts();
        in->clear_pad_deadzones();
      }
    }

  }  // namespace game_input
}  // namespace other
