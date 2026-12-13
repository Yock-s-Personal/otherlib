/**
 * \file renderer/render_pipeline.hpp
 **/
#ifndef OTHER_RENDERER_RENDERER_RENDER_PIPELINE_HPP
#define OTHER_RENDERER_RENDERER_RENDER_PIPELINE_HPP

#include <array>
#include <chrono>
#include <string>
#include <string_view>

#include "gpu_resource/imgui_fwd.hpp"
#include "gpu_resource/renderer_resource.hpp"
#include "gpu_resource/surface_shader.hpp"
#include "renderer/frame_node.hpp"
#include "renderer/light_lists.hpp"
#include "renderer/light_shadows.hpp"
#include "renderer/pass_runtime.hpp"
#include "renderer/pipeline_definition.hpp"
#include "renderer/post_effects.hpp"
#include "renderer/render_graph.hpp"
#include "renderer/resource_tag.hpp"
#include "renderer/shadow_cascades.hpp"
#include "renderer/sky_light.hpp"

namespace other {

  /// where the sky's picture is bound for every pass (OE_sky_map): past the units a pass's
  ///  own textures and a material's are given
  constexpr uint32_t kSkyTextureUnit = 15;
  /// and where a sampler of the sky's light is pointed in a pass that does not bind it
  constexpr uint32_t kNoSkyCubeUnit = 14;
  /// and the samplers of the reflection probes' light
  constexpr uint32_t kNoProbeCubesUnit = 13;
  /// and the sampler of the grid's light: past the sky's picture, so that it is no unit
  ///  a pass that reads the probes' light has them at
  constexpr uint32_t kNoGridCubesUnit = 17;

  struct render_data;
  class renderer;

  struct frame_resources {
    ostd::map<resource_tag, resource_handle> tagged_buffers;
    ostd::map<resource_tag, resource_handle> tagged_textures;

    inline opt<resource_handle> find(resource_tag tag) const {
      if (auto itr = tagged_buffers.find(tag); itr != tagged_buffers.end()) {
        return itr->second;
      }
      if (auto itr = tagged_textures.find(tag); itr != tagged_textures.end()) {
        return itr->second;
      }
      return std::nullopt;
    }

    inline bool has(resource_tag tag) const {
      return tagged_buffers.contains(tag) || tagged_textures.contains(tag);
    }
  };

  class render_pipeline {
   public:
    static constexpr uint32_t kMaxFramesInFlight = 3;

    render_pipeline() = default;
    render_pipeline(const pipeline_definition& def)
        : definition(def) {}
    virtual ~render_pipeline() = default;

    void initialize_pipeline(renderer* renderer_ptr);
    void shutdown_pipeline();

    bool has_pass(natural_t pass_id) const;
    pass_runtime& get_pass_runtime(natural_t pass_id);

    bool reload(pipeline_definition&& new_def);
    void rebuild();

    /// before each view drawn. the frame's own data goes to the card with the first view
    ///  of a filling of it, and what is a view's with every one
    void prepare_frame(render_data* data);
    /// frames_too false: the frame's own data is with the card, the view's alone is sent
    void bind_frame_resources(const render_data& data, bool frames_too = true);
    void render_frame(renderer* renderer_ptr);
    /// the window's size, or a twin's own
    glm::ivec2 get_window_size() const;
    /// the size of a texture that takes the window's and is not marked unscaled
    glm::ivec2 get_render_size() const;

    /// this pipeline with its window-sized pictures at another size, for a view that is
    ///  smaller than the window: made the first time it is asked for at a size and kept.
    ///  its buffers, shaders and fixed-size pictures are this pipeline's own. nullptr where
    ///  it can not be one: a size that is none, or a window-sized picture that is another's
    render_pipeline* twin_at(const glm::ivec2& window_size);
    /// every twin is let go: what they borrowed is about to change
    void drop_twins();
    bool is_twin() const { return twin_of != nullptr; }
    size_t twin_count() const { return twins.size(); }

