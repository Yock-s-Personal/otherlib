/**
 * \file renderer/backends/opengl_api.cpp
 **/
#include "renderer/backends/opengl_api.hpp"

#include <cstdint>

#include <SDL3/SDL.h>
#include <SDL3/SDL_video.h>
#include <glad/glad.h>
#include <glm/gtc/type_ptr.hpp>
#include <imgui/backends/imgui_impl_opengl3.h>
#include <imgui/backends/imgui_impl_sdl3.h>

#include "core/engine_stats.hpp"
#include "core/enum_formatter.hpp"
#include "core/fnv.hpp"
#include "core/logger.hpp"
#include "core/profiler.hpp"

#include "gpu_resource/framebuffer.hpp"
#include "renderer/backends/gl_profiler.hpp"
#include "renderer/draw_command.hpp"

namespace other {
  namespace {

    SDL_GLContext gl_ctx(void* handle) {
      return static_cast<SDL_GLContext>(handle);
    }

    void check_for_gl_error(const char* func_name, const char* file, int line);

#if defined(OTHER_ENVIRONMENT_DEBUG) || defined(OTHER_ENVIRONMENT_PROFILED)
    void APIENTRY gl_debug_message_callback(GLenum source, GLenum type, GLuint id, GLenum severity, GLsizei /* length */, const GLchar* message, const void* /* user_param */) {
      switch (severity) {
        case GL_DEBUG_SEVERITY_HIGH:
          CORE_LOG_ERROR("[GL] {} (id {:#x}, type {:#x}, source {:#x})", message, id, type, source);
          break;
        case GL_DEBUG_SEVERITY_MEDIUM:
        case GL_DEBUG_SEVERITY_LOW:
          CORE_LOG_WARN("[GL] {} (id {:#x}, type {:#x}, source {:#x})", message, id, type, source);
          break;
        default:
          CORE_LOG_TRACE("[GL] {}", message);
          break;
      }
    }
#endif

  }  // namespace

}  // namespace other

/// GL error checks (and the debug-output callback below) are compiled into the debug
///  configurations only; release builds stay free of per-call glGetError round-trips
#if defined(OTHER_ENVIRONMENT_DEBUG) || defined(OTHER_ENVIRONMENT_PROFILED)
  #define CHECKGL()                                     \
    do {                                                \
      check_for_gl_error(__func__, __FILE__, __LINE__); \
    } while (0)
#else
  #define CHECKGL() ((void)0)
#endif

namespace other {
  namespace {

    /// the version every shader and pipeline of the engine is written for
    constexpr int32_t kOpenGLMajor = 4;
    constexpr int32_t kOpenGLMinor = 6;

    struct offered_opengl {
      std::string version;
      std::string card;
    };

    /// what the driver has where it will not give the version asked for: a context with
    ///  no version named is whatever it has. empty where it has none at all
    offered_opengl ask_what_is_offered(SDL_Window* window) {
      SDL_GL_ResetAttributes();
      SDL_GLContext any = SDL_GL_CreateContext(window);
      if (any == nullptr) {
        return {};
      }
      offered_opengl offered;
      gladLoadGLLoader(reinterpret_cast<GLADloadproc>(SDL_GL_GetProcAddress));
      if (glGetString != nullptr) {
        const GLubyte* version = glGetString(GL_VERSION);
        const GLubyte* card = glGetString(GL_RENDERER);
        offered.version = version != nullptr ? reinterpret_cast<const char*>(version) : "";
        offered.card = card != nullptr ? reinterpret_cast<const char*>(card) : "";
      }
      SDL_GL_DestroyContext(any);
      return offered;
    }

    /// for whoever runs the program, who can do something about a driver and nothing about a context
    std::string too_old_message(const offered_opengl& offered) {
      const std::string has = offered.version.empty() ? std::string{ "no OpenGL at all" } : std::format("OpenGL {}", offered.version);
      const std::string card = offered.card.empty() ? std::string{ "not named by its driver" } : offered.card;
      return std::format(
        "This program draws with OpenGL {}.{}, and the graphics driver of this machine offers {}.\n\n"
        "Graphics card: {}\n\n"
        "What can be done:\n"
        " - Install the newest driver from the maker of the graphics card (NVIDIA, AMD or Intel).\n"
        " - On a machine with two graphics cards, give this program the stronger one in the Graphics settings of Windows.\n\n"
        "A card whose newest driver has no OpenGL {}.{} cannot run this program.",
        kOpenGLMajor, kOpenGLMinor, has, card, kOpenGLMajor, kOpenGLMinor);
    }

  }  // namespace

  opengl_api::~opengl_api() {}

  void opengl_api::on_initialize(scope<window_manager>& window_mgr) {
    PROFILE_SECTION("opengl_api::on_initialize");
    if (native_window() == nullptr) {
      CORE_LOG_ERROR("Native window handle is null.");
      return;
    }
    SDL_Window* window = native_window();

    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, kOpenGLMajor);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, kOpenGLMinor);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_ACCELERATED_VISUAL, 1);
    // SDL_GL_SetAttribute(SDL_GL_FRAMEBUFFER_SRGB_CAPABLE, 1);

    SDL_GLContext gpu_context = SDL_GL_CreateContext(window);
    if (gpu_context == nullptr) {
      CORE_LOG_ERROR("Failed to create an OpenGL {}.{} context: {}", kOpenGLMajor, kOpenGLMinor, SDL_GetError());
      fail_start(too_old_message(ask_what_is_offered(window)));
      return;
    }

    /// the swap interval belongs to the context that is current, so it is set once there is
    ///  one: set before, it did nothing, and every frame waited for the display. off until
    ///  the backend says what the config asks for
    set_vsync(vsync_mode::OFF);

    if (!gladLoadGLLoader((GLADloadproc)SDL_GL_GetProcAddress)) {
      CORE_LOG_ERROR("Failed to initialize GLAD: {}", SDL_GetError());
      fail_start(too_old_message({}));
      return;
    }

    /// a driver may answer a request for a version with an older one
    int32_t major = 0;
    int32_t minor = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    glGetIntegerv(GL_MINOR_VERSION, &minor);
    if (major < kOpenGLMajor || (major == kOpenGLMajor && minor < kOpenGLMinor)) {
      const GLubyte* card = glGetString(GL_RENDERER);
      fail_start(too_old_message({ .version = std::format("{}.{}", major, minor), .card = card != nullptr ? reinterpret_cast<const char*>(card) : "" }));
      return;
    }

    CHECKGL();

#if defined(OTHER_ENVIRONMENT_DEBUG) || defined(OTHER_ENVIRONMENT_PROFILED)
    glEnable(GL_DEBUG_OUTPUT);
    glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
    glDebugMessageCallback(gl_debug_message_callback, nullptr);
    glDebugMessageControl(GL_DONT_CARE, GL_DONT_CARE, GL_DEBUG_SEVERITY_NOTIFICATION, 0, nullptr, GL_FALSE);
    /// one driver's remark, made at the frame's end for every texture read asked
    ///  (begin_texture_read), that the transfer keeps its place among the drawing: it is
    ///  what is asked for, and said once a read it would bury what else a log says
    const GLuint kept_in_step = 0x20052;
    glDebugMessageControl(GL_DEBUG_SOURCE_API, GL_DEBUG_TYPE_PERFORMANCE, GL_DONT_CARE, 1, &kept_in_step, GL_FALSE);
