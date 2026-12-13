/**
 * \file renderer/backends/opengl_api.hpp
 */
#ifndef OTHER_RENDERER_RENDERER_BACKENDS_OPENGL_API_HPP
#define OTHER_RENDERER_RENDERER_BACKENDS_OPENGL_API_HPP

#include <array>
#include <string>

#include "gpu_resource/framebuffer.hpp"
#include "gpu_resource/gpu_buffer.hpp"
#include "gpu_resource/mesh.hpp"
#include "gpu_resource/renderer_resource.hpp"
#include "gpu_resource/shader.hpp"
#include "gpu_resource/texture.hpp"
#include "model/vertex.hpp"
#include "renderer/rendering_api.hpp"

namespace other {

  class opengl_api final : public rendering_api {
   public:
    opengl_api() : rendering_api() {}
    virtual ~opengl_api() override;

    void on_initialize(scope<window_manager>& window_mgr) override;
    void on_shutdown(scope<window_manager>& window_mgr) override;

    void initialize_ui_context() override;
    void shutdown_ui_context() override;

    void handle_event(SDL_Event* event) override;

    void set_clear_color(const glm::vec4& color) override;
    void set_clear_depth(float depth) override;
    void set_clear_stencil(uint32_t stencil) override;

    void debug_group_begin(const std::string_view name) override;
    void debug_group_end() override;

    void on_begin_frame(scope<window_manager>& window_mgr) override;
    void on_end_frame(scope<window_manager>& window_mgr) override;

    void begin_pass(const pass_begin_info& info) override;
    void end_pass() override;

    void bind_set(uint32_t set_index, std::span<const binding_record> records) override;
    void set_dynamic_offsets(uint32_t, std::span<const uint32_t>) override;

    void execute_draw_call(render_polygon_mode render_state, mesh::primitive_type draw_mode, const draw_call& call) override;
    void end_draw_calls() override;

    void set_viewport(int32_t x, int32_t y, int32_t width, int32_t height) override;
    void clear_viewport(const glm::vec4& clear_color, uint32_t clear_mask) override;
    void set_color_mask(bool enabled_or_disabled) override;
    void set_depth_mask(bool enabled_or_disabled) override;
    void set_depth_test(bool enabled_or_disabled) override;
    void set_blending(bool enabled_or_disabled) override;
    void set_additive_blending(bool enabled_or_disabled) override;
    void set_face_culling(bool cull_back_faces, bool clockwise_front) override;
    void set_stencil_test(bool enabled) override;

    void memory_barrier(shader::compute_barrier_type bits) override;

    void set_polygon_mode(render_polygon_mode mode) override;
    void set_stencil_func(stencil_func func, int32_t ref, uint32_t mask) override;
    void set_stencil_op(stencil_op sfail, stencil_op dpfail, stencil_op dppass) override;
    void set_stencil_mask(uint32_t mask) override;
    void set_depth_func(depth_func func) override;

    void begin_ui_frame_backend_newframe() override;
    void end_ui_frame_backend_draw_data() override;

    void bind_shader_resource(const resource_handle& handle) override;
    void unbind_shader_resource(const resource_handle& handle) override;
    void compile_and_attach_source(const resource_handle& handle, const std::string_view source, shader::source_type type) override;
    void finalize_shader(const resource_handle& handle) override;
    void dispatch_shader(const resource_handle& handle, const glm::ivec3& group_dims, shader::compute_barrier_type barrier_type) override;

