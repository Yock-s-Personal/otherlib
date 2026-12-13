/**
 * \file renderer/renderer_backend.hpp
 */
#ifndef OTHER_RENDERER_RENDERER_RENDERER_BACKEND_HPP
#define OTHER_RENDERER_RENDERER_RENDERER_BACKEND_HPP

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_video.h>

#include "core/scope.hpp"
#include "core/subsystem.hpp"

#include "gpu_resource/imgui_fwd.hpp"
#include "gpu_resource/material.hpp"
#include "gpu_resource/surface_shader.hpp"
#include "model/animation_graph.hpp"
#include "model/model.hpp"
#include "model/model_source.hpp"
#include "renderer/rendering_api.hpp"

#include "text/font.hpp"

struct ImGuiContext;
namespace other {

  constexpr static ImWchar kUnicodeExtraRanges[] = {
    0x0020, 0xFFFF,  /// enough range to cover all unicode characters
    0
  };

  class renderer_backend : public subsystem<renderer_backend> {
   public:
    renderer_backend() = default;

    static void on_set(renderer_backend* instance);

    SDL_Window* get_main_window() const { return rendering_api_instance->window_handle(); }

    ImGuiContext* get_ui_context() const { return ui_context; }

    scope<rendering_api>& api() { return rendering_api_instance; }
    bool has_backend() const { return rendering_api_instance != nullptr; }

    void load_backend(const config_table& config, const std::string& name, const glm::uvec2& window_size);

    /// don't ever use this unless you really know what you're doing,
    /// it will skip proper initialization steps, useful for testing, etc.
    void force_set_backend(scope<rendering_api> api);
    void unload_backend();

    void handle_event(SDL_Event* event);

    void add_model_source(natural_t handle, ref<model_source> source);
    ref<model_source> get_model_source(natural_t handle) const;
    /// goes up when a model source or a material is added or taken away: what was found
    ///  by a handle before it moved is what would be found now
    uint64_t resources_changed_count() const { return resource_changes; }
    void remove_model_source(natural_t handle);
    /// the uploaded source takes the place of the one held under the handle, which is
    ///  destroyed after it: nothing drawn with the handle is ever without a source
    void replace_model_source(natural_t handle, ref<model_source> source);

    /// gpu half of a model source; upload interleaves via vertex::to_gpu_buffer into one MESH
    ///  resource. main thread only. remove_model_source and shutdown call destroy_model.
    void upload_model(model_source& source);
    void destroy_model(model_source& source);

    /// texture assets keyed by asset path hash, mirroring model sources; removal
    /// destroys the gpu resource
    void add_texture(natural_t handle, resource_handle texture_handle);
    resource_handle get_texture(natural_t handle) const;
    void remove_texture(natural_t handle);
    /// writes a rectangle (x, y, width, height) of a held texture from the rectangle's pixels
    bool update_texture(natural_t handle, const glm::ivec4& rect, const std::span<const uint8_t> pixels);
    /// puts another texture where a held one is and destroys the held one: what is drawn by
    ///  the handle is never without a texture
    void replace_texture(natural_t handle, resource_handle texture_handle);

    /// fonts keyed by asset path hash: the texture is made here from what was made of
    ///  the font, and destroyed on removal. main thread only. nothing for a font that
    ///  is not there, and what is given holds until the font is removed
    void add_font(natural_t handle, const std::string& name, const font_data& data);
    const font* get_font(natural_t handle) const;
    void remove_font(natural_t handle);

    /// where a font made from its file is kept between runs, so that it is made once on
    ///  a machine: an open project's `.other/fonts`. empty, as in a packaged game, and
    ///  none is kept
    void set_kept_fonts_folder(const filepath& folder) { kept_fonts = folder; }
    const filepath& kept_fonts_folder() const { return kept_fonts; }

    /// material assets keyed by asset path hash; pure cpu data. revision is monotonic per handle
    ///  across remove/add so pack caches invalidate on refresh (unload runs first, so add still asserts on duplicates)
    void add_material(natural_t handle, material mat);
    /// gives a registered material other values, or registers it: it stays where it is,
    ///  so a draw that has it this frame has it still, and its revision goes up, so every
    ///  pipeline packs it again. the handle need not be a file's
    void update_material(natural_t handle, material mat);
    const material* get_material(natural_t handle) const;
    void remove_material(natural_t handle);