#endif

    std::string gl_version = reinterpret_cast<const char*>(glGetString(GL_VERSION));
    std::string gl_renderer = reinterpret_cast<const char*>(glGetString(GL_RENDERER));

    CORE_LOG_DEBUG("OpenGL Version: {}", gl_version);
    CORE_LOG_DEBUG("OpenGL Renderer: {}", gl_renderer);
    set_gpu_context(gpu_context);

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    /// a cube is filtered across its faces' edges: without this each face ends at its own
    ///  texels and the edges show as lines in what mirrors it
    glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);

    SDL_GL_MakeCurrent(window_mgr->get_main_window(), gl_ctx(get_gpu_context()));
    PROFILE_GPU_CONTEXT();
  }

  vsync_mode opengl_api::on_set_vsync(const vsync_mode wanted) {
    /// -1 is a refresh waited for unless the frame is late, which not every driver has
    if (wanted == vsync_mode::ADAPTIVE && SDL_GL_SetSwapInterval(-1)) {
      return vsync_mode::ADAPTIVE;
    }
    const vsync_mode plain = wanted == vsync_mode::OFF ? vsync_mode::OFF : vsync_mode::ON;
    if (!SDL_GL_SetSwapInterval(plain == vsync_mode::ON ? 1 : 0)) {
      CORE_LOG_WARN("Whether a frame waits for the display could not be set to '{}', and stays '{}': {}", vsync_mode_word(wanted), vsync_mode_word(vsync()), SDL_GetError());
      return vsync();
    }
    return plain;
  }

  void opengl_api::on_shutdown(scope<window_manager>& window_mgr) {
    PROFILE_SECTION("opengl_api::on_shutdown");
    if (get_gpu_context() == nullptr) {
      CORE_LOG_ERROR("OpenGL context handle is null, cannot shutdown.");
      return;
    }

    gpu_resources.clear();
    resource_types.clear();
    in_process_resources.clear();
    shader_resources.clear();
    shader_uniforms.clear();
    shader_block_bindings.clear();
    texture_resources.clear();
    buffer_resources.clear();
    mesh_resources.clear();
    resource_handles.clear();

    if (present_framebuffer != 0) {
      glDeleteFramebuffers(1, &present_framebuffer);
      present_framebuffer = 0;
    }
    if (scaled_read_framebuffer != 0) {
      glDeleteFramebuffers(1, &scaled_read_framebuffer);
      glDeleteFramebuffers(1, &scaled_draw_framebuffer);
      scaled_read_framebuffer = 0;
      scaled_draw_framebuffer = 0;
    }
    if (scaled_scratch_texture != 0) {
      glDeleteTextures(1, &scaled_scratch_texture);
      scaled_scratch_texture = 0;
      scaled_scratch_size = { 0, 0, 0 };
    }
    while (!texture_reads.empty()) {
      drop_texture_read(texture_reads.begin()->first);
    }
    for (size_t kind = 0; kind < read_scratch_textures.size(); ++kind) {
      if (read_scratch_textures[kind] != 0) {
        glDeleteTextures(1, &read_scratch_textures[kind]);
        read_scratch_textures[kind] = 0;
        read_scratch_sizes[kind] = { 0, 0 };
        read_scratch_formats[kind] = 0;
      }
    }
    if (depth_read_framebuffer != 0) {
      glDeleteFramebuffers(1, &depth_read_framebuffer);
      glDeleteFramebuffers(1, &depth_draw_framebuffer);
      depth_read_framebuffer = 0;
      depth_draw_framebuffer = 0;
    }

    SDL_GLContext ctx = gl_ctx(get_gpu_context());
    if (ctx == nullptr) {
      CORE_LOG_ERROR("OpenGL context is already null, cannot shutdown.");
      return;
    }

    SDL_GL_DestroyContext(ctx);
    set_gpu_context(nullptr);
  }

  void opengl_api::initialize_ui_context() {
    PROFILE_SECTION("opengl_api::initialize_ui_context");
    if (get_gpu_context() == nullptr) {
      CORE_LOG_ERROR("OpenGL context handle is null, cannot initialize UI context.");
      return;
    }

    ImGui_ImplSDL3_InitForOpenGL(native_window(), get_context_handle());
    ImGui_ImplOpenGL3_Init("#version 460 core");
  }

  void opengl_api::shutdown_ui_context() {
    PROFILE_SECTION("opengl_api::shutdown_ui_context");
    if (get_gpu_context() == nullptr) {
      CORE_LOG_ERROR("OpenGL context handle is null, cannot shutdown UI context.");
      return;
    }

    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
  }

  void opengl_api::handle_event(SDL_Event* event) {
    PROFILE_SECTION("opengl_api::handle_event");
    if (event->type == SDL_EVENT_WINDOW_RESIZED) {
      SDL_Window* window = native_window();
      int width, height;
      SDL_GetWindowSize(window, &width, &height);
      glViewport(0, 0, width, height);
    }

    ImGui_ImplSDL3_ProcessEvent(event);
  }

  void opengl_api::set_clear_color(const glm::vec4& color) {
    override_clear_color(color);
  }

  void opengl_api::set_clear_depth(float depth) {
    override_clear_depth(depth);
  }

  void opengl_api::set_clear_stencil(uint32_t stencil) {
    override_clear_stencil(stencil);
  }

  void opengl_api::debug_group_begin(const std::string_view name) {
    glPushDebugGroup(GL_DEBUG_SOURCE_APPLICATION, 0, -1, name.data());
    CHECKGL();
  }

  void opengl_api::debug_group_end() {
    glPopDebugGroup();
    CHECKGL();
  }

  void opengl_api::on_begin_frame(scope<window_manager>& window_mgr) {
    PROFILE_SECTION("opengl_api::on_begin_frame");
    if (frame_timers[0] == 0) {
      glGenQueries(static_cast<GLsizei>(kFrameTimers), frame_timers.data());
    }
    if (!frame_timer_open) {
      glBeginQuery(GL_TIME_ELAPSED, frame_timers[frame_timer_at]);
      frame_timer_open = true;
    }
    glm::vec3 clear_color = get_clear_color();

    glPushDebugGroup(GL_DEBUG_SOURCE_APPLICATION, 0, -1, "Frame");
    glClearColor(clear_color.r, clear_color.g, clear_color.b, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
  }

  void opengl_api::on_end_frame(scope<window_manager>& window_mgr) {
    PROFILE_SECTION("opengl_api::on_end_frame");
    SDL_GL_MakeCurrent(native_window(), gl_ctx(get_gpu_context()));
    if (frame_timer_open) {
      glEndQuery(GL_TIME_ELAPSED);
      frame_timer_open = false;
      ++frame_timers_begun;
      frame_timer_at = (frame_timer_at + 1) % kFrameTimers;
      /// the oldest, which the next frame takes: left unread when the GPU is not done with it
      if (frame_timers_begun >= kFrameTimers) {
        GLint done = 0;
        glGetQueryObjectiv(frame_timers[frame_timer_at], GL_QUERY_RESULT_AVAILABLE, &done);
        if (done != 0) {
          GLuint64 nanoseconds = 0;
          glGetQueryObjectui64v(frame_timers[frame_timer_at], GL_QUERY_RESULT, &nanoseconds);
          static const engine_stats::stat_id gpu_time = engine_stats::get().find_or_add("draw.gpu", engine_stats::kind::TIME);
          engine_stats::get().add_seconds(gpu_time, static_cast<double>(nanoseconds) * 1e-9);
        }
      }
    }
    SDL_GL_SwapWindow(native_window());
    PROFILE_GPU_COLLECT();
    glPopDebugGroup();
  }

  void opengl_api::begin_pass(const pass_begin_info& info) {
    PROFILE_SECTION("opengl_api::begin_pass");

    glPushDebugGroup(GL_DEBUG_SOURCE_APPLICATION, 0, -1, info.pass_name.c_str());
    if (info.pass_type == render_pass::RENDER_PASS) {
    } else if (info.pass_type == render_pass::COMPUTE_PASS) {
    }

    CHECKGL();
  }

  void opengl_api::end_pass() {
    PROFILE_SECTION("opengl_api::end_pass");
    if (current_pass_framebuffer_id != 0 &&
        framebuffer_msaa_fbos.contains(current_pass_framebuffer_id)) {
      resolve_msaa_framebuffer(current_pass_framebuffer_id);
    }
    current_pass_framebuffer_id = 0;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glPopDebugGroup();
    CHECKGL();
  }

  void opengl_api::bind_set(uint32_t set_index, std::span<const binding_record> records) {
    PROFILE_SECTION("opengl_api::bind_set");
    // OpenGL has no concept of descriptor sets - set_index is ignored.
    // each record maps to glBindBufferRange / glBindTextureUnit / glBindImageTexture per binding_type.
    for (const binding_record& r : records) {
      switch (r.type) {
        case binding_type::UNIFORM_BUFFER:
        case binding_type::STORAGE_BUFFER:
        case binding_type::DRAW_INDIRECT_BUFFER: {
          const GLenum target = buffer_type_from_binding(r.type);
          const GLuint gpu = (GLuint)get_resource_handle(r.handle.id);
          if (r.size == 0) {
            glBindBufferBase(target, r.binding_point, gpu);
          } else {
            glBindBufferRange(target, r.binding_point, gpu, r.offset, r.size);
          }
          break;
        }
        case binding_type::TEXTURE_2D:
        case binding_type::TEXTURE_ARRAY: {
          const GLuint gpu = (GLuint)get_resource_handle(r.handle.id);
          glBindTextureUnit(r.binding_point, gpu);
          break;
        }
        case binding_type::STORAGE_IMAGE: {
          const GLuint gpu = (GLuint)get_resource_handle(r.handle.id);
          glBindImageTexture(r.binding_point, gpu, 0, GL_FALSE, 0, GL_READ_WRITE, GL_RGBA32F);
          break;
        }
        default:
          OTHER_ASSERT(false, "opengl_api::bind_set: unhandled binding_type {}", int(r.type));
      }
    }
    CHECKGL();
  }

  void opengl_api::set_dynamic_offsets(uint32_t, std::span<const uint32_t>) {
    // no-op opengl
  }

  void opengl_api::execute_draw_call(render_polygon_mode render_state, mesh::primitive_type draw_mode, const draw_call& call) {
    PROFILE_SECTION("opengl_api::execute_draw_call");
    if (get_gpu_context() == nullptr) {
      CORE_LOG_ERROR("OpenGL context handle is null, cannot execute draw call.");
      return;
    }

    auto gpu_mesh_handle = gpu_resources.find(call.mesh_handle.id);
    if (gpu_mesh_handle == gpu_resources.end()) {
      CORE_LOG_ERROR("Mesh resource with ID {} not found.", call.mesh_handle.id);
      return;
    }

    glLineWidth(call.line_thickness);
    glPolygonMode(GL_FRONT_AND_BACK, get_gl_render_polygon_mode(render_state));

    /// a model's parts are ranges of one vertex array: binding it again for each of them
    ///  cost the GPU about a microsecond a draw
    if (drawn_vertex_array != gpu_mesh_handle->second) {
      glBindVertexArray(gpu_mesh_handle->second);
      drawn_vertex_array = gpu_mesh_handle->second;
    }
    glDrawElementsInstancedBaseVertexBaseInstance(get_gl_prim_type(draw_mode), call.index_count, GL_UNSIGNED_INT, (void*)(call.index_offset * sizeof(uint32_t)), call.instance_count, call.vertex_offset, call.base_instance);

    CHECKGL();
  }

  void opengl_api::end_draw_calls() {
    if (drawn_vertex_array != 0) {
      glBindVertexArray(0);
      drawn_vertex_array = 0;
    }
  }

  void opengl_api::set_viewport(int32_t x, int32_t y, int32_t width, int32_t height) {
    glViewport(x, y, width, height);
    CHECKGL();
  }

  void opengl_api::clear_viewport(const glm::vec4& clear_color, uint32_t clear_mask) {
    glClearColor(clear_color.r, clear_color.g, clear_color.b, clear_color.a);
    glClear(get_gl_clear_bits(clear_mask));
    CHECKGL();
  }

  void opengl_api::set_color_mask(bool enabled_or_disabled) {
    glColorMask(enabled_or_disabled, enabled_or_disabled, enabled_or_disabled, enabled_or_disabled);
    CHECKGL();
  }

  void opengl_api::set_depth_mask(bool enabled_or_disabled) {
    glDepthMask(enabled_or_disabled);
    CHECKGL();
  }

  void opengl_api::set_depth_test(bool enabled_or_disabled) {
    if (enabled_or_disabled) {
      glEnable(GL_DEPTH_TEST);
    } else {
      glDisable(GL_DEPTH_TEST);
    }
    CHECKGL();
  }

  void opengl_api::set_blending(bool enabled_or_disabled) {
    if (enabled_or_disabled) {
      glEnable(GL_BLEND);
      glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    } else {
      glDisable(GL_BLEND);
    }
    CHECKGL();
  }

  void opengl_api::set_additive_blending(bool enabled_or_disabled) {
    if (enabled_or_disabled) {
      glEnable(GL_BLEND);
      glBlendFunc(GL_ONE, GL_ONE);
    } else {
      glDisable(GL_BLEND);
    }
    CHECKGL();
  }

  void opengl_api::set_face_culling(bool cull_back_faces, bool clockwise_front) {
    if (cull_back_faces) {
      glEnable(GL_CULL_FACE);
      glCullFace(GL_BACK);
    } else {
      glDisable(GL_CULL_FACE);
    }
    glFrontFace(clockwise_front ? GL_CW : GL_CCW);
    CHECKGL();
  }

  void opengl_api::set_stencil_test(bool enabled) {
    if (enabled) {
      glEnable(GL_STENCIL_TEST);
    } else {
      glDisable(GL_STENCIL_TEST);
    }
    CHECKGL();
  }

  void opengl_api::memory_barrier(shader::compute_barrier_type bits) {
    PROFILE_SECTION("opengl_api::memory_barrier");
    GLbitfield gl_bits = 0;
    if (bits & shader::SHADER_IMAGE_ACCESS) {
      gl_bits |= GL_SHADER_IMAGE_ACCESS_BARRIER_BIT;
    }
    if (bits & shader::TEXTURE_FETCH) {
      gl_bits |= GL_TEXTURE_FETCH_BARRIER_BIT;
    }
    glMemoryBarrier(gl_bits);
    CHECKGL();
  }

  void opengl_api::set_polygon_mode(render_polygon_mode mode) {
    glPolygonMode(GL_FRONT_AND_BACK, get_gl_render_polygon_mode(mode));
    CHECKGL();
  }

  void opengl_api::set_stencil_func(stencil_func func, int32_t ref, uint32_t mask) {
    glStencilFunc(get_gl_stencil_func(func), ref, mask);
    CHECKGL();
  }

  void opengl_api::set_stencil_op(stencil_op sfail, stencil_op dpfail, stencil_op dppass) {
    glStencilOp(get_gl_stencil_op(sfail), get_gl_stencil_op(dpfail), get_gl_stencil_op(dppass));
    CHECKGL();
  }

  void opengl_api::set_stencil_mask(uint32_t mask) {
    glStencilMask(mask);
    CHECKGL();
  }

  void opengl_api::set_depth_func(depth_func func) {
    glDepthFunc(get_gl_depth_func(func));
    CHECKGL();
  }

  void opengl_api::begin_ui_frame_backend_newframe() {
    PROFILE_SECTION("opengl_api::begin_ui_frame_backend_newframe");
    glPushDebugGroup(GL_DEBUG_SOURCE_APPLICATION, 0, -1, "UI Frame");
    ImGui_ImplOpenGL3_NewFrame();
  }

  void opengl_api::end_ui_frame_backend_draw_data() {
    PROFILE_SECTION("opengl_api::end_ui_frame_backend_draw_data");
    PROFILE_GPU_SECTION("opengl_api::end_ui_frame_backend_draw_data");
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    glPopDebugGroup();
  }

  void opengl_api::bind_shader_resource(const resource_handle& handle) {
    PROFILE_SECTION("opengl_api::bind_shader_resource");
    auto itr = gpu_resources.find(handle.id);
    if (itr == gpu_resources.end()) {
      CORE_LOG_ERROR("Shader resource with ID {} not found.", handle.id);
      return;
    }

    uint32_t shader_id = itr->second;
    glUseProgram(shader_id);
    CHECKGL();
  }

  void opengl_api::unbind_shader_resource(const resource_handle& handle) {
    PROFILE_SECTION("opengl_api::unbind_shader_resource");
    glUseProgram(0);

    CHECKGL();
  }

  void opengl_api::compile_and_attach_source(const resource_handle& handle, const std::string_view source, shader::source_type type) {
    PROFILE_SECTION("opengl_api::compile_and_attach_source");
    if (get_gpu_context() == nullptr) {
      CORE_LOG_ERROR("OpenGL context handle is null, cannot compile shader.");
      return;
    }

    int32_t shader_src_id = -1;
    switch (type) {
      case shader::source_type::VERTEX_SHADER:
        shader_src_id = glCreateShader(GL_VERTEX_SHADER);
        break;

      case shader::source_type::GEOMETRY_SHADER:
        shader_src_id = glCreateShader(GL_GEOMETRY_SHADER);
        break;

      case shader::source_type::FRAGMENT_SHADER:
        shader_src_id = glCreateShader(GL_FRAGMENT_SHADER);
        break;

      case shader::source_type::COMPUTE_SHADER:
        shader_src_id = glCreateShader(GL_COMPUTE_SHADER);
        break;

      default:
        CORE_LOG_ERROR("Unsupported shader type for OpenGL: {}", static_cast<int>(type));
        return;
    }
    if (shader_src_id <= 0) {
      CORE_LOG_ERROR("Failed to create OpenGL shader source: {}", glGetError());
      return;
    }
    CHECKGL();

    const char* source_cstr = source.data();
    glShaderSource(shader_src_id, 1, &source_cstr, nullptr);
    glCompileShader(shader_src_id);
    CHECKGL();

    int success;
    glGetShaderiv(shader_src_id, GL_COMPILE_STATUS, &success);
    if (!success) {
      int32_t length = 0;
      glGetShaderiv(shader_src_id, GL_INFO_LOG_LENGTH, &length);
      std::string said(static_cast<size_t>(std::max(length, 1)), '\0');
      glGetShaderInfoLog(shader_src_id, static_cast<GLsizei>(said.size()), nullptr, said.data());
      if (const shader* made = get_resource_as<shader>(handle); made != nullptr) {
        made->report("did not compile", said.c_str());
      } else {
        CORE_LOG_ERROR("Failed to compile OpenGL shader source : {}", said.c_str());
      }
      /// its linking fails for this, and says the same again: it is not said twice
      unbuilt_shaders.insert(handle.id);
    }
    CHECKGL();

    auto itr = in_process_resources.find(handle.id);
    if (itr == in_process_resources.end()) {
      auto [empl_itr, inserted] = in_process_resources.emplace(handle.id, ostd::vector<uint32_t>());
      if (!inserted || empl_itr == in_process_resources.end()) {
        CORE_LOG_ERROR("Failed to create in-process resources for shader ID: {}", handle.id);
        return;
      }
      itr = empl_itr;  // Get the iterator to the newly created entry
    }
    auto& in_process = itr->second;
    in_process.push_back(shader_src_id);
  }

  void opengl_api::finalize_shader(const resource_handle& handle) {
    PROFILE_SECTION("opengl_api::finalize_shader");
    if (get_gpu_context() == nullptr) {
      CORE_LOG_ERROR("OpenGL context handle is null, cannot finalize shader.");
      return;
    }
    if (handle.type != resource_type::SHADER) {
      CORE_LOG_ERROR("Resource with ID {} is not a shader.", handle.id);
      return;
    }

    /// \todo check resource status
    auto itr = in_process_resources.find(handle.id);
    if (itr == in_process_resources.end()) {
      CORE_LOG_ERROR("In-process resources for shader ID {} not found.", handle.id);
      return;
    }

    int32_t shader_id = glCreateProgram();
    if (shader_id <= 0) {
      CORE_LOG_ERROR("Failed to create OpenGL shader program: {}", glGetError());
      return;
    }

    for (auto& shader_src_id : itr->second) {
      glAttachShader(shader_id, shader_src_id);
    }
    glLinkProgram(shader_id);
    CHECKGL();

    int success;
    char info_log[512];
    memset(info_log, 0, sizeof(info_log));
    glGetProgramiv(shader_id, GL_LINK_STATUS, &success);
    const bool stage_failed = unbuilt_shaders.contains(handle.id);

    if (!success && !stage_failed) {
      int32_t length = 0;
      glGetProgramiv(shader_id, GL_INFO_LOG_LENGTH, &length);
      std::string said(static_cast<size_t>(std::max(length, 1)), '\0');
      glGetProgramInfoLog(shader_id, static_cast<GLsizei>(said.size()), nullptr, said.data());
      if (const shader* made = get_resource_as<shader>(handle); made != nullptr) {
        made->report("did not link", said.c_str());
      } else {
        CORE_LOG_ERROR("Failed to link OpenGL shader program: {}", said.c_str());
      }
      unbuilt_shaders.insert(handle.id);
    }
    CHECKGL();

    glValidateProgram(shader_id);
    glGetProgramiv(shader_id, GL_VALIDATE_STATUS, &success);
    if (!success && !unbuilt_shaders.contains(handle.id)) {
      glGetProgramInfoLog(shader_id, sizeof(info_log), nullptr, info_log);
      CORE_LOG_ERROR("OpenGL shader program validation failed: {} ({})", info_log, glGetError());
      memset(info_log, 0, sizeof(info_log));
    }
    CHECKGL();

    for (auto& shader_src_id : itr->second) {
      glDeleteShader(shader_src_id);
    }
    in_process_resources.erase(itr);
    CHECKGL();

    auto [res_itr, inserted] = gpu_resources.emplace(handle.id, shader_id);
    if (!inserted || res_itr == gpu_resources.end()) {
      CORE_LOG_ERROR("Failed to create GPU resource for shader ID: {}", handle.id);
      glDeleteProgram(shader_id);
      return;
    }

    auto ip_itr = in_process_resources.find(handle.id);
    if (ip_itr != in_process_resources.end()) {
      in_process_resources.erase(ip_itr);
    }
  }

  void opengl_api::dispatch_shader(const resource_handle& handle, const glm::ivec3& group_dims, shader::compute_barrier_type barrier_type) {
    PROFILE_SECTION("opengl_api::dispatch_shader");
    PROFILE_GPU_SECTION("opengl_api::dispatch_shader");
    if (get_gpu_context() == nullptr) {
      CORE_LOG_ERROR("OpenGL context handle is null, cannot dispatch shader.");
      return;
    }

    auto itr = gpu_resources.find(handle.id);
    if (itr == gpu_resources.end()) {
      CORE_LOG_ERROR("Shader resource with ID {} not found.", handle.id);
      return;
    }

    glUseProgram(itr->second);
    glDispatchCompute(group_dims.x, group_dims.y, group_dims.z);
    CHECKGL();

    /// \todo make gl-specific barrier mask from barrier_type
    glMemoryBarrier(get_gl_barrier_mask(barrier_type));
    CHECKGL();

    glUseProgram(0);
    CHECKGL();
  }

  void opengl_api::bind_texture_resource(const resource_handle& handle, uint32_t index, bool as_srgb) {
    PROFILE_SECTION("opengl_api::bind_texture_resource");
    auto itr = gpu_resources.find(handle.id);
    if (itr == gpu_resources.end()) {
      CORE_LOG_ERROR("Texture resource with ID {} not found. Can't bind resource", handle.id);
    } else {
      uint32_t texture_id = itr->second;

      auto texture_itr = texture_resources.find(handle.id);
      if (texture_itr == texture_resources.end()) {
        auto cube_map_itr = cube_map_resources.find(handle.id);
        if (cube_map_itr == cube_map_resources.end()) {
          CORE_LOG_ERROR("Texture resource with ID {} not found in texture resources.", handle.id);
          return;
        }
        glActiveTexture(GL_TEXTURE0 + index);
        glBindTexture(GL_TEXTURE_CUBE_MAP, texture_id);
      } else {
        if (as_srgb) {
          texture_id = srgb_view_of(handle.id, texture_id, texture_itr->second);
        }
        glActiveTexture(GL_TEXTURE0 + index);
        glBindTexture(get_gl_texture_type(texture_itr->second.get_type()), texture_id);
      }

      CHECKGL();
    }
  }

  void opengl_api::unbind_texture_resource(const resource_handle& handle, uint32_t index) {
    PROFILE_SECTION("opengl_api::unbind_texture_resource");
    auto itr = gpu_resources.find(handle.id);
    if (itr == gpu_resources.end()) {
      CORE_LOG_ERROR("Texture resource with ID {} not found. Can't unbind resource", handle.id);
    } else {
      auto texture_itr = texture_resources.find(handle.id);
      if (texture_itr == texture_resources.end()) {
        auto cube_map_itr = cube_map_resources.find(handle.id);
        if (cube_map_itr == cube_map_resources.end()) {
          CORE_LOG_ERROR("Texture resource with ID {} not found in texture resources.", handle.id);
          return;
        }
        glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
      } else {
        glBindTexture(get_gl_texture_type(texture_itr->second.get_type()), 0);  // Unbind the texture
      }

      CHECKGL();
    }
  }

  void opengl_api::set_texture_filter(const resource_handle& handle, texture::filter min_filter, texture::filter mag_filter) {
    PROFILE_SECTION("opengl_api::set_texture_filter");
    auto itr = gpu_resources.find(handle.id);
    if (itr == gpu_resources.end()) {
      CORE_LOG_ERROR("Texture resource with ID {} not found. Can't set filter", handle.id);
      return;
    }

    auto texture_itr = texture_resources.find(handle.id);
    if (texture_itr == texture_resources.end()) {
      auto cube_map_itr = cube_map_resources.find(handle.id);
      if (cube_map_itr == cube_map_resources.end()) {
        CORE_LOG_ERROR("Texture resource with ID {} not found in texture resources.", handle.id);
        return;
      }
      glBindTexture(GL_TEXTURE_CUBE_MAP, itr->second);
      glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, get_gl_texture_filter(min_filter));
      glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, get_gl_texture_filter(mag_filter));
      glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
    } else {
      glBindTexture(get_gl_texture_type(texture_itr->second.get_type()), itr->second);
      glTexParameteri(get_gl_texture_type(texture_itr->second.get_type()), GL_TEXTURE_MIN_FILTER, get_gl_texture_filter(min_filter));
      glTexParameteri(get_gl_texture_type(texture_itr->second.get_type()), GL_TEXTURE_MAG_FILTER, get_gl_texture_filter(mag_filter));
      glBindTexture(get_gl_texture_type(texture_itr->second.get_type()), 0);  // Unbind the texture
    }
    drop_srgb_view(handle.id);
    CHECKGL();
  }

  void opengl_api::set_texture_wrap_mode(const resource_handle& handle, texture::wrap wrap_s, texture::wrap wrap_t, texture::wrap wrap_r) {
    PROFILE_SECTION("opengl_api::set_texture_wrap_mode");
    auto itr = gpu_resources.find(handle.id);
    if (itr == gpu_resources.end()) {
      CORE_LOG_ERROR("Texture resource with ID {} not found. Can't set wrap mode", handle.id);
      return;
    }

    auto texture_itr = texture_resources.find(handle.id);
    if (texture_itr == texture_resources.end()) {
      auto cube_map_itr = cube_map_resources.find(handle.id);
      if (cube_map_itr == cube_map_resources.end()) {
        CORE_LOG_ERROR("Texture resource with ID {} not found in texture resources.", handle.id);
        return;
      }

      glBindTexture(GL_TEXTURE_CUBE_MAP, itr->second);
      glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, get_gl_texture_wrap_mode(wrap_s));
      glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, get_gl_texture_wrap_mode(wrap_t));
      glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, get_gl_texture_wrap_mode(wrap_r));
      glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
    } else {
      glBindTexture(get_gl_texture_type(texture_itr->second.get_type()), itr->second);
      glTexParameteri(get_gl_texture_type(texture_itr->second.get_type()), GL_TEXTURE_WRAP_S, get_gl_texture_wrap_mode(wrap_s));
      glTexParameteri(get_gl_texture_type(texture_itr->second.get_type()), GL_TEXTURE_WRAP_T, get_gl_texture_wrap_mode(wrap_t));
      glTexParameteri(get_gl_texture_type(texture_itr->second.get_type()), GL_TEXTURE_WRAP_R, get_gl_texture_wrap_mode(wrap_r));
      glBindTexture(get_gl_texture_type(texture_itr->second.get_type()), 0);  // Unbind the texture
    }
    drop_srgb_view(handle.id);
    CHECKGL();
  }

  void opengl_api::set_texture_anisotropy(const resource_handle& handle, float samples) {
    PROFILE_SECTION("opengl_api::set_texture_anisotropy");
    const auto itr = gpu_resources.find(handle.id);
    const auto texture_itr = texture_resources.find(handle.id);
    if (itr == gpu_resources.end() || texture_itr == texture_resources.end()) {
      CORE_LOG_ERROR("Texture resource with ID {} not found. Can't set anisotropy", handle.id);
      return;
    }

    GLfloat most = 1.f;
    glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY, &most);
    const int32_t gl_type = get_gl_texture_type(texture_itr->second.get_type());
    glBindTexture(gl_type, itr->second);
    glTexParameterf(gl_type, GL_TEXTURE_MAX_ANISOTROPY, std::clamp(samples, 1.f, std::max(most, 1.f)));
    glBindTexture(gl_type, 0);
    drop_srgb_view(handle.id);
    CHECKGL();
  }

  uint32_t opengl_api::srgb_view_of(natural_t id, uint32_t texture_id, const texture& text) {
    if (const auto held = srgb_views.find(id); held != srgb_views.end()) {
      return held->second != 0 ? held->second : texture_id;
    }

    /// a view is of storage that cannot change, and only these bytes have an sRGB reading
    GLint fixed = GL_FALSE;
    GLint levels = 0;
    if (text.get_type() == texture::tex_type::TEXTURE_2D && text.get_format() == texture::format::RGBA8) {
      glGetTextureParameteriv(texture_id, GL_TEXTURE_IMMUTABLE_FORMAT, &fixed);
      glGetTextureParameteriv(texture_id, GL_TEXTURE_IMMUTABLE_LEVELS, &levels);
    }
    if (fixed == GL_FALSE || levels <= 0) {
      srgb_views[id] = 0;
      return texture_id;
    }

    uint32_t view = 0;
    glGenTextures(1, &view);
    glTextureView(view, GL_TEXTURE_2D, texture_id, GL_SRGB8_ALPHA8, 0, static_cast<GLuint>(levels), 0, 1);
    for (const GLenum name : { GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER, GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T }) {
      GLint value = 0;
      glGetTextureParameteriv(texture_id, name, &value);
      glTextureParameteri(view, name, value);
    }
    GLfloat samples = 1.f;
    glGetTextureParameterfv(texture_id, GL_TEXTURE_MAX_ANISOTROPY, &samples);
    glTextureParameterf(view, GL_TEXTURE_MAX_ANISOTROPY, samples);
    CHECKGL();

    srgb_views[id] = view;
    return view;
  }

  void opengl_api::drop_srgb_view(natural_t id) {
    const auto held = srgb_views.find(id);
    if (held == srgb_views.end()) {
      return;
    }
    if (held->second != 0) {
      glDeleteTextures(1, &held->second);
    }
    srgb_views.erase(held);
  }

  void opengl_api::upload_texture(const resource_handle& handle, texture::tex_type type, texture::format format, uint32_t mip_levels, bool generate_mipmaps, const glm::ivec2& img_size, uint32_t depth, void* data, size_t data_size) {
    PROFILE_SECTION("opengl_api::upload_texture");
    PROFILE_GPU_SECTION("opengl_api::upload_texture");
    auto gpu_itr = gpu_resources.find(handle.id);
    if (gpu_itr == gpu_resources.end()) {
      CORE_LOG_ERROR("GPU resource for texture ID {} not found. Can't upload texture", handle.id);
      return;
    }
    drop_srgb_view(handle.id);

    const uint32_t levels = generate_mipmaps ? std::max(mip_levels, full_mip_chain_count(img_size, type, depth)) : mip_levels;
    const int32_t gl_type = get_gl_texture_type(type);
    const int32_t gl_iformat = get_gl_texture_format(format);
    const int32_t gl_cformat = get_gl_texture_channel_format(format);
    const int32_t gl_ctype = get_gl_texture_format_type(format);
    const uint32_t tex_id = gpu_itr->second;

    auto itr = texture_resources.find(handle.id);
    if (itr == texture_resources.end()) {
      auto cube_map_itr = cube_map_resources.find(handle.id);
      if (cube_map_itr == cube_map_resources.end()) {
        CORE_LOG_ERROR("Texture resource with ID {} not found. Can't upload texture", handle.id);
        return;
      }

      uint32_t texture_id = gpu_itr->second;
      glBindTexture(GL_TEXTURE_CUBE_MAP, texture_id);
      switch (gl_type) {
        case GL_TEXTURE_CUBE_MAP_POSITIVE_X:
        case GL_TEXTURE_CUBE_MAP_NEGATIVE_X:
        case GL_TEXTURE_CUBE_MAP_POSITIVE_Y:
        case GL_TEXTURE_CUBE_MAP_NEGATIVE_Y:
        case GL_TEXTURE_CUBE_MAP_POSITIVE_Z:
        case GL_TEXTURE_CUBE_MAP_NEGATIVE_Z:
          glTexImage2D(gl_type, 0, gl_iformat, img_size.x, img_size.y, 0, gl_cformat, gl_ctype, data);
          break;
        default:
          CORE_LOG_ERROR("Unsupported cube map face for OpenGL cubemape face texture: {}", gl_type);
          glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
          return;
      }

      glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
      CHECKGL();
    } else {
      uint32_t texture_id = gpu_itr->second;
      glBindTexture(get_gl_texture_type(type), texture_id);

      int32_t gl_type = get_gl_texture_type(type);

      GLint has_storage = GL_FALSE;
      glGetTexParameteriv(gl_type, GL_TEXTURE_IMMUTABLE_FORMAT, &has_storage);

      switch (gl_type) {
        case GL_TEXTURE_1D:
          if (has_storage == GL_FALSE) {
            glTexStorage1D(gl_type, levels, gl_iformat, img_size.x);
          }
          if (data != nullptr) {
            glTexSubImage1D(gl_type, 0, 0, img_size.x, gl_cformat, gl_ctype, data);
          }
          break;
        case GL_TEXTURE_2D:
          if (has_storage == GL_FALSE) {
            glTexStorage2D(gl_type, levels, gl_iformat, img_size.x, img_size.y);
          }
          if (data != nullptr) {
            glTexSubImage2D(gl_type, 0, 0, 0, img_size.x, img_size.y, gl_cformat, gl_ctype, data);
          }
          break;
        case GL_TEXTURE_3D:
          if (has_storage == GL_FALSE) {
            glTexStorage3D(gl_type, levels, gl_iformat, img_size.x, img_size.y, depth);
          }
          if (data != nullptr) {
            glTexSubImage3D(gl_type, 0, 0, 0, 0, img_size.x, img_size.y, depth, gl_cformat, gl_ctype, data);
          }
          break;
        /// a cube that passes write: its six faces and their levels, and no bytes sent
        case GL_TEXTURE_CUBE_MAP:
          if (has_storage == GL_FALSE) {
            glTexStorage2D(gl_type, levels, gl_iformat, img_size.x, img_size.y);
          }
          break;
        /// cubes side by side, six faces each
        case GL_TEXTURE_CUBE_MAP_ARRAY:
          if (has_storage == GL_FALSE) {
            glTexStorage3D(gl_type, levels, gl_iformat, img_size.x, img_size.y, static_cast<GLsizei>(std::max(depth, 1u) * 6));
          }
          break;
        default:
          CORE_LOG_ERROR("Unsupported texture type for OpenGL texture: {}", gl_type);
          glBindTexture(gl_type, 0);
          return;
      }

      if (generate_mipmaps && data != nullptr) {
        glGenerateMipmap(gl_type);
      }

      glBindTexture(gl_type, 0);
      CHECKGL();
    }
  }

  void opengl_api::update_texture(const resource_handle& handle, texture::tex_type type, texture::format format, const glm::ivec4& rect, bool generate_mipmaps, const void* data, size_t data_size) {
    PROFILE_SECTION("opengl_api::update_texture");
    PROFILE_GPU_SECTION("opengl_api::update_texture");
    OTHER_ASSERT(data != nullptr && data_size > 0, "No pixels were given to write into texture ID {}", handle.id);
    auto gpu_itr = gpu_resources.find(handle.id);
    if (gpu_itr == gpu_resources.end() || texture_resources.find(handle.id) == texture_resources.end()) {
      CORE_LOG_ERROR("Texture resource with ID {} not found. Can't update texture", handle.id);
      return;
    }

    if (type != texture::tex_type::TEXTURE_2D) {
      CORE_LOG_ERROR("Only a 2D texture has its pixels written where they are. Can't update texture ID {}", handle.id);
      return;
    }

    glBindTexture(GL_TEXTURE_2D, gpu_itr->second);
    glTexSubImage2D(GL_TEXTURE_2D, 0, rect.x, rect.y, rect.z, rect.w, get_gl_texture_channel_format(format), get_gl_texture_format_type(format), data);
    if (generate_mipmaps) {
      glGenerateMipmap(GL_TEXTURE_2D);
    }

    glBindTexture(GL_TEXTURE_2D, 0);
    CHECKGL();
  }

  void opengl_api::make_texture_mips(const resource_handle& handle) {
    PROFILE_SECTION("opengl_api::make_texture_mips");
    auto itr = gpu_resources.find(handle.id);
    if (itr == gpu_resources.end()) {
      CORE_LOG_ERROR("Texture resource with ID {} not found. Can't make its smaller levels", handle.id);
      return;
    }
    glGenerateTextureMipmap(itr->second);
    CHECKGL();
  }

  void opengl_api::bind_image(const resource_handle& handle, uint32_t index, uint32_t level, bool layered, int32_t layer, texture::format frmt, access_flags flags) {
    PROFILE_SECTION("opengl_api::bind_image");
    auto itr = gpu_resources.find(handle.id);
    if (itr == gpu_resources.end()) {
      CORE_LOG_ERROR("Texture resource with ID {} not found. Can't bind image", handle.id);
      return;
    }

    auto texture_itr = texture_resources.find(handle.id);
    if (texture_itr == texture_resources.end()) {
      CORE_LOG_ERROR("Texture resource with ID {} not found in texture resources.", handle.id);
      return;
    }

    uint32_t texture_id = itr->second;
    glBindImageTexture(index, texture_id, level, layered, layer, get_gl_access_flags(flags), get_gl_texture_format(texture_itr->second.get_format()));
    CHECKGL();
  }

  void* opengl_api::get_texture_gpu_resource(const resource_handle& handle) {
    PROFILE_SECTION("opengl_api::get_texture_gpu_resource");
    auto itr = gpu_resources.find(handle.id);
    if (itr == gpu_resources.end()) {
      CORE_LOG_ERROR("Texture resource with ID {} not found. Can't get GPU resource", handle.id);
      return nullptr;
    }

    if (texture_resources.find(handle.id) == texture_resources.end()) {
      CORE_LOG_ERROR("Texture resource with ID {} is not a valid texture or cube map.", handle.id);
      return nullptr;
    }
    return (void*)(uintptr_t)itr->second;
  }

  void opengl_api::blit_texture(const blit_data& src, const blit_data& dest, const glm::ivec3& size) {
    PROFILE_SECTION("opengl_api::blit_texture");
    PROFILE_GPU_SECTION("opengl_api::blit_texture");
    auto src_itr = gpu_resources.find(src.handle.id);
    if (src_itr == gpu_resources.end()) {
      CORE_LOG_ERROR("Source texture resource with ID {} not found. Can't blit texture", src.handle.id);
      return;
    }

    auto dest_itr = gpu_resources.find(dest.handle.id);
    if (dest_itr == gpu_resources.end()) {
      CORE_LOG_ERROR("Destination texture resource with ID {} not found. Can't blit texture", dest.handle.id);
      return;
    }

    debug_group_begin(std::format("Blit Texture '{}'", get_resource_name(src.handle)));
    glBindTexture(get_gl_texture_type(texture_resources[src.handle.id].get_type()), src_itr->second);
    glCopyImageSubData(src_itr->second, get_gl_texture_type(texture_resources[src.handle.id].get_type()), 0, src.x, src.y, src.z,
                       dest_itr->second, get_gl_texture_type(texture_resources[dest.handle.id].get_type()), 0, dest.x, dest.y, dest.z,
                       size.x, size.y, size.z);
    glBindTexture(get_gl_texture_type(texture_resources[src.handle.id].get_type()), 0);
    debug_group_end();
    CHECKGL();
  }

  void opengl_api::copy_texture_scaled(const resource_handle& src, const glm::ivec4& src_rect, const resource_handle& dest, bool flip_rows) {
    PROFILE_SECTION("opengl_api::copy_texture_scaled");
    PROFILE_GPU_SECTION("opengl_api::copy_texture_scaled");
    const auto src_itr = gpu_resources.find(src.id);
    const auto dest_itr = gpu_resources.find(dest.id);
    const auto dest_texture = texture_resources.find(dest.id);
    if (src_itr == gpu_resources.end() || dest_itr == gpu_resources.end() || dest_texture == texture_resources.end()) {
      CORE_LOG_ERROR("A texture of a scaled copy ({} to {}) was not found. Nothing is copied.", src.id, dest.id);
      return;
    }
    const glm::ivec2 size = dest_texture->second.get_size();
    if (size.x <= 0 || size.y <= 0 || src_rect.z <= 0 || src_rect.w <= 0) {
      return;
    }

    if (scaled_read_framebuffer == 0) {
      glCreateFramebuffers(1, &scaled_read_framebuffer);
      glCreateFramebuffers(1, &scaled_draw_framebuffer);
    }
    /// one stretch of a picture to a much smaller one keeps one pixel in many and drops
    ///  the rest. it is stretched to the nearest size that is the small one doubled, and
    ///  halved from there, each pixel the mean of four
    int32_t halvings = 0;
    while (halvings < 3 && (size.x << (halvings + 1)) <= src_rect.z && (size.y << (halvings + 1)) <= src_rect.w) {
      ++halvings;
    }
    /// read from its last row to its first, the stretch writes the rows the other way up
    const int32_t first_row = flip_rows ? src_rect.y + src_rect.w : src_rect.y;
    const int32_t last_row = flip_rows ? src_rect.y : src_rect.y + src_rect.w;

    debug_group_begin("Scaled Copy");
    glNamedFramebufferTexture(scaled_read_framebuffer, GL_COLOR_ATTACHMENT0, src_itr->second, 0);
    if (halvings == 0) {
      glNamedFramebufferTexture(scaled_draw_framebuffer, GL_COLOR_ATTACHMENT0, dest_itr->second, 0);
      glBlitNamedFramebuffer(scaled_read_framebuffer, scaled_draw_framebuffer, src_rect.x, first_row, src_rect.x + src_rect.z, last_row, 0, 0, size.x, size.y,
                             GL_COLOR_BUFFER_BIT, GL_LINEAR);
    } else {
      const glm::ivec3 wanted = { size.x << halvings, size.y << halvings, halvings + 1 };
      if (scaled_scratch_texture == 0 || scaled_scratch_size != wanted) {
        if (scaled_scratch_texture != 0) {
          glDeleteTextures(1, &scaled_scratch_texture);
        }
        glCreateTextures(GL_TEXTURE_2D, 1, &scaled_scratch_texture);
        glTextureStorage2D(scaled_scratch_texture, wanted.z, GL_RGBA8, wanted.x, wanted.y);
        scaled_scratch_size = wanted;
      }
      glNamedFramebufferTexture(scaled_draw_framebuffer, GL_COLOR_ATTACHMENT0, scaled_scratch_texture, 0);
      glBlitNamedFramebuffer(scaled_read_framebuffer, scaled_draw_framebuffer, src_rect.x, first_row, src_rect.x + src_rect.z, last_row, 0, 0, wanted.x, wanted.y,
                             GL_COLOR_BUFFER_BIT, GL_LINEAR);
      glGenerateTextureMipmap(scaled_scratch_texture);
      glCopyImageSubData(scaled_scratch_texture, GL_TEXTURE_2D, halvings, 0, 0, 0, dest_itr->second, GL_TEXTURE_2D, 0, 0, 0, 0, size.x, size.y, 1);
    }
    if (dest_texture->second.get_mips() > 1 || dest_texture->second.generated_mips()) {
      glGenerateTextureMipmap(dest_itr->second);
    }
    /// neither texture is kept hold of: either may be gone before the next copy
    glNamedFramebufferTexture(scaled_read_framebuffer, GL_COLOR_ATTACHMENT0, 0, 0);
    glNamedFramebufferTexture(scaled_draw_framebuffer, GL_COLOR_ATTACHMENT0, 0, 0);
    debug_group_end();
    CHECKGL();
  }

  void opengl_api::copy_texture_into(const resource_handle& src, const resource_handle& dest, const glm::ivec4& dest_rect) {
    PROFILE_SECTION("opengl_api::copy_texture_into");
    PROFILE_GPU_SECTION("opengl_api::copy_texture_into");
    const auto src_itr = gpu_resources.find(src.id);
    const auto dest_itr = gpu_resources.find(dest.id);
    const auto src_texture = texture_resources.find(src.id);
    if (src_itr == gpu_resources.end() || dest_itr == gpu_resources.end() || src_texture == texture_resources.end()) {
      CORE_LOG_ERROR("A texture of a copy into a rectangle ({} to {}) was not found. Nothing is copied.", src.id, dest.id);
      return;
    }
    const glm::ivec2 from = src_texture->second.get_size();
    if (from.x <= 0 || from.y <= 0 || dest_rect.z <= 0 || dest_rect.w <= 0) {
      return;
    }

    if (scaled_read_framebuffer == 0) {
      glCreateFramebuffers(1, &scaled_read_framebuffer);
      glCreateFramebuffers(1, &scaled_draw_framebuffer);
    }
    /// as copy_texture_scaled: to a much smaller rectangle it is halved, each pixel the
    ///  mean of four, from the nearest size that is the rectangle's doubled
    int32_t halvings = 0;
    while (halvings < 3 && (dest_rect.z << (halvings + 1)) <= from.x && (dest_rect.w << (halvings + 1)) <= from.y) {
      ++halvings;
    }

    debug_group_begin("Copy Into Rectangle");
    glNamedFramebufferTexture(scaled_read_framebuffer, GL_COLOR_ATTACHMENT0, src_itr->second, 0);
    if (halvings == 0) {
      glNamedFramebufferTexture(scaled_draw_framebuffer, GL_COLOR_ATTACHMENT0, dest_itr->second, 0);
      glBlitNamedFramebuffer(scaled_read_framebuffer, scaled_draw_framebuffer, 0, 0, from.x, from.y, dest_rect.x, dest_rect.y, dest_rect.x + dest_rect.z, dest_rect.y + dest_rect.w,
                             GL_COLOR_BUFFER_BIT, GL_LINEAR);
    } else {
      const glm::ivec3 wanted = { dest_rect.z << halvings, dest_rect.w << halvings, halvings + 1 };
      if (scaled_scratch_texture == 0 || scaled_scratch_size != wanted) {
        if (scaled_scratch_texture != 0) {
          glDeleteTextures(1, &scaled_scratch_texture);
        }
        glCreateTextures(GL_TEXTURE_2D, 1, &scaled_scratch_texture);
        glTextureStorage2D(scaled_scratch_texture, wanted.z, GL_RGBA8, wanted.x, wanted.y);
        scaled_scratch_size = wanted;
      }
      glNamedFramebufferTexture(scaled_draw_framebuffer, GL_COLOR_ATTACHMENT0, scaled_scratch_texture, 0);
      glBlitNamedFramebuffer(scaled_read_framebuffer, scaled_draw_framebuffer, 0, 0, from.x, from.y, 0, 0, wanted.x, wanted.y, GL_COLOR_BUFFER_BIT, GL_LINEAR);
      glGenerateTextureMipmap(scaled_scratch_texture);
      /// from the level that is the rectangle's size, whatever the two textures' formats
      glNamedFramebufferTexture(scaled_read_framebuffer, GL_COLOR_ATTACHMENT0, scaled_scratch_texture, halvings);
      glNamedFramebufferTexture(scaled_draw_framebuffer, GL_COLOR_ATTACHMENT0, dest_itr->second, 0);
      glBlitNamedFramebuffer(scaled_read_framebuffer, scaled_draw_framebuffer, 0, 0, dest_rect.z, dest_rect.w, dest_rect.x, dest_rect.y, dest_rect.x + dest_rect.z,
                             dest_rect.y + dest_rect.w, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    }
    /// neither texture is kept hold of: either may be gone before the next copy
    glNamedFramebufferTexture(scaled_read_framebuffer, GL_COLOR_ATTACHMENT0, 0, 0);
    glNamedFramebufferTexture(scaled_draw_framebuffer, GL_COLOR_ATTACHMENT0, 0, 0);
    debug_group_end();
    CHECKGL();
  }

  void opengl_api::clear_texture(const resource_handle& handle, const glm::vec4& color) {
    PROFILE_SECTION("opengl_api::clear_texture");
    const auto itr = gpu_resources.find(handle.id);
    if (itr == gpu_resources.end()) {
      return;
    }
    glClearTexImage(itr->second, 0, GL_RGBA, GL_FLOAT, &color.x);
    CHECKGL();
  }

  uint64_t opengl_api::begin_texture_read(const resource_handle& src, const glm::ivec2& size, const texture_read_as as, const bool flip_rows) {
    PROFILE_SECTION("opengl_api::begin_texture_read");
    PROFILE_GPU_SECTION("opengl_api::begin_texture_read");
    const auto src_itr = gpu_resources.find(src.id);
    const auto src_texture = texture_resources.find(src.id);
    if (src_itr == gpu_resources.end() || src_texture == texture_resources.end() || size.x <= 0 || size.y <= 0) {
      return 0;
    }
    const glm::ivec2 from = src_texture->second.get_size();
    if (from.x <= 0 || from.y <= 0) {
      return 0;
    }
    const bool floats = as == texture_read_as::FLOATS;
    GLint depth_bits = 0;
    GLint stencil_bits = 0;
    GLint kept_as = 0;
    glGetTextureLevelParameteriv(src_itr->second, 0, GL_TEXTURE_DEPTH_SIZE, &depth_bits);
    glGetTextureLevelParameteriv(src_itr->second, 0, GL_TEXTURE_STENCIL_SIZE, &stencil_bits);
    glGetTextureLevelParameteriv(src_itr->second, 0, GL_TEXTURE_INTERNAL_FORMAT, &kept_as);
    const bool of_depth = depth_bits > 0;
    /// a depth is one number a pixel, and one kept beside a stencil is not brought back
    if ((of_depth && !floats) || stencil_bits > 0) {
      return 0;
    }
    uint32_t read_from = src_itr->second;

    debug_group_begin("Read Texture");
    /// at another size or the other way up, it is brought to a texture of the read's own
    ///  first, and a depth always is. how far a pixel is, is its nearest pixel's: never
    ///  the mean of two
    if (of_depth || flip_rows || from != size) {
      const size_t kind = of_depth ? 2 : floats ? 1 :
                                                  0;
      const GLenum scratch_as = of_depth ? static_cast<GLenum>(kept_as) : floats ? GL_R32F :
                                                                                   GL_RGBA8;
      if (read_scratch_textures[kind] == 0 || read_scratch_sizes[kind] != size || read_scratch_formats[kind] != scratch_as) {
        if (read_scratch_textures[kind] != 0) {
          glDeleteTextures(1, &read_scratch_textures[kind]);
        }
        glCreateTextures(GL_TEXTURE_2D, 1, &read_scratch_textures[kind]);
        glTextureStorage2D(read_scratch_textures[kind], 1, scratch_as, size.x, size.y);
        read_scratch_sizes[kind] = size;
        read_scratch_formats[kind] = scratch_as;
      }
      if (scaled_read_framebuffer == 0) {
        glCreateFramebuffers(1, &scaled_read_framebuffer);
        glCreateFramebuffers(1, &scaled_draw_framebuffer);
      }
      if (depth_read_framebuffer == 0) {
        /// a depth is copied only to one kept the same way, between framebuffers of depth alone
        glCreateFramebuffers(1, &depth_read_framebuffer);
        glCreateFramebuffers(1, &depth_draw_framebuffer);
        for (const uint32_t of_depth_alone : { depth_read_framebuffer, depth_draw_framebuffer }) {
          glNamedFramebufferDrawBuffer(of_depth_alone, GL_NONE);
          glNamedFramebufferReadBuffer(of_depth_alone, GL_NONE);
        }
      }
      const uint32_t read_framebuffer = of_depth ? depth_read_framebuffer : scaled_read_framebuffer;
      const uint32_t draw_framebuffer = of_depth ? depth_draw_framebuffer : scaled_draw_framebuffer;
      const GLenum attached = of_depth ? GL_DEPTH_ATTACHMENT : GL_COLOR_ATTACHMENT0;
      glNamedFramebufferTexture(read_framebuffer, attached, src_itr->second, 0);
      glNamedFramebufferTexture(draw_framebuffer, attached, read_scratch_textures[kind], 0);
      glBlitNamedFramebuffer(read_framebuffer, draw_framebuffer, 0, flip_rows ? from.y : 0, from.x, flip_rows ? 0 : from.y, 0, 0, size.x, size.y,
                             of_depth ? GL_DEPTH_BUFFER_BIT : GL_COLOR_BUFFER_BIT, floats ? GL_NEAREST : GL_LINEAR);
      read_from = read_scratch_textures[kind];
    }

    /// asked into a buffer of the GPU's: nothing waits here for the pixels
    texture_read asked{ .bytes = static_cast<size_t>(size.x) * static_cast<size_t>(size.y) * 4 };
    glCreateBuffers(1, &asked.buffer);
    glNamedBufferData(asked.buffer, static_cast<GLsizeiptr>(asked.bytes), nullptr, GL_STREAM_READ);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, asked.buffer);
    glGetTextureImage(read_from, 0, of_depth ? GL_DEPTH_COMPONENT : floats ? GL_RED :
                                                                             GL_RGBA,
                      floats ? GL_FLOAT : GL_UNSIGNED_BYTE, static_cast<GLsizei>(asked.bytes), nullptr);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    asked.fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    CHECKGL();
    debug_group_end();

    texture_reads[++last_texture_read] = asked;
    return last_texture_read;
  }

  texture_read_state opengl_api::take_texture_read(const uint64_t read, const std::span<uint8_t> into) {
    PROFILE_SECTION("opengl_api::take_texture_read");
    const auto itr = texture_reads.find(read);
    if (itr == texture_reads.end()) {
      return texture_read_state::GONE;
    }
    /// asked, not waited for: the frame that asked has been given to the GPU since
    const GLenum passed = glClientWaitSync(static_cast<GLsync>(itr->second.fence), 0, 0);
    if (passed == GL_TIMEOUT_EXPIRED) {
      return texture_read_state::WAITING;
    }
    const bool came = passed != GL_WAIT_FAILED && into.size() == itr->second.bytes;
    if (came) {
      glGetNamedBufferSubData(itr->second.buffer, 0, static_cast<GLsizeiptr>(itr->second.bytes), into.data());
    }
    drop_texture_read(read);
    return came ? texture_read_state::CAME : texture_read_state::GONE;
  }

  void opengl_api::drop_texture_read(const uint64_t read) {
    const auto itr = texture_reads.find(read);
    if (itr == texture_reads.end()) {
      return;
    }
    glDeleteSync(static_cast<GLsync>(itr->second.fence));
    glDeleteBuffers(1, &itr->second.buffer);
    texture_reads.erase(itr);
  }

  void opengl_api::present_texture(const resource_handle& handle) {
    PROFILE_SECTION("opengl_api::present_texture");
    PROFILE_GPU_SECTION("opengl_api::present_texture");
    auto gpu_itr = gpu_resources.find(handle.id);
    auto tex_itr = texture_resources.find(handle.id);
    if (gpu_itr == gpu_resources.end() || tex_itr == texture_resources.end()) {
      CORE_LOG_ERROR("Texture resources with ID {} not found. Can't present texture", handle.id);
      return;
    }

    if (present_framebuffer == 0) {
      glCreateFramebuffers(1, &present_framebuffer);
    }

    int32_t width = 0;
    int32_t height = 0;
    SDL_GetWindowSizeInPixels(native_window(), &width, &height);

    const glm::ivec2 size = tex_itr->second.get_size();
    glNamedFramebufferTexture(present_framebuffer, GL_COLOR_ATTACHMENT0, gpu_itr->second, 0);
    glBlitNamedFramebuffer(present_framebuffer, 0, 0, 0, size.x, size.y, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_LINEAR);
    CHECKGL();
  }

  void opengl_api::bind_buffer_resource(const resource_handle& handle, gpu_buffer::buf_type type) {
    PROFILE_SECTION("opengl_api::bind_buffer_resource");

    auto itr = gpu_resources.find(handle.id);
    if (itr == gpu_resources.end()) {
      CORE_LOG_ERROR("Buffer resource with ID {} not found. Can't bind buffer", handle.id);
      return;
    }

    uint32_t buffer_id = itr->second;
    glBindBuffer(get_gl_buffer_type(type), buffer_id);
    CHECKGL();
  }

  void opengl_api::unbind_buffer_resource(const resource_handle& handle) {
    PROFILE_SECTION("opengl_api::unbind_buffer_resource");

    auto itr = gpu_resources.find(handle.id);
    if (itr == gpu_resources.end()) {
      CORE_LOG_ERROR("Buffer resource with ID {} not found.", handle.id);
      return;
    }
    auto buf_itr = buffer_resources.find(handle.id);
    if (buf_itr == buffer_resources.end()) {
      CORE_LOG_ERROR("Buffer resource with ID {} not found in buffer resources.", handle.id);
      return;
    }

    glBindBuffer(get_gl_buffer_type(buf_itr->second.get_buffer_type()), 0);
    CHECKGL();
  }

  void opengl_api::bind_shader_buffer_resource(const resource_handle& handle, const resource_handle& shader_handle, const std::string_view name, uint32_t binding_point, gpu_buffer::buf_type buffer_type) {
    PROFILE_SECTION("opengl_api::bind_shader_buffer_resource");
    auto gpu_itr = gpu_resources.find(handle.id);
    if (gpu_itr == gpu_resources.end()) {
      CORE_LOG_ERROR("Buffer resource with ID {} not found.", handle.id);
      return;
    }
    uint32_t buffer_id = gpu_itr->second;

    ensure_block_binding(shader_handle, name, binding_point, buffer_type);
    glBindBufferBase(get_gl_buffer_type(buffer_type), binding_point, buffer_id);
    CHECKGL();
  }

  ostd::vector<std::string> opengl_api::shader_block_names(const resource_handle& shader_handle) {
    PROFILE_SECTION("opengl_api::shader_block_names");
    ostd::vector<std::string> names;
    auto gpu_itr = gpu_resources.find(shader_handle.id);
    if (gpu_itr == gpu_resources.end()) {
      return names;
    }
    const uint32_t shader_id = gpu_itr->second;

    for (const GLenum kind : { GL_UNIFORM_BLOCK, GL_SHADER_STORAGE_BLOCK }) {
      GLint count = 0;
      glGetProgramInterfaceiv(shader_id, kind, GL_ACTIVE_RESOURCES, &count);
      for (GLint index = 0; index < count; ++index) {
        char name[256] = {};
        GLsizei length = 0;
        glGetProgramResourceName(shader_id, kind, static_cast<GLuint>(index), sizeof(name), &length, name);
        names.emplace_back(name, static_cast<size_t>(length));
      }
    }
    CHECKGL();
    return names;
  }

  void opengl_api::ensure_block_binding(const resource_handle& shader_handle, const std::string_view name, uint32_t binding_point, gpu_buffer::buf_type buffer_type) {
    if (const auto followed = followed_shaders.find(shader_handle.id); followed != followed_shaders.end()) {
      /// the two kinds of buffer may have a block of one name each
      followed_block& block = followed->second.blocks[FNV(name) ^ (static_cast<natural_t>(buffer_type) + 1)];
      if (block.changed == 0 || block.binding_point != binding_point) {
        block = followed_block{ .name = std::string{ name }, .binding_point = binding_point, .buffer_type = buffer_type, .changed = ++followed->second.changes };
      }
    }
    auto key = block_binding_key{ shader_handle.id, FNV(name), buffer_type };
    auto cached = shader_block_bindings.find(key);
    if (cached != shader_block_bindings.end() && (cached->second.block_index == GL_INVALID_INDEX || cached->second.binding_point == binding_point)) {
      return;
    }

    auto gpu_itr = gpu_resources.find(shader_handle.id);
    if (gpu_itr == gpu_resources.end()) {
      CORE_LOG_ERROR("Shader resource with ID {} not found.", shader_handle.id);
      return;
    }
    uint32_t shader_id = gpu_itr->second;

    uint32_t block_index = GL_INVALID_INDEX;
    if (cached != shader_block_bindings.end()) {
      block_index = cached->second.block_index;
    } else {
      std::string name_str{ name };
      if (buffer_type == gpu_buffer::buf_type::UNIFORM_BUFFER) {
        block_index = glGetUniformBlockIndex(shader_id, name_str.c_str());
      } else if (buffer_type == gpu_buffer::buf_type::STORAGE_BUFFER) {
        block_index = glGetProgramResourceIndex(shader_id, GL_SHADER_STORAGE_BLOCK, name_str.c_str());
      }
    }

    if (block_index != GL_INVALID_INDEX) {
      if (buffer_type == gpu_buffer::buf_type::UNIFORM_BUFFER) {
        glUniformBlockBinding(shader_id, block_index, binding_point);
      } else {
        glShaderStorageBlockBinding(shader_id, block_index, binding_point);
      }
    }
    shader_block_bindings.insert_or_assign(key, block_binding{ block_index, binding_point });
    CHECKGL();
  }

  void opengl_api::buffer_data(const resource_handle& handle, uint32_t binding_point, const void* data, size_t size) {
    PROFILE_SECTION("opengl_api::buffer_data");
    PROFILE_GPU_SECTION("opengl_api::buffer_data");
    auto itr = gpu_resources.find(handle.id);
    if (itr == gpu_resources.end()) {
      CORE_LOG_ERROR("Buffer resource with ID {} not found.", handle.id);
      return;
    }

    auto buf_itr = buffer_resources.find(handle.id);
    if (buf_itr == buffer_resources.end()) {
      CORE_LOG_ERROR("Buffer resource with ID {} not found in buffer resources.", handle.id);
      return;
    }
    if (size == 0) {
      CORE_LOG_ERROR("Buffer data size must be greater than 0 for buffer resource with ID {}.", handle.id);
      return;
    }

    uint32_t buffer_id = itr->second;
    glBindBuffer(get_gl_buffer_type(buf_itr->second.get_buffer_type()), buffer_id);
    glBufferData(get_gl_buffer_type(buf_itr->second.get_buffer_type()), size, data, get_gl_buffer_usage(buf_itr->second.get_usage()));
    glBindBuffer(get_gl_buffer_type(buf_itr->second.get_buffer_type()), 0);
    CHECKGL();
  }

  void opengl_api::buffer_range(const resource_handle& handle, uint32_t binding_point, size_t start, size_t size, const void* data) {
    PROFILE_SECTION("opengl_api::buffer_range");

    auto itr = gpu_resources.find(handle.id);
    if (itr == gpu_resources.end()) {
      CORE_LOG_ERROR("Buffer resource with ID {} not found.", handle.id);
      return;
    }

    auto buf_itr = buffer_resources.find(handle.id);
    if (buf_itr == buffer_resources.end()) {
      CORE_LOG_ERROR("Buffer resource with ID {} not found in buffer resources.", handle.id);
      return;
    }

    uint32_t buffer_id = itr->second;
    const auto type = buf_itr->second.get_buffer_type();
    const GLenum gl_type = get_gl_buffer_type(type);
    const bool indexed = (type == gpu_buffer::buf_type::UNIFORM_BUFFER || type == gpu_buffer::buf_type::STORAGE_BUFFER);

    glBindBuffer(gl_type, buffer_id);
    glBufferSubData(gl_type, start, size, data);
    if (indexed) {
      glBindBufferRange(gl_type, binding_point, buffer_id, start, size);
    }
    glBindBuffer(gl_type, 0);
    CHECKGL();
  }

  void opengl_api::bind_mesh_resource(const resource_handle& handle) {
    PROFILE_SECTION("opengl_api::bind_mesh_resource");

    auto itr = gpu_resources.find(handle.id);
    if (itr == gpu_resources.end()) {
      CORE_LOG_ERROR("Mesh resource with ID {} not found.", handle.id);
      return;
    }

    uint32_t mesh_id = itr->second;
    glBindVertexArray(mesh_id);
    CHECKGL();
  }

  void opengl_api::unbind_mesh_resource(const resource_handle& handle) {
    PROFILE_SECTION("opengl_api::unbind_mesh_resource");
    glBindVertexArray(0);
  }

  void opengl_api::set_mesh_vertex_attributes(const resource_handle& handle, const std::span<const vertex_attribute> attributes) {
    PROFILE_SECTION("opengl_api::set_mesh_vertex_attributes");
    auto itr = gpu_resources.find(handle.id);
    if (itr == gpu_resources.end()) {
      CORE_LOG_ERROR("Mesh resource with ID {} not found.", handle.id);
      return;
    }

    size_t stride = 0;
    for (const auto& attr : attributes) {
      stride += attr.size;
    }

    uint32_t mesh_id = itr->second;
    glBindVertexArray(mesh_id);

    size_t offset = 0;
    size_t full_stride = stride * get_gl_attr_size(mesh::FLOAT);
    for (const auto& attr : attributes) {
      size_t full_offset = offset * get_gl_attr_size(mesh::FLOAT);

      glEnableVertexAttribArray(attr.idx);
      glVertexAttribPointer(attr.idx, attr.size, get_gl_attr_type(mesh::FLOAT), GL_FALSE, full_stride, (void*)full_offset);

      offset += attr.size;

      CHECKGL();
    }

    glBindVertexArray(0);
    CHECKGL();
  }

  void opengl_api::draw_mesh(const resource_handle& handle, mesh::primitive_type prim_type, size_t vertex_count, size_t index_count, mesh::attribute_type index_type) {
    PROFILE_SECTION("opengl_api::draw_mesh");
    PROFILE_GPU_SECTION("opengl_api::draw_mesh");
    auto itr = gpu_resources.find(handle.id);
    if (itr == gpu_resources.end()) {
      CORE_LOG_ERROR("Mesh resource with ID {} not found.", handle.id);
      return;
    }

    uint32_t mesh_id = itr->second;
    glBindVertexArray(mesh_id);

    if (index_count > 0) {
      glDrawElements(get_gl_prim_type(prim_type), index_count, GL_UNSIGNED_INT, nullptr);
    } else {
      glDrawArrays(get_gl_prim_type(prim_type), 0, vertex_count);
    }
    CHECKGL();

    glBindVertexArray(0);
    CHECKGL();
  }

  void opengl_api::draw_mesh_part(const resource_handle& handle, mesh::primitive_type prim_type, size_t first_index, size_t index_count, size_t base_vertex) {
    PROFILE_SECTION("opengl_api::draw_mesh_part");
    PROFILE_GPU_SECTION("opengl_api::draw_mesh_part");
    auto itr = gpu_resources.find(handle.id);
    if (itr == gpu_resources.end()) {
      CORE_LOG_ERROR("Mesh resource with ID {} not found.", handle.id);
      return;
    }

    glBindVertexArray(itr->second);
    glDrawElementsBaseVertex(get_gl_prim_type(prim_type), static_cast<GLsizei>(index_count), GL_UNSIGNED_INT,
                             reinterpret_cast<const void*>(first_index * sizeof(uint32_t)), static_cast<GLint>(base_vertex));
    CHECKGL();

    glBindVertexArray(0);
    CHECKGL();
  }

  void opengl_api::draw_mesh_range(const resource_handle& handle, mesh::primitive_type prim_type, size_t first_vertex, size_t vertex_count) {
    PROFILE_SECTION("opengl_api::draw_mesh_range");
    PROFILE_GPU_SECTION("opengl_api::draw_mesh_range");
    auto itr = gpu_resources.find(handle.id);
    if (itr == gpu_resources.end()) {
      CORE_LOG_ERROR("Mesh resource with ID {} not found.", handle.id);
      return;
    }

    glBindVertexArray(itr->second);
    glDrawArrays(get_gl_prim_type(prim_type), static_cast<GLint>(first_vertex), static_cast<GLsizei>(vertex_count));
    CHECKGL();

    glBindVertexArray(0);
    CHECKGL();
  }

  void opengl_api::draw_mesh_instanced(const resource_handle& handle, const draw_call& call) {
    PROFILE_SECTION("opengl_api::draw_mesh_instanced");
    PROFILE_GPU_SECTION("opengl_api::draw_mesh_instanced");
    auto itr = gpu_resources.find(handle.id);
    if (itr == gpu_resources.end()) {
      CORE_LOG_ERROR("Mesh resource with ID {} not found.", handle.id);
      return;
    }

    uint32_t mesh_id = itr->second;
    glBindVertexArray(mesh_id);
    // glDrawElementsInstancedBaseVertexBaseInstance(GL_TRIANGLES, command.index_count, GL_UNSIGNED_INT, (void*)0, 1, command.vertex_offset, 0);
    // glDrawElementsInstancedBaseVertexBaseInstance(get_gl_prim_type(command.draw_mode), command.index_count, GL_UNSIGNED_INT, (void*)0, command.instance_count, command.vertex_offset, 0);
    glBindVertexArray(0);
  }

  void opengl_api::bind_framebuffer_resource(const resource_handle& handle, bool clear) {
    PROFILE_SECTION("opengl_api::bind_framebuffer_resource");
    auto itr = framebuffer_resources.find(handle.id);
    if (itr == framebuffer_resources.end()) {
      CORE_LOG_ERROR("Framebuffer resource with ID {} not found. cannot bind", handle.id);
      return;
    }

    uint32_t framebuffer_id = gpu_resources[handle.id];
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_id);

    CHECKGL();

    if (!itr->second.complete) {
      return;
    }

    const auto& fb = itr->second;
    glViewport(0, 0, fb.size.x, fb.size.y);
    if (clear) {
      clear_viewport(fb.clear_color, fb.clear_mask);
    }
    CHECKGL();
  }

  void opengl_api::unbind_framebuffer_resource(const resource_handle& handle) {
    PROFILE_SECTION("opengl_api::unbind_framebuffer_resource");
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    CHECKGL();
  }

  void opengl_api::framebuffer_texture_2d(const resource_handle& handle, const resource_handle& texture, framebuffer::attachment_type type, uint32_t mip_level, uint32_t color_attachment_index) {
    PROFILE_SECTION("opengl_api::framebuffer_texture_2d");

    if (get_gpu_context() == nullptr) {
      CORE_LOG_ERROR("OpenGL context handle is null, cannot bind framebuffer texture.");
      return;
    }

    auto fb_gpu_itr = gpu_resources.find(handle.id);
    if (fb_gpu_itr == gpu_resources.end()) {
      CORE_LOG_ERROR("Framebuffer resource with ID {} not found.", handle.id);
      return;
    }

    auto text_gpu_itr = gpu_resources.find(texture.id);
    if (text_gpu_itr == gpu_resources.end()) {
      CORE_LOG_ERROR("Framebuffer texture attachment resource with ID {} not found for framebuffer with ID {}.", texture.id, handle.id);
      return;
    }

    int32_t gl_attachment_type = -1;
    if (type == framebuffer::attachment_type::COLOR) {
      gl_attachment_type = GL_COLOR_ATTACHMENT0 + color_attachment_index;
    } else {
      gl_attachment_type = get_gl_fb_attachment_type(type);
    }
    if (gl_attachment_type == -1) {
      CORE_LOG_ERROR("Invalid framebuffer attachment type for OpenGL: {}", static_cast<int>(type));
      return;
    }

    glBindFramebuffer(GL_FRAMEBUFFER, fb_gpu_itr->second);

    auto texture_res_itr = texture_resources.find(texture.id);
    auto cube_map_res_itr = cube_map_resources.find(texture.id);

    bool is_cube_map = texture_res_itr == texture_resources.end() && cube_map_res_itr != cube_map_resources.end();

    if (is_cube_map) {
      glFramebufferTexture(GL_FRAMEBUFFER, gl_attachment_type, text_gpu_itr->second, mip_level);
    } else {
      auto texture_itr = texture_resources.find(texture.id);
      if (texture_itr != texture_resources.end()) {
        glFramebufferTexture2D(GL_FRAMEBUFFER, gl_attachment_type, get_gl_texture_type(texture_itr->second.get_type()), text_gpu_itr->second, mip_level);
      } else {
        CORE_LOG_ERROR("Texture resource with ID {} not found.", texture.id);
      }
    }

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    CHECKGL();
  }

  void opengl_api::finalize_framebuffer(const resource_handle& handle) {
    PROFILE_SECTION("opengl_api::finalize_framebuffer");

    auto fb_itr = gpu_resources.find(handle.id);
    if (fb_itr == gpu_resources.end()) {
      CORE_LOG_ERROR("GPU resource for framebuffer ID {} not found.", handle.id);
      return;
    }

    auto itr = framebuffer_resources.find(handle.id);
    if (itr == framebuffer_resources.end()) {
      CORE_LOG_ERROR("Framebuffer resource with ID {} not found. cannot finalize", handle.id);
      return;
    }

    if (!itr->second.ready_to_finalize) {
      CORE_LOG_ERROR("Framebuffer with ID {} is not complete.", handle.id);
      return;
    }

    glBindFramebuffer(GL_FRAMEBUFFER, fb_itr->second);

    if (itr->second.color_attachments.empty()) {
      glDrawBuffer(GL_NONE);
      glReadBuffer(GL_NONE);
    } else {
      ostd::vector<uint32_t> draw_buffers;
      for (size_t i = 0; i < itr->second.color_attachments.size(); ++i) {
        draw_buffers.push_back(GL_COLOR_ATTACHMENT0 + i);
      }
      glDrawBuffers(draw_buffers.size(), draw_buffers.data());

      /// an explicit depth(-stencil) texture attachment replaces the implicit renderbuffer,
      ///   otherwise attaching the renderbuffer below would clobber it
      const bool has_explicit_depth = itr->second.attachment_textures[static_cast<size_t>(framebuffer::attachment_type::DEPTH)].has_value() ||
        itr->second.attachment_textures[static_cast<size_t>(framebuffer::attachment_type::DEPTH_STENCIL)].has_value();

      if (!has_explicit_depth) {
        /// create the renderbuffer now
        uint32_t renderbuffer_id = 0;
        glGenRenderbuffers(1, &renderbuffer_id);
        glBindRenderbuffer(GL_RENDERBUFFER, renderbuffer_id);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, itr->second.size.x, itr->second.size.y);
        glBindRenderbuffer(GL_RENDERBUFFER, 0);

        auto [rb_itr, rb_inserted] = framebuffer_renderbuffers.emplace(handle.id, renderbuffer_id);
        if (!rb_inserted || rb_itr == framebuffer_renderbuffers.end()) {
          CORE_LOG_ERROR("Failed to create GPU resource for framebuffer renderbuffer ID: {}", handle.id);
          glDeleteRenderbuffers(1, &renderbuffer_id);
          return;
        }

        glBindRenderbuffer(GL_RENDERBUFFER, renderbuffer_id);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, renderbuffer_id);
        glBindRenderbuffer(GL_RENDERBUFFER, 0);

        /// the depth made here is no attachment the framebuffer knows of, so its clear is asked
        ///  for here: a clear of colour does not clear depth with it
        itr->second.clear_mask |= framebuffer::DEPTH_BIT;
      }
    }

    CHECKGL();

    // Check if the framebuffer is complete
    GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    CHECKGL();
    if (status != GL_FRAMEBUFFER_COMPLETE) {
      std::string error_msg;
      switch (status) {
        case GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT:
          error_msg = "Framebuffer incomplete: Attachment point is not complete.";
          break;
        case GL_FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT:
          error_msg = "Framebuffer incomplete: No images are attached to the framebuffer.";
          break;
        case GL_FRAMEBUFFER_INCOMPLETE_DRAW_BUFFER:
          error_msg = "Framebuffer incomplete: Draw buffer is not complete.";
          break;
        case GL_FRAMEBUFFER_INCOMPLETE_READ_BUFFER:
          error_msg = "Framebuffer incomplete: Read buffer is not complete.";
          break;
        case GL_FRAMEBUFFER_UNSUPPORTED:
          error_msg = "Framebuffer unsupported: The combination of internal formats is not supported.";
          break;
        default:
          error_msg = "Framebuffer incomplete: Unknown error.";
          break;
      }
      CORE_LOG_ERROR("Failed to finalize framebuffer with ID {}: ({}) {}", handle.id, status, error_msg);
    } else {
      itr->second.complete = true;
      if (itr->second.complete && itr->second.samples > 1) {
        build_msaa_framebuffer(handle, itr->second);
      }
    }

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    CHECKGL();
  }

  bool opengl_api::shader_built(const resource_handle& handle) {
    return !unbuilt_shaders.contains(handle.id);
  }

  void opengl_api::follow_shader(const resource_handle& shader) {
    followed_shaders.try_emplace(shader.id);
  }

  void opengl_api::keep_followed(const resource_handle& shader, const std::string_view name, followed_value::kind as, int64_t whole, std::span<const float> numbers) {
    if (followed_shaders.empty()) {
      return;
    }
    const auto followed = followed_shaders.find(shader.id);
    if (followed == followed_shaders.end()) {
      return;
    }
    followed_value given{ .as = as, .whole = whole };
    std::ranges::copy(numbers, given.numbers.begin());
    const auto [kept, added] = followed->second.values.try_emplace(FNV(name));
    if (!added && kept->second.as == given.as && kept->second.whole == given.whole && kept->second.numbers == given.numbers) {
      return;
    }
    given.name = added ? std::string{ name } : std::move(kept->second.name);
    given.changed = ++followed->second.changes;
    kept->second = std::move(given);
  }

  void opengl_api::use_shader_twin(const resource_handle& followed_handle, const resource_handle& twin) {
    PROFILE_SECTION("opengl_api::use_shader_twin");
    const auto gpu_itr = gpu_resources.find(twin.id);
    if (gpu_itr == gpu_resources.end()) {
      CORE_LOG_ERROR("Shader resource with ID {} not found.", twin.id);
      return;
    }
    glUseProgram(gpu_itr->second);
    CHECKGL();

    const auto followed_itr = followed_shaders.find(followed_handle.id);
    if (followed_itr == followed_shaders.end()) {
      return;
    }
    followed_shader& followed = followed_itr->second;
    uint64_t& given = followed.given[twin.id];
    if (given == followed.changes) {
      return;
    }
    for (const auto& [hash, value] : followed.values) {
      if (value.changed <= given) {
        continue;
      }
      if (value.as == followed_value::kind::WHOLE) {
        set_integer_uniform(twin, value.name, value.whole);
        continue;
      }
      const uint32_t location = get_shader_uniform_location(twin, value.name);
      if (location == static_cast<uint32_t>(-1)) {
        continue;
      }
      switch (value.as) {
        case followed_value::kind::FLOAT: glUniform1f(location, value.numbers[0]); break;
        case followed_value::kind::VEC2: glUniform2fv(location, 1, value.numbers.data()); break;
        case followed_value::kind::VEC3: glUniform3fv(location, 1, value.numbers.data()); break;
        case followed_value::kind::VEC4: glUniform4fv(location, 1, value.numbers.data()); break;
        case followed_value::kind::MAT4: glUniformMatrix4fv(location, 1, GL_FALSE, value.numbers.data()); break;
        case followed_value::kind::MAT4_TRANSPOSED: glUniformMatrix4fv(location, 1, GL_TRUE, value.numbers.data()); break;
        default: break;
      }
    }
    for (const auto& [hash, block] : followed.blocks) {
      if (block.changed > given) {
        ensure_block_binding(twin, block.name, block.binding_point, block.buffer_type);
      }
    }
    given = followed.changes;
    CHECKGL();
  }

  void opengl_api::set_integer_uniform(const resource_handle& shader, const std::string_view name, int64_t value) {
    keep_followed(shader, name, followed_value::kind::WHOLE, value, {});
    const kept_uniform found = find_shader_uniform(shader, name);
    if (found.location == -1) {
      return;
    }

    /// gl takes a value only through the call for the type the shader declared, and the
    ///  type of the value given here says nothing of that: a texture unit kept as an
    ///  unsigned number is set on a sampler, which is signed
    switch (found.type) {
      case GL_UNSIGNED_INT: glUniform1ui(found.location, static_cast<GLuint>(value)); break;
      case GL_INT64_ARB: glUniform1i64NV(found.location, value); break;
      case GL_UNSIGNED_INT64_ARB: glUniform1ui64NV(found.location, static_cast<GLuint64EXT>(value)); break;
      default: glUniform1i(found.location, static_cast<GLint>(value)); break;
    }
    CHECKGL();
  }

  void opengl_api::set_shader_uniform(const resource_handle& shader, const std::string_view name, int8_t value) {
    PROFILE_SECTION("opengl_api::set_shader_uniform");
    set_integer_uniform(shader, name, static_cast<int64_t>(value));
  }

  void opengl_api::set_shader_uniform(const resource_handle& shader, const std::string_view name, uint8_t value) {
    PROFILE_SECTION("opengl_api::set_shader_uniform");
    set_integer_uniform(shader, name, static_cast<int64_t>(value));
  }

  void opengl_api::set_shader_uniform(const resource_handle& shader, const std::string_view name, int16_t value) {
    PROFILE_SECTION("opengl_api::set_shader_uniform");
    set_integer_uniform(shader, name, static_cast<int64_t>(value));
  }

  void opengl_api::set_shader_uniform(const resource_handle& shader, const std::string_view name, uint16_t value) {
    PROFILE_SECTION("opengl_api::set_shader_uniform");
    set_integer_uniform(shader, name, static_cast<int64_t>(value));
  }

  void opengl_api::set_shader_uniform(const resource_handle& shader, const std::string_view name, int32_t value) {
    PROFILE_SECTION("opengl_api::set_shader_uniform");
    set_integer_uniform(shader, name, static_cast<int64_t>(value));
  }

  void opengl_api::set_shader_uniform(const resource_handle& shader, const std::string_view name, uint32_t value) {
    PROFILE_SECTION("opengl_api::set_shader_uniform");
    set_integer_uniform(shader, name, static_cast<int64_t>(value));
  }

  void opengl_api::set_shader_uniform(const resource_handle& shader, const std::string_view name, int64_t value) {
    PROFILE_SECTION("opengl_api::set_shader_uniform");
    set_integer_uniform(shader, name, value);
  }

  void opengl_api::set_shader_uniform(const resource_handle& shader, const std::string_view name, uint64_t value) {
    PROFILE_SECTION("opengl_api::set_shader_uniform");
    set_integer_uniform(shader, name, static_cast<int64_t>(value));
  }

  void opengl_api::set_shader_uniform(const resource_handle& shader, const std::string_view name, real_t value) {
    PROFILE_SECTION("opengl_api::set_shader_uniform");
    keep_followed(shader, name, followed_value::kind::FLOAT, 0, std::span<const float>{ &value, 1 });

    uint32_t shader_id = get_shader_uniform_location(shader, name);
    if (shader_id == -1) {
      return;
    }

    glUniform1f(shader_id, value);
    CHECKGL();
  }

  void opengl_api::set_shader_uniform(const resource_handle& shader, const std::string_view name, const glm::vec2& value) {
    PROFILE_SECTION("opengl_api::set_shader_uniform");
    keep_followed(shader, name, followed_value::kind::VEC2, 0, std::span<const float>{ glm::value_ptr(value), 2 });

    uint32_t shader_id = get_shader_uniform_location(shader, name);
    if (shader_id == -1) {
      return;
    }

    glUniform2fv(shader_id, 1, glm::value_ptr(value));
    CHECKGL();
  }

  void opengl_api::set_shader_uniform(const resource_handle& shader, const std::string_view name, const glm::vec3& value) {
    PROFILE_SECTION("opengl_api::set_shader_uniform");
    keep_followed(shader, name, followed_value::kind::VEC3, 0, std::span<const float>{ glm::value_ptr(value), 3 });

    uint32_t shader_id = get_shader_uniform_location(shader, name);
    if (shader_id == -1) {
      return;
    }

    glUniform3fv(shader_id, 1, glm::value_ptr(value));
    CHECKGL();
  }

  void opengl_api::set_shader_uniform(const resource_handle& shader, const std::string_view name, const glm::vec4& value) {
    PROFILE_SECTION("opengl_api::set_shader_uniform");
    keep_followed(shader, name, followed_value::kind::VEC4, 0, std::span<const float>{ glm::value_ptr(value), 4 });

    uint32_t shader_id = get_shader_uniform_location(shader, name);
    if (shader_id == -1) {
      return;
    }

    glUniform4fv(shader_id, 1, glm::value_ptr(value));
    CHECKGL();
  }

  void opengl_api::set_shader_uniform(const resource_handle& shader, const std::string_view name, const glm::mat4& value, bool transpose) {
    PROFILE_SECTION("opengl_api::set_shader_uniform");
    keep_followed(shader, name, transpose ? followed_value::kind::MAT4_TRANSPOSED : followed_value::kind::MAT4, 0, std::span<const float>{ glm::value_ptr(value), 16 });

    uint32_t shader_id = get_shader_uniform_location(shader, name);
    if (shader_id == -1) {
      return;
    }

    glUniformMatrix4fv(shader_id, 1, transpose ? GL_TRUE : GL_FALSE, glm::value_ptr(value));
    CHECKGL();
  }

  int32_t opengl_api::get_gpu_api_window_flags() const {
    return SDL_WINDOW_OPENGL;
  }

  framebuffer* opengl_api::create_framebuffer_resource(const resource_handle& handle, resource_type type) {
    PROFILE_SECTION("opengl_api::create_framebuffer_resource");

    auto itr = framebuffer_resources.find(handle.id);
    if (itr != framebuffer_resources.end()) {
      return &itr->second;
    }

    auto [itr2, inserted] = framebuffer_resources.emplace(handle.id, framebuffer(handle));
    if (!inserted || itr2 == framebuffer_resources.end()) {
      CORE_LOG_ERROR("Failed to create framebuffer resource with ID: {}", handle.id);
      return nullptr;
    }

    uint32_t framebuffer_id = 0;
    glGenFramebuffers(1, &framebuffer_id);
    if (framebuffer_id == 0) {
      CORE_LOG_ERROR("Failed to create OpenGL framebuffer resource: {}", glGetError());
      framebuffer_resources.erase(itr2);
      return nullptr;
    }
    CHECKGL();

    auto [gpu_itr, gpu_inserted] = gpu_resources.emplace(handle.id, framebuffer_id);
    if (!gpu_inserted || gpu_itr == gpu_resources.end()) {
      CORE_LOG_ERROR("Failed to create GPU resource for framebuffer ID: {}", handle.id);
      glDeleteFramebuffers(1, &framebuffer_id);
      framebuffer_resources.erase(itr2);
      return nullptr;
    }

    resource_types[handle.id] = type;
    return &itr2->second;
  }

  void opengl_api::destroy_framebuffer_resource(const resource_handle& handle) {
    PROFILE_SECTION("opengl_api::destroy_framebuffer_resource");

    auto itr = framebuffer_resources.find(handle.id);
    if (itr == framebuffer_resources.end()) {
      CORE_LOG_ERROR("Framebuffer resource with ID {} not found. cannot destroy", handle.id);
      return;
    }

    auto rb_itr = framebuffer_renderbuffers.find(handle.id);
    if (rb_itr != framebuffer_renderbuffers.end()) {
      uint32_t renderbuffer_id = rb_itr->second;
      glDeleteRenderbuffers(1, &renderbuffer_id);
      framebuffer_renderbuffers.erase(rb_itr);
    }

    framebuffer_resources.erase(itr);

    if (auto it = framebuffer_msaa_color_rbs.find(handle.id); it != framebuffer_msaa_color_rbs.end()) {
      if (!it->second.empty()) {
        glDeleteRenderbuffers((GLsizei)it->second.size(), it->second.data());
      }
      framebuffer_msaa_color_rbs.erase(it);
    }
    if (auto it = framebuffer_msaa_depth_rbs.find(handle.id); it != framebuffer_msaa_depth_rbs.end()) {
      glDeleteRenderbuffers(1, &it->second);
      framebuffer_msaa_depth_rbs.erase(it);
    }
    if (auto it = framebuffer_msaa_fbos.find(handle.id); it != framebuffer_msaa_fbos.end()) {
      glDeleteFramebuffers(1, &it->second);
      framebuffer_msaa_fbos.erase(it);
    }

    auto gpu_itr = gpu_resources.find(handle.id);
    if (gpu_itr != gpu_resources.end()) {
      uint32_t framebuffer_id = gpu_itr->second;
      glDeleteFramebuffers(1, &framebuffer_id);
      gpu_resources.erase(gpu_itr);
    } else {
      CORE_LOG_ERROR("GPU resource with ID {} not found.", handle.id);
    }

    resource_types.erase(handle.id);
    CHECKGL();
  }

  mesh* opengl_api::create_mesh_resource(const resource_handle& handle, resource_type type) {
    PROFILE_SECTION("opengl_api::create_mesh_resource");

    auto itr = mesh_resources.find(handle.id);
    if (itr != mesh_resources.end()) {
      return &itr->second;
    }

    auto [itr2, inserted] = mesh_resources.emplace(handle.id, mesh(handle));
    if (!inserted || itr2 == mesh_resources.end()) {
      CORE_LOG_ERROR("Failed to create mesh resource with ID: {}", handle.id);
      return nullptr;
    }

    uint32_t mesh_id = 0;
    glGenVertexArrays(1, &mesh_id);
    if (mesh_id == 0) {
      CORE_LOG_ERROR("Failed to create OpenGL mesh resource: {}", glGetError());
      mesh_resources.erase(itr2);
      return nullptr;
    }
    CHECKGL();

    auto [gpu_itr, gpu_inserted] = gpu_resources.emplace(handle.id, mesh_id);
    if (!gpu_inserted || gpu_itr == gpu_resources.end()) {
      CORE_LOG_ERROR("Failed to create GPU resource for mesh ID: {}", handle.id);
      glDeleteVertexArrays(1, &mesh_id);
      mesh_resources.erase(itr2);
      return nullptr;
    }

    CORE_LOG_DEBUG("Created OpenGL mesh resource with ID: {}", handle.id);

    resource_types[handle.id] = type;
    return &itr2->second;
  }

  void opengl_api::destroy_mesh_resource(const resource_handle& handle) {
    PROFILE_SECTION("opengl_api::destroy_mesh_resource");

    auto itr = mesh_resources.find(handle.id);
    if (itr == mesh_resources.end()) {
      CORE_LOG_ERROR("Mesh resource with ID {} not found.", handle.id);
      return;
    }
    itr->second.destroy_resources();
    mesh_resources.erase(itr);

    auto gpu_itr = gpu_resources.find(handle.id);
    if (gpu_itr != gpu_resources.end()) {
      uint32_t mesh_id = gpu_itr->second;
      glDeleteVertexArrays(1, &mesh_id);
      gpu_resources.erase(gpu_itr);
    } else {
      CORE_LOG_ERROR("GPU resource with ID {} not found.", handle.id);
    }

    resource_types.erase(handle.id);
    CHECKGL();
  }

  gpu_buffer* opengl_api::create_buffer_resource(const resource_handle& handle, resource_type type) {
    PROFILE_SECTION("opengl_api::create_buffer_resource");

    auto itr = buffer_resources.find(handle.id);
    if (itr != buffer_resources.end()) {
      return &itr->second;
    }

    auto [itr2, inserted] = buffer_resources.emplace(handle.id, gpu_buffer(handle));
    if (!inserted || itr2 == buffer_resources.end()) {
      CORE_LOG_ERROR("Failed to create buffer resource with ID: {}", handle.id);
      return nullptr;
    }

    uint32_t buffer_id = 0;
    glGenBuffers(1, &buffer_id);
    if (buffer_id == 0) {
      CORE_LOG_ERROR("Failed to create OpenGL buffer resource: {}", glGetError());
      buffer_resources.erase(itr2);
      return nullptr;
    }
    CHECKGL();

    auto [gpu_itr, gpu_inserted] = gpu_resources.emplace(handle.id, buffer_id);
    if (!gpu_inserted || gpu_itr == gpu_resources.end()) {
      CORE_LOG_ERROR("Failed to create GPU resource for buffer ID: {}", handle.id);
      glDeleteBuffers(1, &buffer_id);
      buffer_resources.erase(itr2);
      return nullptr;
    }

    resource_types[handle.id] = type;

    return &itr2->second;
  }

  void opengl_api::destroy_buffer_resource(const resource_handle& handle) {
    PROFILE_SECTION("opengl_api::destroy_buffer_resource");

    auto itr = buffer_resources.find(handle.id);
    if (itr == buffer_resources.end()) {
      CORE_LOG_ERROR("Buffer resource with ID {} not found.", handle.id);
      return;
    }

    buffer_resources.erase(itr);

    auto gpu_itr = gpu_resources.find(handle.id);
    if (gpu_itr != gpu_resources.end()) {
      uint32_t buffer_id = gpu_itr->second;
      glDeleteBuffers(1, &buffer_id);
      gpu_resources.erase(gpu_itr);
    } else {
      CORE_LOG_ERROR("GPU resource with ID {} not found.", handle.id);
    }

    resource_types.erase(handle.id);
    CHECKGL();
  }

  texture* opengl_api::create_texture_resource(const resource_handle& handle, resource_type type) {
    PROFILE_SECTION("opengl_api::create_texture_resource");

    auto itr = texture_resources.find(handle.id);
    OTHER_ASSERT(itr == texture_resources.end(), "Texture resource with ID {} already exists.", handle.id);

    auto [itr2, inserted] = texture_resources.emplace(handle.id, texture(handle));
    if (!inserted || itr2 == texture_resources.end()) {
      CORE_LOG_ERROR("Failed to create texture resource with ID: {}", handle.id);
      return nullptr;
    }

    /// create gpu resource here because texture does not have same requirements as shader
    uint32_t texture_id = 0;
    glGenTextures(1, &texture_id);
    if (texture_id == 0) {
      CORE_LOG_ERROR("Failed to create OpenGL texture resource: {}", glGetError());
      texture_resources.erase(itr2);
      return nullptr;
    }
    CHECKGL();

    auto [gpu_itr, gpu_inserted] = gpu_resources.emplace(handle.id, texture_id);
    if (!gpu_inserted || gpu_itr == gpu_resources.end()) {
      CORE_LOG_ERROR("Failed to create GPU resource for texture ID: {}", handle.id);
      glDeleteTextures(1, &texture_id);
      texture_resources.erase(itr2);
      return nullptr;
    }

    resource_types[handle.id] = type;
    return &itr2->second;
  }

  void opengl_api::destroy_texture_resource(const resource_handle& handle) {
    PROFILE_SECTION("opengl_api::destroy_texture_resource");
    drop_srgb_view(handle.id);

    auto itr = texture_resources.find(handle.id);
    if (itr == texture_resources.end()) {
      CORE_LOG_ERROR("Texture resource with ID {} not found.", handle.id);
      return;
    }

    texture_resources.erase(itr);

    auto gpu_itr = gpu_resources.find(handle.id);
    if (gpu_itr != gpu_resources.end()) {
      uint32_t texture_id = gpu_itr->second;
      glDeleteTextures(1, &texture_id);
      gpu_resources.erase(gpu_itr);
    } else {
      CORE_LOG_ERROR("GPU resource with ID {} not found.", handle.id);
    }

    resource_types.erase(handle.id);
    CHECKGL();
  }

  cube_map* opengl_api::create_cube_map_resource(const resource_handle& handle, resource_type type) {
    PROFILE_SECTION("opengl_api::create_cube_map_resource");

    auto itr = cube_map_resources.find(handle.id);
    OTHER_ASSERT(itr == cube_map_resources.end(), "Cube map resource with ID {} already exists.", handle.id);

    auto [itr2, inserted] = cube_map_resources.emplace(handle.id, cube_map(handle));
    if (!inserted || itr2 == cube_map_resources.end()) {
      CORE_LOG_ERROR("Failed to create cube map resource with ID: {}", handle.id);
      return nullptr;
    }

    /// create gpu resource here because cube map does not have same requirements as shader
    uint32_t cube_map_id = 0;
    glGenTextures(1, &cube_map_id);
    if (cube_map_id == 0) {
      CORE_LOG_ERROR("Failed to create OpenGL cube map resource: {}", glGetError());
      cube_map_resources.erase(itr2);
      return nullptr;
    }
    CHECKGL();

    auto [gpu_itr, gpu_inserted] = gpu_resources.emplace(handle.id, cube_map_id);
    if (!gpu_inserted || gpu_itr == gpu_resources.end()) {
      CORE_LOG_ERROR("Failed to create GPU resource for cube map ID: {}", handle.id);
      glDeleteTextures(1, &cube_map_id);
      cube_map_resources.erase(itr2);
      return nullptr;
    }

    resource_types[handle.id] = type;
    return &itr2->second;
  }

  void opengl_api::destroy_cube_map_resource(const resource_handle& handle) {
    PROFILE_SECTION("opengl_api::destroy_cube_map_resource");

    auto itr = cube_map_resources.find(handle.id);
    if (itr == cube_map_resources.end()) {
      CORE_LOG_ERROR("Cube map resource with ID {} not found.", handle.id);
      return;
    }

    cube_map_resources.erase(itr);

    auto gpu_itr = gpu_resources.find(handle.id);
    if (gpu_itr != gpu_resources.end()) {
      uint32_t cube_map_id = gpu_itr->second;
      glDeleteTextures(1, &cube_map_id);
      gpu_resources.erase(gpu_itr);
    } else {
      CORE_LOG_ERROR("GPU resource with ID {} not found.", handle.id);
    }

    resource_types.erase(handle.id);
    CHECKGL();
  }

  shader* opengl_api::create_shader_resource(const resource_handle& handle, resource_type type) {
    PROFILE_SECTION("opengl_api::create_shader_resource");

    auto itr = shader_resources.find(handle.id);
    if (itr != shader_resources.end()) {
      return &itr->second;
    }

    /// \note we don't create the gpu resource here because the shader needs to be compiled and linked first,
    ///      which is done in compile_and_attach_source and finalize_shader methods.
    auto [itr2, inserted] = shader_resources.emplace(handle.id, shader(handle));
    if (!inserted || itr2 == shader_resources.end()) {
      CORE_LOG_ERROR("Failed to create shader resource with ID: {}", handle.id);
      return nullptr;
    }

    resource_types[handle.id] = type;
    return &itr2->second;
  }

  void opengl_api::destroy_shader_resource(const resource_handle& handle) {
    PROFILE_SECTION("opengl_api::destroy_shader_resource");

    auto itr = shader_resources.find(handle.id);
    if (itr == shader_resources.end()) {
      CORE_LOG_ERROR("Shader resource with ID {} not found.", handle.id);
      return;
    }

    shader_resources.erase(itr);

    auto gpu_itr = gpu_resources.find(handle.id);
    if (gpu_itr != gpu_resources.end()) {
      uint32_t shader_id = gpu_itr->second;
      glDeleteProgram(shader_id);
      gpu_resources.erase(gpu_itr);
    } else {
      CORE_LOG_ERROR("GPU resource with ID {} not found.", handle.id);
    }

    std::erase_if(shader_uniforms, [&](const auto& entry) { return entry.first.resource_id == handle.id; });
    followed_shaders.erase(handle.id);
    unbuilt_shaders.erase(handle.id);
    for (auto& [id, followed] : followed_shaders) {
      followed.given.erase(handle.id);
    }
    std::erase_if(shader_block_bindings, [&](const auto& entry) { return entry.first.shader_id == handle.id; });

    resource_types.erase(handle.id);
    CHECKGL();
  }

  int32_t opengl_api::get_gl_access_flags(access_flags flags) const {
    if (flags & access_flags::READ_WRITE) {
      return GL_READ_WRITE;
    }
    if (flags & access_flags::READ) {
      return GL_READ_ONLY;
    }
    if (flags & access_flags::WRITE) {
      return GL_WRITE_ONLY;
    }
    OTHER_ASSERT(false, "Unsupported access flags: {}", static_cast<int>(flags));
    return -1;
  }

  int32_t opengl_api::get_gl_render_polygon_mode(render_polygon_mode mode) const {
    switch (mode) {
      case POLYGON_MODE_FILL: return GL_FILL;
      case POLYGON_MODE_LINE: return GL_LINE;
      case POLYGON_MODE_POINT: return GL_POINT;
      default:
        CORE_LOG_ERROR("Unsupported polygon mode: {}", mode);
        return -1;
    }
  }

  int32_t opengl_api::get_gl_stencil_func(stencil_func func) const {
    switch (func) {
      case stencil_func::STENCIL_NEVER: return GL_NEVER;
      case stencil_func::STENCIL_LESS: return GL_LESS;
      case stencil_func::STENCIL_EQUAL: return GL_EQUAL;
      case stencil_func::STENCIL_LEQUAL: return GL_LEQUAL;
      case stencil_func::STENCIL_GREATER: return GL_GREATER;
      case stencil_func::STENCIL_NOTEQUAL: return GL_NOTEQUAL;
      case stencil_func::STENCIL_GEQUAL: return GL_GEQUAL;
      case stencil_func::STENCIL_ALWAYS: return GL_ALWAYS;
      default:
        CORE_LOG_ERROR("Unsupported stencil function: {}", func);
        return -1;  // Invalid function
    }
  }

  int32_t opengl_api::get_gl_stencil_op(stencil_op op) const {
    switch (op) {
      case stencil_op::STENCIL_KEEP: return GL_KEEP;
      case stencil_op::STENCIL_ZERO: return GL_ZERO;
      case stencil_op::STENCIL_REPLACE: return GL_REPLACE;
      case stencil_op::STENCIL_INCR: return GL_INCR;
      case stencil_op::STENCIL_INCR_WRAP: return GL_INCR_WRAP;
      case stencil_op::STENCIL_DECR: return GL_DECR;
      case stencil_op::STENCIL_DECR_WRAP: return GL_DECR_WRAP;
      case stencil_op::STENCIL_INVERT: return GL_INVERT;
      default:
        CORE_LOG_ERROR("Unsupported stencil operation: {}", op);
        return -1;  // Invalid operation
    }
  }

  int32_t opengl_api::get_gl_depth_func(depth_func func) const {
    switch (func) {
      case depth_func::DEPTH_NEVER: return GL_NEVER;
      case depth_func::DEPTH_LESS: return GL_LESS;
      case depth_func::DEPTH_EQUAL: return GL_EQUAL;
      case depth_func::DEPTH_LEQUAL: return GL_LEQUAL;
      case depth_func::DEPTH_GREATER: return GL_GREATER;
      case depth_func::DEPTH_NOTEQUAL: return GL_NOTEQUAL;
      case depth_func::DEPTH_GEQUAL: return GL_GEQUAL;
      case depth_func::DEPTH_ALWAYS: return GL_ALWAYS;
      default:
        CORE_LOG_ERROR("Unsupported depth function: {}", func);
        return -1;  // Invalid function
    }
  }

  int32_t opengl_api::get_gl_texture_type(texture::tex_type type) const {
    switch (type) {
      case texture::tex_type::TEXTURE_1D:
        return GL_TEXTURE_1D;

      case texture::tex_type::TEXTURE_2D:
        return GL_TEXTURE_2D;

      case texture::tex_type::TEXTURE_3D:
        return GL_TEXTURE_3D;

      case texture::tex_type::TEXTURE_CUBE:
        return GL_TEXTURE_CUBE_MAP;

      case texture::tex_type::TEXTURE_CUBE_ARRAY:
        return GL_TEXTURE_CUBE_MAP_ARRAY;

      case texture::tex_type::TEXTURE_CUBE_FACE_POSITIVE_X:
        return GL_TEXTURE_CUBE_MAP_POSITIVE_X;

      case texture::tex_type::TEXTURE_CUBE_FACE_NEGATIVE_X:
        return GL_TEXTURE_CUBE_MAP_NEGATIVE_X;

      case texture::tex_type::TEXTURE_CUBE_FACE_POSITIVE_Y:
        return GL_TEXTURE_CUBE_MAP_POSITIVE_Y;

      case texture::tex_type::TEXTURE_CUBE_FACE_NEGATIVE_Y:
        return GL_TEXTURE_CUBE_MAP_NEGATIVE_Y;

      case texture::tex_type::TEXTURE_CUBE_FACE_POSITIVE_Z:
        return GL_TEXTURE_CUBE_MAP_POSITIVE_Z;

      case texture::tex_type::TEXTURE_CUBE_FACE_NEGATIVE_Z:
        return GL_TEXTURE_CUBE_MAP_NEGATIVE_Z;

      default:
        CORE_LOG_ERROR("Unsupported texture type: {}", type);
        return -1;  // Invalid type
    }
  }

  int32_t opengl_api::get_gl_texture_format(texture::format format) const {
    switch (format) {
      case texture::format::R8: return GL_R8;
      case texture::format::RG8: return GL_RG8;

      case texture::format::R16F: return GL_R16F;
      case texture::format::R32F: return GL_R32F;
      case texture::format::RG16F: return GL_RG16F;
      case texture::format::RGBA16F: return GL_RGBA16F;
      case texture::format::RGBA32U:
      case texture::format::RGBA32F:
        return GL_RGBA32F;

      case texture::format::RGBA8: return GL_RGBA8;
      case texture::format::RGB8: return GL_RGB8;
      case texture::format::DEPTHF: return GL_DEPTH_COMPONENT32F;
      default:
        CORE_LOG_ERROR("Unsupported texture format: {}", format);
        return -1;  // Invalid format
    }
  }

  int32_t opengl_api::get_gl_texture_channel_format(texture::format format) const {
    switch (format) {
      case texture::format::R8: return GL_RED;
      case texture::format::RG8: return GL_RG;
      case texture::format::RGB8: return GL_RGB;
      case texture::format::DEPTHF: return GL_DEPTH_COMPONENT;
      case texture::format::R16F: return GL_RED;
      case texture::format::R32F: return GL_RED;
      case texture::format::RG16F: return GL_RG;
      case texture::format::RGBA16F:
      case texture::format::RGBA32F:
      case texture::format::RGBA8:
      case texture::format::RGBA8U:
      case texture::format::RGBA32U:
        return GL_RGBA;
      default:
        CORE_LOG_ERROR("Unsupported texture channel format: {}", format);
        return -1;  // Invalid channel format
    }
  }

  int32_t opengl_api::get_gl_texture_format_type(texture::format format) const {
    switch (format) {
      case texture::format::R16F:
      case texture::format::R32F:
      case texture::format::RG16F:
      case texture::format::RGBA16F:
      case texture::format::RGBA32F:
      case texture::format::DEPTHF:
        return GL_FLOAT;
      case texture::format::RGBA32U:
        return GL_UNSIGNED_INT;
      case texture::format::RGBA8U:
      case texture::format::RGBA8:
      case texture::format::RGB8:
      case texture::format::RG8:
      case texture::format::R8:
        return GL_UNSIGNED_BYTE;

      default:
        CORE_LOG_ERROR("Unsupported texture format type: {}", format);
        return -1;  // Invalid format type
    }
  }

  int32_t opengl_api::get_gl_texture_filter(texture::filter filter) const {
    switch (filter) {
      case texture::filter::NEAREST: return GL_NEAREST;
      case texture::filter::LINEAR: return GL_LINEAR;
      case texture::filter::LINEAR_MIPMAP_NEAREST: return GL_LINEAR_MIPMAP_NEAREST;
      case texture::filter::NEAREST_MIPMAP_LINEAR: return GL_NEAREST_MIPMAP_LINEAR;
      case texture::filter::NEAREST_MIPMAP_NEAREST: return GL_NEAREST_MIPMAP_NEAREST;
      case texture::filter::LINEAR_MIPMAP_LINEAR: return GL_LINEAR_MIPMAP_LINEAR;
      default:
        CORE_LOG_ERROR("Unsupported texture filter: {}", filter);
        return -1;  // Invalid filter
    }
  }

  int32_t opengl_api::get_gl_texture_wrap_mode(texture::wrap wrap) const {
    switch (wrap) {
      case texture::wrap::CLAMP_TO_EDGE:
        return GL_CLAMP_TO_EDGE;

      case texture::wrap::MIRRORED_REPEAT:
        return GL_MIRRORED_REPEAT;

      case texture::wrap::REPEAT:
        return GL_REPEAT;

      case texture::wrap::CLAMP_TO_BORDER:
        return GL_CLAMP_TO_BORDER;

      default:
        CORE_LOG_ERROR("Unsupported texture wrap mode: {}", wrap);
        return -1;  // Invalid wrap mode
    }
  }

  bool opengl_api::format_supports_auto_mipgen(texture::format f) const {
    switch (f) {
      case texture::format::R8:
      case texture::format::RG8:
      case texture::format::RGB8:
      case texture::format::RGBA8:
      case texture::format::BGRA8:
      case texture::format::R16F:
      case texture::format::RG16F:
      case texture::format::RGBA16F:
      case texture::format::RG11B10F:
      case texture::format::RGB9E5F:
      case texture::format::R32F:
      case texture::format::RG32F:
      case texture::format::RGBA32F:
        return true;
      default:  // int/uint and depth
        return false;
    }
  }

  int32_t opengl_api::get_gl_buffer_type(gpu_buffer::buf_type type) const {
    switch (type) {
      case gpu_buffer::buf_type::VERTEX_BUFFER:
        return GL_ARRAY_BUFFER;

      case gpu_buffer::buf_type::INDEX_BUFFER:
        return GL_ELEMENT_ARRAY_BUFFER;

      case gpu_buffer::buf_type::UNIFORM_BUFFER:
        return GL_UNIFORM_BUFFER;

      case gpu_buffer::buf_type::STORAGE_BUFFER:
        return GL_SHADER_STORAGE_BUFFER;

      default:
        CORE_LOG_ERROR("Unsupported buffer type: {}", type);
        return -1;  // Invalid type
    }
  }

  int32_t opengl_api::get_gl_buffer_usage(gpu_buffer::usage usage) const {
    switch (usage) {
      case gpu_buffer::usage::STATIC:
        return GL_STATIC_DRAW;

      case gpu_buffer::usage::DYNAMIC:
        return GL_DYNAMIC_DRAW;

      case gpu_buffer::usage::STREAM:
        return GL_STREAM_DRAW;

      default:
        CORE_LOG_ERROR("Unsupported buffer usage: {}", usage);
        return -1;  // Invalid usage
    }
  }

  int32_t opengl_api::get_gl_barrier_mask(shader::compute_barrier_type barrier_type) const {
    switch (barrier_type) {
      case shader::compute_barrier_type::SHADER_IMAGE_ACCESS: return GL_SHADER_IMAGE_ACCESS_BARRIER_BIT;
      case shader::compute_barrier_type::SHADER_STORAGE: return GL_SHADER_STORAGE_BARRIER_BIT;
      case shader::compute_barrier_type::UNIFORM_BARRIER: return GL_UNIFORM_BARRIER_BIT;
      case shader::compute_barrier_type::TEXTURE_FETCH: return GL_TEXTURE_FETCH_BARRIER_BIT;
      case shader::compute_barrier_type::ALL_BARRIER: return GL_ALL_BARRIER_BITS;
      default:
        CORE_LOG_ERROR("Unsupported compute barrier type: {}", barrier_type);
        return -1;  // Invalid barrier type
    }
  }

  int32_t opengl_api::get_gl_attr_type(mesh::attribute_type type) const {
    switch (type) {
      case mesh::attribute_type::BYTE: return GL_BYTE;
      case mesh::attribute_type::UNSIGNED_BYTE: return GL_UNSIGNED_BYTE;
      case mesh::attribute_type::SHORT: return GL_SHORT;
      case mesh::attribute_type::UNSIGNED_SHORT: return GL_UNSIGNED_SHORT;
      case mesh::attribute_type::INT: return GL_INT;
      case mesh::attribute_type::UNSIGNED_INT: return GL_UNSIGNED_INT;
      case mesh::attribute_type::FLOAT: return GL_FLOAT;
      case mesh::attribute_type::DOUBLE: return GL_DOUBLE;
      default:
        CORE_LOG_ERROR("Unsupported attribute type: {}", type);
        return -1;  // Invalid type
    }
  }

  int32_t opengl_api::get_gl_attr_size(mesh::attribute_type type) const {
    switch (type) {
      case mesh::attribute_type::BYTE:
        return sizeof(int8_t);
      case mesh::attribute_type::UNSIGNED_BYTE:
        return sizeof(uint8_t);

      case mesh::attribute_type::SHORT:
        return sizeof(int16_t);
      case mesh::attribute_type::UNSIGNED_SHORT:
        return sizeof(uint16_t);

      case mesh::attribute_type::INT:
        return sizeof(int32_t);
      case mesh::attribute_type::UNSIGNED_INT:
        return sizeof(uint32_t);

      case mesh::attribute_type::FLOAT:
        return sizeof(float);
      case mesh::attribute_type::DOUBLE:
        return sizeof(double);

      default:
        CORE_LOG_ERROR("Unsupported attribute type: {}", type);
        return -1;  // Invalid type
    }
  }

  int32_t opengl_api::get_gl_prim_type(mesh::primitive_type type) const {
    switch (type) {
      case mesh::primitive_type::POINTS:
        return GL_POINTS;

      case mesh::primitive_type::LINES:
        return GL_LINES;

      case mesh::primitive_type::LINE_STRIP:
        return GL_LINE_STRIP;

      case mesh::primitive_type::TRIANGLES:
        return GL_TRIANGLES;

      case mesh::primitive_type::TRIANGLE_STRIP:
        return GL_TRIANGLE_STRIP;

      case mesh::primitive_type::TRIANGLE_FAN:
        return GL_TRIANGLE_FAN;

      default:
        CORE_LOG_ERROR("Unsupported primitive type: {}", type);
        return -1;  // Invalid type
    }
  }

  int32_t opengl_api::get_gl_fb_attachment_type(framebuffer::attachment_type type) const {
    switch (type) {
      case framebuffer::attachment_type::COLOR:
        return GL_COLOR_ATTACHMENT0;

      case framebuffer::attachment_type::DEPTH:
        return GL_DEPTH_ATTACHMENT;

      case framebuffer::attachment_type::STENCIL:
        return GL_STENCIL_ATTACHMENT;

      case framebuffer::attachment_type::DEPTH_STENCIL:
        return GL_DEPTH_STENCIL_ATTACHMENT;

      default:
        CORE_LOG_ERROR("Unsupported framebuffer attachment type: {}", type);
        return -1;
    }
  }

  int32_t opengl_api::get_gl_clear_bits(int32_t mask) const {
    int32_t gl_bits = 0;

    /// each bit is its own: a pass that clears its colour and reads the depth another pass
    ///  wrote, as the see-through pass does, keeps that depth
    if ((mask & framebuffer::COLOR_BIT) == framebuffer::COLOR_BIT) {
      gl_bits |= GL_COLOR_BUFFER_BIT;
    }
    if ((mask & framebuffer::DEPTH_BIT) == framebuffer::DEPTH_BIT) {
      gl_bits |= GL_DEPTH_BUFFER_BIT;
    }

    if ((mask & framebuffer::STENCIL_BIT) == framebuffer::STENCIL_BIT) {
      gl_bits |= GL_STENCIL_BUFFER_BIT;
    }

    return gl_bits;
  }

  void opengl_api::build_msaa_framebuffer(const resource_handle& handle, const framebuffer& fb) {
    PROFILE_SECTION("opengl_api::build_msaa_framebuffer");
    const uint32_t samples = clamp_sample_count(fb.samples);
    if (samples <= 1) {
      return;
    }

    uint32_t msaa_fbo = 0;
    glGenFramebuffers(1, &msaa_fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, msaa_fbo);

    ostd::vector<uint32_t> color_rbs;
    ostd::vector<uint32_t> draw_bufs;
    color_rbs.reserve(fb.color_attachments.size());

    for (size_t i = 0; i < fb.color_attachments.size(); ++i) {
      const texture& t = texture_resources.at(fb.color_attachments[i].id);
      const int32_t internal_format = get_gl_texture_format(t.get_format());
      OTHER_ASSERT(internal_format != -1, "MSAA: unsupported color format for attachment {}", i);

      uint32_t rb = 0;
      glGenRenderbuffers(1, &rb);
      glBindRenderbuffer(GL_RENDERBUFFER, rb);
      glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, internal_format, fb.size.x, fb.size.y);
      glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + i, GL_RENDERBUFFER, rb);
      color_rbs.push_back(rb);
      draw_bufs.push_back(GL_COLOR_ATTACHMENT0 + i);
    }

    uint32_t depth_rb = 0;
    glGenRenderbuffers(1, &depth_rb);
    glBindRenderbuffer(GL_RENDERBUFFER, depth_rb);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_DEPTH24_STENCIL8, fb.size.x, fb.size.y);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, depth_rb);
    glBindRenderbuffer(GL_RENDERBUFFER, 0);

    if (!draw_bufs.empty()) glDrawBuffers((GLsizei)draw_bufs.size(), draw_bufs.data());

    const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    OTHER_ASSERT(status == GL_FRAMEBUFFER_COMPLETE, "MSAA framebuffer for resource {} incomplete: 0x{:x}", handle.id, status);

    framebuffer_msaa_fbos[handle.id] = msaa_fbo;
    framebuffer_msaa_color_rbs[handle.id] = std::move(color_rbs);
    framebuffer_msaa_depth_rbs[handle.id] = depth_rb;

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    CHECKGL();
  }

  void opengl_api::resolve_msaa_framebuffer(natural_t fb_id) {
    PROFILE_SECTION("opengl_api::resolve_msaa_framebuffer");
    PROFILE_GPU_SECTION("opengl_api::resolve_msaa_framebuffer");
    const framebuffer& fb = framebuffer_resources.at(fb_id);
    const uint32_t msaa = framebuffer_msaa_fbos.at(fb_id);
    const uint32_t resolve = (uint32_t)get_resource_handle(fb_id);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, msaa);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, resolve);

    for (size_t i = 0; i < fb.color_attachments.size(); ++i) {
      glReadBuffer(GL_COLOR_ATTACHMENT0 + i);
      glDrawBuffer(GL_COLOR_ATTACHMENT0 + i);
      glBlitFramebuffer(0, 0, fb.size.x, fb.size.y,
                        0, 0, fb.size.x, fb.size.y,
                        GL_COLOR_BUFFER_BIT, GL_NEAREST);
    }

    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    CHECKGL();
  }

  uint32_t opengl_api::clamp_sample_count(uint32_t requested) const {
    if (requested <= 1) {
      return 1;
    }

    GLint max_samples = 1;
    glGetIntegerv(GL_MAX_SAMPLES, &max_samples);
    uint32_t s = requested;
    if (s != 2 && s != 4 && s != 8) {
      s = 4;
    }
    while (s > 1 && (GLint)s > max_samples) {
      s >>= 1;
    }
    return s;
  }

  int32_t opengl_api::get_resource_handle(natural_t id) const {
    auto itr = gpu_resources.find(id);
    if (itr != gpu_resources.end()) {
      return itr->second;
    }

    CORE_LOG_ERROR("Resource handle with ID {} not found.", id);
    return -1;  // Resource not found
  }

  uint32_t opengl_api::get_shader_uniform_location(const resource_handle& shader, const std::string_view name) {
    return find_shader_uniform(shader, name).location;
  }

  opengl_api::kept_uniform opengl_api::find_shader_uniform(const resource_handle& shader, const std::string_view name) {
    auto key = uniform_key{ shader.id, FNV(name) };
    {
      auto itr = shader_uniforms.find(key);
      if (itr != shader_uniforms.end()) {
        return itr->second;
      }
    }

    auto shader_itr = gpu_resources.find(shader.id);
    if (shader_itr == gpu_resources.end()) {
      CORE_LOG_ERROR("Shader resource with ID {} not found.", shader.id);
      return kept_uniform{ .location = static_cast<uint32_t>(-1) };
    }

    uint32_t shader_id = shader_itr->second;
    std::string name_str{ name };
    GLint location = glGetUniformLocation(shader_id, name_str.c_str());
    CHECKGL();

    GLint type = 0;
    if (location != -1) {
      /// gl lists an array by its name and not by an element's, and an element has the
      ///  array's type
      if (name_str.ends_with(']')) {
        name_str.erase(name_str.rfind('['));
      }
      const char* listed = name_str.c_str();
      GLuint index = GL_INVALID_INDEX;
      glGetUniformIndices(shader_id, 1, &listed, &index);
      if (index != GL_INVALID_INDEX) {
        glGetActiveUniformsiv(shader_id, 1, &index, GL_UNIFORM_TYPE, &type);
      }
      CHECKGL();
    }

    /// memoize -1 too, else absent names re-query gl every frame
    const kept_uniform found{ .location = static_cast<uint32_t>(location), .type = static_cast<uint32_t>(type) };
    auto [itr, inserted] = shader_uniforms.emplace(key, found);
    OTHER_ASSERT(inserted, "Failed to insert uniform '{}' for shader with ID {} into cache.", name, shader.id);
    if (location != -1) {
      CORE_LOG_DEBUG("Found uniform '{}' in shader with ID {} at location {}", name, shader.id, location);
    }
    return found;
  }

  namespace {

    void check_for_gl_error(const char* func_name, const char* file, int line) {
      GLenum err;

      constexpr static int max_errors = 10;
      int error_count = 0;
      do {
        err = glGetError();
        switch (err) {
          case GL_NO_ERROR:
            break;

          case GL_INVALID_ENUM:
            CORE_LOG_ERROR("OpenGL error in {} at {}:{}: GL_INVALID_ENUM", func_name, file, line);
            break;

          case GL_INVALID_VALUE:
            CORE_LOG_ERROR("OpenGL error in {} at {}:{}: GL_INVALID_VALUE", func_name, file, line);
            break;

          case GL_INVALID_OPERATION:
            CORE_LOG_ERROR("OpenGL error in {} at {}:{}: GL_INVALID_OPERATION", func_name, file, line);
            break;

          case GL_OUT_OF_MEMORY:
            CORE_LOG_ERROR("OpenGL error in {} at {}:{}: GL_OUT_OF_MEMORY", func_name, file, line);
            break;

          case GL_INVALID_FRAMEBUFFER_OPERATION:
            CORE_LOG_ERROR("OpenGL error in {} at {}:{}: GL_INVALID_FRAMEBUFFER_OPERATION", func_name, file, line);
            break;

          default:
            CORE_LOG_ERROR("Unknown OpenGL error code in {} at {}:{}: {}", func_name, file, line, err);
            return;  // Exit on unknown error
        }
        ++error_count;
      } while (err != GL_NO_ERROR && error_count < max_errors);
      if (error_count >= max_errors) {
        assert(false && "Too many OpenGL errors encountered");
      }
    }

  }  // namespace

}  // namespace other