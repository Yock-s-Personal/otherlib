/**
 * \file renderer/rendering_api.hpp
 **/
#ifndef OTHER_RENDERER_RENDERER_RENDERING_API_HPP
#define OTHER_RENDERER_RENDERER_RENDERING_API_HPP

#include <map>
#include <span>
#include <string>

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_video.h>
#include <glm/glm.hpp>

#include "core/scope.hpp"

#include "gpu_resource/cube_map.hpp"
#include "gpu_resource/framebuffer.hpp"
#include "gpu_resource/gpu_buffer.hpp"
#include "gpu_resource/mesh.hpp"
#include "gpu_resource/renderer_resource.hpp"
#include "gpu_resource/shader.hpp"
#include "gpu_resource/texture.hpp"
#include "model/vertex.hpp"
#include "renderer/draw_command.hpp"
#include "renderer/pipeline_definition.hpp"
#include "renderer/render_pass.hpp"
#include "renderer/window_manager.hpp"

namespace other {

  struct pass_begin_info {
    opt<resource_handle> framebuffer;  // none = swapchain
    std::string pass_name;
    glm::ivec2 render_area_size;
    opt<glm::vec4> clear_color;
    opt<float> clear_depth;
    render_pass::type pass_type;
  };

  struct binding_record {
    uint32_t binding_point;
    binding_type type;
    resource_handle handle;
    size_t offset = 0;  // where a ranged bind begins
    size_t size = 0;    // 0 = whole resource
  };

  struct blit_data {
    resource_handle handle;
    uint32_t level;
    uint32_t x;
    uint32_t y;
    uint32_t z;
  };

  /// how a frame waits for the display: not at all, for each of its refreshes, or for a
  ///  refresh unless the frame is already late
  enum class vsync_mode : uint8_t {
    OFF,
    ON,
    ADAPTIVE,
  };
  /// `off`, `on`, `adaptive`, as a config file and a log say them
  opt<vsync_mode> vsync_mode_from_word(const std::string_view word);
  std::string_view vsync_mode_word(vsync_mode mode);

  /// what a texture's pixels are brought back as: four bytes a pixel, or the first of a
  ///  pixel's numbers as a float, which is all a depth texture can be read as
  enum class texture_read_as : uint8_t {
    BYTES,
    FLOATS,
  };

  enum class texture_read_state : uint8_t {
    WAITING,
    CAME,
    GONE,
  };

  class rendering_api {
   public:
    rendering_api() = default;
    virtual ~rendering_api() {
      window_mgr = nullptr;
    }

    SDL_Window* window_handle();
    void* get_context_handle();

    void initialize(scope<window_manager> window_mgr);
    void shutdown();

    scope<window_manager>& get_window_manager() {
      return window_mgr;
    }

    uint32_t full_mip_chain_count(const glm::ivec2& size, texture::tex_type type, uint32_t depth) const;

    /// why drawing could not start, in words for whoever runs the program: empty where it
    ///  did. nothing of the api is to be used when it is not
    const std::string& start_failure() const { return why_not_started; }

    /// answers what took: ADAPTIVE is ON where the driver has no such thing
    vsync_mode set_vsync(vsync_mode wanted);
    vsync_mode vsync() const { return waits_for_display; }

    virtual void on_initialize(scope<window_manager>& window_mgr) = 0;
    virtual void on_shutdown(scope<window_manager>& window_mgr) = 0;
    void verify_shutdown();

    void destroy_windows();

    virtual void initialize_ui_context() = 0;
    virtual void shutdown_ui_context() = 0;

    virtual void handle_event(SDL_Event* event) = 0;

    virtual void set_clear_color(const glm::vec4& color) = 0;
    virtual void set_clear_depth(float depth) = 0;
    virtual void set_clear_stencil(uint32_t stencil) = 0;

    void begin_frame();
    void end_frame();

    virtual void debug_group_begin(const std::string_view name) = 0;
    virtual void debug_group_end() = 0;

    virtual void on_begin_frame(scope<window_manager>& window_mgr) = 0;
    virtual void on_end_frame(scope<window_manager>& window_mgr) = 0;

    virtual void begin_pass(const pass_begin_info& info) = 0;
    virtual void end_pass() = 0;

    virtual void bind_set(uint32_t set_index, std::span<const binding_record> records) = 0;
    virtual void set_dynamic_offsets(uint32_t set_index, std::span<const uint32_t> offsets) = 0;

    /// leaves its mesh bound, so a run of draws of one mesh binds it once: end_draw_calls
    ///  after the last of a run, before anything else binds or builds a mesh
    virtual void execute_draw_call(render_polygon_mode render_state, mesh::primitive_type draw_mode, const draw_call& call) = 0;
    virtual void end_draw_calls() = 0;

