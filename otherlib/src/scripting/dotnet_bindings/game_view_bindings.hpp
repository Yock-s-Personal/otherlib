/**
 * \file scripting/dotnet_bindings/game_view_bindings.hpp
 * what C# asks of the camera the scene is seen through, of the picture and the window a
 * game has, and of the game's end (Other.Camera, Other.Window, Application.Quit)
 **/
#ifndef OTHERLIB_SCRIPTING_DOTNET_BINDINGS_GAME_VIEW_BINDINGS_HPP
#define OTHERLIB_SCRIPTING_DOTNET_BINDINGS_GAME_VIEW_BINDINGS_HPP

#include "core/defines.hpp"

#include "dotnet/types.hpp"

namespace other {
  namespace bindings {

    natural_t native_camera_main();
    nbool32 native_camera_set_main(natural_t object_id);
    /// width and height
    void native_camera_view_size(float* out_size);
    /// camera 0 is the main one. out_line is the origin and the direction, 6 numbers.
    ///  false, with nothing written, where there is no such camera or no picture
    nbool32 native_camera_screen_ray(natural_t camera, float x, float y, float* out_line);
    /// point and out_point are 3 numbers each
    nbool32 native_camera_world_to_screen(natural_t camera, const float* point, float* out_point);
    /// the scene is drawn from the object's camera into a texture a script made; asset 0
    ///  stops it. false for an object with no camera, and for an asset that is no such texture
    nbool32 native_camera_set_target(natural_t object_id, natural_t texture_asset);
    /// the texture's path; empty for none
    const char* native_camera_target(natural_t object_id);

    int32_t native_renderer_pipeline_count();
    const char* native_renderer_pipeline_name(int32_t index);
    int32_t native_renderer_pass_count(const char* pipeline);
    const char* native_renderer_pass_name(const char* pipeline, int32_t index);
    /// 1 to 4 numbers. false for a pipeline or a pass there is not, and for a value of
    ///  another kind than the pipeline's file sets under the name
    nbool32 native_renderer_set_value(const char* pipeline, const char* pass, const char* name, int32_t count, const float* numbers);
    nbool32 native_renderer_set_whole(const char* pipeline, const char* pass, const char* name, int32_t number);
    /// how many numbers were written, of at most 4: what a script set, else what the
    ///  pipeline's file sets. 0 where the pass is given nothing under the name
    int32_t native_renderer_get_value(const char* pipeline, const char* pass, const char* name, float* out_numbers);
    nbool32 native_renderer_clear_value(const char* pipeline, const char* pass, const char* name);
    void native_renderer_clear_values();

    void native_window_size(int32_t* out_size);
    nbool32 native_window_set_size(int32_t width, int32_t height);
    nbool32 native_window_fullscreen();
    nbool32 native_window_set_fullscreen(nbool32 fullscreen);
    const char* native_window_title();
    nbool32 native_window_set_title(const char* title);
    nbool32 native_window_has_keyboard();
    nbool32 native_window_in_editor();
    /// a vsync_mode's number
    int32_t native_window_vsync();
    nbool32 native_window_set_vsync(int32_t mode);
    int32_t native_window_frame_limit();
    nbool32 native_window_set_frame_limit(int32_t frames_a_second);
    float native_window_render_scale();
    nbool32 native_window_set_render_scale(float scale);
    int32_t native_window_display_count();
    int32_t native_window_display();
    nbool32 native_window_set_display(int32_t display);
    const char* native_window_display_name(int32_t display);
    int32_t native_window_display_mode_count(int32_t display);
    /// out_size is a width and a height. 0 where the display has no such mode
    nbool32 native_window_display_mode(int32_t display, int32_t index, int32_t* out_size, float* out_refresh_rate);
    nbool32 native_window_set_fullscreen_mode(int32_t width, int32_t height, float refresh_rate);

    void native_application_quit();

  }  // namespace bindings
}  // namespace other

#endif  // OTHERLIB_SCRIPTING_DOTNET_BINDINGS_GAME_VIEW_BINDINGS_HPP
