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
    /// the button with the focus, and giving it to one: 0 takes it from every button
    natural_t native_ui_focused_button();
    void native_ui_focus_button(natural_t object_id);

    /// the texture of a picture and the font of a text, by the file's path: "" for none
    const char* native_ui_image_get_texture(natural_t object_id);
    void native_ui_image_set_texture(natural_t object_id, const char* path);
    /// the functions a button's click runs: how many, one by its place, one more at
    ///  the end, and one taken out. a language is 0 C#, 1 Lua, 2 the command language
    int32_t native_ui_button_function_count(natural_t object_id);
    const char* native_ui_button_function_at(natural_t object_id, int32_t index, int32_t* language);
    void native_ui_button_add_function(natural_t object_id, int32_t language, const char* name);
    void native_ui_button_remove_function(natural_t object_id, int32_t index);
    /// the next component section of the inspector is drawn open, or shut
    void native_ui_set_next_component_section_open(nbool32 open);

    const char* native_ui_text_get_font(natural_t object_id);
    void native_ui_text_set_font(natural_t object_id, const char* path);

  }  // namespace bindings
}  // namespace other

#endif  // OTHERLIB_SCRIPTING_DOTNET_BINDINGS_INPUT_BINDINGS_HPP