    virtual void set_viewport(int32_t x, int32_t y, int32_t width, int32_t height) = 0;
    virtual void clear_viewport(const glm::vec4& clear_color, uint32_t clear_mask) = 0;
    virtual void set_color_mask(bool enabled_or_disabled) = 0;
    virtual void set_depth_mask(bool enabled_or_disabled) = 0;
    virtual void set_depth_test(bool enabled_or_disabled) = 0;
    /// standard alpha blending (src_alpha, one_minus_src_alpha); disabled by default
    virtual void set_blending(bool enabled_or_disabled) = 0;
    /// what is drawn is added to what is there, whole: what a pass that sums its draws up
    ///  wants, where set_blending lays each over the last
    virtual void set_additive_blending(bool enabled_or_disabled) = 0;
    /// whether a face that is turned away is left out, and which way round a face's corners
    ///  go when it is turned towards the eye: counter-clockwise, or clockwise for a mesh
    ///  that is drawn mirrored. neither is on by default
    virtual void set_face_culling(bool cull_back_faces, bool clockwise_front) = 0;

    virtual void memory_barrier(shader::compute_barrier_type bits) = 0;

    virtual void set_polygon_mode(render_polygon_mode mode) = 0;
    virtual void set_stencil_func(stencil_func func, int32_t ref, uint32_t mask) = 0;
    virtual void set_stencil_test(bool enabled) = 0;
    virtual void set_stencil_op(stencil_op sfail, stencil_op dpfail, stencil_op dppass) = 0;
    virtual void set_stencil_mask(uint32_t mask) = 0;
    virtual void set_depth_func(depth_func func) = 0;

    void begin_ui_frame();
    void end_ui_frame();

    virtual void begin_ui_frame_backend_newframe() = 0;
    virtual void end_ui_frame_backend_draw_data() = 0;

    virtual void bind_shader_resource(const resource_handle& handle) = 0;
    virtual void unbind_shader_resource(const resource_handle& handle) = 0;
    virtual void compile_and_attach_source(const resource_handle& handle, const std::string_view source, shader::source_type type) = 0;
    virtual void finalize_shader(const resource_handle& handle) = 0;
    /// false for a shader whose build failed: nothing is to be drawn with it
    virtual bool shader_built(const resource_handle& handle) { return true; }
    /// from here on the values the shader is given, and the buffers it is attached to, are
    ///  remembered, so that a twin of it can be given the same. a pass's shader, where a
    ///  material's own shader may stand in for it
    virtual void follow_shader(const resource_handle& shader) {}
    /// the twin is made the shader that draws, and is given what the one it follows has
    ///  been given since the twin last drew. the followed one is bound again by the caller
    virtual void use_shader_twin(const resource_handle& followed, const resource_handle& twin) {}
    virtual void dispatch_shader(const resource_handle& handle, const glm::ivec3& group_dims, shader::compute_barrier_type barrier_type) = 0;

