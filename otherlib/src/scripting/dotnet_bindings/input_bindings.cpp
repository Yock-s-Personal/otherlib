/**
 * \file scripting/dotnet_bindings/input_bindings.cpp
 * what a script is told of the keys and the pointer comes from the engine's own input,
 * which a game has whether or not it has ImGui
 **/
#include "scripting/dotnet_bindings/input_bindings.hpp"

#include "input/input_system.hpp"

#include "object/ui_button_component.hpp"
#include "object/ui_image_component.hpp"
#include "object/ui_text_component.hpp"
#include "scene/scene.hpp"

#include "driver/driver.hpp"
#include "driver/systems/rendering_system.hpp"
#include "scripting/dotnet_bindings/driver_bindings.hpp"
#include "scripting/dotnet_bindings/scene_bindings.hpp"
#include "scripting/game_input.hpp"
#include "scripting/main_thread_only.hpp"
#include "scripting/script_assets.hpp"
#include "ui/inspector_widgets.hpp"

namespace other {
  namespace bindings {

    namespace {

      /// past the end for a number that is no key: the engine refuses that
      key_code key_of(int32_t key) {
        return key > 0 && key < static_cast<int32_t>(key_code::NUM_KEY_CODES) ? static_cast<key_code>(key) : key_code::NUM_KEY_CODES;
      }

      template <typename E>
      E enum_of(int32_t number) {
        return number >= 0 && number < 255 ? static_cast<E>(number) : static_cast<E>(255);
      }

      const driver* host() {
        return detail::get_dotnet_native_driver_unchecked();
      }

      std::string_view text_of(const char* text) {
        return text != nullptr ? std::string_view{ text } : std::string_view{};
      }

      /// the path of the asset a field names, and "" for none
      const char* asset_path_of(natural_t asset_id) {
        std::string path;
        if (asset_id != 0) {
          if (driver* d = detail::get_dotnet_native_driver_unchecked(); d != nullptr) {
            if (const asset* named = d->get_asset(asset_id); named != nullptr) {
              path = named->load_path.generic_string();
            }
          }
        }
        return returned_string(path);
      }

      /// the asset a path names, asked to load: 0 for "" and for a file that is not there
      opt<natural_t> asset_of_path(const char* path, const std::string_view what, const asset::type kind, natural_t object_id) {
        const std::string named = path != nullptr ? path : "";
        if (named.empty()) {
          return natural_t{ 0 };
        }
        const natural_t asset_id = script_assets::of_path(named, kind);
        if (asset_id == 0) {
          CORE_LOG_ERROR("The {} '{}' could not begin loading for object ID {}.", what, named, object_id);
          return std::nullopt;
        }
        return asset_id;
      }

      template <typename T>
      T* component_of(natural_t object_id, const std::string_view what) {
        ASSERT_MAIN_THREAD();
        scene* active = detail::get_active_scene();
        if (active == nullptr || !active->has_object(object_id) || !active->has_component<T>(object_id)) {
          CORE_LOG_ERROR("Object with ID {} has no {} component.", object_id, what);
          return nullptr;
        }
        return active->get_component<T>(object_id);
      }

    }  // namespace

    nbool32 native_input_is_key_down(int32_t key) {
      return game_input::key_down(host(), key_of(key));
    }

    nbool32 native_input_is_key_pressed(int32_t key) {
      return game_input::key_pressed(host(), key_of(key));
    }

    nbool32 native_input_is_key_released(int32_t key) {
      return game_input::key_released(host(), key_of(key));
    }

    int32_t native_input_get_modifiers() {
      int32_t held = 0;
      for (const modifier_flags flag : { modifier_flags::SHIFT, modifier_flags::CTRL, modifier_flags::ALT, modifier_flags::SUPER }) {
        held |= game_input::modifier_down(host(), flag) ? static_cast<int32_t>(flag) : 0;
      }
      return held;
    }

    const char* native_input_get_text() {
      return returned_string(game_input::text(host()));
    }

    nbool32 native_input_is_mouse_button_down(int32_t button) {
      return game_input::mouse_down(host(), enum_of<mouse_button>(button));
    }

    nbool32 native_input_is_mouse_button_clicked(int32_t button) {
      return game_input::mouse_pressed(host(), enum_of<mouse_button>(button));
    }

