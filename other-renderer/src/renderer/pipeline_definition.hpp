/**
 * \file renderer/pipeline_definition.hpp
 **/
#ifndef OTHER_RENDERER_RENDERER_PIPELINE_DEFINITION_HPP
#define OTHER_RENDERER_RENDERER_PIPELINE_DEFINITION_HPP

#include "core/defines.hpp"
#include "core/value.hpp"

#include "gpu_resource/framebuffer.hpp"
#include "gpu_resource/gpu_buffer.hpp"
#include "gpu_resource/shader.hpp"
#include "gpu_resource/texture.hpp"
#include "renderer/frame_binding_definition.hpp"
#include "renderer/material_layout.hpp"
#include "renderer/render_pass.hpp"
#include "renderer/resource_tag.hpp"
#include "renderer/util/validation_result.hpp"
#include "renderer/view_culling.hpp"

namespace other {

  enum class executor_type : uint32_t {
    DRAW_SCENE,  /// renderer.execute_draw_calls(node)
    FULLSCREEN_QUAD,
    COMPUTE_DISPATCH,
    WINDOW_SIZED_COMPUTE_DISPATCH,
    VOXELIZE,
    NOOP,  /// used for resource transitions that don't issue draw calls or dispatches
    SCRIPT,
  };

  struct pipeline_buffer_definition {
    std::string name;
    gpu_buffer::buf_type type = gpu_buffer::buf_type::UNIFORM_BUFFER;
    gpu_buffer::usage usage = gpu_buffer::usage::DYNAMIC;
    resource_tag tag = resource_tag::none();
  };

  struct pipeline_texture_definition {
    std::string name;
    /// the window's size times the render scale, or the window's size itself when unscaled
    bool use_window_size = true;
    bool unscaled = false;
    /// a texture of the window's size may be that size divided by a whole number, for what
    ///  can be made from fewer pixels: a pass that writes it draws at its size
    uint32_t divide = 1;
    glm::ivec2 fixed_size = { 1080, 720 };
    uint32_t depth = 0;  // For 3D textures, store the depth separately
    texture::tex_type type = texture::tex_type::TEXTURE_2D;
    texture::format format = texture::format::RGBA16F;
    resource_tag tag = resource_tag::none();

    // 0 = full chain, 1 = no mips
    uint32_t mip_levels = 1;
    bool generate_mips = false;

    /// raw as written, resolved in render_pipeline
    opt<std::string> seed_texture_path;

    opt<std::pair<texture::filter, texture::filter>> filters;
    opt<std::tuple<texture::wrap, texture::wrap, texture::wrap>> wraps;
  };

  struct pipeline_shader_definition {
    std::string name;
    std::string vertex_path;
    std::string fragment_path;
    opt<std::string> geometry_path;
    opt<std::string> compute_path;
    ostd::vector<shader::setting> defines;
  };

  struct pipeline_resource_reference {
    std::string resource_name;
    resource_type type;

    std::string uniform_name;  //< for samplerXD uniforms, imageXD uniforms, or bindless resource indexing
    uint32_t binding = 0;
    framebuffer::attachment_type attachment = framebuffer::COLOR;
    uint32_t mip_level = 0;
    access_flags access = access_flags::READ;
  };

  struct pipeline_executor_definition {
    std::string name = "noop";
    ostd::map<std::string, value> params;
  };

  struct pass_uniform_definition {
    std::string pass_name;
    std::string name;
    value val;
  };

  struct pipeline_pass_definition {
    std::string name;
    render_pass::type pass_type = render_pass::RENDER_PASS;
    std::string shader_name;

    bool use_window_size = true;
    glm::ivec2 fixed_size = { 0, 0 };
    bool create_framebuffer = true;
    uint32_t samples = 1;
    opt<glm::vec4> clear_color;

    ostd::vector<pipeline_resource_reference> inputs;
    ostd::vector<pipeline_resource_reference> outputs;
    pipeline_executor_definition executor;

    ostd::vector<std::string> depends_on;
    ostd::vector<frame_binding_definition> bindings;

    ostd::map<natural_t, pass_uniform_definition> uniforms;  //< FNV(pass_name + "." + name) -> value