    void bind_texture_resource(const resource_handle& handle, uint32_t index, bool as_srgb) override;
    void unbind_texture_resource(const resource_handle& handle, uint32_t index) override;
    void set_texture_anisotropy(const resource_handle& handle, float samples) override;
    void set_texture_filter(const resource_handle& handle, texture::filter min_filter, texture::filter mag_filter) override;
    void set_texture_wrap_mode(const resource_handle& handle, texture::wrap wrap_s, texture::wrap wrap_t = texture::wrap::CLAMP_TO_EDGE, texture::wrap wrap_r = texture::wrap::CLAMP_TO_EDGE) override;
    void upload_texture(const resource_handle& handle, texture::tex_type type, texture::format format, uint32_t mip_levels, bool generate_mipmaps, const glm::ivec2& img_size, uint32_t depth, void* data, size_t data_size) override;
    void update_texture(const resource_handle& handle, texture::tex_type type, texture::format format, const glm::ivec4& rect, bool generate_mipmaps, const void* data, size_t data_size) override;
    void bind_image(const resource_handle& handle, uint32_t index, uint32_t level, bool layered, int32_t layer, texture::format frmt, access_flags flags) override;
    void* get_texture_gpu_resource(const resource_handle& handle) override;
    void make_texture_mips(const resource_handle& handle) override;
    void blit_texture(const blit_data& src, const blit_data& dest, const glm::ivec3& size) override;
    void copy_texture_scaled(const resource_handle& src, const glm::ivec4& src_rect, const resource_handle& dest, bool flip_rows) override;
    void copy_texture_into(const resource_handle& src, const resource_handle& dest, const glm::ivec4& dest_rect) override;
    void clear_texture(const resource_handle& handle, const glm::vec4& color) override;
    uint64_t begin_texture_read(const resource_handle& src, const glm::ivec2& size, texture_read_as as, bool flip_rows) override;
    bool shader_built(const resource_handle& handle) override;
    void follow_shader(const resource_handle& shader) override;
    void use_shader_twin(const resource_handle& followed, const resource_handle& twin) override;
    texture_read_state take_texture_read(uint64_t read, std::span<uint8_t> into) override;
    void drop_texture_read(uint64_t read) override;
    void present_texture(const resource_handle& handle) override;

    void bind_buffer_resource(const resource_handle& handle, gpu_buffer::buf_type type) override;
    void unbind_buffer_resource(const resource_handle& handle) override;
    void bind_shader_buffer_resource(const resource_handle& handle, const resource_handle& shader_handle, const std::string_view name, uint32_t binding_point, gpu_buffer::buf_type buffer_type) override;
    ostd::vector<std::string> shader_block_names(const resource_handle& shader_handle) override;
    void buffer_data(const resource_handle& handle, uint32_t binding_point, const void* data, size_t size) override;
    void buffer_range(const resource_handle& handle, uint32_t binding_point, size_t start, size_t size, const void* data) override;

    void bind_mesh_resource(const resource_handle& handle) override;
    void unbind_mesh_resource(const resource_handle& handle) override;
    void set_mesh_vertex_attributes(const resource_handle& handle, const std::span<const vertex_attribute> attributes) override;
    void draw_mesh(const resource_handle& handle, mesh::primitive_type prim_type, size_t vertex_count, size_t index_count = 0, mesh::attribute_type index_type = mesh::UNSIGNED_BYTE) override;
    void draw_mesh_part(const resource_handle& handle, mesh::primitive_type prim_type, size_t first_index, size_t index_count, size_t base_vertex) override;
    void draw_mesh_range(const resource_handle& handle, mesh::primitive_type prim_type, size_t first_vertex, size_t vertex_count) override;
    void draw_mesh_instanced(const resource_handle& handle, const draw_call& call) override;

    void bind_framebuffer_resource(const resource_handle& handle, bool clear = true) override;
    void unbind_framebuffer_resource(const resource_handle& handle) override;
    void framebuffer_texture_2d(const resource_handle& handle, const resource_handle& texture, framebuffer::attachment_type type, uint32_t mip_level, uint32_t color_attachment_index = 0) override;
    void finalize_framebuffer(const resource_handle& handle) override;

    void set_shader_uniform(const resource_handle& shader, const std::string_view name, int8_t value) override;
    void set_shader_uniform(const resource_handle& shader, const std::string_view name, uint8_t value) override;
    void set_shader_uniform(const resource_handle& shader, const std::string_view name, int16_t value) override;
    void set_shader_uniform(const resource_handle& shader, const std::string_view name, uint16_t value) override;
    void set_shader_uniform(const resource_handle& shader, const std::string_view name, int32_t value) override;
    void set_shader_uniform(const resource_handle& shader, const std::string_view name, uint32_t value) override;
    void set_shader_uniform(const resource_handle& shader, const std::string_view name, int64_t value) override;
    void set_shader_uniform(const resource_handle& shader, const std::string_view name, uint64_t value) override;
    void set_shader_uniform(const resource_handle& shader, const std::string_view name, real_t value) override;
    void set_shader_uniform(const resource_handle& shader, const std::string_view name, const glm::vec2& value) override;
    void set_shader_uniform(const resource_handle& shader, const std::string_view name, const glm::vec3& value) override;
    void set_shader_uniform(const resource_handle& shader, const std::string_view name, const glm::vec4& value) override;
    void set_shader_uniform(const resource_handle& shader, const std::string_view name, const glm::mat4& value, bool transpose = false) override;


   protected:
    vsync_mode on_set_vsync(vsync_mode wanted) override;

