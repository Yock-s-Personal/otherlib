/**
 * \file renderer/renderer_backend.cpp
 **/
#include "renderer/renderer_backend.hpp"

#include <array>
#include <cstdio>
#include <cstdlib>

#ifdef OTHER_ENVIRONMENT_WINDOWS
  #include <io.h>
#endif

#include "SDL3/SDL_events.h"
#include "SDL3/SDL_init.h"
#include "SDL3/SDL_video.h"

#undef main
#include <SDL3/SDL.h>
#include <imgui/imgui.h>
#include <imgui/imgui_internal.h>

#include "core/config_table.hpp"
#include "core/fnv.hpp"
#include "core/logger.hpp"
#include "core/profiler.hpp"
#include "file/path_helpers.hpp"

#include "gpu_resource/texture.hpp"
#include "renderer/backends/opengl_api.hpp"

namespace other {
  namespace backend_keys {

    static constexpr std::string_view kOpenGL = "opengl";
    /// planned second backend; recognized so configs get "not implemented yet", not "unknown"
    static constexpr std::string_view kVulkan = "vulkan";

    static constexpr natural_t kOpenGLHash = FNV(kOpenGL);
    static constexpr natural_t kVulkanHash = FNV(kVulkan);

  }  // namespace backend_keys

  namespace {

    /// a file or a pipe is read by whatever started the program: a build, a test, a proof.
    ///  a console, or nothing at all, is somebody who started it by hand
    bool output_goes_to_a_program() {
#ifdef OTHER_ENVIRONMENT_WINDOWS
      const int out = _fileno(stdout);
      return out >= 0 && _isatty(out) == 0;
#else
      return true;
#endif
    }