    /// as_srgb: its bytes are read as sRGB, where it is a flat texture of four channels
    ///  of eight bits; any other is bound as it is
    virtual void bind_texture_resource(const resource_handle& handle, uint32_t index, bool as_srgb = false) = 0;
    virtual void unbind_texture_resource(const resource_handle& handle, uint32_t index) = 0;
    /// samples taken along a surface seen at a slant, from 1 (none) to what the card has
    virtual void set_texture_anisotropy(const resource_handle& handle, float samples) = 0;
    virtual void set_texture_filter(const resource_handle& handle, texture::filter min_filter, texture::filter mag_filter) = 0;
    virtual void set_texture_wrap_mode(const resource_handle& handle, texture::wrap wrap_s, texture::wrap wrap_t = texture::wrap::CLAMP_TO_EDGE, texture::wrap wrap_r = texture::wrap::CLAMP_TO_EDGE) = 0;
    virtual void upload_texture(const resource_handle& handle, texture::tex_type type, texture::format format, uint32_t mip_levels, bool generate_mipmaps, const glm::ivec2& img_size, uint32_t depth, void* data, size_t data_size) = 0;
    /// writes a rectangle (x, y, width, height) of a texture that has its storage, from the
    ///  rectangle's own pixels row by row, and makes its mipmaps again when asked
    virtual void update_texture(const resource_handle& handle, texture::tex_type type, texture::format format, const glm::ivec4& rect, bool generate_mipmaps, const void* data, size_t data_size) = 0;
    virtual void bind_image(const resource_handle& handle, uint32_t index, uint32_t level, bool layered, int32_t layer = 0, texture::format frmt = texture::format::RGBA32F, access_flags flags = access_flags::READ_WRITE) = 0;
    virtual void* get_texture_gpu_resource(const resource_handle& handle) = 0;
    /// a texture's smaller levels made from its largest, after a pass wrote that
    virtual void make_texture_mips(const resource_handle& handle) = 0;
    virtual void blit_texture(const blit_data& src, const blit_data& dest, const glm::ivec3& size) = 0;
    /// copies a rectangle of one texture (x, y, width, height, in its pixels) over the
    ///  whole of another of another size, smoothly: a small picture of a large one. the
    ///  one written to is RGBA8, and its mipmaps are made again. flip_rows turns a drawn
    ///  picture, whose first row is its lowest, into what an image file's texture is
    virtual void copy_texture_scaled(const resource_handle& src, const glm::ivec4& src_rect, const resource_handle& dest, bool flip_rows = false) = 0;
    /// the whole of one texture's picture brought to a rectangle of another's (x and y
    ///  from its first row, width, height), whatever their sizes. a backend that has none
    ///  copies nothing
    virtual void copy_texture_into(const resource_handle& src, const resource_handle& dest, const glm::ivec4& dest_rect) {}
    /// every pixel of a texture's first level made the one colour
    virtual void clear_texture(const resource_handle& handle, const glm::vec4& color) {}
    /// begins bringing a texture's first level back at a size, its rows the other way up
    ///  or not, with no frame waiting for it. the number it is taken by; 0 where it could
    ///  not begin, which is every time for a backend that has none
    virtual uint64_t begin_texture_read(const resource_handle& src, const glm::ivec2& size, texture_read_as as, bool flip_rows) { return 0; }
    /// CAME once, the pixels in `into` (four bytes a pixel of the size asked) and the read
    ///  let go. WAITING until the GPU has done it, which is a frame or two
    virtual texture_read_state take_texture_read(uint64_t read, std::span<uint8_t> into) { return texture_read_state::GONE; }
    virtual void drop_texture_read(uint64_t read) {}
    virtual void present_texture(const resource_handle& handle) = 0;

    virtual void bind_buffer_resource(const resource_handle& handle, gpu_buffer::buf_type type) = 0;
    virtual void unbind_buffer_resource(const resource_handle& handle) = 0;
    virtual void bind_shader_buffer_resource(const resource_handle& handle, const resource_handle& shader_handle, const std::string_view name, uint32_t binding_point, gpu_buffer::buf_type buffer_type) = 0;
    /// the uniform and storage blocks of a linked shader. one it declares and never
    ///  reads is among them wherever the API keeps it, which for std140 blocks it does
    virtual ostd::vector<std::string> shader_block_names(const resource_handle& shader_handle) = 0;
    virtual void buffer_data(const resource_handle& handle, uint32_t binding_point, const void* data, size_t size) = 0;
    virtual void buffer_range(const resource_handle& handle, uint32_t binding_point, size_t start, size_t size, const void* data) = 0;

    virtual void bind_mesh_resource(const resource_handle& handle) = 0;
    virtual void unbind_mesh_resource(const resource_handle& handle) = 0;
    virtual void set_mesh_vertex_attributes(const resource_handle& handle, const std::span<const vertex_attribute> attributes) = 0;
    virtual void draw_mesh(const resource_handle& handle, mesh::primitive_type prim_type, size_t vertex_count, size_t index_count = 0, mesh::attribute_type index_type = mesh::UNSIGNED_BYTE) = 0;
    /// a run of a mesh's indices, each counted from base_vertex: one part of a model
    virtual void draw_mesh_part(const resource_handle& handle, mesh::primitive_type prim_type, size_t first_index, size_t index_count, size_t base_vertex) = 0;
    /// a run of a mesh's vertices, with no indices: what is kept in one buffer and drawn
    ///  in parts, each with its own texture
    virtual void draw_mesh_range(const resource_handle& handle, mesh::primitive_type prim_type, size_t first_vertex, size_t vertex_count) = 0;
    virtual void draw_mesh_instanced(const resource_handle& handle, const draw_call& call) = 0;

    virtual void bind_framebuffer_resource(const resource_handle& handle, bool clear = true) = 0;
    virtual void unbind_framebuffer_resource(const resource_handle& handle) = 0;
    virtual void framebuffer_texture_2d(const resource_handle& handle, const resource_handle& texture, framebuffer::attachment_type type, uint32_t mip_level, uint32_t color_attachment_index = 0) = 0;
    virtual void finalize_framebuffer(const resource_handle& handle) = 0;