    /// a pass that binds the material tag has the frame's materials, packed against this
    ///  pipeline's layout, and its texture slots bound for each draw; the samplers' uniforms
    ///  are set once a pass
    bool pass_uses_material_binding(const pass_runtime& runtime) const;
    void apply_material_sampler_uniforms(const frame_node* node);
    void bind_material_textures(const render_data& data, size_t draw_index);

    /// a pass's shader built again with a material's own shader in it, made the first
    ///  time it is asked for and kept. nothing where the pass's own shader is to draw:
    ///  the surface changes nothing of this pass, the pass's shader has no place for
    ///  one, or it did not build (said once, as an error)
    opt<resource_handle> surface_twin(const resource_handle& pass_shader, const surface_shader& surface);
    /// every file the shaders of its definition were made of, added to @p into
    void shader_files(ostd::vector<filepath>& into) const;
    /// each of its shaders made of @p file is built again from its files, beside the one
    ///  that is drawing, and takes its place only if it built. how many did
    size_t rebuild_shaders_of(const filepath& file);
    /// the numbers and pictures a material gives its surface, set on a twin that is drawing
    void bind_surface_values(const resource_handle& twin, const surface_shader& surface, const material* mat);

    /// what a pass draws of the frame for the view that is being drawn. nullptr for a pass
    ///  that draws every instance
    const culled_draws* culled_draws_of(const pass_runtime& runtime) const;

    void register_texture_resource(const std::string_view name, resource_handle handle);
    void register_buffer_resource(const std::string_view name, resource_handle handle);
    void register_shader_resource(const std::string_view name, resource_handle handle);

    ostd::vector<std::string> get_texture_names() const;

    ImTextureID get_final_output_texture_id();
    ImTextureID get_texture_id(const std::string_view name);

    glm::ivec2 get_texture_size(const std::string_view name) const;
    opt<resource_handle> get_final_output_texture() const;

    resource_handle get_screen_texture() const;
    frame_resources get_frame_resources() const;

    const pipeline_definition& get_definition() const { return definition; }
    const std::string& get_name() const { return definition.name; }
    inline bool is_valid() const { return valid; }
    /// whether its passes take a reflection probe's faces and make its light
    bool makes_probes() const { return makes_probe_light; }
    /// and whether they make the light of a grid of probes
    bool makes_grid() const { return makes_grid_light; }

    void upload_buffer(resource_handle handle, const void* data, size_t size);
    void upload_to_handle(resource_handle handle, const void* data, size_t size);
    opt<resource_handle> find_buffer_by_name(const std::string_view name) const;
    opt<resource_handle> find_texture_by_name(const std::string_view name) const;
    opt<resource_handle> find_tagged(resource_tag tag) const;
    shader* get_pass_shader(const std::string_view pass_name);

    resource_handle get_quad_mesh_handle() const;

    static void apply_uniforms(shader& s, const ostd::map<std::string, value>& uniforms);

    /// a value a pass's shader is given each frame, after what the pipeline's file sets for
    ///  it, until it is cleared: kept when the pipeline is made again. false for a pass the
    ///  pipeline has not, and for a value of another kind than the file sets under the name
    bool set_pass_value(const std::string_view pass, const std::string_view name, const value& val);
    /// what was set, else what the file sets. nothing where neither does
    opt<value> pass_value(const std::string_view pass, const std::string_view name) const;
    bool clear_pass_value(const std::string_view pass, const std::string_view name);
    void clear_pass_values() { set_values.clear(); }
    /// in the order the file has them
    ostd::vector<std::string> get_pass_names() const;

   private:
    struct named_resource {
      std::string name;
      resource_handle handle;
      resource_tag tag = resource_tag::none();
    };

    pipeline_definition definition;
    bool valid = false;

    render_graph* graph = nullptr;
    render_data* frame_render_data = nullptr;

    renderer* renderer_ptr = nullptr;

