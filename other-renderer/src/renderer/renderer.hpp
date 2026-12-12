/**
 * \file renderer/renderer.hpp
 */
#ifndef OTHER_RENDERER_RENDERER_RENDERER_HPP
#define OTHER_RENDERER_RENDERER_RENDERER_HPP

#include <algorithm>
#include <array>

#include <glm/glm.hpp>

#include "core/config_table.hpp"
#include "core/engine_stats.hpp"

#include "gpu_resource/renderer_resource.hpp"
#include "renderer/camera.hpp"
#include "renderer/canvas_draw.hpp"
#include "renderer/debug_draw.hpp"
#include "renderer/draw_command.hpp"
#include "renderer/frame_binding_registry.hpp"
#include "renderer/gpu_structs.hpp"
#include "renderer/pass_executor_resolver.hpp"
#include "renderer/pipeline_definition.hpp"
#include "renderer/post_effects.hpp"
#include "renderer/probe_grid.hpp"
#include "renderer/reflection_probes.hpp"
#include "renderer/render_executor_registry.hpp"
#include "renderer/render_graph.hpp"
#include "renderer/render_pipeline.hpp"
#include "renderer/render_stream.hpp"
#include "renderer/render_stream_registry.hpp"
#include "renderer/renderer_backend.hpp"
#include "renderer/shader_file_watch.hpp"
#include "renderer/view_culling.hpp"

namespace other {

  class renderer_backend;

  struct frame_node;
  class render_pipeline;
  class camera;

  struct debug_line {
    glm::vec3 start;
    glm::vec3 end;
    glm::vec4 color;
  };
  struct debug_triangle {
    glm::vec3 v0;
    glm::vec3 v1;
    glm::vec3 v2;
    glm::vec4 color;
  };

  /// the most cameras that draw the game's picture in one frame
  constexpr uint32_t kMostScreenCameras = 8;

  /// one camera's part of the game's picture
  struct screen_camera {
    camera* cam = nullptr;
    /// x and y from the picture's top left, width, height, as shares of the picture
    glm::vec4 rectangle{ 0.f, 0.f, 1.f, 1.f };
    /// the lower is drawn first, and a higher one over it
    int32_t order = 0;
    /// the layers it draws, a bit for each
    uint32_t layers = ~0u;
    /// where it draws nothing: a colour in rgb where a is 1, the sky where a is 0
    glm::vec4 clear{ 0.f };
    /// the scene's main camera: the game's UI is drawn with its picture
    bool main = false;
  };

  /// a screen camera's rectangle in a picture of a size, as a texture has it: x and y from
  ///  its first row, which is the picture's lowest, then width and height. kept inside it
  glm::ivec4 screen_rectangle_pixels(const glm::vec4& rectangle, const glm::ivec2& size);
  /// the window's size a view in that place of a picture is drawn for: the place's own,
  ///  made larger by what the render scale made the picture smaller. never under a pixel.
  ///  from the picture and not the window, which is another size while its edge is dragged
  glm::ivec2 rectangle_window_size(const glm::ivec4& place, float render_scale);

  struct render_data {
    glm::vec4 clear_color = glm::vec4(0.2f, 0.22f, 0.233f, 1.0f);

    /// which filling of the frame's own data this is (its instances, poses, materials and
    ///  environment, the same for every view): the renderer's, said as it takes the data. a
    ///  pipeline sends that data once for a filling. 0: not said, sent for every view
    natural_t filling = 0;

    camera* primary_camera = nullptr;             //< tag = 'main-camera'
    /// the seconds a shader's OE_time has this frame: the scene's own time while it plays,
    ///  which stops with it, and the program's while it is edited
    float shader_time = 0.f;
    gpu::light* sun_directional_light = nullptr;  //< tag = 'sun'
    ostd::frame_vector<gpu::light> lights;
    /// beside lights: 1 for a light that casts a shadow where a view gives it a map.
    ///  shorter than lights when the last do not
    ostd::frame_vector<uint8_t> light_casts;
    /// false when the scene's sun is told to cast none: its map is not drawn
    bool sun_casts_shadows = true;
    gpu::simulation_environment_buffer simulation_environment;
    /// the sky's picture, the whole sky laid flat, by the hash its texture is held under.
    ///  0: the sky is the environment's three colours
    natural_t sky_texture = 0;
    /// how far the picture is turned about up, in radians, and how strong it is drawn
    float sky_rotation = 0.f;
    float sky_intensity = 1.f;
    /// the scene's reflection probes, in the order the scene has them
    ostd::frame_vector<probe_source> probes;
    /// the probes whose light is made, for the shading: the renderer's, said each frame
    std::span<const shaded_probe> lit_probes;
    /// set while a face of a probe is drawn: the view is that face
    probe_face drawing_probe;
    /// the scene's grid of probes, if it has one, and what the shading reads of it once
    ///  it is made: the renderer's, said each frame
    opt<grid_source> grid;
    shaded_grid lit_grid;
    /// how the lit picture is finished: the scene's Post Effects, or as it stands here
    post_settings post;
    /// the scene's fog, or none
    fog_settings fog;
    /// the boxes in which a camera has other values of the two, by priority
    ostd::frame_vector<post_volume> volumes;
    /// the two as the view being drawn has them, its camera's place in the boxes taken
    ///  in: the pipeline's, said as each view is begun
    post_settings view_post;
    fog_settings view_fog;