   private:
    /// the GPU's time for a frame's drawing: a query a frame, read some frames on, when
    ///  asking for it does not make the frame wait
    constexpr static size_t kFrameTimers = 4;
    std::array<uint32_t, kFrameTimers> frame_timers = {};
    size_t frame_timer_at = 0;
    uint64_t frame_timers_begun = 0;
    bool frame_timer_open = false;
    /// the vertex array execute_draw_call left bound, 0 for none
    uint32_t drawn_vertex_array = 0;

    ostd::map<natural_t, uint32_t> gpu_resources;
    ostd::map<natural_t, resource_type> resource_types;
    ostd::map<natural_t, ostd::vector<uint32_t>> in_process_resources;

    ostd::map<natural_t, shader> shader_resources;
    struct uniform_key {
      natural_t resource_id;
      natural_t uniform_hash;

      constexpr auto operator<=>(const uniform_key&) const = default;
    };
    /// where a uniform is in its shader, and the type the shader declared it with
    struct kept_uniform {
      uint32_t location = 0;
      uint32_t type = 0;
    };
    ostd::map<uniform_key, kept_uniform> shader_uniforms;

    ostd::map<natural_t, texture> texture_resources;
    /// a second view of a texture's storage that reads it as sRGB, made when the texture
    ///  is first bound as a colour. 0: it can have none (not rgba8, or not flat)
    ostd::map<natural_t, uint32_t> srgb_views;
    uint32_t srgb_view_of(natural_t id, uint32_t texture_id, const texture& text);
    /// a view samples by its own settings, so one made before they changed is let go
    void drop_srgb_view(natural_t id);
    ostd::map<natural_t, cube_map> cube_map_resources;
    ostd::map<natural_t, std::array<uint32_t, cube_map::kCubeFaces>> cube_map_faces;

    struct block_binding_key {
      natural_t shader_id;
      natural_t name_hash;
      gpu_buffer::buf_type buffer_type;

      constexpr auto operator<=>(const block_binding_key&) const = default;
    };
    struct block_binding {
      uint32_t block_index;
      uint32_t binding_point;
    };
    /// GL_INVALID_INDEX = block absent from program (memoized)
    ostd::map<block_binding_key, block_binding> shader_block_bindings;
    ostd::map<natural_t, gpu_buffer> buffer_resources;

    ostd::map<natural_t, mesh> mesh_resources;

    ostd::map<natural_t, framebuffer> framebuffer_resources;
    ostd::map<natural_t, uint32_t> framebuffer_renderbuffers;
    ostd::map<natural_t, uint32_t> framebuffer_msaa_fbos;
    ostd::map<natural_t, ostd::vector<uint32_t>> framebuffer_msaa_color_rbs;
    ostd::map<natural_t, uint32_t> framebuffer_msaa_depth_rbs;
    natural_t current_pass_framebuffer_id = 0;
    uint32_t present_framebuffer = 0;
    /// what a scaled copy is read from and written to, and the texture it is made
    ///  smaller in by halves on the way, kept from one copy to the next
    uint32_t scaled_read_framebuffer = 0;
    uint32_t scaled_draw_framebuffer = 0;
    uint32_t scaled_scratch_texture = 0;
    glm::ivec3 scaled_scratch_size = { 0, 0, 0 };  //< width, height, levels

    /// a texture's pixels on their way back: the buffer they were asked into, and the
    ///  fence put after the asking, which is passed once the GPU has done it
    struct texture_read {
      uint32_t buffer = 0;
      void* fence = nullptr;
      size_t bytes = 0;
    };
    ostd::map<uint64_t, texture_read> texture_reads;
    uint64_t last_texture_read = 0;

