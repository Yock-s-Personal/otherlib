/**
 * \file scripting/dotnet_bindings/input_bindings.hpp
 **/
#ifndef OTHERLIB_SCRIPTING_DOTNET_BINDINGS_INPUT_BINDINGS_HPP
#define OTHERLIB_SCRIPTING_DOTNET_BINDINGS_INPUT_BINDINGS_HPP

#include <cstdint>

#include "dotnet/types.hpp"

namespace other {
  namespace bindings {

    nbool32 native_input_is_key_down(int32_t sdl_scancode);
    nbool32 native_input_is_key_pressed(int32_t sdl_scancode);
    nbool32 native_input_is_mouse_button_down(int32_t button);
    nbool32 native_input_is_mouse_button_clicked(int32_t button);
    void native_input_get_mouse_position(float* out_x, float* out_y);
    void native_input_get_mouse_delta(float* out_x, float* out_y);
    float native_input_get_mouse_wheel();

    /// whether the pointer is over a button of the game's UI, and which it is over and
    ///  which it holds, by their objects and 0 for none
    nbool32 native_ui_pointer_over_ui();
    natural_t native_ui_hovered_button();
    natural_t native_ui_pressed_button();

    /// the texture of a picture and the font of a text, by the file's path: "" for none
    const char* native_ui_image_get_texture(natural_t object_id);
    void native_ui_image_set_texture(natural_t object_id, const char* path);
    const char* native_ui_text_get_font(natural_t object_id);
    void native_ui_text_set_font(natural_t object_id, const char* path);

  }  // namespace bindings
}  // namespace other

#endif  // OTHERLIB_SCRIPTING_DOTNET_BINDINGS_INPUT_BINDINGS_HPP