    size_t num_draw_calls = 0;
    ostd::map<mesh_key, size_t> mesh_indices;
    ostd::frame_vector<mesh_key> mesh_keys;
    ostd::frame_vector<draw_call> draw_calls;
    /// effective material per draw (component override, else model's imported material, else
    ///  nullptr = active layout defaults); registry/model-source pointers valid for the frame
    ostd::frame_vector<const material*> draw_materials;
    /// every instance of the frame, those of one draw side by side: a draw says where its
    ///  own begin (draw_call::base_instance) and how many they are
    ostd::frame_vector<gpu::instance> instances;
    /// where each instance can be in the world, at its place in the list. shorter than the
    ///  list when the last have none (add_instance gives none): those are in every view
    ostd::frame_vector<instance_bound> bounds;
    /// each material the frame is drawn with, once, in the order place_of met them. the
    ///  first is no material at all: the pipeline's own values
    ostd::frame_vector<const material*> materials;
    /// every posed object's bone matrices, one object after another, once each however many
    ///  draws it is in. an instance says where its own are
    ostd::frame_vector<glm::mat4> palettes;
    /// where each instance was the frame before, at its place in the list, and each
    ///  posed object's bone matrices of that frame at the places of this frame's.
    ///  shorter than those when the last have none: what has none has not moved
    ostd::frame_vector<glm::mat4> instances_before;
    ostd::frame_vector<glm::mat4> palettes_before;

    /// where a material is in the frame's list, put there now if it is not in it. what an
    ///  instance drawn with it has as its place.z
    int32_t place_of(const material* mat);
    /// one more instance at the end of the list, for a draw that is filled as it is made.
    ///  pose: the first matrix of its pose in the palettes and how many joints
    uint32_t add_instance(const glm::mat4& model, const material* mat, const glm::vec4& tint = glm::vec4(1.f), const glm::ivec2& pose = glm::ivec2(0));
    std::span<const gpu::instance> instances_of(const draw_call& call) const;

    /// partition of live draws in [0, num_draw_calls), rebuilt in renderer::begin_frame: transparent
    ///  by the material's alpha mode, or when any live tint's alpha < 1 (folds into fragment alpha)
    ostd::frame_vector<natural_t> opaque_draws;
    ostd::frame_vector<natural_t> transparent_draws;
    /// those of opaque_draws whose material's own shader has a light function
    ostd::frame_vector<natural_t> own_light_draws;
    /// each draw's material read once for the frame, beside the partition
    ostd::frame_vector<material_surface> draw_surfaces;
    /// place_of's own: where each material of the list is
    ostd::unordered_map<const material*, int32_t> material_places;

    /// the game's UI, in the order it is drawn. whoever fills this keeps what it points at
    ///  for the frame
    std::span<const canvas_draw> canvases = {};
    /// the view that is drawn is the game's picture: the canvases of the screen are flat
    ///  over it. another view shows them where they are in the world
    bool game_picture = true;
    /// which of the views drawn this is: one keeps an exposure of its own from frame to
    ///  frame, taken from its own picture
    uint32_t view_index = 0;
    /// what this view's edges are smoothed with, and how far its picture is shifted for
    ///  the temporal one (1 the picture's width and its height). the pipeline says both
    ///  as it draws the view: one view alone has the picture kept for it
    anti_aliasing view_aliasing = anti_aliasing::SMAA;
    glm::vec2 view_shift{ 0.f };
    /// the cameras that draw the game's picture, in the order they are drawn. none: the
    ///  primary camera alone, over the whole of it
    std::array<screen_camera, kMostScreenCameras> screen_cameras{};
    uint32_t screen_camera_count = 0;
    /// of the view that is drawn: the layers it draws, what it has where it draws
    ///  nothing (screen_camera::clear), and whether the screen's canvases are over it
    uint32_t view_layers = ~0u;
    glm::vec4 view_clear{ 0.f };
    bool screen_canvases = true;
  };

