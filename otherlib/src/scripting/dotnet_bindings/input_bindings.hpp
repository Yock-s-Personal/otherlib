/**
 * \file scripting/dotnet_bindings/input_bindings.hpp
 **/
#ifndef OTHERLIB_SCRIPTING_DOTNET_BINDINGS_INPUT_BINDINGS_HPP
#define OTHERLIB_SCRIPTING_DOTNET_BINDINGS_INPUT_BINDINGS_HPP

#include <cstdint>

#include "dotnet/types.hpp"

namespace other {
  namespace bindings {

    /// what a game is given of the keys, the pointer, the pads and the actions
    ///  (scripting/game_input.hpp). a key, a button and an axis are the engine's own
    ///  numbers, which C#'s enums have
    nbool32 native_input_is_key_down(int32_t key);
    nbool32 native_input_is_key_pressed(int32_t key);
    nbool32 native_input_is_key_released(int32_t key);
    /// the modifiers held, as modifier_flags' bits
    int32_t native_input_get_modifiers();
    const char* native_input_get_text();
    nbool32 native_input_is_mouse_button_down(int32_t button);
    nbool32 native_input_is_mouse_button_clicked(int32_t button);
    nbool32 native_input_is_mouse_button_released(int32_t button);
    void native_input_get_mouse_position(float* out_x, float* out_y);
    void native_input_get_mouse_delta(float* out_x, float* out_y);
    float native_input_get_mouse_wheel();
    void native_input_get_mouse_scroll(float* out_x, float* out_y);

    int32_t native_input_gamepad_count();
    nbool32 native_input_gamepad_connected(int32_t pad);
    const char* native_input_gamepad_name(int32_t pad);
    /// what: 0 down, 1 pressed this frame, 2 released this frame
    nbool32 native_input_gamepad_button(int32_t button, int32_t pad, int32_t what);
    float native_input_gamepad_axis(int32_t axis, int32_t pad);
    void native_input_gamepad_stick(int32_t stick, int32_t pad, float* out_x, float* out_y);
    float native_input_get_dead_zone(int32_t axis, int32_t pad);
    nbool32 native_input_set_dead_zone(int32_t axis, int32_t pad, float zone);

    nbool32 native_input_has_action(const char* name);
    /// what: 0 down, 1 pressed this frame, 2 released this frame
    nbool32 native_input_action(const char* name, int32_t what);
    void native_input_action_value(const char* name, float* out_x, float* out_y);
    nbool32 native_input_define_action(const char* name, int32_t kind, const char* context);
    /// from: 0 a key, 1 a mouse button, 2 a mouse axis, 3 a pad's button, 4 a pad's axis
    nbool32 native_input_bind(const char* action, int32_t from, int32_t code, int32_t pad, float scale, int32_t part);
    /// what: 0 push, 1 pop, 2 switch to
    nbool32 native_input_change_context(int32_t what, const char* name);
    const char* native_input_get_context();
    /// which: 0 locked, 1 hidden
    nbool32 native_input_get_pointer(int32_t which);
    nbool32 native_input_set_pointer(int32_t which, nbool32 on);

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