    virtual void set_shader_uniform(const resource_handle& shader, const std::string_view name, int8_t value) = 0;
    virtual void set_shader_uniform(const resource_handle& shader, const std::string_view name, uint8_t value) = 0;
    virtual void set_shader_uniform(const resource_handle& shader, const std::string_view name, int16_t value) = 0;
    virtual void set_shader_uniform(const resource_handle& shader, const std::string_view name, uint16_t value) = 0;
    virtual void set_shader_uniform(const resource_handle& shader, const std::string_view name, int32_t value) = 0;
    virtual void set_shader_uniform(const resource_handle& shader, const std::string_view name, uint32_t value) = 0;
    virtual void set_shader_uniform(const resource_handle& shader, const std::string_view name, int64_t value) = 0;
    virtual void set_shader_uniform(const resource_handle& shader, const std::string_view name, uint64_t value) = 0;
    virtual void set_shader_uniform(const resource_handle& shader, const std::string_view name, real_t value) = 0;
    virtual void set_shader_uniform(const resource_handle& shader, const std::string_view name, const glm::vec2& value) = 0;
    virtual void set_shader_uniform(const resource_handle& shader, const std::string_view name, const glm::vec3& value) = 0;
    virtual void set_shader_uniform(const resource_handle& shader, const std::string_view name, const glm::vec4& value) = 0;
    virtual void set_shader_uniform(const resource_handle& shader, const std::string_view name, const glm::mat4& value, bool transpose = false) = 0;


    resource_handle create_resource(const std::string_view name, resource_type type);
    void destroy_resource(const resource_handle& handle);

    uint32_t get_reference_count(const resource_handle& handle) const;

    void set_resource_name(const resource_handle& handle, const std::string_view name);

    bool resource_exists(const resource_handle& handle);

    template <typename T>
    T* get_resource_as(const resource_handle& handle) {
      return (T*)get_resource(handle.id);
    }
    resource* get_resource(natural_t id);
    std::string get_resource_name(const resource_handle& handle) const;

   protected:
    /// misnamed: this is always an SDL_Window*, never a native handle; some rendering APIs may want
    ///  to manage windows themselves, complicating a shared window-manager interface (incl. multi-window)
    SDL_Window* native_window();
    void set_gpu_context(void* context);

    void* get_gpu_context() const;

    glm::vec3 get_clear_color() const;
    void override_clear_color(const glm::vec3& color);
    void override_clear_depth(float depth);
    void override_clear_stencil(uint32_t stencil);

    glm::ivec2 get_window_size() const;
    void set_window_size(const glm::ivec2& size);

    void increment_resource_reference(const resource_handle& handle);
    void decrement_resource_reference(const resource_handle& handle);

    inline natural_t get_next_resource_id() {
      static natural_t next_id = 0;
      /// start at 1
      return ++next_id;
    }

    virtual int32_t get_gpu_api_window_flags() const = 0;

    void fail_start(std::string why);
    /// what took, which is what was there before where nothing could be set
    virtual vsync_mode on_set_vsync(vsync_mode wanted) = 0;

    virtual framebuffer* create_framebuffer_resource(const resource_handle& handle, resource_type type) = 0;
    virtual void destroy_framebuffer_resource(const resource_handle& handle) = 0;

    virtual mesh* create_mesh_resource(const resource_handle& handle, resource_type type) = 0;
    virtual void destroy_mesh_resource(const resource_handle& handle) = 0;

    virtual gpu_buffer* create_buffer_resource(const resource_handle& handle, resource_type type) = 0;
    virtual void destroy_buffer_resource(const resource_handle& handle) = 0;

    virtual texture* create_texture_resource(const resource_handle& handle, resource_type type) = 0;
    virtual void destroy_texture_resource(const resource_handle& handle) = 0;

    virtual cube_map* create_cube_map_resource(const resource_handle& handle, resource_type type) = 0;
    virtual void destroy_cube_map_resource(const resource_handle& handle) = 0;

    virtual shader* create_shader_resource(const resource_handle& handle, resource_type type) = 0;
    virtual void destroy_shader_resource(const resource_handle& handle) = 0;

    ostd::map<natural_t, resource_handle> resource_handles;

   private:
    /// asks the window that has the keys for text while a text field of the UI wants it
    void type_into_keyed_window();

    void* gpu_context = nullptr;
    scope<window_manager> window_mgr;
    /// the window text was asked of by type_into_keyed_window, to stop asking it
    SDL_Window* typed_into = nullptr;

    glm::vec3 clear_color;
    float clear_depth = 1.0f;
    uint32_t clear_stencil = 0;
    glm::ivec2 window_size;
    std::string why_not_started;
    vsync_mode waits_for_display = vsync_mode::OFF;

    ostd::map<natural_t, resource*> resources;
    ostd::map<natural_t, std::string> resource_names;
  };

}  // namespace other

#endif  // OTHER_RENDERER_RENDERER_RENDERING_API_HPP