  struct viewport {
    natural_t id;
    std::string name;
    /// what its window is titled. ImGui keeps the window by the name all the same
    std::string label;
    glm::ivec2 size;
    /// where its picture is on the screen, for whoever maps the pointer into it
    glm::vec2 screen_position = { 0.f, 0.f };
    /// where the pointer is in its picture, in the picture's pixels from its top left,
    ///  over it or not. whoever shows the view says so each frame
    glm::vec2 pointer = { 0.f, 0.f };

    bool hovered = false;
    /// its picture was the last thing clicked: a game shown in it has the keys. whoever
    ///  shows the view says so
    bool keyboard = false;
    /// whether it is the game's own picture, with the game's UI flat over it. a view of the
    ///  scene from some other camera shows the game's UI where it is in the world
    bool game_ui = true;
    /// false while nothing shows it (its window is shut, folded, or a tab behind another):
    ///  the scene is then not drawn for it. whoever shows it says so each frame
    bool visible = true;

    render_pipeline* pipeline = nullptr;
    camera* cam = nullptr;

    resource_handle texture;

    /// what its drawing is timed under, found by its name when it is first drawn
    engine_stats::stat_id time_stat = engine_stats::kNone;
  };

  class renderer {
   public:
    renderer(const config_table& config)
        : config(config),
          cull_views(config.get_value<bool>("rendering.cull-views", true)),
          allowed_detail_error(std::max(config.get_value<float>("rendering.detail-error", 0.002f), 0.f)),
          sun_shadow_distance(std::max(config.get_value<float>("rendering.shadow-distance", 150.f), 1.f)),
          most_shadowed_lights(std::min(config.get_value<uint32_t>("rendering.shadowed-lights", 4u), 16u)),
          list_lights(config.get_value<bool>("rendering.light-lists", true)) {}
    virtual ~renderer() = default;

    render_executor_registry& get_executor_registry() { return executor_registry; }
    frame_binding_registry& get_binding_registry() { return binding_registry; }
    pass_executor_resolver* get_pass_executor_resolver() { return pass_exec_resolver; }
    render_stream_registry& get_stream_registry() { return stream_registry; }

    void initialize_pass_resolver(pass_executor_resolver* resolver);

    void rebuild_pipeline(const std::string_view pipeline_name);

    void shutdown();

    void begin_frame(render_data* data);
    void bind_frame_bindings(const render_data& data);
    void clear(framebuffer::clear_mask_bit clear_flags, const glm::vec4& clear_color = glm::vec4(0.0f), float clear_depth = 1.0f, uint32_t clear_stencil = 0);
    void render(std::span<viewport> viewports);
    /// draws one view from things to draw of its own, which are not the scene's: its
    ///  pipeline run once more with them and its camera, and the picture copied into its
    ///  texture. after begin_frame and before render, whose things are as they were after
    void render_view(viewport& view, render_data& data);
    /// draws the scene once more from another camera, through every pipeline up to the one
    ///  named, and puts that one's picture into a texture of any size. after begin_frame and
    ///  before render. false where there is no scene, no such pipeline or no texture
    bool render_to_texture(camera& from, const std::string_view pipeline, const resource_handle& target, uint32_t layers = ~0u, const glm::vec4& clear = glm::vec4(0.f));
    /// which probe each of a pipeline's cubes holds, and which is to be drawn
    probe_slots& reflection_probes() { return probes; }
    probe_grid& grid_probes() { return grid_of_probes; }
    /// draws the scene once more as a face of a probe sees it, through every pipeline up
    ///  to the one named, whose passes take the picture into the probe's cube. after
    ///  begin_frame and before render. false where there is no scene or no such pipeline
    bool render_probe_face(const probe_face& face, const std::string_view pipeline, float near_plane, float far_plane);
    void present_texture(const resource_handle& handle);
    void end_frame();

