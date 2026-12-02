/**
 * \file scripting/dotnet_bindings/input_bindings.cpp
 * what a script is told of the keys and the pointer comes from the engine's own input,
 * which a game has whether or not it has ImGui
 **/
#include "scripting/dotnet_bindings/input_bindings.hpp"

#include <SDL3/SDL.h>

#include "input/input_system.hpp"

#include "object/ui_button_component.hpp"
#include "object/ui_image_component.hpp"
#include "object/ui_text_component.hpp"
#include "scene/scene.hpp"

#include "driver/driver.hpp"
#include "driver/systems/rendering_system.hpp"
#include "scripting/dotnet_bindings/driver_bindings.hpp"
#include "scripting/dotnet_bindings/scene_bindings.hpp"
#include "scripting/main_thread_only.hpp"
#include "ui/inspector_widgets.hpp"

namespace other {
  namespace bindings {

    namespace {

      /// a script names a key by where it is on the keyboard, and the engine keeps keys
      ///  by what the layout in use makes of them
      key_code key_of(int32_t sdl_scancode) {
        if (sdl_scancode <= 0 || sdl_scancode >= SDL_SCANCODE_COUNT) {
          return key_code::UNKNOWN;
        }
        return subsystem<input_system>::get()->key_from_sdl(SDL_GetKeyFromScancode(static_cast<SDL_Scancode>(sdl_scancode), SDL_KMOD_NONE, false));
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
      opt<natural_t> asset_of_path(const char* path, const std::string_view what, natural_t object_id) {
        const std::string named = path != nullptr ? path : "";
        if (named.empty()) {
          return natural_t{ 0 };
        }
        driver* d = detail::get_dotnet_native_driver_unchecked();
        const natural_t asset_id = d != nullptr ? d->begin_asset_load(filepath{ named }) : 0;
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

      opt<mouse_button> button_of(int32_t button) {
        if (button < 0 || button >= static_cast<int32_t>(mouse_button::NUM_MOUSE_BUTTONS)) {
          return std::nullopt;
        }
        return static_cast<mouse_button>(button);
      }

    }  // namespace

    nbool32 native_input_is_key_down(int32_t sdl_scancode) {
      const bool* keyboard_state = SDL_GetKeyboardState(nullptr);
      if (keyboard_state == nullptr || sdl_scancode < 0 || sdl_scancode >= SDL_SCANCODE_COUNT) {
        return false;
      }
      return keyboard_state[sdl_scancode];
    }

    nbool32 native_input_is_key_pressed(int32_t sdl_scancode) {
      const key_code key = key_of(sdl_scancode);
      return key != key_code::UNKNOWN && subsystem<input_system>::get()->is_key_pressed(key);
    }

    nbool32 native_input_is_mouse_button_down(int32_t button) {
      const opt<mouse_button> which = button_of(button);
      return which.has_value() && subsystem<input_system>::get()->is_mouse_down(*which);
    }

    nbool32 native_input_is_mouse_button_clicked(int32_t button) {
      const opt<mouse_button> which = button_of(button);
      return which.has_value() && subsystem<input_system>::get()->is_mouse_pressed(*which);
    }

    void native_input_get_mouse_position(float* out_x, float* out_y) {
      /// in the game's own picture: the window's in a game, the Game View's in the editor
      glm::vec2 at = subsystem<input_system>::get()->get_mouse_position();
      if (driver* d = detail::get_dotnet_native_driver_unchecked(); d != nullptr && d->get_kernel().has_core_system<rendering_system>()) {
        at = d->get_kernel().get_core_system<rendering_system>().game_pointer_position();
      }
      *out_x = at.x;
      *out_y = at.y;
    }

    void native_input_get_mouse_delta(float* out_x, float* out_y) {
      const glm::vec2 moved = subsystem<input_system>::get()->get_mouse_delta();
      *out_x = moved.x;
      *out_y = moved.y;
    }

    float native_input_get_mouse_wheel() {
      return subsystem<input_system>::get()->get_mouse_scroll().y;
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
        if (const opt<natural_t> asset_id = asset_of_path(path, "texture", object_id); asset_id.has_value()) {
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
        if (const opt<natural_t> asset_id = asset_of_path(path, "font", object_id); asset_id.has_value()) {
          text->font_asset_id = *asset_id;
        }
      }
    }

  }  // namespace bindings
}  // namespace other
