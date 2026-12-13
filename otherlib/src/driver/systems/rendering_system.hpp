/**
 * \file driver/systems/rendering_system.hpp
 **/
#ifndef OTHERLIB_DRIVER_SYSTEMS_RENDERING_SYSTEM_HPP
#define OTHERLIB_DRIVER_SYSTEMS_RENDERING_SYSTEM_HPP

#include <chrono>

#include "core/scope.hpp"

#include "renderer/pass_executor_resolver.hpp"
#include "renderer/renderer.hpp"

#include "driver/driver_kernel.hpp"
#include "driver/systems/core_system.hpp"
#include "ui/driver_ui.hpp"

#include "gui/scene_canvases.hpp"

namespace other {

  class asset_handler;
  class scene;

  struct viewport_definition {
    natural_t id;
    std::string name;
    std::string render_pipeline_name;
    /// what the view's window is titled. with none it is titled by its name
    std::string title;
    camera* cam = nullptr;

    resource_handle texture;
  };

  class OTHER_CLASS rendering_system : public core_system<rendering_system> {
   public:
    rendering_system(driver* driver_instance)
        : core_system<rendering_system>(driver_instance, static_cast<uint32_t>(driver_system_type::RENDERING_DRIVER_SYSTEM)) {}

    std::string name() const override { return "Rendering System"; }

    void initialize(driver_kernel* kernel) override;
    void late_initialize(driver_kernel* kernel) override;
    void on_driver_ready(driver_kernel* kernel) override;
    void tick(driver_kernel* kernel, double dt) override;
    void shutdown(driver_kernel* kernel) override;

    void render(driver_kernel* kernel);

    void open_ui_window(const std::string_view name);
    void close_ui_window(const std::string_view name);
    void close_all_windows();

    std::span<viewport> get_viewports() { return viewports; }
    ImTextureID get_texture_id(const resource_handle& handle) const;

    scope<renderer>& get_renderer();
    scope<driver_ui>& get_driver_ui();
    /// false before the system is initialized and after it is shut down
    inline bool has_driver_ui() const { return driver_ui_ptr != nullptr; }

    natural_t register_viewport(const std::string_view name, const viewport_definition& def);
    void remove_viewport(natural_t vp_id);

    viewport& get_viewport(natural_t vp_id);

    using file_dialog_callback_fn = void (*)(void* userdata, const char* const* filelist, int32_t filter);
    void show_open_file_dialog(file_dialog_callback_fn callback_fn, void* user_data, uint32_t props);
    void show_open_folder_dialog(file_dialog_callback_fn callback_fn, void* user_data, uint32_t props);
    void show_save_file_dialog(file_dialog_callback_fn callback_fn, void* user_data, uint32_t props);

    void handle_viewport_resize_event(const value& data);

   private:
    struct pipeline_asset {
      natural_t asset_id;
      pipeline_definition definition;
    };

    ostd::vector<viewport> viewports;

    /// `[rendering] game-ui`: false and no canvas is walked or drawn
    bool game_ui_enabled = true;
    /// `[rendering] game-ui-report-seconds`: above 0, what the game's UI costs is said in
    ///  the log that often
    double game_ui_report_seconds = 0.0;
    struct game_ui_report {
      std::chrono::steady_clock::time_point since = {};
      uint64_t frames = 0;
      double walk_ms = 0.0;
      double made_ms = 0.0;
      double point_ms = 0.0;
      uint64_t made = 0;
      size_t canvases = 0;
      size_t elements = 0;
      renderer::canvas_pass_totals passes_before = {};
      uint64_t uploads_before = 0;
    };
    game_ui_report ui_report = {};
    void report_game_ui(const gui::canvas_counts& counts);