    /// emitters over renderer-owned draw streams, valid any time in the frame (incl. script ticks);
    ///   streams accumulate until the views are drawn, and are emptied then: what the UI
    ///   asks for, after the views, is in the next frame's
    debug_draw debug() {
      return debug_draw{ &draw_streams, builtin_debug_streams::kSet };
    }
    debug_draw debug_occluded() {
      return debug_draw{ &draw_streams, builtin_debug_occluded_streams::kSet };
    }
    debug_draw debug_outlined() {
      return debug_draw{ &draw_streams, builtin_debug_outline_streams::kSet };
    }
    debug_draw scene_overlay() {
      return debug_draw{ &draw_streams, builtin_scene_streams::kSet };
    }

    /// registers the stream and configures its storage/mesh immediately
    void register_draw_stream(std::string_view name, render_stream_definition defn);
    render_stream& get_draw_streams() { return draw_streams; }

    /// immediate-mode procedural grid submission, drawn by the scene pipeline's grid pass
    ///   the next time the views are drawn and discarded then
    void submit_grid(const grid_draw_data& grid) { pending_grids.push_back(grid); }
    const ostd::vector<grid_draw_data>& get_pending_grids() const { return pending_grids; }
    /// the same for a grid that is not the scene's: drawn by the debug overlay's grid pass,
    ///   so only in a view that has the overlay
    void submit_debug_grid(const grid_draw_data& grid) { pending_debug_grids.push_back(grid); }
    const ostd::vector<grid_draw_data>& get_pending_debug_grids() const { return pending_debug_grids; }

    bool has_pipeline(const std::string_view name) const {
      return pipelines.find(FNV(name)) != pipelines.end();
    }
    render_pipeline* get_pipeline(const std::string_view name) const {
      auto itr = pipelines.find(FNV(name));
      if (itr == pipelines.end()) {
        return nullptr;
      }
      return itr->second;
    }
    ostd::vector<std::string> get_pipeline_names() const;

    void register_texture_resource(const std::string_view pipeline, const std::string_view name, resource_handle handle);
    /// the pipeline's texture is the source pipeline's from now on: registered now, and
    ///  again each time the pipelines are remade, when the source's is another texture
    void link_texture_resource(const std::string_view pipeline, const std::string_view name, const std::string_view source_pipeline, const std::string_view source_name);
    /// every pipeline is made again from its definition, at the window's size of the
    ///  moment. a pipeline's textures and passes are other resources afterwards
    void remake_pipelines();
    /// the files the shaders were made of are looked at, and what was made of one that
    ///  changed is built again: a pipeline's shaders, and a material's own
    void reload_changed_shaders();
    /// how many shader files have been acted on: what keeps a picture it drew asks
    uint32_t shader_changes() const { return changed_shader_files; }
    void register_buffer_resource(const std::string_view pipeline, const std::string_view name, resource_handle handle);

    void register_shader_resource(const std::string_view pipeline, const std::string_view name, const filepath& vert_path, const filepath& geom_path, const filepath& frag_path);
    void register_shader_resource(const std::string_view pipeline, const std::string_view name, const filepath& comp_path);
    void register_shader_resource(const std::string_view pipeline, const std::string_view name, resource_handle handle);

    ImTextureID get_texture_id(const resource_handle& handle);
    ImTextureID get_debug_overlay_id(const std::string_view pipeline_name);
    ImTextureID get_texture_id(const std::string_view pipeline, const std::string_view name);

    opt<resource_handle> find_texture_resource(const std::string_view name) const;
    opt<resource_handle> find_buffer_resource(const std::string_view name) const;

    opt<resource_handle> get_pipeline_output(const std::string_view pipeline_name) const;
    resource_handle get_or_create_stream_mesh(std::string_view stream_name, const render_stream_definition& definition);

    /// the mesh kept for a canvas, with the canvas's vertices in it. they are handed to
    ///  the GPU only when the canvas's revision is another than the kept one
    resource_handle canvas_mesh(const canvas_draw& canvas);
    /// how many times a canvas's vertices were handed to the GPU since the renderer began
    uint64_t canvas_uploads() const { return canvas_upload_count; }

    /// what drawing canvases has taken since the renderer began: for whoever reports it
    struct canvas_pass_totals {
      uint64_t passes = 0;
      uint64_t draws = 0;
      double milliseconds = 0.0;
    };
    void note_canvas_pass(double milliseconds, uint32_t draws) {
      ++canvas_totals.passes;
      canvas_totals.draws += draws;
      canvas_totals.milliseconds += milliseconds;
    }
    const canvas_pass_totals& canvas_passes() const { return canvas_totals; }
    opt<resource_handle> get_stream_shader_handle(std::string_view shader_name);