    // for passes that need to run multiple times per frame, i.e cascaded shadow maps
    uint32_t iterations_per_frame = 1;

    framebuffer::clear_mask_bit clear_flags = framebuffer::ALL_BITS;
    bool override_fb_clear = false;
  };

  /// what a pipeline's file says as its 'version'. 2: a draw's instances are one list for the
  ///  frame (instance_buffer, material_buffer) and no longer blocks filled for each draw
  constexpr uint32_t kPipelineFormatVersion = 2;

  struct pipeline_definition {
    std::string name = "unnamed";
    uint32_t version = kPipelineFormatVersion;

    std::string display_texture_name;

    ostd::vector<pipeline_buffer_definition> buffers;
    ostd::vector<pipeline_texture_definition> textures;
    ostd::vector<pipeline_shader_definition> shaders;
    ostd::vector<pipeline_pass_definition> passes;

    /// the material block this pipeline's shaders read (its material-layout);
    ///  materials are layout-agnostic value bags packed against this at bind time
    opt<material_layout> materials;

    /// if non-empty, assert these tags are present before marking valid
    ostd::vector<resource_tag> required_tags;

    // source file of pipeline, empty if built in code
    filepath source_path;
  };

  /// what a pass's draws are tested against. NOTHING for a pass that does not bind the
  ///  frame's visible list: it draws every instance, as a file written before the list
  ///  does. by_executor: what the pass's executor draws for, when it is no shadow map's
  cull_against pass_cull_volume(const pipeline_definition& pipeline, const pipeline_pass_definition& pass, cull_against by_executor = cull_against::VIEW);

  /// true for the pass that draws the sun's shadow map: the one that writes the texture
  ///  some pass reads as OE_shadow_map. it is run once a cascade (its iterations)
  bool writes_sun_shadow_map(const pipeline_definition& pipeline, const pipeline_pass_definition& pass);

  /// true for the pass that draws the lamps' shadow maps: the one that writes the texture
  ///  some pass reads as OE_light_shadow_map. it is run once a lamp that has a map
  bool writes_light_shadow_map(const pipeline_definition& pipeline, const pipeline_pass_definition& pass);

  /// true for a pass that makes the sky's light: one that writes a texture some pass reads
  ///  as OE_sky_cube or OE_sky_round_cube. it is run when the sky is another one, not each
  ///  frame. a file with no such pass is lit by the sky's three colours summed
  bool writes_sky_light(const pipeline_definition& pipeline, const pipeline_pass_definition& pass);
  /// whether a pass writes the cube a reflection probe's six faces are taken into, and
  ///  whether it writes the probes' light that the shading reads
  bool writes_probe_capture(const pipeline_definition& pipeline, const pipeline_pass_definition& pass);
  bool writes_probe_light(const pipeline_definition& pipeline, const pipeline_pass_definition& pass);
  /// whether it writes the light of the grid's probes
  bool writes_grid_light(const pipeline_definition& pipeline, const pipeline_pass_definition& pass);

  /// true when the pass reads a texture under the name
  bool reads_texture_as(const pipeline_pass_definition& pass, const std::string_view read_as);

  executor_type executor_type_from_string(const std::string_view str);
  shader::compute_barrier_type compute_barrier_type_from_string(const std::string_view str);
  std::string_view executor_type_to_string(executor_type type);
  gpu_buffer::buf_type buffer_type_from_binding(binding_type type);

  resource_tag resource_tag_from_string(const std::string_view str);

  /// a pipeline is a file of declarations, read by what set_pipeline_declarations_reader
  ///  was given. a definition with no name when the file is none the renderer takes
  pipeline_definition read_pipeline_definition_from_file(const filepath& path);

  /// reads a pipeline from a file of declarations; a definition with no name when it cannot
  using pipeline_declarations_reader = pipeline_definition (*)(const filepath& path);
  /// the renderer cannot read a file of declarations itself: the command language is above
  ///  it. whatever starts the engine says how
  void set_pipeline_declarations_reader(pipeline_declarations_reader reader);
  pipeline_definition get_empty_pipeline();

  detail::validation_result validate_pipeline_definition(const pipeline_definition& def);

}  // namespace other

#endif  // OTHER_RENDERER_RENDERER_PIPELINE_DEFINITION_HPP