    nbool32 native_input_is_mouse_button_released(int32_t button) {
      return game_input::mouse_released(host(), enum_of<mouse_button>(button));
    }

    void native_input_get_mouse_position(float* out_x, float* out_y) {
      const glm::vec2 at = game_input::mouse_position(host());
      *out_x = at.x;
      *out_y = at.y;
    }

    void native_input_get_mouse_delta(float* out_x, float* out_y) {
      const glm::vec2 moved = game_input::mouse_delta(host());
      *out_x = moved.x;
      *out_y = moved.y;
    }

    float native_input_get_mouse_wheel() {
      return game_input::mouse_scroll(host()).y;
    }

    void native_input_get_mouse_scroll(float* out_x, float* out_y) {
      const glm::vec2 turned = game_input::mouse_scroll(host());
      *out_x = turned.x;
      *out_y = turned.y;
    }

    int32_t native_input_gamepad_count() {
      return game_input::gamepad_count();
    }

    nbool32 native_input_gamepad_connected(int32_t pad) {
      return game_input::gamepad_connected(pad);
    }

    const char* native_input_gamepad_name(int32_t pad) {
      return returned_string(game_input::gamepad_name(pad));
    }

    nbool32 native_input_gamepad_button(int32_t button, int32_t pad, int32_t what) {
      const gamepad_button which = enum_of<gamepad_button>(button);
      switch (what) {
        case 0: return game_input::gamepad_down(host(), which, pad);
        case 1: return game_input::gamepad_pressed(host(), which, pad);
        case 2: return game_input::gamepad_released(host(), which, pad);
        default: return false;
      }
    }

    float native_input_gamepad_axis(int32_t axis, int32_t pad) {
      return game_input::gamepad_axis_value(host(), enum_of<gamepad_axis>(axis), pad);
    }

    void native_input_gamepad_stick(int32_t stick, int32_t pad, float* out_x, float* out_y) {
      const glm::vec2 at = game_input::gamepad_stick(host(), stick != 0, pad);
      *out_x = at.x;
      *out_y = at.y;
    }

    float native_input_get_dead_zone(int32_t axis, int32_t pad) {
      return game_input::dead_zone(enum_of<gamepad_axis>(axis), pad);
    }

    nbool32 native_input_set_dead_zone(int32_t axis, int32_t pad, float zone) {
      return game_input::set_dead_zone(enum_of<gamepad_axis>(axis), pad, zone);
    }

    nbool32 native_input_has_action(const char* name) {
      return game_input::has_action(text_of(name));
    }

    nbool32 native_input_action(const char* name, int32_t what) {
      switch (what) {
        case 0: return game_input::action_down(host(), text_of(name));
        case 1: return game_input::action_pressed(host(), text_of(name));
        case 2: return game_input::action_released(host(), text_of(name));
        default: return false;
      }
    }

    void native_input_action_value(const char* name, float* out_x, float* out_y) {
      const glm::vec2 value = game_input::action_value_2d(host(), text_of(name));
      *out_x = value.x;
      *out_y = value.y;
    }

    nbool32 native_input_define_action(const char* name, int32_t kind, const char* context) {
      return game_input::define_action(text_of(name), enum_of<action_value_type>(kind), text_of(context));
    }

    nbool32 native_input_bind(const char* action, int32_t from, int32_t code, int32_t pad, float scale, int32_t part) {
      const uint8_t component = part >= 0 && part < 255 ? static_cast<uint8_t>(part) : uint8_t{ 255 };
      switch (from) {
        case 0: return game_input::bind_key(text_of(action), key_of(code), scale, component);
        case 1: return game_input::bind_mouse_button(text_of(action), enum_of<mouse_button>(code));
        case 2: return game_input::bind_mouse_axis(text_of(action), enum_of<mouse_axis>(code), scale, component);
        case 3: return game_input::bind_gamepad_button(text_of(action), enum_of<gamepad_button>(code), pad);
        case 4: return game_input::bind_gamepad_axis(text_of(action), enum_of<gamepad_axis>(code), pad, scale, component);
        default: return false;
      }
    }

    nbool32 native_input_change_context(int32_t what, const char* name) {
      switch (what) {
        case 0: return game_input::push_context(text_of(name));
        case 1: return game_input::pop_context();
        case 2: return game_input::switch_context(text_of(name));
        default: return false;
      }
    }