    resource_handle copy_texture(const std::string_view pipeline_name, const resource_handle& src_handle, const std::string_view dst_name);
    void destroy_texture(const resource_handle& handle);
    void resize_viewport_texture(const resource_handle& texture_handle, const glm::ivec2& new_size);

    void begin_ui_frame();
    void end_ui_frame();

    bool executor_resolves(const std::string_view name) const;
    bool frame_binder_resolves(const resource_tag& tag) const;
    render_graph::pass_executor attempt_executor_resolution(const std::string_view name, const pipeline_pass_definition& def, render_pipeline* pl);

    inline const config_table& get_config() const { return config; }

    inline decltype(auto) get_pipeline_list() {
      return pipelines |
        std::views::values |
        std::views::filter([](render_pipeline* pipeline) { return pipeline != nullptr; }) |
        std::ranges::to<std::vector>();
    }

    glm::ivec2 get_window_size();
    void set_window_size(const glm::ivec2& size);

    /// the scene is drawn at the window's size times this, and drawn up to the window by
    ///  the pipeline's last pass. pipelines made before a change keep the size they have
    ///  until they are made again
    constexpr static float kLeastRenderScale = 0.25f;
    float get_render_scale() const { return render_scale; }
    void set_render_scale(float scale);
    glm::ivec2 get_render_size();

    /// the pipeline whose passes are being drawn, said by it while it draws. a pass's
    ///  number is its graph's own, so a pipeline and its twins all have every number
    void set_drawing_pipeline(render_pipeline* pl) { drawing_pipeline = pl; }
    /// the window's size as what is being drawn has it: a twin's is its own
    glm::ivec2 drawing_window_size();
    static glm::ivec2 scaled_size(const glm::ivec2& window, float scale);
    void clear_cache_window_size() { cached_window_size.reset(); }
    void set_clear_color(const glm::vec4& color);

    glm::vec2 get_mouse_position();

    resource_handle create_resource(const std::string& name, resource_type type);
    void destroy_resource(const resource_handle& handle);

    bool resource_exists(const resource_handle& handle);

    template <typename T>
    T& get_resource(const resource_handle& handle) {
      return *rendering()->api()->get_resource_as<T>(handle);
    }

    void* get_texture_gpu_resource(const resource_handle& handle) {
      return rendering()->api()->get_texture_gpu_resource(handle);
    }

    void add_pipeline(const std::string_view name, const pipeline_definition& definition) {
      uint64_t hash = FNV(name);
      auto itr = pipelines.find(hash);
      if (itr != pipelines.end()) {
        CORE_LOG_ERROR("Pipeline with name [{}] already exists.", name);
        return;
      }

      auto* pl = arena_allocator<render_pipeline>{}.allocate(definition);
      pl->initialize_pipeline(this);
      auto [pitr, res] = pipelines.insert({ hash, pl });
      if (!res) {
        CORE_LOG_ERROR("Failed to insert pipeline [{}] into pipeline map.", name);
        pl->shutdown_pipeline();
        arena_allocator<render_pipeline>{}.free(pl);
        return;
      }

      auto [ditr, dres] = pipeline_dependencies.insert({ hash, {} });
      OTHER_ASSERT(dres, "Failed to insert pipeline dependency entry for pipeline [{}].", name);
      pipeline_ids = get_pipeline_order();
    }

    void add_post_processing_pipeline(const std::string_view source_name, const std::string_view name, const pipeline_definition& definition) {
      auto itr = pipelines.find(FNV(name));
      if (itr != pipelines.end()) {
        CORE_LOG_ERROR("Pipeline with name [{}] already exists.", name);
        return;
      }
      add_pipeline(name, definition);
      add_pipeline_dependency(name, source_name);
    }

    void add_pipeline_dependency(const std::string_view pipeline, const std::string_view depends_on);
    void remove_pipeline(const std::string_view name);

    virtual void draw_mesh(const resource_handle& mesh_handle);
    /// every_face: no face is left out for facing away, whatever its material says, as a
    ///  pass that draws for a shadow wants
    virtual void execute_draw_calls(frame_node* current_node, draw_set set = draw_set::kOpaque, bool every_face = false);

    renderer_backend* rendering();