   public:
    /// the pointer over the picture the game's UI is drawn in: the window's own where
    ///  there are no views, the game's view where there are. nothing when it is not over
    ///  that picture, or the game's UI is turned off
    opt<gui::pointer> game_pointer() const;
    /// `[rendering] game-ui` is not false: the game's UI is walked, drawn and answers
    bool game_ui_on() const { return game_ui_enabled; }
    /// where the pointer is from that picture's top left, in its pixels, over it or not:
    ///  what a script is told the mouse's place is
    glm::vec2 game_pointer_position() const;
    /// the driver shows the game in a view among others, as the editor does, and not in
    ///  the window itself
    bool has_views() const { return !viewports.empty(); }
    /// the scene's share of the window's size, 0.25 to 1 (`[rendering] render-scale`): the
    ///  pipelines are made again at the next frame after a change. what is drawn at is 1
    ///  whatever was asked while there are views, which are made for the window's size
    void set_render_scale(float scale);
    float render_scale() const { return has_views() ? 1.f : wanted_render_scale; }
    /// what a game's scripts are given. the keys: always where the game has the window,
    ///  and among views while the game's own was the last thing clicked and no field is
    ///  typed into. the pointer: while it is over the game's picture
    bool game_has_keyboard() const;
    bool game_has_pointer() const;
    /// the size of the picture the game's UI is laid out for, and the one a script's
    ///  points of the screen are in: the window's with no views, else that of the first
    ///  view shown that draws it. nothing when none does
    opt<glm::vec2> game_picture_size() const;

   private:
    /// `[rendering] game-ui-font`: what a text that names no font is drawn in
    std::string game_ui_font = std::string{ kEngineGameFont };
    natural_t engine_font_asset = 0;
    bool engine_font_missing = false;
    /// the asset of that font, asked to load the first time it is wanted. 0 when the
    ///  file is not there
    natural_t engine_font(asset_handler& assets);

    /// the window's size the pipelines' textures were made at, the size it has been since,
    ///  and for how many frames it has been that
    glm::ivec2 pipelines_window_size = { 0, 0 };
    glm::ivec2 awaited_window_size = { 0, 0 };
    uint32_t window_size_still_frames = 0;
    float wanted_render_scale = 1.f;

    void follow_window_size();
    void remake_pipelines_at(const glm::ivec2& size);

    /// the scene is drawn once more from each camera a script gave a texture, through the
    ///  pipeline `[rendering] main-pipeline` names, before the views: what shows such a
    ///  texture in a view shows this frame's
    void draw_camera_targets(scene& drawn, asset_handler& assets);
    bool target_pipeline_missing = false;
    /// shader files are looked at when the assets are (`[filesystem] watch-assets`)
    bool watch_shaders = false;
    double shader_watch_interval = 0.25;
    double shader_watch_waited = 0.0;
    /// the textures cameras draw into this frame, for what a script asks read back
    ostd::vector<natural_t> camera_targets;
    /// the texture the game's own picture is in once the frame's views are drawn; none
    ///  where no view shows it
    resource_handle game_picture();
    /// the next face of a reflection probe that is to be drawn, if any, and the probes
    ///  whose light is made said to the frame
    void draw_reflection_probes(const scene& drawn, render_data& data);
    bool probes_left_out_said = false;
    bool grid_cut_down_said = false;
    /// the scene the probes' light was drawn for: told from another by where it is, never read
    const scene* probes_scene = nullptr;

    scope<renderer> renderer_ptr = nullptr;
    scope<pass_executor_resolver> pass_resolver_ptr = nullptr;
    scope<driver_ui> driver_ui_ptr = nullptr;

    ostd::vector<pipeline_asset> pending_rendering_pipeline_assets;
    ostd::vector<pipeline_asset> rendering_pipeline_assets;

    void register_field_widgets();
    void register_component_widgets();

    void register_builtin_resource_tags();
    void register_builtin_render_executors();
    void register_builtin_draw_streams();

    void configure_pipelines(driver_kernel* kernel);

    void handle_ls_windows_event(driver_kernel* kernel, const value& data);
    void handle_ls_menus_event(driver_kernel* kernel, const value& data);
    void handle_rendering_pipeline_asset_loaded_event(driver_kernel* kernel, const value& data);
    void handle_rendering_pipeline_asset_unloaded_event(driver_kernel* kernel, const value& data);
  };

}  // namespace other

#endif  // OTHERLIB_DRIVER_SYSTEMS_RENDERING_SYSTEM_HPP