    /// the machine cannot draw this program at all: nothing was made that needs taking
    ///  down, and what is left of starting would use a context that is not there. said in
    ///  a box only to somebody who would otherwise see a window come and go
    [[noreturn]] void stop_at_start(const std::string& title, const std::string& why) {
      CORE_LOG_CRITICAL("Drawing could not start, and the program stops here.\n{}", why);
      if (!output_goes_to_a_program()) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title.c_str(), why.c_str(), nullptr);
      }
      std::_Exit(1);
    }

  }  // namespace

  namespace detail {

    void* imgui_allocate(size_t size, void* user_data) {
      return arena::allocate(size);
    }

    void imgui_deallocate(void* ptr, void* user_data) {
      arena::free(ptr);
    }

  };  // namespace detail

  void renderer_backend::on_set(renderer_backend* instance) {
    GImGui = instance->ui_context;
  }

  void renderer_backend::load_backend(const config_table& config, const std::string& name, const glm::uvec2& window_size) {
    PROFILE_SECTION("renderer_backend::load-backend");
    uint32_t flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;

    if (config.get_value<bool>("rendering.fullscreen", false)) {
      flags |= SDL_WINDOW_FULLSCREEN;
    } else if (config.get_value<bool>("rendering.windowed-fullscreen", false)) {
      flags |= SDL_WINDOW_MAXIMIZED;
    }

    {
      PROFILE_SECTION("renderer_backend::load-backend--initialize-sdl3");

      if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
        CORE_LOG_ERROR("Failed to initialize SDL: {}", SDL_GetError());
        return;
      }
    }

    {
      PROFILE_SECTION("renderer_backend::load-backend--create-window-and-load-api");

      scope<window_manager> window_mgr = make_scope<window_manager>();
      CORE_LOG_DEBUG("Creating main window with size: {}x{}", window_size.x, window_size.y);

      natural_t hash = FNV(name);
      switch (hash) {
        case backend_keys::kOpenGLHash: flags |= SDL_WINDOW_OPENGL; break;
        case backend_keys::kVulkanHash:
          CORE_LOG_ERROR("Vulkan backend is not implemented yet; rendering cannot start");
          return;
        default:
          CORE_LOG_ERROR("Unknown rendering backend: {}", name);
          return;
      }

      const std::string title = config.get_value<std::string>("application.name", "Other Environment");

      SDL_Window* window = window_mgr->create_window(title.c_str(), window_size.x, window_size.y, flags);
      OTHER_ASSERT(window != nullptr, "Failed to create main window: {}", SDL_GetError());

      set_rendering_api(make_scope<opengl_api>(), std::move(window_mgr));
      if (const std::string& why = rendering_api_instance->start_failure(); !why.empty()) {
        stop_at_start(title, why);
      }

      const std::string waits = config.get_value<std::string>("rendering.vsync", "off");
      const opt<vsync_mode> vsync = vsync_mode_from_word(waits);
      if (!vsync.has_value()) {
        CORE_LOG_WARN("rendering.vsync is 'off', 'on' or 'adaptive', and '{}' is none of them: it is off.", waits);
      }
      rendering_api_instance->set_vsync(vsync.value_or(vsync_mode::OFF));

      state_flags.backend_loaded = true;
    }

    std::string ui_ini_name = "engine://resources/ui/default_ui_layout.ini";
    asset_path resolved_ui_ini_name = resolve_asset_path(ui_ini_name);
    /// \todo should we assert here?
    if (resolved_ui_ini_name.found()) {
      ui_ini_name = resolved_ui_ini_name.resolved.string();
    } else {
      CORE_LOG_ERROR("UI ini not found");
    }

    static std::string real_ini_name = config.get_value<std::string>("rendering.ui-layout-ini", ui_ini_name);
    /// configured or default, the font goes through the resolver so relative and
    ///  mount-qualified values both fall back to the engine mount
    const std::string font_setting = config.get_value<std::string>("rendering.imgui-font", "engine://resources/fonts/BlexMonoNerdFont-Regular.ttf");
    static std::string main_imgui_font = resolve_asset_path(font_setting).resolved.string();
    {
      PROFILE_SECTION("renderer_backend::load-backend--imgui-init");
      // ImGui::SetAllocatorFunctions(&detail::imgui_allocate, &detail::imgui_deallocate);

      IMGUI_CHECKVERSION();
      ImGui::CreateContext();
      ImGuiIO& io = ImGui::GetIO();
      io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
      io.ConfigFlags |= ImGuiConfigFlags_ViewportsEnable;
      io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
      io.ConfigWindowsMoveFromTitleBarOnly = true;
      io.IniFilename = real_ini_name.c_str();
      ImGui::StyleColorsDark();
      OTHER_ASSERT(!main_imgui_font.empty(), "Failed to find ImGui font: {}", font_setting);

      ImFontConfig config;
      ImFont* font = ImGui::GetIO().Fonts->AddFontFromFileTTF(main_imgui_font.c_str(), 16.0f, &config, kUnicodeExtraRanges);
      OTHER_ASSERT(font != nullptr, "Failed to load ImGui font: {}", main_imgui_font);
      io.FontDefault = font;

      ui_context = ImGui::GetCurrentContext();
      api()->initialize_ui_context();

      ui_context = GImGui;
    }

    state_flags.full_initialization = true;
  }

  void renderer_backend::force_set_backend(scope<rendering_api> api) {
    scope<window_manager> window_mgr = make_scope<window_manager>();
    set_rendering_api(std::move(api), std::move(window_mgr));
    state_flags.forced_api_set = true;
  }

  void renderer_backend::unload_backend() {
    PROFILE_SECTION("renderer_backend::unload_backend");
    if (rendering_api_instance != nullptr) {
      CORE_LOG_DEBUG("Shutting down rendering API instance.");

      /// model sources still registered at shutdown (asset unload never ran) must release their
      ///  gpu half while the api is alive, or ~model_source trips its handles-destroyed assert
      for (auto& [handle, source] : model_sources) {
        destroy_model(*source);
      }
      model_sources.clear();
      material_assets.clear();
      surface_shaders.clear();
      ++resource_changes;

      if (fallback_white.id != 0) {
        texture::destroy_texture(fallback_white);
        fallback_white = {};
      }
      if (fallback_flat_normal.id != 0) {
        texture::destroy_texture(fallback_flat_normal);
        fallback_flat_normal = {};
      }
      if (fallback_cube.id != 0) {
        texture::destroy_texture(fallback_cube);
        fallback_cube = {};
      }
      if (fallback_cube_array.id != 0) {
        texture::destroy_texture(fallback_cube_array);
        fallback_cube_array = {};
      }

      bool should_shutdown_imgui = !state_flags.forced_api_set;
      rendering_api_instance->shutdown_ui_context();

      if (should_shutdown_imgui) {
        ImGui::DestroyContext();
        ui_context = nullptr;
      }

      rendering_api_instance->destroy_windows();

      rendering_api_instance->shutdown();
      rendering_api_instance->verify_shutdown();
      rendering_api_instance = nullptr;

      SDL_Quit();
    }

    state_flags.full_initialization = false;
    state_flags.forced_api_set = false;
  }

  void renderer_backend::handle_event(SDL_Event* event) {
    api()->handle_event(event);
  }

  void renderer_backend::add_model_source(natural_t handle, ref<model_source> source) {
    OTHER_ASSERT(source != nullptr, "Model source cannot be null.");
    OTHER_ASSERT(model_sources.find(handle) == model_sources.end(), "Model source with handle {} already exists.", handle);

    /// imported materials get registry identity here so pipeline pack caches invalidate
    ///  across model reloads: derived keys stay stable per (model, slot), revisions bump
    uint32_t index = 0;
    for (material& mat : source->imported_materials()) {
      mat.key = handle ^ (0x9e3779b97f4a7c15ull * (index + 1));
      mat.revision = ++material_revisions[mat.key];
      ++index;
    }

    model_sources[handle] = std::move(source);
    ++resource_changes;
    CORE_LOG_DEBUG("Added model source with handle: {}", handle);
  }

  ref<model_source> renderer_backend::get_model_source(natural_t handle) const {
    auto it = model_sources.find(handle);
    if (it != model_sources.end()) {
      return it->second;
    }

    return nullptr;
  }

  void renderer_backend::remove_model_source(natural_t handle) {
    auto it = model_sources.find(handle);
    if (it != model_sources.end()) {
      destroy_model(*it->second);

      model_sources.erase(it);
      ++resource_changes;
      CORE_LOG_DEBUG("Removed model source with handle: {}", handle);
    } else {
      CORE_LOG_ERROR("Model source with handle {} not found.", handle);
    }
  }

  void renderer_backend::replace_model_source(natural_t handle, ref<model_source> source) {
    OTHER_ASSERT(source != nullptr, "Model source cannot be null.");
    OTHER_ASSERT(source->uploaded(), "Model source '{}' takes another's place before it is uploaded.", source->get_name());
    auto it = model_sources.find(handle);
    if (it == model_sources.end()) {
      add_model_source(handle, std::move(source));
      return;
    }

    /// a model that still has the old one keeps its data, and finds the new one when the
    ///  count below has moved
    ref<model_source> old = std::move(it->second);
    it->second = std::move(source);
    destroy_model(*old);
    ++resource_changes;
    CORE_LOG_DEBUG("Replaced model source with handle: {}", handle);
  }

  void renderer_backend::upload_model(model_source& source) {
    OTHER_ASSERT(!source.uploaded(), "Model source '{}' is already uploaded.", source.get_name());
    PROFILE_SECTION("renderer_backend::upload_model");

    const model_data& data = source.source_data();
    const std::string& name = data.name;

    ostd::vector<float> vertex_data = vertex::to_gpu_buffer(data.vertices);
    ostd::vector<uint32_t> index_data = index::to_gpu_buffer(data.indices);
    /// the coarser levels after the model's own triangles, where each level says it is
    index_data.insert(index_data.end(), data.detail_indices.begin(), data.detail_indices.end());

    resource_handle mesh_handle = api()->create_resource(name + "_vertex_buffer", resource_type::MESH);
    mesh* m = api()->get_resource_as<mesh>(mesh_handle);
    m->set_primitive_type(mesh::primitive_type::TRIANGLES);

    /// use the static vertex function instead of the one stored in the mesh because we know the layout here and don't
    ///      want the user to be able to get this wrong
    buffer_layout layout = vertex::get_buffer_layout();
    for (const auto& attr : layout) {
      m->add_attribute(attr);
    }

    m->upload_vertex_buffer(name + "_model_vertices", gpu_buffer::usage::STATIC, data.vertices.size(), vertex_data.data(), vertex_data.size() * sizeof(float))
      .upload_index_buffer(name + "_model_indices", gpu_buffer::usage::STATIC, index_data.size(), index_data.data(), index_data.size() * sizeof(uint32_t))
      .finalize_mesh();

    OTHER_ASSERT(m->index_handle().has_value(), "Mesh must have an index buffer handle.");
    /// whoever draws the mesh whole (an outline, a script's wire shape) draws the model's
    ///  own triangles, each part over its own vertices, and none of the coarser levels
    for (const submesh& sm : data.submeshes) {
      m->add_part({ .base_vertex = sm.base_vertex, .first_index = sm.base_idx, .index_count = sm.idx_cnt });
    }

    source.mesh_handle = m->handle();
    source.vertex_buffer_handle = m->vertex_handle();
    source.index_buffer_handle = *m->index_handle();
    CORE_LOG_DEBUG("Uploaded model source '{}' ({} vertices, {} indices)", name, data.vertices.size(), data.indices.size());
  }

  void renderer_backend::destroy_model(model_source& source) {
    PROFILE_SECTION("renderer_backend::destroy_model");
    if (api()->resource_exists(source.index_buffer_handle)) {
      api()->destroy_resource(source.index_buffer_handle);
      CORE_LOG_DEBUG("Destroyed index buffer resource for model source '{}'", source.get_name());
    }
    if (api()->resource_exists(source.vertex_buffer_handle)) {
      api()->destroy_resource(source.vertex_buffer_handle);
      CORE_LOG_DEBUG("Destroyed vertex buffer resource for model source '{}'", source.get_name());
    }
    if (api()->resource_exists(source.mesh_handle)) {
      api()->destroy_resource(source.mesh_handle);
      CORE_LOG_DEBUG("Destroyed mesh resource for model source '{}'", source.get_name());
    }

    source.mesh_handle = {};
    source.vertex_buffer_handle = {};
    source.index_buffer_handle = {};
  }

  void renderer_backend::add_texture(natural_t handle, resource_handle texture_handle) {
    OTHER_ASSERT(texture_handle.id != 0, "Texture resource handle cannot be null.");
    OTHER_ASSERT(texture_assets.find(handle) == texture_assets.end(), "Texture with handle {} already exists.", handle);

    texture_assets[handle] = texture_handle;
    CORE_LOG_DEBUG("Added texture with handle: {}", handle);
  }

  resource_handle renderer_backend::get_texture(natural_t handle) const {
    auto it = texture_assets.find(handle);
    if (it != texture_assets.end()) {
      return it->second;
    }

    return { 0, resource_type::EMPTY };
  }

  void renderer_backend::remove_texture(natural_t handle) {
    auto it = texture_assets.find(handle);
    if (it != texture_assets.end()) {
      texture::destroy_texture(it->second);

      texture_assets.erase(it);
      CORE_LOG_DEBUG("Removed texture with handle: {}", handle);
    } else {
      CORE_LOG_ERROR("Texture with handle {} not found.", handle);
    }
  }

  bool renderer_backend::update_texture(natural_t handle, const glm::ivec4& rect, const std::span<const uint8_t> pixels) {
    PROFILE_SECTION("renderer_backend::update_texture");
    const auto it = texture_assets.find(handle);
    texture* held = it != texture_assets.end() ? api()->get_resource_as<texture>(it->second) : nullptr;
    if (held == nullptr) {
      CORE_LOG_ERROR("Texture with handle {} not found.", handle);
      return false;
    }
    return held->update(rect, pixels.data(), pixels.size());
  }

  void renderer_backend::replace_texture(natural_t handle, resource_handle texture_handle) {
    OTHER_ASSERT(texture_handle.id != 0, "Texture resource handle cannot be null.");
    auto it = texture_assets.find(handle);
    OTHER_ASSERT(it != texture_assets.end(), "Texture with handle {} is not held: there is none to take the place of.", handle);

    const resource_handle replaced = it->second;
    it->second = texture_handle;
    texture::destroy_texture(replaced);
    CORE_LOG_DEBUG("Replaced texture with handle: {}", handle);
  }

  void renderer_backend::add_font(natural_t handle, const std::string& name, const font_data& data) {
    OTHER_ASSERT(data.valid(), "Font '{}' was not made.", name);
    OTHER_ASSERT(font_assets.find(handle) == font_assets.end(), "Font with handle {} already exists.", handle);

    const resource_handle made = upload_font_texture(name, data);
    OTHER_ASSERT(made.id != 0, "Font '{}' has no texture.", name);
    font_assets[handle] = font{ .table = data.table, .texture = made };
    CORE_LOG_DEBUG("Added font with handle: {}", handle);
  }

  const font* renderer_backend::get_font(natural_t handle) const {
    auto it = font_assets.find(handle);
    return it != font_assets.end() ? &it->second : nullptr;
  }

  void renderer_backend::remove_font(natural_t handle) {
    auto it = font_assets.find(handle);
    if (it != font_assets.end()) {
      texture::destroy_texture(it->second.texture);

      font_assets.erase(it);
      CORE_LOG_DEBUG("Removed font with handle: {}", handle);
    } else {
      CORE_LOG_ERROR("Font with handle {} not found.", handle);
    }
  }

  void renderer_backend::add_material(natural_t handle, material mat) {
    OTHER_ASSERT(material_assets.find(handle) == material_assets.end(), "Material with handle {} already exists.", handle);

    mat.key = handle;
    mat.revision = ++material_revisions[handle];
    material_assets[handle] = std::move(mat);
    ++resource_changes;
    CORE_LOG_DEBUG("Added material with handle: {} (revision {})", handle, material_assets[handle].revision);
  }

  void renderer_backend::update_material(natural_t handle, material mat) {
    mat.key = handle;
    mat.revision = ++material_revisions[handle];
    /// one given other values stays where it is; only a new one changes what a handle finds
    const bool is_new = material_assets.find(handle) == material_assets.end();
    material_assets[handle] = std::move(mat);
    if (is_new) {
      ++resource_changes;
    }
  }

  const material* renderer_backend::get_material(natural_t handle) const {
    auto it = material_assets.find(handle);
    if (it != material_assets.end()) {
      return &it->second;
    }

    return nullptr;
  }

  natural_t renderer_backend::load_surface_shader(const filepath& file) {
    PROFILE_SECTION("renderer_backend::load_surface_shader");
    std::error_code ec;
    const filepath whole = std::filesystem::weakly_canonical(file, ec);
    const natural_t handle = FNV((ec ? file : whole).generic_string());
    const std::filesystem::file_time_type written = std::filesystem::last_write_time(file, ec);
    if (const auto before = surface_written.find(handle); !ec && surface_shaders.contains(handle) && before != surface_written.end() && before->second == written) {
      return handle;
    }
    surface_written[handle] = written;
    surface_parse_result read = read_surface_file(file);
    for (const std::string& warning : read.warnings) {
      CORE_LOG_WARN("{}", warning);
    }
    if (!read.success()) {
      CORE_LOG_ERROR("{}", read.error);
      return 0;
    }
    read.made->key = handle;
    read.made->revision = ++surface_revision;
    read.made->file = ec ? file : whole;
    surface_shaders[handle] = std::move(*read.made);
    return handle;
  }

  void renderer_backend::surface_shader_files(ostd::vector<filepath>& into) const {
    for (const auto& [handle, surface] : surface_shaders) {
      if (!surface.file.empty()) {
        into.push_back(surface.file);
      }
    }
  }

  bool renderer_backend::reload_surface_shader(const filepath& file) {
    for (const auto& [handle, surface] : surface_shaders) {
      if (surface.file != file) {
        continue;
      }
      const uint32_t before = surface.revision;
      const std::string name = surface.name;
      /// a material loaded again since may have read it already: then nothing is said
      if (load_surface_shader(file) == 0) {
        CORE_LOG_ERROR("surface shader '{}' changed and is not read as one: the line above says why, and the one before it is still drawing", name);
      } else if (const surface_shader* now = get_surface_shader(handle); now != nullptr && now->revision != before) {
        CORE_LOG_INFO("surface shader '{}' read again: its file changed", name);
      }
      return true;
    }
    return false;
  }

  bool renderer_backend::set_surface_shader(natural_t handle, const std::string_view text, const std::string_view name) {
    surface_parse_result read = read_surface_text(text, name);
    for (const std::string& warning : read.warnings) {
      CORE_LOG_WARN("{}", warning);
    }
    if (!read.success()) {
      CORE_LOG_ERROR("{}", read.error);
      return false;
    }
    read.made->key = handle;
    read.made->revision = ++surface_revision;
    surface_shaders[handle] = std::move(*read.made);
    return true;
  }

  const surface_shader* renderer_backend::get_surface_shader(natural_t handle) const {
    if (handle == 0) {
      return nullptr;
    }
    const auto found = surface_shaders.find(handle);
    return found == surface_shaders.end() ? nullptr : &found->second;
  }

  void renderer_backend::remove_material(natural_t handle) {
    auto it = material_assets.find(handle);
    if (it != material_assets.end()) {
      material_assets.erase(it);
      ++resource_changes;
      CORE_LOG_DEBUG("Removed material with handle: {}", handle);
    } else {
      CORE_LOG_ERROR("Material with handle {} not found.", handle);
    }
  }

  void renderer_backend::add_animation(natural_t handle, animation_clip clip) {
    OTHER_ASSERT(animation_assets.find(handle) == animation_assets.end(), "Animation clip with handle {} already exists.", handle);

    clip.serial = ++animation_serial;
    animation_assets[handle] = std::move(clip);
    CORE_LOG_DEBUG("Added animation clip with handle: {}", handle);
  }

  void renderer_backend::replace_animation(natural_t handle, animation_clip clip) {
    clip.serial = ++animation_serial;
    animation_assets.insert_or_assign(handle, std::move(clip));
    CORE_LOG_DEBUG("Replaced animation clip with handle: {}", handle);
  }

  const animation_clip* renderer_backend::get_animation(natural_t handle) const {
    auto it = animation_assets.find(handle);
    if (it != animation_assets.end()) {
      return &it->second;
    }

    return nullptr;
  }

  void renderer_backend::remove_animation(natural_t handle) {
    auto it = animation_assets.find(handle);
    if (it != animation_assets.end()) {
      animation_assets.erase(it);
      CORE_LOG_DEBUG("Removed animation clip with handle: {}", handle);
    } else {
      CORE_LOG_ERROR("Animation clip with handle {} not found.", handle);
    }
  }

  void renderer_backend::set_animation_graph(natural_t handle, animation_graph graph) {
    OTHER_ASSERT(graph.linked, "Animation graph '{}' with handle {} was not linked before it was registered.", graph.name, handle);

    animation_graph& held = animation_graphs[handle];
    graph.replaced = held.serial;
    graph.replaced_parameters.clear();
    for (const graph_parameter& parameter : held.parameters) {
      graph.replaced_parameters.push_back(parameter.name);
    }
    graph.serial = ++animation_graph_serial;
    held = std::move(graph);
    CORE_LOG_DEBUG("Registered animation graph '{}' with handle: {}", held.name, handle);
  }

  const animation_graph* renderer_backend::get_animation_graph(natural_t handle) const {
    const auto it = animation_graphs.find(handle);
    return it != animation_graphs.end() && it->second.linked ? &it->second : nullptr;
  }

  void renderer_backend::remove_animation_graph(natural_t handle) {
    const auto it = animation_graphs.find(handle);
    if (it == animation_graphs.end() || !it->second.linked) {
      CORE_LOG_ERROR("Animation graph with handle {} not found.", handle);
      return;
    }
    /// emptied where it is: a player that is on it finds it is on nothing
    animation_graph gone;
    gone.serial = ++animation_graph_serial;
    it->second = std::move(gone);
    CORE_LOG_DEBUG("Removed animation graph with handle: {}", handle);
  }

  resource_handle renderer_backend::get_fallback_texture(fallback_texture kind) {
    OTHER_ASSERT(rendering_api_instance != nullptr, "Rendering API must be loaded before fallback textures are requested.");

    /// one texel a face, never read for what is in it
    if (kind == fallback_texture::CUBE) {
      if (fallback_cube.id == 0) {
        const std::pair filters{ texture::filter::LINEAR, texture::filter::LINEAR };
        const std::tuple wraps{ texture::wrap::CLAMP_TO_EDGE, texture::wrap::CLAMP_TO_EDGE, texture::wrap::CLAMP_TO_EDGE };
        fallback_cube = texture::create("__sampler_fallback_cube", texture::tex_type::TEXTURE_CUBE, texture::format::RGBA8, filters, wraps, 1, false, 1, 1);
        OTHER_ASSERT(fallback_cube.id != 0, "Failed to create a cube sampler's fallback texture.");
      }
      return fallback_cube;
    }
    if (kind == fallback_texture::CUBE_ARRAY) {
      if (fallback_cube_array.id == 0) {
        fallback_cube_array = texture::create_cube_array("__sampler_fallback_cube_array", texture::format::RGBA8, std::pair{ texture::filter::LINEAR, texture::filter::LINEAR }, 1, 1, 1);
        OTHER_ASSERT(fallback_cube_array.id != 0, "Failed to create the fallback texture of a sampler of cubes.");
      }
      return fallback_cube_array;
    }

    resource_handle& handle = kind == fallback_texture::FLAT_NORMAL ? fallback_flat_normal : fallback_white;
    if (handle.id != 0) {
      return handle;
    }

    const bool normal = kind == fallback_texture::FLAT_NORMAL;
    /// flat tangent-space normal (128,128,255) decodes to (0,0,1); white multiplies out to identity
    const std::array<uint8_t, 4> pixel = normal ?
      std::array<uint8_t, 4>{ 128, 128, 255, 255 } :
      std::array<uint8_t, 4>{ 255, 255, 255, 255 };

    handle = api()->create_resource(normal ? "__material_fallback_flat_normal" : "__material_fallback_white", resource_type::TEXTURE);
    OTHER_ASSERT(handle.id != 0, "Failed to create material fallback texture resource.");

    texture& text = *api()->get_resource_as<texture>(handle);
    text.set_type(texture::tex_type::TEXTURE_2D)
      .set_format(texture::format::RGBA8)
      .set_size(1, 1)
      .set_filter(texture::filter::NEAREST, texture::filter::NEAREST)
      .set_wrap_mode(texture::wrap::REPEAT, texture::wrap::REPEAT)
      .set_data(const_cast<uint8_t*>(pixel.data()), pixel.size());
    text.finalize_texture();
    text.data = nullptr;
    text.data_size = 0;

    return handle;
  }

  void renderer_backend::set_rendering_api(scope<rendering_api> api, scope<window_manager> window_mgr) {
    OTHER_ASSERT(api != nullptr, "Rendering API instance cannot be null.");
    OTHER_ASSERT(window_mgr != nullptr, "Window manager instance cannot be null.");
    PROFILE_SECTION("renderer_backend::set-rendering-api");
    rendering_api_instance = std::move(api);
    rendering_api_instance->initialize(std::move(window_mgr));
  }

}  // namespace other