    const char* native_input_get_context() {
      return returned_string(game_input::context());
    }

    nbool32 native_input_get_pointer(int32_t which) {
      return which == 0 ? game_input::pointer_locked() : game_input::pointer_hidden();
    }

    nbool32 native_input_set_pointer(int32_t which, nbool32 on) {
      return which == 0 ? game_input::set_pointer_locked(host(), on) : game_input::set_pointer_hidden(host(), on);
    }

    nbool32 native_ui_pointer_over_ui() {
      scene* active = detail::get_active_scene();
      return active != nullptr && active->canvases().pointing().hovered != 0;
    }

    natural_t native_ui_hovered_button() {
      scene* active = detail::get_active_scene();
      return active != nullptr ? active->canvases().pointing().hovered : 0;
    }

    natural_t native_ui_pressed_button() {
      scene* active = detail::get_active_scene();
      return active != nullptr ? active->canvases().pointing().pressed : 0;
    }

    int32_t native_ui_button_function_count(natural_t object_id) {
      const ui_button_component* button = component_of<ui_button_component>(object_id, "UI Button");
      return button != nullptr ? static_cast<int32_t>(button->on_click.size()) : 0;
    }

    const char* native_ui_button_function_at(natural_t object_id, int32_t index, int32_t* language) {
      const ui_button_component* button = component_of<ui_button_component>(object_id, "UI Button");
      if (button == nullptr || index < 0 || static_cast<size_t>(index) >= button->on_click.size()) {
        return returned_string("");
      }
      const ui_function& function = button->on_click[static_cast<size_t>(index)];
      if (language != nullptr) {
        *language = static_cast<int32_t>(function.written_in);
      }
      return returned_string(function.name);
    }

    void native_ui_button_add_function(natural_t object_id, int32_t language, const char* name) {
      ui_button_component* button = component_of<ui_button_component>(object_id, "UI Button");
      if (button == nullptr || name == nullptr || language < 0 || language >= static_cast<int32_t>(ui_function_language::NUM_UI_FUNCTION_LANGUAGES)) {
        return;
      }
      button->on_click.push_back({ .written_in = static_cast<ui_function_language>(language), .name = name });
    }

    void native_ui_button_remove_function(natural_t object_id, int32_t index) {
      ui_button_component* button = component_of<ui_button_component>(object_id, "UI Button");
      if (button != nullptr && index >= 0 && static_cast<size_t>(index) < button->on_click.size()) {
        button->on_click.erase(button->on_click.begin() + index);
      }
    }

    void native_ui_set_next_component_section_open(nbool32 open) {
      ui::inspector::set_next_component_section_open(open);
    }

    natural_t native_ui_focused_button() {
      scene* active = detail::get_active_scene();
      return active != nullptr ? active->canvases().pointing().focused : 0;
    }

    void native_ui_focus_button(natural_t object_id) {
      if (scene* active = detail::get_active_scene(); active != nullptr) {
        active->canvases().focus(object_id);
      }
    }

    const char* native_ui_image_get_texture(natural_t object_id) {
      const ui_image_component* image = component_of<ui_image_component>(object_id, "UI Image");
      return asset_path_of(image != nullptr ? image->texture_asset_id : 0);
    }

    void native_ui_image_set_texture(natural_t object_id, const char* path) {
      if (ui_image_component* image = component_of<ui_image_component>(object_id, "UI Image"); image != nullptr) {
        if (const opt<natural_t> asset_id = asset_of_path(path, "texture", asset::TEXTURE, object_id); asset_id.has_value()) {
          image->texture_asset_id = *asset_id;
        }
      }
    }

    const char* native_ui_text_get_font(natural_t object_id) {
      const ui_text_component* text = component_of<ui_text_component>(object_id, "UI Text");
      return asset_path_of(text != nullptr ? text->font_asset_id : 0);
    }

    void native_ui_text_set_font(natural_t object_id, const char* path) {
      if (ui_text_component* text = component_of<ui_text_component>(object_id, "UI Text"); text != nullptr) {
        if (const opt<natural_t> asset_id = asset_of_path(path, "font", asset::FONT, object_id); asset_id.has_value()) {
          text->font_asset_id = *asset_id;
        }
      }
    }

  }  // namespace bindings
}  // namespace other