    ostd::map<natural_t, named_resource> buffer_resources;   /// keyed by FNV(name)
    ostd::map<natural_t, named_resource> texture_resources;  /// keyed by FNV(name)
    /// the textures above that were registered from outside, by FNV(name): they are
    ///  another's, and are not destroyed with this pipeline's own
    ostd::vector<natural_t> borrowed_textures;
    ostd::map<natural_t, resource_handle> shader_handles;  /// keyed by shader def name

    ostd::map<resource_tag, resource_handle> tagged_buffer_handles;
    ostd::map<resource_tag, resource_handle> tagged_texture_handles;

    opt<resource_handle> screen_texture_handle;
    opt<resource_handle> quad_mesh_handle;

    ostd::map<natural_t, pass_runtime> pass_runtimes;
    /// by a pass's name, and in it by the value's
    ostd::map<std::string, ostd::map<std::string, value>> set_values;

    /// packed param blobs per material key, invalidated by material revision bumps (reload)
    ///  and cleared on pipeline rebuild/reload (the layout itself may have changed)
    struct material_pack_entry {
      uint32_t revision = 0;
      ostd::vector<uint8_t> blob;
    };
    ostd::map<natural_t, material_pack_entry> material_pack_cache;

    /// by a pass's shader and a surface: the surface's revision the twin was built at
    struct surface_twin_entry {
      uint32_t revision = 0;
      opt<resource_handle> twin;
    };
    ostd::map<std::pair<natural_t, natural_t>, surface_twin_entry> surface_twins;
    /// a shader made of the engine's mesh modules may be given twins: it is followed
    ///  from the moment it is made, so that nothing it is given is missed
    void follow_if_surfaced(const resource_handle& made);
    void destroy_surface_twins(natural_t of_pass_shader);
    ostd::vector<uint8_t> default_material_pack;
    /// the frame's materials as they are sent, kept between frames for its room
    ostd::vector<uint8_t> packed_materials;

    /// what the view that is being drawn draws of the frame, by what its passes are tested
    ///  against, and the list their ranges are places in. made again for each view, and
    ///  kept between them for their room
    std::array<culled_draws, static_cast<size_t>(cull_against::COUNT)> culled;
    /// the sun's shadow map is a volume a cascade, and the one that is being drawn
    std::array<culled_draws, kMostCascades> culled_cascades;
    uint32_t drawing_cascade = 0;
    /// the lamps this view gives a shadow, a volume a map of theirs (a point light has
    ///  six), and the map that is being drawn
    light_shadows light_maps;
    /// a scene with more lights than the shaders are given is told of once, not each frame
    bool told_of_lights_left_out = false;
    /// the filling of the frame's own data the buffers hold (render_data::filling). a
    ///  twin's buffers are its pipeline's, so it reads and says its pipeline's
    natural_t sent_filling = 0;