    /// a material's own shader, read from its file and kept under what is given back. 0
    ///  for one that cannot be read, and the log says why. one read before is read again
    ///  when its file has been written since: its revision goes up, and every pass
    ///  builds it anew
    natural_t load_surface_shader(const filepath& file);
    /// the same from text, under a handle that need not be a file's
    bool set_surface_shader(natural_t handle, const std::string_view text, const std::string_view name);
    const surface_shader* get_surface_shader(natural_t handle) const;
    /// the file of every surface shader that was read, added to @p into
    void surface_shader_files(ostd::vector<filepath>& into) const;
    /// true where @p file is a surface shader's: it is read again, and one that is no
    ///  surface shader any more leaves the one before
    bool reload_surface_shader(const filepath& file);

    /// standalone animation clips keyed by asset path hash, immutable after registration (playback
    ///  state lives with the player); same refresh contract as materials - embedded clips stay on model_source
    void add_animation(natural_t handle, animation_clip clip);
    /// the clip under the handle is given other contents where it is, or added if there is
    ///  none: what plays it has a clip at every moment, and binds it again by its serial
    void replace_animation(natural_t handle, animation_clip clip);
    const animation_clip* get_animation(natural_t handle) const;
    void remove_animation(natural_t handle);

    /// animation graphs keyed by asset path hash. one that was registered stays where it
    ///  is for as long as the backend does, whatever becomes of its contents: each object
    ///  that runs it points at it. registering one again gives it the new contents there
    void set_animation_graph(natural_t handle, animation_graph graph);
    /// nullptr for one that is not registered, or was removed
    const animation_graph* get_animation_graph(natural_t handle) const;
    void remove_animation_graph(natural_t handle);

    /// CUBE stands in for a cube's sampler that a pass does not bind
    enum class fallback_texture : uint8_t { WHITE,
                                            FLAT_NORMAL,
                                            CUBE,
                                            CUBE_ARRAY };
    /// 1x1 stand-ins for material texture slots with no loaded texture (samples white * params,
    ///  so zero shader variants); created lazily on first use, destroyed in unload_backend
    resource_handle get_fallback_texture(fallback_texture kind);

   protected:
    friend class renderer;

    ImGuiContext* ui_context = nullptr;
    scope<rendering_api> rendering_api_instance;

    ostd::map<natural_t, ref<model_source>> model_sources;
    ostd::map<natural_t, resource_handle> texture_assets;
    ostd::map<natural_t, font> font_assets;
    filepath kept_fonts = {};
    ostd::map<natural_t, material> material_assets;
    ostd::map<natural_t, uint32_t> material_revisions;  //< high-water marks, survive remove_material
    ostd::map<natural_t, surface_shader> surface_shaders;
    ostd::map<natural_t, std::filesystem::file_time_type> surface_written;
    uint32_t surface_revision = 0;
    ostd::map<natural_t, animation_clip> animation_assets;
    uint64_t animation_serial = 0;
    ostd::map<natural_t, animation_graph> animation_graphs;
    uint64_t animation_graph_serial = 0;
    uint64_t resource_changes = 1;

    resource_handle fallback_white = {};
    resource_handle fallback_flat_normal = {};
    resource_handle fallback_cube = {};
    resource_handle fallback_cube_array = {};

    struct {
      bool backend_loaded = false;
      bool ui_initialized = false;
      bool full_initialization = false;
      bool forced_api_set = false;
    } state_flags;

    void set_rendering_api(scope<rendering_api> api, scope<window_manager> window_mgr);
  };

}  // namespace other

OTHER_DEPENDENT_SUBSYSTEM(
  other::renderer_backend,
  subsystem_profile::kArena,
  subsystem_profile::kLogger,
  subsystem_profile::kFileSystem);

#endif  // OTHER_RENDERER_RENDERER_RENDERER_BACKEND_HPP