    /// a value a followed shader was given, by the call it was given through, and the
    ///  count of the shader's changes when it last became another
    struct followed_value {
      enum class kind : uint8_t { WHOLE,
                                  FLOAT,
                                  VEC2,
                                  VEC3,
                                  VEC4,
                                  MAT4,
                                  MAT4_TRANSPOSED };
      std::string name;
      kind as = kind::WHOLE;
      int64_t whole = 0;
      std::array<float, 16> numbers{};
      uint64_t changed = 0;
    };
    struct followed_block {
      std::string name;
      uint32_t binding_point = 0;
      gpu_buffer::buf_type buffer_type = gpu_buffer::buf_type::UNIFORM_BUFFER;
      uint64_t changed = 0;
    };
    struct followed_shader {
      ostd::map<natural_t, followed_value> values;
      ostd::map<natural_t, followed_block> blocks;
      uint64_t changes = 0;
      /// each twin's count of the changes it has been given
      ostd::map<natural_t, uint64_t> given;
    };
    ostd::map<natural_t, followed_shader> followed_shaders;
    ostd::set<natural_t> unbuilt_shaders;
    /// kept before the shader is asked where the value goes: a twin may read one that
    ///  the followed shader itself does not
    void keep_followed(const resource_handle& shader, const std::string_view name, followed_value::kind as, int64_t whole, std::span<const float> numbers);
    /// what a read at another size, or the other way up, is brought to first: one of
    ///  bytes, one of floats and one of depth, kept from one read to the next
    std::array<uint32_t, 3> read_scratch_textures = { 0, 0, 0 };
    std::array<glm::ivec2, 3> read_scratch_sizes = { glm::ivec2{ 0, 0 }, glm::ivec2{ 0, 0 }, glm::ivec2{ 0, 0 } };
    std::array<uint32_t, 3> read_scratch_formats = { 0, 0, 0 };
    uint32_t depth_read_framebuffer = 0;
    uint32_t depth_draw_framebuffer = 0;

    int32_t get_gpu_api_window_flags() const override;

    framebuffer* create_framebuffer_resource(const resource_handle& handle, resource_type type) override;
    void destroy_framebuffer_resource(const resource_handle& handle) override;

    mesh* create_mesh_resource(const resource_handle& handle, resource_type type) override;
    void destroy_mesh_resource(const resource_handle& handle) override;

    gpu_buffer* create_buffer_resource(const resource_handle& handle, resource_type type) override;
    void destroy_buffer_resource(const resource_handle& handle) override;

    texture* create_texture_resource(const resource_handle& handle, resource_type type) override;
    void destroy_texture_resource(const resource_handle& handle) override;

    cube_map* create_cube_map_resource(const resource_handle& handle, resource_type type) override;
    void destroy_cube_map_resource(const resource_handle& handle) override;

    shader* create_shader_resource(const resource_handle& handle, resource_type type) override;
    void destroy_shader_resource(const resource_handle& handle) override;

    int32_t get_gl_access_flags(access_flags flags) const;

    int32_t get_gl_render_polygon_mode(render_polygon_mode mode) const;
    int32_t get_gl_stencil_func(stencil_func func) const;
    int32_t get_gl_stencil_op(stencil_op op) const;
    int32_t get_gl_depth_func(depth_func func) const;

    int32_t get_gl_texture_type(texture::tex_type type) const;
    int32_t get_gl_texture_format(texture::format format) const;
    int32_t get_gl_texture_channel_format(texture::format format) const;
    int32_t get_gl_texture_format_type(texture::format format) const;
    int32_t get_gl_texture_filter(texture::filter filter) const;
    int32_t get_gl_texture_wrap_mode(texture::wrap wrap) const;
    bool format_supports_auto_mipgen(texture::format f) const;

    int32_t get_gl_buffer_type(gpu_buffer::buf_type type) const;
    int32_t get_gl_buffer_usage(gpu_buffer::usage usage) const;
    // int32_t get_gl_buffer_access(gpu_buffer::access access) const;

    int32_t get_gl_barrier_mask(shader::compute_barrier_type barrier_type) const;

    int32_t get_gl_attr_type(mesh::attribute_type type) const;
    int32_t get_gl_attr_size(mesh::attribute_type type) const;
    int32_t get_gl_prim_type(mesh::primitive_type type) const;

    int32_t get_gl_fb_attachment_type(framebuffer::attachment_type type) const;
    int32_t get_gl_clear_bits(int32_t mask) const;

    void build_msaa_framebuffer(const resource_handle& handle, const framebuffer& fb);
    void resolve_msaa_framebuffer(natural_t fb_id);
    uint32_t clamp_sample_count(uint32_t requested) const;

    int32_t get_resource_handle(natural_t id) const;
    kept_uniform find_shader_uniform(const resource_handle& shader, const std::string_view name);
    uint32_t get_shader_uniform_location(const resource_handle& shader, const std::string_view name);
    void set_integer_uniform(const resource_handle& shader, const std::string_view name, int64_t value);
    void ensure_block_binding(const resource_handle& shader_handle, const std::string_view name, uint32_t binding_point, gpu_buffer::buf_type buffer_type);
  };

}  // namespace other

#endif  // OTHER_RENDERER_RENDERER_BACKENDS_OPENGL_API_HPP