    /// the most twins kept: one more lets the one drawn longest ago go
    static constexpr size_t kMostTwins = 4;
    struct twin_kept {
      glm::ivec2 size{ 0 };
      render_pipeline* twin = nullptr;
      std::chrono::steady_clock::time_point drawn;
    };
    ostd::vector<twin_kept> twins;
    /// set in a twin: the pipeline it is one of, and the size it takes for the window's
    render_pipeline* twin_of = nullptr;
    glm::ivec2 own_window{ 0 };
    /// the pipeline whose buffers and shaders these are: itself, but for a twin
    render_pipeline& owner() { return twin_of != nullptr ? *twin_of : *this; }
    const render_pipeline& owner() const { return twin_of != nullptr ? *twin_of : *this; }
    std::array<culled_draws, kMostLightShadowMaps> culled_lights;
    /// which lights reach each part of this view, as the shading reads them
    light_lists lights_by_cell;
    /// whether a pass of this pipeline makes the sky's light (a file written before there
    ///  was one has none, and is lit by the sky's three colours summed), and the sky it
    ///  was last made from
    bool makes_sky_light = false;
    opt<sky_light_source> sky_light_made;
    /// whether passes of this pipeline make a reflection probe's light: a file written
    ///  before there were probes has none, and none is drawn for it
    bool makes_probe_light = false;
    bool makes_grid_light = false;
    /// how many times a view was drawn: the film grain's pattern is another each time
    uint32_t frames_drawn = 0;
    /// when each view's exposure was last taken from its picture: how long ago says how
    ///  far it goes this time. none for a view it was never taken for
    std::array<opt<std::chrono::steady_clock::time_point>, kExposureViews> exposure_taken;
    /// each view's camera matrix (its projection by its view) as it was last drawn with
    ///  motion blur, and when: what the frame after takes as where the camera was
    struct view_kept {
      glm::mat4 matrix{ 1.f };
      std::chrono::steady_clock::time_point taken;
    };
    std::array<opt<view_kept>, kExposureViews> views_before;
    /// the view the temporal anti-aliasing's kept picture is of, when and at what size it
    ///  was last drawn, and how many frames running: there is one such picture
    struct temporal_kept {
      uint32_t view = 0;
      std::chrono::steady_clock::time_point taken;
      glm::ivec2 size{ 0 };
      uint32_t frames = 0;
    };
    opt<temporal_kept> temporal;
    uint32_t drawing_light = 0;
    ostd::vector<uint32_t> visible_instances;

    using executor_fn = render_graph::pass_executor;
    ostd::map<std::string, executor_fn> executor_overrides;

    // for avoiding resource collisions in rendering backend when user loads multiple pipelines with same resource names
    std::string get_pipeline_name(const std::string_view n) const;

    void build_pass_runtimes();
    void destroy_pass_runtimes();
    void report_unattached_blocks();

    /// the sun's cascades for a view: as many as its shadow pass has iterations, fitted to
    ///  the view's camera
    shadow_cascades sun_cascades(const render_data& data) const;
    /// the size of the texture some pass reads under a name: the sun's map, or the lamps'
    glm::ivec2 shadow_map_size(std::string_view read_as = "OE_shadow_map") const;
    /// which lamps this view gives a shadow map, said to each light the shaders read
    void choose_shadowed_lights(render_data& data);

    void override_pass_executor(const std::string_view pass_name, executor_fn&& fn);

    void create_resources_from_def();
    resource_handle make_shader(const pipeline_shader_definition& shader_def) const;

    void replace_texture_resource(const std::string_view name, resource_handle new_handle);
    void replace_buffer_resource(const std::string_view name, resource_handle new_handle);
    void replace_shader_resource(const std::string_view name, resource_handle new_handle);

    void build_tag_maps();
    void build_passes_from_def();
    void validate();
    void destroy_resources();

    void build_pass(const pipeline_pass_definition& pass_def, render_graph::pass_builder& builder);

    renderer* get_renderer() const;
    /// a pass is the size of what it writes
    glm::ivec2 pass_size(const pipeline_pass_definition& pass_def) const;
    bool is_buffer_resource(const std::string_view name) const;

    executor_fn make_executor(const pipeline_pass_definition& pass);

    opt<resource_handle> get_shader_handle(const std::string_view shader_name) const;
    pass_runtime& build_pass_runtime(pass_runtime& runtime, render_pass* pass, const pipeline_pass_definition& pass_def);

    void upload_frame_materials(const render_data& data, resource_handle handle);
    /// nothing for a volume that can not be made this frame (a view with no camera)
    opt<frustum> cull_volume(cull_against against, const render_data& data) const;
    void upload_visible_instances(const render_data& data, resource_handle handle);
    void upload_light_lists(const render_data& data, resource_handle handle);
    const ostd::vector<uint8_t>& packed_blob_for(const material* mat);
  };

}  // namespace other

#endif  // OTHER_RENDERER_RENDERER_RENDER_PIPELINE_HPP