    /// false when the config says so (`[rendering] cull-views`): every view then draws
    ///  every instance, for a picture to hold a culled one against
    bool culls_views() const { return cull_views; }
    /// the most a thing's coarser level may be from its own shape as a view sees it, as a
    ///  share of the view's height (`[rendering] detail-error`). 0: everything at its full
    ///  detail
    float detail_error() const { return allowed_detail_error; }
    /// how far from a camera the sun's shadows are drawn (`[rendering] shadow-distance`),
    ///  where the camera's own far plane is not nearer
    float shadow_distance() const { return sun_shadow_distance; }
    /// how many lamps a view gives a shadow map (`[rendering] shadowed-lights`), the nearest
    ///  to its camera first. 0: no lamp has a shadow
    uint32_t shadowed_lights() const { return most_shadowed_lights; }
    /// false when the config says so (`[rendering] light-lists`): the shading then goes
    ///  through every light, for a frame to hold a listed one against
    bool lists_lights() const { return list_lights; }

   private:
    friend struct frame_node;
    friend class render_pipeline;
    friend class render_graph;
    friend class pass_context;

    config_table config;
    bool cull_views = true;
    float allowed_detail_error = 0.002f;
    float sun_shadow_distance = 150.f;
    uint32_t most_shadowed_lights = 4;
    bool list_lights = true;
    opt<glm::ivec2> cached_window_size;
    render_pipeline* drawing_pipeline = nullptr;
    float render_scale = 1.f;

    frame_resources current_frame_resources;
    render_data* scene_data = nullptr;

    pass_executor_resolver* pass_exec_resolver = nullptr;
    render_executor_registry executor_registry;
    frame_binding_registry binding_registry;
    render_stream_registry stream_registry;
    /// renderer-owned dynamic draw storage (debug + in-scene streams and grid submissions),
    ///   emptied once the views are drawn
    render_stream draw_streams;
    ostd::vector<grid_draw_data> pending_grids;
    ostd::vector<grid_draw_data> pending_debug_grids;
    probe_slots probes;
    probe_grid grid_of_probes;

    ostd::map<natural_t, resource_handle> stream_meshes;
    ostd::map<natural_t, resource_handle> stream_shaders;

    struct kept_canvas_mesh {
      resource_handle mesh = {};
      uint64_t revision = 0;
      bool uploaded = false;
      /// how many vertices its buffer has room for. one that still fits is written over
      ///  what is there; only one that has outgrown it gets another buffer
      size_t room = 0;
      /// the frame it was last asked for
      uint64_t used = 0;
    };
    /// a canvas nobody has drawn for this many frames gives its mesh back
    static constexpr uint64_t kCanvasMeshKept = 600;
    ostd::unordered_map<natural_t, kept_canvas_mesh> canvas_meshes;
    uint64_t canvas_frame = 0;
    uint64_t canvas_upload_count = 0;
    canvas_pass_totals canvas_totals = {};
    void forget_unused_canvas_meshes();
    ostd::map<natural_t, render_pipeline*> pipelines;

    /// \todo replace this with chains to reduce current rendering time when we are rendering
    ///         to multiple viewports
    ostd::map<natural_t, ostd::vector<natural_t>> pipeline_dependencies;
    ostd::vector<natural_t> pipeline_ids;

    struct texture_link {
      std::string pipeline;
      std::string name;
      std::string source_pipeline;
      std::string source_name;
    };
    ostd::vector<texture_link> texture_links;
    shader_file_watch shader_files;
    uint32_t changed_shader_files = 0;

    void apply_texture_link(const texture_link& link);

    ostd::vector<natural_t> get_pipeline_order() const;

    render_pipeline* get_pass_pipeline(natural_t pass_id) const;

    void partition_draw_calls(render_data& data);
    /// the last render_data::filling given
    natural_t fillings = 0;
    /// at: the view is that size and not the window's, and is drawn by each pipeline's
    ///  twin at it, where it has one
    void render_current_scene(render_data* data, opt<std::string> break_on = std::nullopt, opt<glm::ivec2> at = std::nullopt);
    void render_scene_to_viewports(std::span<viewport> viewports, render_data* data);
    /// with no view: the game's picture is the pipeline's own, which is presented
    void render_game_picture();
    /// each of the scene's screen cameras through a pipeline, into its rectangle of a
    ///  texture the size of the pipeline's picture. shape: the size the whole is shown at
    void draw_screen_cameras(render_pipeline& drawn_by, const glm::vec2& shape, uint32_t main_view, const resource_handle& into);
    /// where the screen cameras are put together when there is no view to put them in
    resource_handle game_composite{};
    glm::ivec2 game_composite_size{ 0 };
  };

}  // namespace other

#endif  // OTHER_RENDERER_RENDERER_RENDERER_HPP