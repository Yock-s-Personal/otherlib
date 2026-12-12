/**
 * \file renderer/render_pipeline.cpp
 **/
#include "renderer/render_pipeline.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <string>
#include <unordered_set>

#include <glm/glm.hpp>

#include "core/job_system.hpp"
#include "file/path_helpers.hpp"
#include "thread/thread_safety.hpp"

#include "gpu_resource/renderer_resource.hpp"
#include "gpu_resource/shader_source.hpp"
#include "renderer/camera.hpp"
#include "renderer/render_graph.hpp"
#include "renderer/renderer.hpp"
#include "renderer/resource_tag.hpp"

#include "gpu_structs.hpp"
#include "pipeline_definition.hpp"

namespace other {
  namespace {

    // clang-format off
    constexpr float kQuadVertices[] = {
      -1.0f,  1.0f,  0.0f, 1.0f,
      -1.0f, -1.0f,  0.0f, 0.0f,
       1.0f, -1.0f,  1.0f, 0.0f,
      -1.0f,  1.0f,  0.0f, 1.0f,
       1.0f, -1.0f,  1.0f, 0.0f,
       1.0f,  1.0f,  1.0f, 1.0f,
    };
    // clang-format on

    ostd::vector<uint8_t> read_seed_texture_file(const filepath& path) {
      OTHER_ASSERT(std::filesystem::exists(path), "Seed texture file does not exist: {}", path.string());
      std::ifstream file(path, std::ios::binary);
      OTHER_ASSERT(file.is_open(), "Failed to open seed texture file: {}", path.string());
      return ostd::vector<uint8_t>(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    }

  }  // namespace

  void render_pipeline::initialize_pipeline(renderer* renderer) {
    PROFILE_SECTION("render_pipeline::initialize_pipeline");
    renderer_ptr = renderer;
    graph = arena_allocator<render_graph>{}.allocate(renderer_ptr);

    /// stale packs must not survive a reload - the layout itself may have changed
    material_pack_cache.clear();
    default_material_pack.clear();
    /// and its buffers are new ones, with nothing in them
    sent_filling = 0;

    create_resources_from_def();
    build_tag_maps();

    graph->start_pipeline();
    build_passes_from_def();
    graph->end_pipeline();

    build_pass_runtimes();
    /// a twin's blocks are its pipeline's, which has said what it found
    if (!is_twin()) {
      report_unattached_blocks();
    }

    validate();

    if (valid && !definition.display_texture_name.empty()) {
      auto handle_opt = find_texture_by_name(definition.display_texture_name);
      if (!handle_opt.has_value()) {
        CORE_LOG_ERROR("Pipeline '{}' specifies display texture '{}', but no such resource was found.", definition.name, definition.display_texture_name);
      } else {
        screen_texture_handle = *handle_opt;
      }
    }
  }

  void render_pipeline::shutdown_pipeline() {
    PROFILE_SECTION("render_pipeline::shutdown_pipeline");
    /// before what they borrowed goes
    drop_twins();
    destroy_resources();

    material_pack_cache.clear();
    default_material_pack.clear();

    destroy_pass_runtimes();

    arena_allocator<render_graph>{}.free(graph);
    graph = nullptr;

    renderer_ptr = nullptr;
  }

  bool render_pipeline::has_pass(natural_t pass_id) const {
    return pass_runtimes.find(pass_id) != pass_runtimes.end();
  }

  pass_runtime& render_pipeline::get_pass_runtime(natural_t pass_id) {
    auto itr = pass_runtimes.find(pass_id);
    OTHER_ASSERT(itr != pass_runtimes.end(), "Pass runtime with id {} not found.", pass_id);
    return itr->second;
  }

  void render_pipeline::rebuild() {
    graph->end_pipeline();
  }

  bool render_pipeline::reload(pipeline_definition&& new_def) {
    if (renderer_ptr == nullptr) {
      CORE_LOG_ERROR("Cannot reload pipeline - not initialized.");
      return false;
    }

    renderer* r = renderer_ptr;
    shutdown_pipeline();
    definition = std::move(new_def);
    initialize_pipeline(r);
    return valid;
  }

  void render_pipeline::prepare_frame(render_data* data) {
    PROFILE_SECTION("render_pipeline::prepare_frame");
    frame_render_data = data;
    if (frame_render_data == nullptr) {
      /// possible if scene is empty
      return;
    }

    /// before the lights are sent: each is told which map is its own
    choose_shadowed_lights(*data);
    const bool frames_too = frame_data_unsent(data->filling, owner().sent_filling);
    bind_frame_resources(*data, frames_too);
    owner().sent_filling = data->filling;
    if (frames_too) {
      OTHER_STAT_COUNT("draw.frame-sends", 1);
    }
  }

  void render_pipeline::choose_shadowed_lights(render_data& data) {
    PROFILE_SECTION("render_pipeline::choose_shadowed_lights");
    const bool drawn = std::ranges::any_of(pass_runtimes, [](const auto& entry) -> bool { return entry.second.light_shadow; });
    light_shadow_view view;
    view.most = drawn ? renderer_ptr->shadowed_lights() : 0;
    view.map_size = shadow_map_size("OE_light_shadow_map");
    const opt<frustum> seen = cull_volume(cull_against::VIEW, data);
    if (seen.has_value()) {
      view.seen = &*seen;
    }
    if (data.primary_camera != nullptr) {
      view.eye = data.primary_camera->position;
    }
    /// the shaders are given no more than their buffer holds: a light past that is not
    ///  drawn, so it has no shadow map either
    const size_t given = std::min(data.lights.size(), gpu::kMaxLights);
    if (data.lights.size() > gpu::kMaxLights && !told_of_lights_left_out) {
      CORE_LOG_WARN("the scene has {} lights and no more than {} are drawn: {} are left out", data.lights.size(), gpu::kMaxLights, data.lights.size() - gpu::kMaxLights);
    }
    told_of_lights_left_out = data.lights.size() > gpu::kMaxLights;
    light_maps = choose_light_shadows(std::span<const gpu::light>{ data.lights.data(), given }, data.light_casts, view);

    /// the frame's lights are every view's: what the view before this one said is unsaid
    for (gpu::light& lit : data.lights) {
      if (lit.light_type == gpu::light::kSpot || lit.light_type == gpu::light::kPoint) {
        lit.direction.w = 0.f;
      }
    }
    for (uint32_t i = 0; i < light_maps.count; ++i) {
      data.lights[light_maps.lights[i].light].direction.w = static_cast<float>(i + 1);
    }
  }

  void render_pipeline::bind_frame_resources(const render_data& data, const bool frames_too) {
    ASSERT_MAIN_THREAD();
    PROFILE_SECTION("render_pipeline::pump_pipeline_per_frame_bindings");

    auto& reg = renderer_ptr->get_binding_registry();

    ostd::unordered_set<uint64_t> visited;
    for (auto& [pass_id, runtime] : pass_runtimes) {
      OTHER_ASSERT(runtime.def != nullptr, "pass_runtime[{}] has null def", pass_id);

      for (size_t i = 0; i < runtime.def->bindings.size(); ++i) {
        const auto& bd = runtime.def->bindings[i];
        if (bd.scope != binding_scope::PER_FRAME || bd.tag.is_none()) {
          continue;
        }

        auto handle_opt = find_tagged(bd.tag);
        // clang-format off
        OTHER_ASSERT(handle_opt.has_value(), "pipeline '{}' pass '{}' binding '{}': no resource for tag '{}' but a producer is declared", 
                     definition.name, runtime.def->name, bd.name, bd.tag.value());
        // clang-format on

        const resource_handle handle = *handle_opt;
        const uint64_t key = (uint64_t(bd.tag.value()) << 32) | handle.id;
        if (!visited.insert(key).second) {
          runtime.state.per_frame_handles[i] = handle;
          continue;
        }

        /// the frame's materials are packed against this pipeline's own layout: the pipeline
        ///  has the shaders' side of it, which a producer that knows no pipeline has not
        if (bd.tag.value() == resource_tag::kMaterialTag && definition.materials.has_value()) {
          if (frames_too) {
            upload_frame_materials(data, handle);
          }
          runtime.state.per_frame_handles[i] = handle;
          continue;
        }

        /// what the view draws of the frame is the pipeline's to say as well: the sun's
        ///  volume is laid out by its own shadow map
        if (bd.tag.value() == resource_tag::kVisibleTag) {
          upload_visible_instances(data, handle);
          runtime.state.per_frame_handles[i] = handle;
          continue;
        }

        /// and which lights reach each part of it
        if (bd.tag.value() == resource_tag::kLightListsTag) {
          upload_light_lists(data, handle);
          runtime.state.per_frame_handles[i] = handle;
          continue;
        }

        /// a producer the registry does not know says nothing of whose its data is: it is
        ///  taken as a view's
        const frame_producer* known = reg.find(bd.tag);
        per_frame_producer_fn binder = known != nullptr ? known->fill : nullptr;
        const bool every_view = known == nullptr || known->every_view;
        if (binder == nullptr) {
          auto* resolver = renderer_ptr->get_pass_executor_resolver();
          if (resolver != nullptr) {
            binder = resolver->resolve_frame_binder("default", bd.tag);
          }
        }

        if (binder == nullptr) {
          // some tags (kScreenTag) legitimately have no producer
          runtime.state.per_frame_handles[i] = handle;
          continue;
        }

        if (every_view || frames_too) {
          binder(*this, data, handle);
        }
        runtime.state.per_frame_handles[i] = handle;
      }
    }
  }

  bool render_pipeline::pass_uses_material_binding(const pass_runtime& runtime) const {
    if (!definition.materials.has_value()) {
      return false;
    }
    for (const auto& bd : runtime.def->bindings) {
      if (bd.tag.value() == resource_tag::kMaterialTag) {
        return true;
      }
    }
    return false;
  }

  void render_pipeline::apply_material_sampler_uniforms(const frame_node* node) {
    OTHER_ASSERT(node != nullptr, "Frame node must not be null in apply_material_sampler_uniforms.");
    if (!definition.materials.has_value() || !node->pass->shader_handle.has_value()) {
      return;
    }

    auto& sh = renderer_ptr->get_resource<shader>(*node->pass->shader_handle);
    for (const auto& slot : definition.materials->texture_slots) {
      sh.set_uniform(slot.uniform, static_cast<int32_t>(slot.unit));
    }
  }

  void render_pipeline::bind_material_textures(const render_data& data, size_t draw_index) {
    PROFILE_SECTION("render_pipeline::bind_material_textures");
    if (!definition.materials.has_value() || definition.materials->texture_slots.empty()) {
      return;
    }

    renderer_backend* backend = renderer_ptr->rendering();
    const material* mat = draw_index < data.draw_materials.size() ? data.draw_materials[draw_index] : nullptr;
    for (const auto& slot : definition.materials->texture_slots) {
      natural_t texture_hash = 0;
      if (mat != nullptr) {
        if (const auto it = mat->texture_hashes.find(slot.name_hash); it != mat->texture_hashes.end()) {
          texture_hash = it->second;
        }
      }

      resource_handle handle = texture_hash != 0 ? backend->get_texture(texture_hash) : resource_handle{};
      if (handle.id == 0) {
        /// always bind something: an untextured slot samples a 1x1 stand-in and the shader
        ///  math degenerates to the params - zero shader variants
        const bool normal_slot = slot.name == "normal";
        handle = backend->get_fallback_texture(normal_slot ? renderer_backend::fallback_texture::FLAT_NORMAL : renderer_backend::fallback_texture::WHITE);
      }
      renderer_ptr->get_resource<texture>(handle).bind_for_material(slot.unit, slot.color);
    }
  }

  void render_pipeline::follow_if_surfaced(const resource_handle& made) {
    if (made.id == 0 || !renderer_ptr->resource_exists(made)) {
      return;
    }
    const shader& built = renderer_ptr->get_resource<shader>(made);
    if (std::ranges::any_of(built.sources, [](const std::string& source) -> bool { return source.contains(kSurfaceTextLine); })) {
      renderer_ptr->rendering()->api()->follow_shader(made);
    }
  }

  void render_pipeline::destroy_surface_twins(natural_t of_pass_shader) {
    std::erase_if(surface_twins, [&](const auto& kept) -> bool {
      if (of_pass_shader != 0 && kept.first.first != of_pass_shader) {
        return false;
      }
      if (kept.second.twin.has_value() && renderer_ptr->resource_exists(*kept.second.twin)) {
        renderer_ptr->destroy_resource(*kept.second.twin);
      }
      return true;
    });
  }

  opt<resource_handle> render_pipeline::surface_twin(const resource_handle& pass_shader, const surface_shader& surface) {
    /// the pass's shader is its pipeline's, and so is what is built from it
    if (is_twin()) {
      return twin_of->surface_twin(pass_shader, surface);
    }
    surface_twin_entry& entry = surface_twins[{ pass_shader.id, surface.key }];
    if (entry.revision == surface.revision) {
      return entry.twin;
    }
    PROFILE_SECTION("render_pipeline::surface_twin");
    /// the twin of the file as it was draws until this one is built, and after that
    ///  where this one is not
    const opt<resource_handle> before = entry.twin.has_value() && renderer_ptr->resource_exists(*entry.twin) ? entry.twin : std::nullopt;
    entry = surface_twin_entry{ .revision = surface.revision };
    const auto without = [&]() -> opt<resource_handle> {
      if (before.has_value()) {
        renderer_ptr->destroy_resource(*before);
      }
      return std::nullopt;
    };

    /// copies: making the twin makes a shader, and the pass's own is kept beside it
    const ostd::vector<std::string> sources = renderer_ptr->get_resource<shader>(pass_shader).sources;
    const ostd::vector<filepath> files = renderer_ptr->get_resource<shader>(pass_shader).files;
    const ostd::vector<shader::source_type> stages = renderer_ptr->get_resource<shader>(pass_shader).sources_attached;
    ostd::vector<std::string> made{ sources.begin(), sources.end() };
    bool vertex_placed = false;
    bool fragment_placed = false;
    /// what the pass's fragment stage is: one that lights where it draws, the one that
    ///  writes a solid thing for the shading, the one that draws the see-through things
    bool lights_here = false;
    bool leaves_light = false;
    bool sees_behind = false;
    for (size_t i = 0; i < made.size() && i < stages.size(); ++i) {
      if (stages[i] != shader::VERTEX_SHADER && stages[i] != shader::FRAGMENT_SHADER) {
        continue;
      }
      const bool vertex_stage = stages[i] == shader::VERTEX_SHADER;
      if (!vertex_stage) {
        lights_here = made[i].contains(kSurfaceLightLine);
        leaves_light = made[i].contains("OE_SURFACE_OWN_LIGHT");
        sees_behind = made[i].contains("#define OE_SEES_BEHIND");
      }
      if (opt<std::string> placed = with_surface_text(made[i], surface, vertex_stage, lights_here); placed.has_value()) {
        made[i] = std::move(*placed);
        (vertex_stage ? vertex_placed : fragment_placed) = true;
      }
    }
    if (!vertex_placed) {
      CORE_LOG_WARN("pipeline '{}': a pass that draws the scene has a shader that is not made of the engine's mesh modules, so the surface shader '{}' is not in it; its materials are drawn there without it",
                    definition.name, surface.name);
      return without();
    }
    const bool fills = surface.fills_surface() && fragment_placed;
    const bool lights = surface.lights() && fragment_placed;
    if (!surface.moves_vertices() && !fills && !lights) {
      return without();
    }
    /// a solid thing with a light of its own is lit by the pass that draws it after the
    ///  shading, where the pipeline has that pass: the geometry pass then leaves it dark
    const bool own_light_pass = std::ranges::any_of(definition.passes, [](const pipeline_pass_definition& pass) -> bool { return pass.executor.name == "draw_scene_own_light"; });
    if (leaves_light && lights && !own_light_pass) {
      CORE_LOG_WARN("pipeline '{}' has no pass that lights solid things by a light function of their own (run = draw_scene_own_light): the solid things of surface shader '{}' take the engine's light there",
                    definition.name, surface.name);
    }
    if (leaves_light && surface.sets_mirror && !(lights && own_light_pass)) {
      CORE_LOG_WARN("surface shader '{}' sets 'mirror', which a solid thing lit by the shading pass does not have: it is for see-through things and for those with a light function", surface.name);
    }
    if (sees_behind && surface.reads_behind &&
        !std::ranges::any_of(definition.passes, [](const pipeline_pass_definition& pass) -> bool { return reads_texture_as(pass, "OE_scene_behind"); })) {
      CORE_LOG_WARN("pipeline '{}' gives its see-through pass nothing of what is behind (OE_scene_behind, OE_scene_behind_depth): surface shader '{}' is drawn there with nothing bent", definition.name,
                    surface.name);
    }
    const std::string defines = std::format("#define OE_SURFACE 1\n{}{}{}{}", surface.moves_vertices() ? "#define OE_SURFACE_VERTEX 1\n" : "", fills ? "#define OE_SURFACE_FRAGMENT 1\n" : "",
                                            lights && lights_here ? "#define OE_SURFACE_LIGHT 1\n" : "", lights && own_light_pass ? "#define OE_SURFACE_OWN_LIGHT 1\n" : "");
    for (std::string& source : made) {
      /// after the line that says the language's version, which is first
      const size_t first_line = source.find('\n');
      if (first_line != std::string::npos) {
        source.insert(first_line + 1, defines);
      }
    }

    const auto began = std::chrono::steady_clock::now();
    const resource_handle twin = shader::create_handle(std::format("{}+{}#{}", definition.name, surface.name, pass_shader.id));
    if (twin.id == 0) {
      entry.twin = before;
      return entry.twin;
    }
    shader& built = renderer_ptr->get_resource<shader>(twin);
    built.files = files;
    built.surface_file = surface.file.empty() ? filepath{ surface.name } : surface.file;
    for (size_t i = 0; i < made.size() && i < stages.size(); ++i) {
      built.add_source(made[i], stages[i]);
    }
    built.finalize_shader();
    if (!renderer_ptr->rendering()->api()->shader_built(twin)) {
      CORE_LOG_ERROR("surface shader '{}' did not build into a pass of pipeline '{}': the lines above say why. {}", surface.name, definition.name,
                     before.has_value() ? "the one before it is still drawing" : "its materials are drawn without it");
      renderer_ptr->destroy_resource(twin);
      entry.twin = before;
      return entry.twin;
    }
    CORE_LOG_INFO("surface shader '{}' built into a pass of pipeline '{}' in {:.1f} ms", surface.name, definition.name,
                  std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - began).count());
    without();
    entry.twin = twin;
    return entry.twin;
  }

  void render_pipeline::bind_surface_values(const resource_handle& twin, const surface_shader& surface, const material* mat) {
    PROFILE_SECTION("render_pipeline::bind_surface_values");
    renderer_backend* backend = renderer_ptr->rendering();
    shader& drawing = renderer_ptr->get_resource<shader>(twin);
    uint32_t unit = kFirstSurfacePictureUnit;
    for (const surface_param& param : surface.params) {
      if (param.picture) {
        natural_t texture_hash = 0;
        if (mat != nullptr) {
          if (const auto given = mat->texture_hashes.find(param.name_hash); given != mat->texture_hashes.end()) {
            texture_hash = given->second;
          }
        }
        resource_handle handle = texture_hash != 0 ? backend->get_texture(texture_hash) : resource_handle{};
        if (handle.id == 0) {
          handle = backend->get_fallback_texture(renderer_backend::fallback_texture::WHITE);
        }
        renderer_ptr->get_resource<texture>(handle).bind_for_material(unit, param.color);
        drawing.set_uniform(param.name, static_cast<int32_t>(unit));
        ++unit;
        continue;
      }
      const material_value value = surface_value_of(param, mat);
      switch (value.value_kind) {
        case material_value::kind::F32: drawing.set_uniform(param.name, value.data.x); break;
        case material_value::kind::VEC2: drawing.set_uniform(param.name, glm::vec2(value.data)); break;
        case material_value::kind::VEC3: drawing.set_uniform(param.name, glm::vec3(value.data)); break;
        case material_value::kind::VEC4: drawing.set_uniform(param.name, value.data); break;
        case material_value::kind::I32:
        case material_value::kind::B32: {
          int32_t whole = 0;
          std::memcpy(&whole, &value.data.x, sizeof(whole));
          drawing.set_uniform(param.name, whole);
        } break;

        default: break;
      }
    }
  }

  void render_pipeline::upload_frame_materials(const render_data& data, resource_handle handle) {
    PROFILE_SECTION("render_pipeline::upload_frame_materials");
    const material_layout& layout = *definition.materials;
    /// a frame with nothing drawn still gives the block a buffer: an upload of nothing is refused
    const size_t count = std::max<size_t>(data.materials.size(), 1);
    packed_materials.resize(count * layout.element_size);
    for (size_t i = 0; i < count; ++i) {
      const ostd::vector<uint8_t>& blob = packed_blob_for(i < data.materials.size() ? data.materials[i] : nullptr);
      std::ranges::copy(blob, packed_materials.begin() + static_cast<ptrdiff_t>(i * layout.element_size));
    }
    upload_to_handle(handle, packed_materials.data(), packed_materials.size());
  }

  opt<frustum> render_pipeline::cull_volume(cull_against against, const render_data& data) const {
    frustum volume;
    switch (against) {
      case cull_against::VIEW: {
        if (data.primary_camera == nullptr) {
          return std::nullopt;
        }
        /// the matrices the camera's buffer is filled from: what is tested is what is drawn
        const gpu::camera_data seen = data.primary_camera->to_gpu_data();
        volume.extract_from_matrix(seen.projection_matrix * seen.view_matrix);
      } break;

      case cull_against::LIGHTING_VOLUME: {
        const auto& env = data.simulation_environment;
        volume.set_from_box(bounding_box{ glm::vec3(env.world_min), glm::vec3(env.world_max) });
      } break;

      default: return std::nullopt;
    }
    return volume;
  }

  void render_pipeline::upload_visible_instances(const render_data& data, resource_handle handle) {
    PROFILE_SECTION("render_pipeline::upload_visible_instances");
    std::array<bool, static_cast<size_t>(cull_against::COUNT)> wanted{};
    size_t sets = 0;
    for (const auto& [pass_id, runtime] : pass_runtimes) {
      bool& one = wanted[static_cast<size_t>(runtime.cull)];
      sets += one ? 0 : 1;
      one = true;
    }

    const bool culling = renderer_ptr->culls_views();
    /// the sun's is a volume a cascade
    const shadow_cascades cascades = culling && wanted[static_cast<size_t>(cull_against::SUN_SHADOW)] ? sun_cascades(data) : shadow_cascades{};
    visible_instances.clear();
    visible_instances.reserve(data.instances.size() * (sets + cascades.count) + data.instances.size() / 4 * light_maps.count);
    /// the view's own camera chooses the level of each thing for all of its passes, so a
    ///  thing's shadow and its light are of the shape that is seen
    detail_view view;
    if (data.primary_camera != nullptr) {
      view.eye = data.primary_camera->position;
      view.lens = std::abs(data.primary_camera->to_gpu_data().projection_matrix[1][1]);
      view.error = renderer_ptr->detail_error();
      view.flat = data.primary_camera->orthographic();
    }
    view.layers = data.view_layers;
    /// each volume's draws are a piece of one loop over the workers, into a list of its own
    struct volume_cull {
      culled_draws* out = nullptr;
      frustum volume;
      bool casters_only = false;
    };
    std::array<volume_cull, static_cast<size_t>(cull_against::COUNT) + kMostCascades + kMostLightShadowMaps> culls;
    size_t cull_count = 0;
    for (size_t set = 0; set < culled.size(); ++set) {
      culled[set].made = false;
      culled[set].passed = 0;
      const cull_against against = static_cast<cull_against>(set);
      if (!culling || !wanted[set] || against == cull_against::NOTHING || against == cull_against::SUN_SHADOW || against == cull_against::LIGHT_SHADOW) {
        continue;
      }
      const opt<frustum> volume = cull_volume(against, data);
      if (!volume.has_value()) {
        continue;
      }
      culls[cull_count++] = { .out = &culled[set], .volume = *volume };
    }
    for (uint32_t i = 0; i < kMostCascades; ++i) {
      culled_cascades[i].made = false;
      culled_cascades[i].passed = 0;
      if (i >= cascades.count) {
        continue;
      }
      frustum volume;
      volume.extract_from_matrix(cascades.cascades[i].light_space);
      culls[cull_count++] = { .out = &culled_cascades[i], .volume = volume, .casters_only = true };
    }
    /// and each of the lamps' maps: what is inside a spot light's cone, or a sixth of what
    ///  is round a point light
    const bool lamps = culling && wanted[static_cast<size_t>(cull_against::LIGHT_SHADOW)];
    for (uint32_t i = 0; i < kMostLightShadowMaps; ++i) {
      culled_lights[i].made = false;
      culled_lights[i].passed = 0;
      if (!lamps || i >= light_maps.map_count) {
        continue;
      }
      frustum volume;
      volume.extract_from_matrix(light_maps.maps[i].light_space);
      culls[cull_count++] = { .out = &culled_lights[i], .volume = volume, .casters_only = true };
    }

    parallel_for(cull_count, 1, [&](const size_t first, const size_t last, uint32_t) {
      for (size_t i = first; i < last; ++i) {
        const volume_cull& one = culls[i];
        one.out->own.clear();
        cull_draws(data.draw_calls, data.bounds, one.volume, one.out->own, *one.out, view, one.casters_only);
      }
    });
    /// side by side in the order they were asked for, each draw's stretch moved with them
    uint64_t in_shadow = 0;
    for (size_t i = 0; i < cull_count; ++i) {
      culled_draws& done = *culls[i].out;
      const uint32_t before = static_cast<uint32_t>(visible_instances.size());
      visible_instances.insert(visible_instances.end(), done.own.begin(), done.own.end());
      for (culled_draws::range& stretch : done.ranges) {
        stretch.first += before;
      }
      in_shadow += culls[i].casters_only ? done.passed : 0;
    }
    OTHER_STAT_COUNT("draw.coarser", culled[static_cast<size_t>(cull_against::VIEW)].coarser);
    OTHER_STAT_COUNT("draw.hidden", culled[static_cast<size_t>(cull_against::VIEW)].hidden);
    OTHER_STAT_COUNT("draw.in-view", culled[static_cast<size_t>(cull_against::VIEW)].passed);
    OTHER_STAT_COUNT("draw.in-shadow", in_shadow);
    OTHER_STAT_COUNT("draw.in-lighting", culled[static_cast<size_t>(cull_against::LIGHTING_VOLUME)].passed);

    /// a view with nothing in it still gives the block a buffer: an upload of nothing is refused
    static const uint32_t kNothing = 0;
    if (visible_instances.empty()) {
      upload_to_handle(handle, &kNothing, sizeof(uint32_t));
      return;
    }
    upload_to_handle(handle, visible_instances.data(), visible_instances.size() * sizeof(uint32_t));
  }

  void render_pipeline::upload_light_lists(const render_data& data, resource_handle handle) {
    PROFILE_SECTION("render_pipeline::upload_light_lists");
    lights_by_cell.grid = glm::uvec3{ 0 };
    if (renderer_ptr->lists_lights() && data.primary_camera != nullptr) {
      const gpu::camera_data seen = data.primary_camera->to_gpu_data();
      const light_list_view view{
        .view = seen.view_matrix,
        .projection = seen.projection_matrix,
        .near_plane = seen.camera_features.x,
        .far_plane = seen.camera_features.y,
      };
      /// the lights the shaders are given, as in choose_shadowed_lights
      const size_t given = std::min(data.lights.size(), gpu::kMaxLights);
      make_light_lists(std::span<const gpu::light>{ data.lights.data(), given }, view, lights_by_cell);
    }
    const bool listed = lights_by_cell.grid.x != 0;
    OTHER_STAT_COUNT("draw.lights-listed", listed ? lights_by_cell.listed : 0);

    /// a view with no lists still gives the block a buffer: an upload of nothing is refused
    static const uint32_t kNothing = 0;
    if (!listed) {
      upload_to_handle(handle, &kNothing, sizeof(uint32_t));
      return;
    }
    upload_to_handle(handle, lights_by_cell.packed.data(), lights_by_cell.packed.size() * sizeof(uint32_t));
  }

  const culled_draws* render_pipeline::culled_draws_of(const pass_runtime& runtime) const {
    if (runtime.cull == cull_against::SUN_SHADOW) {
      const culled_draws& lit = culled_cascades[std::min(drawing_cascade, kMostCascades - 1)];
      return lit.made ? &lit : nullptr;
    }
    if (runtime.cull == cull_against::LIGHT_SHADOW) {
      const culled_draws& lit = culled_lights[std::min(drawing_light, kMostLightShadowMaps - 1)];
      return lit.made ? &lit : nullptr;
    }
    const culled_draws& of = culled[static_cast<size_t>(runtime.cull)];
    return of.made ? &of : nullptr;
  }

  const ostd::vector<uint8_t>& render_pipeline::packed_blob_for(const material* mat) {
    const material_layout& layout = *definition.materials;
    if (mat == nullptr) {
      if (default_material_pack.size() != layout.element_size) {
        default_material_pack.resize(layout.element_size);
        layout.pack(nullptr, default_material_pack);
      }
      return default_material_pack;
    }

    if (const auto it = material_pack_cache.find(mat->key); it != material_pack_cache.end() && it->second.revision == mat->revision) {
      return it->second.blob;
    }

    material_pack_entry& entry = material_pack_cache[mat->key];
    entry.revision = mat->revision;
    entry.blob.resize(layout.element_size);
    layout.pack(mat, entry.blob, [&](std::string_view param_name, std::string_view reason) {
      /// a number of its own shader's is not the layout's to know
      if (const surface_shader* own = renderer_ptr->rendering()->get_surface_shader(mat->surface_hash); own != nullptr && own->find(FNV(param_name)) != nullptr) {
        return;
      }
      CORE_LOG_WARN("material '{}' under pipeline '{}': param '{}' {}", mat->name, definition.name, param_name, reason);
    });
    /// an opaque material's own alpha covers everything: what is left of its alpha is each
    ///  instance's tint, which the shader multiplies in and which fades it as it fades any other
    if (layout.base_color_offset.has_value() && surface_of(mat).alpha == alpha_mode::kOpaque) {
      const float whole = 1.f;
      std::memcpy(entry.blob.data() + *layout.base_color_offset + 3 * sizeof(float), &whole, sizeof(whole));
    }
    return entry.blob;
  }

  void render_pipeline::render_frame(renderer* renderer_ptr) {
    OTHER_ASSERT(renderer_ptr != nullptr, "Renderer pointer must not be null.");
    PROFILE_SECTION("render_pipeline::render_frame");

    auto& g = graph->get_graph();
    const auto& execs = graph->get_executors();
    const auto& sort = graph->get_topological_sort();
    if (sort.empty()) {
      return;
    }

    if (frame_render_data == nullptr) {
      return;
    }

    /// the renderer finds a pass's pipeline by the pass's number, which a twin shares
    ///  with its pipeline: it is told whose passes these are
    struct drawing_said {
      renderer* to;
      ~drawing_said() { to->set_drawing_pipeline(nullptr); }
    } const said{ renderer_ptr };
    renderer_ptr->set_drawing_pipeline(this);

    const shadow_cascades cascades = sun_cascades(*frame_render_data);
    const glm::ivec2 shadow_size = shadow_map_size();
    glm::vec4 cascade_reaches{ 0.f };
    for (uint32_t i = 0; i < cascades.count; ++i) {
      cascade_reaches[static_cast<glm::length_t>(i)] = cascades.cascades[i].reach;
    }
    constexpr std::array<std::string_view, kMostCascades> kCascadeNames = { "OE_cascade_to_map[0]", "OE_cascade_to_map[1]", "OE_cascade_to_map[2]", "OE_cascade_to_map[3]" };
    // clang-format off
    constexpr std::array<std::string_view, kMostShadowedLights> kLampNames = {
      "OE_light_shadow_to_map[0]",  "OE_light_shadow_to_map[1]",  "OE_light_shadow_to_map[2]",  "OE_light_shadow_to_map[3]",
      "OE_light_shadow_to_map[4]",  "OE_light_shadow_to_map[5]",  "OE_light_shadow_to_map[6]",  "OE_light_shadow_to_map[7]",
      "OE_light_shadow_to_map[8]",  "OE_light_shadow_to_map[9]",  "OE_light_shadow_to_map[10]", "OE_light_shadow_to_map[11]",
      "OE_light_shadow_to_map[12]", "OE_light_shadow_to_map[13]", "OE_light_shadow_to_map[14]", "OE_light_shadow_to_map[15]",
    };
    constexpr std::array<std::array<std::string_view, kMostProbes>, 3> kProbeNames = { {
      { "OE_probe_place[0]", "OE_probe_place[1]", "OE_probe_place[2]", "OE_probe_place[3]", "OE_probe_place[4]", "OE_probe_place[5]", "OE_probe_place[6]", "OE_probe_place[7]" },
      { "OE_probe_box[0]",   "OE_probe_box[1]",   "OE_probe_box[2]",   "OE_probe_box[3]",   "OE_probe_box[4]",   "OE_probe_box[5]",   "OE_probe_box[6]",   "OE_probe_box[7]" },
      { "OE_probe_from[0]",  "OE_probe_from[1]",  "OE_probe_from[2]",  "OE_probe_from[3]",  "OE_probe_from[4]",  "OE_probe_from[5]",  "OE_probe_from[6]",  "OE_probe_from[7]" },
    } };
    // clang-format on

    /// the sky's picture, or white for a sky of three colours: the sampler is never without
    ///  a texture. a picture finer than the view is read at the level whose texels are a
    ///  pixel's size, so that a bright sun in it does not glitter
    renderer_backend* backend = renderer_ptr->rendering();
    resource_handle sky = frame_render_data->sky_texture != 0 ? backend->get_texture(frame_render_data->sky_texture) : resource_handle{};
    glm::vec4 sky_picture{ 0.f };
    if (sky.id != 0) {
      constexpr float kWholeTurn = 6.2831853f;
      const float across = static_cast<float>(renderer_ptr->get_resource<texture>(sky).get_size().x);
      const camera* seen = frame_render_data->primary_camera;
      const float pixel = seen != nullptr ? glm::radians(seen->fov) / static_cast<float>(std::max(get_render_size().y, 1)) : 0.f;
      const float level = pixel > 0.f ? std::max(std::log2(pixel * across / kWholeTurn), 0.f) : 0.f;
      sky_picture = glm::vec4(1.f, frame_render_data->sky_rotation, frame_render_data->sky_intensity, level);
    } else {
      sky = backend->get_fallback_texture(renderer_backend::fallback_texture::WHITE);
    }
    const sky_light_source sky_source = sky_light_source_of(frame_render_data->simulation_environment, sky_picture.x > 0.f ? sky.id : 0);
    bool made_sky_light = false;
    const glm::vec2 sky_turn{ std::cos(sky_picture.y), std::sin(sky_picture.y) };
    const resource_handle no_cube = backend->get_fallback_texture(renderer_backend::fallback_texture::CUBE);
    const resource_handle no_cubes = backend->get_fallback_texture(renderer_backend::fallback_texture::CUBE_ARRAY);
    const probe_face probe = frame_render_data->drawing_probe;
    const std::span<const shaded_probe> lit_probes = frame_render_data->lit_probes;
    const shaded_grid& lit_grid = frame_render_data->lit_grid;
    /// a view's own camera says which boxes of other values it is in
    if (const camera* seen = frame_render_data->primary_camera; seen != nullptr) {
      frame_render_data->view_post = post_at(frame_render_data->post, frame_render_data->volumes, seen->position);
      frame_render_data->view_fog = fog_at(frame_render_data->fog, frame_render_data->volumes, seen->position);
    } else {
      frame_render_data->view_post = frame_render_data->post;
      frame_render_data->view_fog = frame_render_data->fog;
    }
    post_uniforms post = post_uniforms_of(frame_render_data->view_post, frame_render_data->game_picture, probe.active, frames_drawn++);
    if (meters_exposure(frame_render_data->view_post, probe.active)) {
      const uint32_t view = std::min(frame_render_data->view_index, kExposureViews - 1);
      const auto now = std::chrono::steady_clock::now();
      const float since = exposure_taken[view].has_value() ? std::chrono::duration<float>(now - *exposure_taken[view]).count() : -1.f;
      exposure_taken[view] = now;
      exposure_uniforms_of(post, frame_render_data->view_post, probe.active, view, since);
    }
    const camera* lens = frame_render_data->primary_camera;
    const glm::vec4 focus = lens != nullptr && !lens->orthographic() ? focus_uniforms_of(lens->defocus_angle, lens->focus_dist, lens->fov, probe.active) : glm::vec4(0.f);
    const fog_uniforms fog = fog_uniforms_of(frame_render_data->view_fog);
    /// what moved: the camera's own part of it is this view's camera matrix of the frame
    ///  before, kept a place a view. a view first drawn so, or not for a while, has not moved
    /// what the view's edges are smoothed with. the temporal one keeps one picture: a
    ///  second view asking for it while the first is still drawn has SMAA, and a view
    ///  not drawn for a while, or at another size, starts from the frame itself
    anti_aliasing aliasing = aliasing_of(frame_render_data->view_post, frame_render_data->game_picture, probe.active);
    const glm::ivec2 drawn_size = get_render_size();
    bool picture_kept = false;
    glm::vec2 shift{ 0.f };
    if (aliasing == anti_aliasing::TEMPORAL) {
      const uint32_t view = std::min(frame_render_data->view_index, kExposureViews - 1);
      const auto now = std::chrono::steady_clock::now();
      const bool fresh = temporal.has_value() && std::chrono::duration<float>(now - temporal->taken).count() < kMotionViewKept;
      if (frame_render_data->primary_camera == nullptr || (fresh && temporal->view != view)) {
        aliasing = anti_aliasing::SMAA;
      } else {
        picture_kept = fresh && temporal->size == drawn_size;
        const uint32_t frames = picture_kept ? temporal->frames + 1 : 0;
        temporal = temporal_kept{ .view = view, .taken = now, .size = drawn_size, .frames = frames };
        shift = temporal_shift(frames);
      }
    }
    const glm::vec4 smoothing = aliasing_uniforms_of(aliasing, picture_kept, shift, drawn_size);
    frame_render_data->view_aliasing = aliasing;
    frame_render_data->view_shift = { smoothing.z, smoothing.w };
    glm::vec4 motion =
      frame_render_data->primary_camera != nullptr ? motion_uniforms_of(frame_render_data->view_post, frame_render_data->game_picture, probe.active, aliasing) : glm::vec4(0.f);
    glm::mat4 view_before{ 1.f };
    if (motion.z > 0.f) {
      const uint32_t view = std::min(frame_render_data->view_index, kExposureViews - 1);
      const auto now = std::chrono::steady_clock::now();
      const gpu::camera_data seen_by = frame_render_data->primary_camera->to_gpu_data();
      const glm::mat4 view_now = seen_by.projection_matrix * seen_by.view_matrix;
      const opt<view_kept>& kept = views_before[view];
      view_before = kept.has_value() && std::chrono::duration<float>(now - kept->taken).count() < kMotionViewKept ? kept->matrix : view_now;
      views_before[view] = view_kept{ .matrix = view_now, .taken = now };
    }

    for (const natural_t id : sort) {
      PROFILE_SECTION("render_pipeline::render_frame--render_pass");
      auto node_itr = g.nodes.find(id);
      OTHER_ASSERT(node_itr != g.nodes.end(), "Node with id {} not found in graph.", id);

      frame_node& n = node_itr->second;
      const render_pass* pass = n.pass;
      OTHER_ASSERT(pass != nullptr, "Node {} has null pass", id);

      auto runtime_itr = pass_runtimes.find(pass->id);
      OTHER_ASSERT(runtime_itr != pass_runtimes.end(), "Pass runtime for pass id {} not built - was build_pass_runtimes() called?", pass->id);
      pass_runtime& runtime = runtime_itr->second;

      auto exec_itr = execs.find(pass->id);
      OTHER_ASSERT(exec_itr != execs.end(), "Executor for pass {} (id {}) not found.", pass->name, pass->id);
      const render_graph::pass_executor& exec = exec_itr->second;

      if (runtime.idle != nullptr && runtime.idle(*frame_render_data)) {
        continue;
      }
      /// the sky's light is as it was made while the sky is the one it was made from
      if (runtime.sky_light && owner().sky_light_made.has_value() && *owner().sky_light_made == sky_source) {
        continue;
      }
      /// a probe's face is taken from the picture of a view that is that face, and its
      ///  light is made once the sixth is in
      if ((runtime.probe_capture && !probe.active) || (runtime.probe_light && !(probe.active && probe.last && !probe.grid))) {
        continue;
      }
      /// and of a probe of the grid, the light from all round alone
      if (runtime.grid_light && !(probe.active && probe.last && probe.grid)) {
        continue;
      }

      frame_binding_view bv{
        .defs = std::span{ runtime.def->bindings },
        .per_frame_handles = std::span{ runtime.state.per_frame_handles },
      };
      pass_diagnostics diag{};

      /// the sun's shadow map is drawn once a cascade, each into its own part of the
      ///  texture: only the first clears it
      const bool cascaded = runtime.sun_shadow;
      /// and the lamps' once a map of theirs: not begun in a frame with none
      const bool lamps = !cascaded && runtime.light_shadow;
      const uint32_t iters = cascaded ? cascades.count : lamps ? light_maps.map_count :
                                                                 std::max<uint32_t>(runtime.def->iterations_per_frame, 1u);

      for (uint32_t iter = 0; iter < iters; ++iter) {
        PROFILE_SECTION("render_pipeline::render_frame--render_pass--iteration");
        diag.mark(iter == 0 ? "pass:begin" : "pass:iter");

        drawing_cascade = cascaded ? iter : 0;
        drawing_light = lamps ? iter : 0;
        n.start_pass(renderer_ptr, &runtime, !(cascaded || lamps) || iter == 0);
        if (lamps) {
          const glm::ivec4& cell = light_maps.maps[iter].cell;
          renderer_ptr->rendering()->api()->set_viewport(cell.x, cell.y, cell.z, cell.w);
        }
        if (cascaded) {
          const glm::vec4 cell = cascade_cell(iter, cascades.count) * glm::vec4(shadow_size, shadow_size);
          renderer_ptr->rendering()->api()->set_viewport(static_cast<int32_t>(cell.x), static_cast<int32_t>(cell.y), static_cast<int32_t>(cell.z), static_cast<int32_t>(cell.w));
        }
        /// set on a pipeline by its name: a twin has its pipeline's
        if (const auto& set_values = owner().set_values; !set_values.empty() && n.pass->shader_handle.has_value()) {
          if (const auto set_itr = set_values.find(pass->name); set_itr != set_values.end()) {
            apply_uniforms(renderer_ptr->get_resource<shader>(*n.pass->shader_handle), set_itr->second);
          }
        }
        if (n.pass->shader_handle.has_value() && frame_render_data != nullptr) {
          const auto& env = frame_render_data->simulation_environment;
          shader& lit = renderer_ptr->get_resource<shader>(*n.pass->shader_handle);
          /// what a place is found in the map by: the shading reads these, and the pass
          ///  that draws the map the one matrix of the cascade it is drawing
          for (uint32_t i = 0; i < cascades.count; ++i) {
            lit.set_uniform(kCascadeNames[i], cascades.cascades[i].to_map);
          }
          for (uint32_t i = 0; i < light_maps.count; ++i) {
            lit.set_uniform(kLampNames[i], light_maps.lights[i].to_map);
          }
          /// a picture of bytes is a colour, read as one; one of floats is as it is
          renderer_ptr->get_resource<texture>(sky).bind_for_material(kSkyTextureUnit, true);
          lit.set_uniform("OE_cascade_count", static_cast<int32_t>(cascades.count))
            .set_uniform("OE_cascade_reach", cascade_reaches)
            .set_uniform("OE_light_shadow_grid", static_cast<int32_t>(light_maps.grid))
            .set_uniform("OE_light_space_matrix", lamps ? light_maps.maps[drawing_light].light_space : cascades.cascades[drawing_cascade].light_space)
            /// the direction alone: the fourth number is the sun's size, and the shader's
            ///  uniform is three numbers
            .set_uniform("OE_sun_dir", glm::normalize(glm::vec3(env.sun_direction)))
            /// no more than the buffer holds, or the shading reads past its end
            .set_uniform("OE_num_lights", static_cast<int32_t>(std::min(frame_render_data->lights.size(), gpu::kMaxLights)))
            /// no cells across where this view has no lists: the shading goes through every light
            .set_uniform("OE_light_grid", glm::vec4(glm::vec3(lights_by_cell.grid), 0.f))
            .set_uniform("OE_light_grid_depth", glm::vec2(lights_by_cell.depth_scale, lights_by_cell.depth_bias))
            .set_uniform("OE_light_grid_view", lights_by_cell.to_view)
            .set_uniform("OE_sky_map", static_cast<int32_t>(kSkyTextureUnit))
            .set_uniform("OE_sky_picture", sky_picture)
            .set_uniform("OE_sky_light_made", makes_sky_light ? 1.f : 0.f)
            .set_uniform("OE_sky_turn", sky_turn)
            .set_uniform("OE_window_size", glm::vec2(get_render_size()))
            .set_uniform("OE_time", frame_render_data->shader_time);
        }

        if (n.pass->shader_handle.has_value()) {
          shader& lit = renderer_ptr->get_resource<shader>(*n.pass->shader_handle);
          if (!runtime.reads_sky_cube || !runtime.reads_sky_round_cube) {
            renderer_ptr->get_resource<texture>(no_cube).bind(kNoSkyCubeUnit);
          }
          if (!runtime.reads_sky_cube) {
            lit.set_uniform("OE_sky_cube", static_cast<int32_t>(kNoSkyCubeUnit));
          }
          if (!runtime.reads_sky_round_cube) {
            lit.set_uniform("OE_sky_round_cube", static_cast<int32_t>(kNoSkyCubeUnit));
          }
          if (runtime.reads_probe_cubes) {
            const uint32_t count = static_cast<uint32_t>(std::min<size_t>(lit_probes.size(), kMostProbes));
            lit.set_uniform("OE_probe_count", static_cast<int32_t>(count));
            for (uint32_t i = 0; i < count; ++i) {
              lit.set_uniform(kProbeNames[0][i], lit_probes[i].place_fade)
                .set_uniform(kProbeNames[1][i], lit_probes[i].half_size_slot)
                .set_uniform(kProbeNames[2][i], lit_probes[i].from_intensity);
            }
          } else {
            renderer_ptr->get_resource<texture>(no_cubes).bind(kNoProbeCubesUnit);
            lit.set_uniform("OE_probe_count", 0)
              .set_uniform("OE_probe_cubes", static_cast<int32_t>(kNoProbeCubesUnit))
              .set_uniform("OE_probe_round_cubes", static_cast<int32_t>(kNoProbeCubesUnit));
          }
          if (runtime.reads_grid_cubes) {
            lit.set_uniform("OE_grid_corner", lit_grid.corner_fade).set_uniform("OE_grid_size", lit_grid.size_intensity).set_uniform("OE_grid_counts", lit_grid.counts_made);
          } else {
            renderer_ptr->get_resource<texture>(no_cubes).bind(kNoGridCubesUnit);
            lit.set_uniform("OE_grid_counts", glm::vec4(0.f)).set_uniform("OE_grid_cubes", static_cast<int32_t>(kNoGridCubesUnit));
          }
          /// how the picture is finished. the exposure is the scene's where it says one,
          ///  and the one the pipeline's file set just now where it does not
          if (frame_render_data->view_post.from_scene) {
            lit.set_uniform("OE_exposure", frame_render_data->view_post.exposure);
          }
          lit.set_uniform("OE_post_bloom", post.bloom).set_uniform("OE_post_grade", post.grade).set_uniform("OE_post_filter", post.filter).set_uniform("OE_post_finish", post.finish);
          lit.set_uniform("OE_post_exposure", post.exposure).set_uniform("OE_post_exposure_range", post.exposure_range).set_uniform("OE_post_focus", focus);
          lit.set_uniform("OE_fog_color", fog.color).set_uniform("OE_fog_shape", fog.shape).set_uniform("OE_fog_more", fog.more);
          lit.set_uniform("OE_post_motion", motion).set_uniform("OE_post_aliasing", smoothing);
          lit.set_uniform("OE_view_clear", probe.active ? glm::vec4(0.f) : frame_render_data->view_clear);
          if (motion.z > 0.f) {
            lit.set_uniform("OE_view_before", view_before);
          }
          if (runtime.probe_capture || runtime.probe_light || runtime.grid_light) {
            lit.set_uniform("OE_probe_face", static_cast<int32_t>(probe.face)).set_uniform("OE_probe_slot", static_cast<int32_t>(probe.slot));
          }
        }

        {
          pass_context ctx{
            renderer_ptr,
            this,
            &n,
            frame_render_data,
            bv,
            &diag,
          };
          exec(ctx);
        }
        n.end_pass(renderer_ptr);
      }
      made_sky_light = made_sky_light || runtime.sky_light;
      /// the light is summed from the six faces read coarse: their smaller levels are
      ///  made when the last is in
      if (runtime.probe_capture && probe.last) {
        for (const pipeline_resource_reference& taken : runtime.def->outputs) {
          if (const opt<resource_handle> cube = find_texture_by_name(taken.resource_name); cube.has_value()) {
            renderer_ptr->rendering()->api()->make_texture_mips(*cube);
          }
        }
      }
    }
    /// said after every pass: more than one may make it, a level of a cube each
    if (made_sky_light) {
      owner().sky_light_made = sky_source;
    }
    OTHER_STAT_COUNT("draw.sky-lights-made", made_sky_light ? 1 : 0);
  }

  shadow_cascades render_pipeline::sun_cascades(const render_data& data) const {
    PROFILE_SECTION("render_pipeline::sun_cascades");
    /// a sun told to cast none has no map: nothing is drawn into it and nothing reads it
    if (!data.sun_casts_shadows) {
      return shadow_cascades{};
    }
    cascade_view seen;
    /// to the sun, as the environment holds it and the sky is drawn from it
    seen.to_sun = glm::vec3(data.simulation_environment.sun_direction);
    seen.map_size = shadow_map_size();
    seen.distance = renderer_ptr->shadow_distance();
    if (data.primary_camera != nullptr) {
      const gpu::camera_data camera = data.primary_camera->to_gpu_data();
      seen.view = camera.view_matrix;
      seen.projection = camera.projection_matrix;
      /// nothing past the camera's far plane is drawn to be shaded
      seen.distance = std::min(seen.distance, camera.camera_features.y);
    }
    seen.caster_reach = std::max(seen.distance, 100.f);

    uint32_t count = 1;
    for (const auto& [pass_id, runtime] : pass_runtimes) {
      if (runtime.sun_shadow) {
        count = std::max<uint32_t>(runtime.def->iterations_per_frame, 1u);
        break;
      }
    }
    return fit_shadow_cascades(seen, count);
  }

  glm::ivec2 render_pipeline::shadow_map_size(const std::string_view read_as) const {
    for (const auto& pass_def : definition.passes) {
      for (const auto& input : pass_def.inputs) {
        if (input.uniform_name != read_as) {
          continue;
        }
        if (const opt<resource_handle> handle = find_texture_by_name(input.resource_name); handle.has_value()) {
          return renderer_ptr->get_resource<texture>(*handle).get_size();
        }
      }
    }
    return glm::ivec2{ 0, 0 };
  }

  glm::ivec2 render_pipeline::get_window_size() const {
    OTHER_ASSERT(renderer_ptr != nullptr, "render_pipeline::get_window_size: no renderer available.");
    return is_twin() ? own_window : renderer_ptr->get_window_size();
  }

  glm::ivec2 render_pipeline::get_render_size() const {
    OTHER_ASSERT(renderer_ptr != nullptr, "render_pipeline::get_render_size: no renderer available.");
    return is_twin() ? renderer::scaled_size(own_window, renderer_ptr->get_render_scale()) : renderer_ptr->get_render_size();
  }

  render_pipeline* render_pipeline::twin_at(const glm::ivec2& window_size) {
    ASSERT_MAIN_THREAD();
    if (is_twin() || !valid || window_size.x <= 0 || window_size.y <= 0) {
      return nullptr;
    }
    const auto now = std::chrono::steady_clock::now();
    if (const auto kept = std::ranges::find(twins, window_size, &twin_kept::size); kept != twins.end()) {
      kept->drawn = now;
      return kept->twin;
    }
    /// a window-sized picture given from outside is the window's size, whatever a twin's is
    for (const pipeline_texture_definition& tex_def : definition.textures) {
      if (tex_def.use_window_size && std::ranges::find(borrowed_textures, FNV(tex_def.name)) != borrowed_textures.end()) {
        return nullptr;
      }
    }
    PROFILE_SECTION("render_pipeline::twin_at");

    if (twins.size() >= kMostTwins) {
      const auto oldest = std::ranges::min_element(twins, {}, &twin_kept::drawn);
      oldest->twin->shutdown_pipeline();
      arena_allocator<render_pipeline>{}.free(oldest->twin);
      twins.erase(oldest);
    }

    render_pipeline* twin = arena_allocator<render_pipeline>{}.allocate(definition);
    twin->twin_of = this;
    twin->own_window = window_size;
    twin->initialize_pipeline(renderer_ptr);
    if (!twin->valid) {
      CORE_LOG_ERROR("Pipeline '{}' could not be made at {}x{}: its views of that size are drawn at the window's.", definition.name, window_size.x, window_size.y);
      twin->shutdown_pipeline();
      arena_allocator<render_pipeline>{}.free(twin);
      return nullptr;
    }
    /// said by its pipeline, and once is enough
    twin->told_of_lights_left_out = true;
    twins.push_back({ .size = window_size, .twin = twin, .drawn = now });
    CORE_LOG_DEBUG("Pipeline '{}' has a twin at {}x{} ({} kept).", definition.name, window_size.x, window_size.y, twins.size());
    return twin;
  }

  void render_pipeline::drop_twins() {
    for (const twin_kept& kept : twins) {
      kept.twin->shutdown_pipeline();
      arena_allocator<render_pipeline>{}.free(kept.twin);
    }
    twins.clear();
  }

  void render_pipeline::register_texture_resource(const std::string_view name, resource_handle handle) {
    /// a twin holds what was there
    drop_twins();
    auto hash = FNV(name);
    auto itr = texture_resources.find(hash);
    if (itr == texture_resources.end()) {
      CORE_LOG_ERROR("Texture resource with name '{}' not declared in pipeline '{}'.", name, definition.name);
      return;
    }
    replace_texture_resource(name, handle);
    if (std::ranges::find(borrowed_textures, hash) == borrowed_textures.end()) {
      borrowed_textures.push_back(hash);
    }
  }

  void render_pipeline::register_buffer_resource(const std::string_view name, resource_handle handle) {
    /// a twin holds what was there
    drop_twins();
    auto hash = FNV(name);
    auto itr = buffer_resources.find(hash);
    if (itr == buffer_resources.end()) {
      CORE_LOG_ERROR("Buffer resource with name '{}' not declared in pipeline '{}'.", name, definition.name);
      return;
    }

    if (!renderer_ptr->resource_exists(handle)) {
      CORE_LOG_ERROR("Cannot register buffer resource '{}' with handle {} - resource does not exist.", name, handle);
      return;
    }

    // destroy existing resource if handle is changing
    if (itr->second.handle != handle) {
      if (renderer_ptr->resource_exists(itr->second.handle)) {
        renderer_ptr->destroy_resource(itr->second.handle);
      }
      itr->second.handle = handle;
    }
  }

  void render_pipeline::register_shader_resource(const std::string_view name, resource_handle handle) {
    /// a twin holds what was there
    drop_twins();
    auto hash = FNV(name);
    auto itr = shader_handles.find(hash);
    if (itr == shader_handles.end()) {
      CORE_LOG_ERROR("Shader resource with name '{}' not declared in pipeline '{}'.", name, definition.name);
      return;
    }

    if (!renderer_ptr->resource_exists(handle)) {
      CORE_LOG_ERROR("Cannot register shader resource '{}' with handle {} - resource does not exist.", name, handle);
      return;
    }

    // destroy existing resource if handle is changing
    if (itr->second != handle) {
      if (renderer_ptr->resource_exists(itr->second)) {
        renderer_ptr->destroy_resource(itr->second);
      }
      itr->second = handle;
    }
  }

  namespace {

    /// what a shader tells apart: a whole number, one with a sign, one with a fraction,
    ///  and two, three or four of those. 0 for what no pass is given
    uint32_t pass_value_kind(const value_type type) {
      switch (type) {
        case value_type::INT8:
        case value_type::INT16:
        case value_type::INT32:
          return 1;
        case value_type::UINT8:
        case value_type::UINT16:
        case value_type::UINT32:
          return 2;
        case value_type::FLOAT: return 3;
        case value_type::VEC2: return 4;
        case value_type::VEC3: return 5;
        case value_type::VEC4: return 6;
        default: return 0;
      }
    }

    const value* value_of_file(const pipeline_pass_definition& pass, const std::string_view name) {
      for (const auto& [_, set] : pass.uniforms) {
        if (set.name == name && !set.val.is_empty()) {
          return &set.val;
        }
      }
      return nullptr;
    }

  }  // namespace

  bool render_pipeline::set_pass_value(const std::string_view pass, const std::string_view name, const value& val) {
    const auto found = std::ranges::find(definition.passes, pass, &pipeline_pass_definition::name);
    if (found == definition.passes.end() || name.empty() || pass_value_kind(val.type()) == 0) {
      return false;
    }
    /// a value of another kind would be refused by the shader each frame it was given
    if (const value* in_file = value_of_file(*found, name); in_file != nullptr && pass_value_kind(in_file->type()) != pass_value_kind(val.type())) {
      return false;
    }
    set_values[std::string{ pass }][std::string{ name }] = val;
    return true;
  }

  opt<value> render_pipeline::pass_value(const std::string_view pass, const std::string_view name) const {
    const auto found = std::ranges::find(definition.passes, pass, &pipeline_pass_definition::name);
    if (found == definition.passes.end()) {
      return std::nullopt;
    }
    if (const auto of_pass = set_values.find(std::string{ pass }); of_pass != set_values.end()) {
      if (const auto set = of_pass->second.find(std::string{ name }); set != of_pass->second.end()) {
        return opt<value>{ std::in_place, set->second };
      }
    }
    const value* in_file = value_of_file(*found, name);
    return in_file != nullptr ? opt<value>{ std::in_place, *in_file } : std::nullopt;
  }

  bool render_pipeline::clear_pass_value(const std::string_view pass, const std::string_view name) {
    const auto of_pass = set_values.find(std::string{ pass });
    if (of_pass == set_values.end() || of_pass->second.erase(std::string{ name }) == 0) {
      return false;
    }
    if (of_pass->second.empty()) {
      set_values.erase(of_pass);
    }
    return true;
  }

  ostd::vector<std::string> render_pipeline::get_pass_names() const {
    ostd::vector<std::string> names;
    names.reserve(definition.passes.size());
    for (const pipeline_pass_definition& pass : definition.passes) {
      names.push_back(pass.name);
    }
    return names;
  }

  ostd::vector<std::string> render_pipeline::get_texture_names() const {
    ostd::vector<std::string> names;
    for (const auto& [_, res] : texture_resources) {
      names.push_back(res.name);
    }
    return names;
  }

  ImTextureID render_pipeline::get_final_output_texture_id() {
    if (!screen_texture_handle.has_value() || !get_renderer()->resource_exists(*screen_texture_handle)) {
      CORE_LOG_ERROR("Screen texture handle not set or resource does not exist for pipeline '{}'.", definition.name);
      return 0;
    }
    return get_renderer()->get_resource<texture>(*screen_texture_handle).get_imgui_texture_id();
  }

  ImTextureID render_pipeline::get_texture_id(const std::string_view name) {
    auto handle_opt = find_texture_by_name(name);
    if (!handle_opt.has_value() || !get_renderer()->resource_exists(*handle_opt)) {
      CORE_LOG_ERROR("Texture resource with name '{}' not found or does not exist for pipeline '{}'.", name, definition.name);
      return 0;
    }
    return get_renderer()->get_resource<texture>(*handle_opt).get_imgui_texture_id();
  }

  glm::ivec2 render_pipeline::get_texture_size(const std::string_view name) const {
    auto handle_opt = find_texture_by_name(name);
    if (!handle_opt.has_value() || !get_renderer()->resource_exists(*handle_opt)) {
      CORE_LOG_ERROR("Texture resource with name '{}' not found or does not exist for pipeline '{}'.", name, definition.name);
      return { 0, 0 };
    }
    return get_renderer()->get_resource<texture>(*handle_opt).get_size();
  }

  opt<resource_handle> render_pipeline::get_final_output_texture() const {
    if (!screen_texture_handle.has_value() || !get_renderer()->resource_exists(*screen_texture_handle)) {
      CORE_LOG_ERROR("Screen texture handle not set or resource does not exist for pipeline '{}'.", definition.name);
      return std::nullopt;
    }
    return get_screen_texture();
  }

  resource_handle render_pipeline::get_screen_texture() const {
    OTHER_ASSERT(screen_texture_handle.has_value(), "Screen texture handle is not set.");
    return *screen_texture_handle;
  }

  frame_resources render_pipeline::get_frame_resources() const {
    return frame_resources{
      .tagged_buffers = tagged_buffer_handles,
      .tagged_textures = tagged_texture_handles,
    };
  }

  void render_pipeline::upload_buffer(resource_handle handle, const void* data, size_t size) {
    PROFILE_SECTION("render_pipeline::upload_buffer");
    if (!get_renderer()->resource_exists(handle)) {
      CORE_LOG_ERROR("Cannot upload to buffer [{}] - resource does not exist.", handle);
      return;
    }
    get_renderer()->get_resource<gpu_buffer>(handle).set_data(data, size).finalize_buffer();
  }

  void render_pipeline::upload_to_handle(resource_handle handle, const void* data, size_t size) {
    PROFILE_SECTION("render_pipeline::upload_to_handle");
    get_renderer()->get_resource<gpu_buffer>(handle).set_data(data, size).finalize_buffer();
  }

  opt<resource_handle> render_pipeline::find_buffer_by_name(const std::string_view name) const {
    natural_t name_hash = FNV(name);
    auto itr = buffer_resources.find(name_hash);
    if (itr == buffer_resources.end()) {
      return std::nullopt;
    }
    return itr->second.handle;
  }

  opt<resource_handle> render_pipeline::find_texture_by_name(const std::string_view name) const {
    natural_t name_hash = FNV(name);
    auto itr = texture_resources.find(name_hash);
    if (itr == texture_resources.end()) {
      return std::nullopt;
    }
    return itr->second.handle;
  }

  opt<resource_handle> render_pipeline::find_tagged(resource_tag tag) const {
    if (auto itr = tagged_buffer_handles.find(tag); itr != tagged_buffer_handles.end()) {
      return itr->second;
    }
    if (auto itr = tagged_texture_handles.find(tag); itr != tagged_texture_handles.end()) {
      return itr->second;
    }
    return std::nullopt;
  }

  shader* render_pipeline::get_pass_shader(const std::string_view pass_name) {
    auto& g = graph->get_graph();
    auto itr = std::ranges::find_if(g.nodes, [&](const auto& pair) {
      return pair.second.pass->name == pass_name;
    });

    if (itr == g.nodes.end()) {
      CORE_LOG_ERROR("Shader pass [{}] not found in graph.", pass_name);
      return nullptr;
    }

    if (!itr->second.pass->shader_handle.has_value()) {
      return nullptr;
    }
    return &get_renderer()->get_resource<shader>(*itr->second.pass->shader_handle);
  }

  resource_handle render_pipeline::get_quad_mesh_handle() const {
    OTHER_ASSERT(quad_mesh_handle.has_value(), "Render pipeline does not have quad mesh for screen texture!");
    return *quad_mesh_handle;
  }

  void render_pipeline::apply_uniforms(shader& s, const ostd::map<std::string, value>& uniforms) {
    PROFILE_SECTION("render_pipeline::apply_uniforms");
    for (const auto& [name, val] : uniforms) {
      switch (val.type()) {
        case value_type::INT8: s.set_uniform(name, (int8_t)val); break;
        case value_type::UINT8: s.set_uniform(name, (uint8_t)val); break;
        case value_type::INT16: s.set_uniform(name, (int16_t)val); break;
        case value_type::UINT16: s.set_uniform(name, (uint16_t)val); break;
        case value_type::INT32: s.set_uniform(name, (int32_t)val); break;
        case value_type::UINT32: s.set_uniform(name, (uint32_t)val); break;
        case value_type::INT64: s.set_uniform(name, (int64_t)val); break;
        case value_type::UINT64: s.set_uniform(name, (uint64_t)val); break;
        case value_type::FLOAT: s.set_uniform(name, (float)val); break;
        case value_type::VEC2: {
          glm::vec2 v = val;
          s.set_uniform(name, v);
        } break;
        case value_type::VEC3: {
          glm::vec3 v = val;
          s.set_uniform(name, v);
        } break;
        case value_type::VEC4: {
          glm::vec4 v = val;
          s.set_uniform(name, v);
        } break;
        case value_type::MAT4: {
          glm::mat4 v = val;
          s.set_uniform(name, v);
        } break;
        default:
          CORE_LOG_WARN("Unsupported uniform value_type {} for '{}'.", static_cast<int>(val.type()), name);
          break;
      }
    }
  }
  std::string render_pipeline::get_pipeline_name(const std::string_view n) const {
    return
      /// \todo buffers break here - the *resource* name and shader buffer name are coupled; fix
      // definition.name + ":" +
      std::string{ n };
  }

  void render_pipeline::build_pass_runtimes() {
    PROFILE_SECTION("render_pipeline::build_pass_runtimes");
    pass_runtimes.clear();
    /// the textures are new ones: the sky's light is made again. a twin's are its
    ///  pipeline's, with the light in them
    makes_sky_light = false;
    if (!is_twin()) {
      sky_light_made.reset();
    }
    bool made_probe_capture = false;
    bool made_probe_light = false;
    bool made_grid_light = false;

    for (const auto& pass_def : definition.passes) {
      natural_t pass_name_hash = FNV(pass_def.name);
      auto nodes_view = graph->get_graph().nodes | std::views::values;
      render_pass* pass = nullptr;
      {
        auto itr = std::ranges::find_if(nodes_view, [&](const frame_node& node) { return FNV(node.pass->name) == pass_name_hash; });
        if (itr == std::ranges::end(nodes_view)) {
          CORE_LOG_ERROR("No node found in graph for pass '{}'", pass_def.name);
          continue;
        }
        frame_node& n = *itr;
        pass = n.pass;
      }

      OTHER_ASSERT(pass != nullptr, "Node for pass '{}' has null pass pointer", pass_def.name);

      auto [itr, inserted] = pass_runtimes.insert({ pass->id, {} });
      OTHER_ASSERT(inserted, "Pass runtime for pass '{}' already exists", pass_def.name);
      pass_runtime& runtime = itr->second;
      build_pass_runtime(runtime, pass, pass_def);
      runtime.cull = pass_cull_volume(definition, pass_def, renderer_ptr->get_executor_registry().find_cull_volume(pass_def.executor.name));
      runtime.sun_shadow = writes_sun_shadow_map(definition, pass_def);
      runtime.light_shadow = writes_light_shadow_map(definition, pass_def);
      runtime.sky_light = writes_sky_light(definition, pass_def);
      makes_sky_light = makes_sky_light || runtime.sky_light;
      runtime.reads_sky_cube = reads_texture_as(pass_def, "OE_sky_cube");
      runtime.reads_sky_round_cube = reads_texture_as(pass_def, "OE_sky_round_cube");
      runtime.probe_capture = writes_probe_capture(definition, pass_def);
      runtime.probe_light = writes_probe_light(definition, pass_def);
      made_probe_capture = made_probe_capture || runtime.probe_capture;
      made_probe_light = made_probe_light || runtime.probe_light;
      runtime.grid_light = writes_grid_light(definition, pass_def);
      made_grid_light = made_grid_light || runtime.grid_light;
      runtime.reads_grid_cubes = reads_texture_as(pass_def, "OE_grid_cubes");
      runtime.reads_probe_cubes = reads_texture_as(pass_def, "OE_probe_cubes") && reads_texture_as(pass_def, "OE_probe_round_cubes");
      if (!pass_def.executor.name.empty() && !pass_def.executor.name.contains(":")) {
        runtime.idle = renderer_ptr->get_executor_registry().find_idle_check(pass_def.executor.name);
      }
    }
    makes_probe_light = made_probe_capture && made_probe_light;
    makes_grid_light = made_probe_capture && made_grid_light;
  }

  void render_pipeline::report_unattached_blocks() {
    PROFILE_SECTION("render_pipeline::report_unattached_blocks");
    /// a block no buffer is attached to is not an error to the graphics API: it reads
    ///  whatever buffer is at binding 0, which is some other pass input, and the shader
    ///  goes on with those numbers. so it is said here, once, when the pipeline is built.
    ///  a block the shader declares and never reads is said too: the API does not tell
    ///  the two apart
    auto& api = renderer_ptr->rendering()->api();
    for (const auto& [node_id, node] : graph->get_graph().nodes) {
      if (node.pass == nullptr || !node.pass->shader_handle.has_value()) {
        continue;
      }

      const auto attached = [&](const std::string_view block) -> bool {
        for (const auto* buffers : { &node.input_buffers, &node.output_buffers }) {
          for (const auto& [buffer_id, buffer] : *buffers) {
            for (const auto& [name_hash, named] : buffer_resources) {
              if (named.handle.id == buffer.handle.id && named.name == block) {
                return true;
              }
            }
          }
        }
        return false;
      };

      for (const std::string& block : api->shader_block_names(*node.pass->shader_handle)) {
        if (!attached(block)) {
          CORE_LOG_WARN("Pipeline '{}' pass '{}': the shader has the block '{}' but the pass attaches no buffer to it. If the shader reads it, it reads whatever buffer is at binding 0. Give the pass an input for it.", definition.name, node.pass->name, block);
        }
      }
    }
  }

  void render_pipeline::destroy_pass_runtimes() {
    PROFILE_SECTION("render_pipeline::destroy_pass_runtimes");
    pass_runtimes.clear();
  }

  void render_pipeline::override_pass_executor(const std::string_view pass_name, executor_fn&& fn) {
    executor_overrides[std::string{ pass_name }] = std::move(fn);
  }

  void render_pipeline::create_resources_from_def() {
    PROFILE_SECTION("render_pipeline::create_resources_from_def");
    for (const auto& buf_def : definition.buffers) {
      PROFILE_SECTION("render_pipeline::create_resources_from_def--buffer");
      /// a twin's buffers are its pipeline's: the frame's data is in them once
      resource_handle handle;
      if (is_twin()) {
        const opt<resource_handle> its = twin_of->find_buffer_by_name(buf_def.name);
        OTHER_ASSERT(its.has_value(), "Pipeline '{}' has no buffer '{}' for its twin.", definition.name, buf_def.name);
        handle = *its;
      } else {
        handle = gpu_buffer::create(get_pipeline_name(buf_def.name), buf_def.type, buf_def.usage);
      }
      natural_t name_hash = FNV(buf_def.name);

      auto [itr, inserted] = buffer_resources.insert({
        name_hash,
        named_resource{ .name = buf_def.name, .handle = handle, .tag = buf_def.tag },
      });
      OTHER_ASSERT(inserted, "Duplicate buffer resource name [{}] in pipeline definition.", buf_def.name);
      CORE_LOG_DEBUG("Created buffer resource [{}] with handle {}.", buf_def.name, handle);
    }

    const glm::ivec2 window_size = get_window_size();
    const glm::ivec2 render_size = get_render_size();

    for (const auto& tex_def : definition.textures) {
      PROFILE_SECTION("render_pipeline::create_resources_from_def--texture");
      /// and so is every picture that is not the window's size: shadow maps, the sky's
      ///  light, a probe's cube
      if (is_twin() && !tex_def.use_window_size) {
        const opt<resource_handle> its = twin_of->find_texture_by_name(tex_def.name);
        OTHER_ASSERT(its.has_value(), "Pipeline '{}' has no texture '{}' for its twin.", definition.name, tex_def.name);
        const natural_t name_hash = FNV(tex_def.name);
        texture_resources.insert({ name_hash, named_resource{ .name = tex_def.name, .handle = *its, .tag = tex_def.tag } });
        borrowed_textures.push_back(name_hash);
        continue;
      }
      glm::ivec2 size = tex_def.fixed_size;
      if (tex_def.use_window_size) {
        size = glm::max((tex_def.unscaled ? window_size : render_size) / static_cast<int32_t>(tex_def.divide), glm::ivec2(1));
      }

      uint32_t mips = tex_def.mip_levels;
      if (mips == 0) {
        mips = get_renderer()->rendering()->api()->full_mip_chain_count(size, tex_def.type, tex_def.depth);
      } else if (tex_def.use_window_size && mips > 1) {
        /// a window too small for the levels asked for has as many as it can
        mips = std::min(mips, get_renderer()->rendering()->api()->full_mip_chain_count(size, tex_def.type, tex_def.depth));
      }

      resource_handle handle;
      if (tex_def.type == texture::tex_type::TEXTURE_CUBE) {
        /// a texture like the others, so that a pass reads it and writes a level of it. with
        ///  levels it is read between two of them
        handle = texture::create(get_pipeline_name(tex_def.name), tex_def.type, tex_def.format,
                                 tex_def.filters.value_or(std::pair{ mips > 1 ? texture::LINEAR_MIPMAP_LINEAR : texture::LINEAR, texture::LINEAR }),
                                 tex_def.wraps.value_or(std::tuple{ texture::CLAMP_TO_EDGE, texture::CLAMP_TO_EDGE, texture::CLAMP_TO_EDGE }), mips, false, size.x, size.y);
      } else if (tex_def.type == texture::tex_type::TEXTURE_CUBE_ARRAY) {
        handle = texture::create_cube_array(get_pipeline_name(tex_def.name), tex_def.format,
                                            tex_def.filters.value_or(std::pair{ mips > 1 ? texture::LINEAR_MIPMAP_LINEAR : texture::LINEAR, texture::LINEAR }), mips,
                                            static_cast<uint32_t>(size.x), tex_def.depth);
      } else if (tex_def.type == texture::tex_type::TEXTURE_3D) {
        glm::vec3 dimensions(size.x, size.y, tex_def.depth > 0 ? tex_def.depth : 1);
        handle = texture::create3d(get_pipeline_name(tex_def.name), tex_def.format,
                                   tex_def.filters.value_or(std::pair{ texture::LINEAR, texture::LINEAR }),
                                   tex_def.wraps.value_or(std::tuple{ texture::CLAMP_TO_EDGE, texture::CLAMP_TO_EDGE, texture::CLAMP_TO_EDGE }),
                                   mips, tex_def.generate_mips, dimensions);
      } else if (tex_def.filters.has_value() && tex_def.wraps.has_value()) {
        handle = texture::create(get_pipeline_name(tex_def.name), tex_def.type, tex_def.format, *tex_def.filters, *tex_def.wraps,
                                 mips, tex_def.generate_mips, size.x, size.y);
      } else if (mips > 1) {
        /// a flat texture with levels that a pass makes: read between two of them
        handle = texture::create(get_pipeline_name(tex_def.name), tex_def.type, tex_def.format,
                                 tex_def.filters.value_or(std::pair{ texture::LINEAR_MIPMAP_LINEAR, texture::LINEAR }),
                                 tex_def.wraps.value_or(std::tuple{ texture::CLAMP_TO_EDGE, texture::CLAMP_TO_EDGE, texture::CLAMP_TO_EDGE }), mips, tex_def.generate_mips, size.x, size.y);
      } else {
        handle = texture::create(get_pipeline_name(tex_def.name), tex_def.type, tex_def.format, size.x, size.y);
      }

      if (tex_def.seed_texture_path.has_value()) {
        /// unresolved seeds are logged by the resolver; the texture is left unseeded
        const asset_path seed = resolve_asset_path(*tex_def.seed_texture_path, definition.source_path);
        if (seed.found()) {
          ostd::vector<uint8_t> bytes = read_seed_texture_file(seed.resolved);
          if (!bytes.empty()) {
            (*get_renderer()->rendering()->api()->get_resource_as<texture>(handle))
              .set_data(bytes.data(), bytes.size())
              .finalize_texture();
          }
        }
      }

      natural_t name_hash = FNV(tex_def.name);
      auto [itr, inserted] = texture_resources.insert({
        name_hash,
        named_resource{ .name = tex_def.name, .handle = handle, .tag = tex_def.tag },
      });
      OTHER_ASSERT(inserted, "Duplicate texture resource name [{}] in pipeline definition.", tex_def.name);
      CORE_LOG_DEBUG("Created texture resource [{}] with handle {}.", tex_def.name, handle);
    }

    /// with its shaders and its quad
    if (is_twin()) {
      shader_handles = twin_of->shader_handles;
      quad_mesh_handle = twin_of->quad_mesh_handle;
      return;
    }

    for (const auto& shader_def : definition.shaders) {
      PROFILE_SECTION("render_pipeline::create_resources_from_def--shader");
      const resource_handle handle = make_shader(shader_def);
      shader_handles[FNV(shader_def.name)] = handle;
      follow_if_surfaced(handle);
      CORE_LOG_DEBUG("Created shader resource [{}] with handle {}.", shader_def.name, handle);
    }

    bool needs_quad = false;
    for (const auto& pass : definition.passes) {
      /// scene_grids draws the quad as world-space grid geometry; debug_overlay_blit is a
      ///  fullscreen quad that writes depth as well
      if (pass.executor.name == "fullscreen_quad" || pass.executor.name == "scene_grids" || pass.executor.name == "debug_grids" || pass.executor.name == "debug_overlay_blit") {
        needs_quad = true;
        break;
      }
    }

    if (!needs_quad) {
      return;
    }

    quad_mesh_handle = get_renderer()->create_resource(get_pipeline_name("__pipeline_quad_mesh"), resource_type::MESH);
    get_renderer()
      ->get_resource<mesh>(*quad_mesh_handle)
      .set_primitive_type(mesh::primitive_type::TRIANGLES)
      .add_attribute("position", mesh::attribute_type::FLOAT, 2, 0)
      .add_attribute("tex_coords", mesh::attribute_type::FLOAT, 2, 2)
      .upload_vertex_buffer("quad_vertices", gpu_buffer::usage::STATIC, 6, kQuadVertices, sizeof(kQuadVertices))
      .finalize_mesh();
  }

  resource_handle render_pipeline::make_shader(const pipeline_shader_definition& shader_def) const {
    const auto resolver = [&](const std::string& raw) -> std::string {
      return resolve_asset_path(raw, definition.source_path).resolved.string();
    };
    if (shader_def.geometry_path.has_value()) {
      return shader::create(get_pipeline_name(shader_def.name), resolver(shader_def.vertex_path), resolver(*shader_def.geometry_path), resolver(shader_def.fragment_path), shader_def.defines);
    }
    if (shader_def.compute_path.has_value()) {
      return shader::create(get_pipeline_name(shader_def.name), resolver(*shader_def.compute_path), shader_def.defines);
    }
    return shader::create(get_pipeline_name(shader_def.name), resolver(shader_def.vertex_path), resolver(shader_def.fragment_path), shader_def.defines);
  }

  void render_pipeline::shader_files(ostd::vector<filepath>& into) const {
    for (const auto& shader_def : definition.shaders) {
      const auto made = shader_handles.find(FNV(shader_def.name));
      if (made == shader_handles.end() || made->second.id == 0 || !renderer_ptr->resource_exists(made->second)) {
        continue;
      }
      const shader& built = renderer_ptr->get_resource<shader>(made->second);
      into.insert(into.end(), built.files.begin(), built.files.end());
    }
  }

  size_t render_pipeline::rebuild_shaders_of(const filepath& file) {
    PROFILE_SECTION("render_pipeline::rebuild_shaders_of");
    size_t replaced = 0;
    for (const auto& shader_def : definition.shaders) {
      const auto drawing = shader_handles.find(FNV(shader_def.name));
      if (drawing == shader_handles.end() || drawing->second.id == 0 || !renderer_ptr->resource_exists(drawing->second)) {
        continue;
      }
      const ostd::vector<filepath>& made_of = renderer_ptr->get_resource<shader>(drawing->second).files;
      if (std::ranges::find(made_of, file) == made_of.end()) {
        continue;
      }
      const auto began = std::chrono::steady_clock::now();
      const resource_handle made = make_shader(shader_def);
      if (made.id == 0 || !renderer_ptr->rendering()->api()->shader_built(made)) {
        if (made.id != 0 && renderer_ptr->resource_exists(made)) {
          /// what the one that failed includes is watched from here on as well: its fault
          ///  may be mended in a file the one drawing was not made of
          const ostd::vector<filepath> of_failed = renderer_ptr->get_resource<shader>(made).files;
          ostd::vector<filepath>& kept = renderer_ptr->get_resource<shader>(drawing->second).files;
          for (const filepath& one : of_failed) {
            if (std::ranges::find(kept, one) == kept.end()) {
              kept.push_back(one);
            }
          }
          renderer_ptr->destroy_resource(made);
        }
        CORE_LOG_ERROR("shader '{}' of pipeline '{}' did not build after {} changed: the lines above say why, and the one before it is still drawing", shader_def.name, definition.name,
                       shown_shader_file(file));
        continue;
      }
      replace_shader_resource(shader_def.name, made);
      ++replaced;
      CORE_LOG_INFO("shader '{}' of pipeline '{}' built again in {:.1f} ms: {} changed", shader_def.name, definition.name,
                    std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - began).count(), shown_shader_file(file));
    }
    return replaced;
  }

  void render_pipeline::replace_texture_resource(const std::string_view name, resource_handle new_handle) {
    auto hash = FNV(name);
    auto itr = texture_resources.find(hash);
    if (itr == texture_resources.end()) {
      CORE_LOG_ERROR("Texture resource with name '{}' not declared in pipeline '{}'.", name, definition.name);
      return;
    }

    CORE_LOG_DEBUG("Replacing texture resource [{}] in pipeline '{}' with new handle {}.", name, definition.name, new_handle);
    /// a twin holds the one that is going
    drop_twins();
    graph->replace_texture_resource(itr->second.handle, new_handle);
    const bool borrowed = std::ranges::find(borrowed_textures, hash) != borrowed_textures.end();
    if (!borrowed && renderer_ptr->resource_exists(itr->second.handle)) {
      renderer_ptr->destroy_resource(itr->second.handle);
    }
    itr->second.handle = new_handle;
  }

  void render_pipeline::replace_buffer_resource(const std::string_view name, resource_handle new_handle) {
    auto hash = FNV(name);
    auto itr = buffer_resources.find(hash);
    if (itr == buffer_resources.end()) {
      CORE_LOG_ERROR("Buffer resource with name '{}' not declared in pipeline '{}'.", name, definition.name);
      return;
    }

    CORE_LOG_DEBUG("Replacing buffer resource '{}' in pipeline '{}' with new handle {}.", name, definition.name, new_handle);
    /// a twin holds the one that is going
    drop_twins();
    graph->replace_buffer_resource(itr->second.handle, new_handle);
    if (renderer_ptr->resource_exists(itr->second.handle)) {
      renderer_ptr->destroy_resource(itr->second.handle);
    }
    itr->second.handle = new_handle;
  }

  void render_pipeline::replace_shader_resource(const std::string_view name, resource_handle new_handle) {
    auto hash = FNV(name);
    auto itr = shader_handles.find(hash);
    if (itr == shader_handles.end()) {
      CORE_LOG_ERROR("Shader resource with name '{}' not declared in pipeline '{}'.", name, definition.name);
      return;
    }

    CORE_LOG_DEBUG("Replacing shader resource '{}' in pipeline '{}' with new handle {}.", name, definition.name, new_handle);
    /// a twin holds the one that is going
    drop_twins();
    graph->replace_pass_shader(itr->second, new_handle);
    /// a buffer keeps the shader of the pass that read it last, and is bound to that one
    ///  when the next frame fills it
    for (const auto& [buffer_hash, named] : buffer_resources) {
      if (!renderer_ptr->resource_exists(named.handle)) {
        continue;
      }
      gpu_buffer& buffer = renderer_ptr->get_resource<gpu_buffer>(named.handle);
      if (buffer.shader_resource().has_value() && *buffer.shader_resource() == itr->second) {
        buffer.set_shader_resource(new_handle);
      }
    }
    destroy_surface_twins(itr->second.id);
    follow_if_surfaced(new_handle);
    if (renderer_ptr->resource_exists(itr->second)) {
      renderer_ptr->destroy_resource(itr->second);
    }
    itr->second = new_handle;
  }

  void render_pipeline::build_tag_maps() {
    PROFILE_SECTION("render_pipeline::build_tag_maps");
    for (const auto& [hash, res] : buffer_resources) {
      if (res.tag != resource_tag::none() && !tagged_buffer_handles.contains(res.tag)) {
        auto itr = tagged_buffer_handles.insert({ res.tag, res.handle });
        if (!itr.second) {
          CORE_LOG_ERROR("Failed to insert tagged buffer handle for tag: {}", res.tag.value());
        }
      }
    }
    for (const auto& [hash, res] : texture_resources) {
      if (res.tag != resource_tag::none() && !tagged_texture_handles.contains(res.tag)) {
        auto itr = tagged_texture_handles.insert({ res.tag, res.handle });
        if (!itr.second) {
          CORE_LOG_ERROR("Failed to insert tagged texture handle for tag: {}", res.tag.value());
        }
      }
    }
  }

  void render_pipeline::build_passes_from_def() {
    PROFILE_SECTION("render_pipeline::build_passes_from_def");
    for (const auto& pass_def : definition.passes) {
      CORE_LOG_DEBUG("Building render-pass: {}", pass_def.name);
      /// find the shader for this pass
      opt<resource_handle> shader_handle = get_shader_handle(pass_def.shader_name);
      if (!shader_handle.has_value()) {
        CORE_LOG_ERROR("Shader [{}] for pass [{}] not found among pipeline shaders.", pass_def.shader_name, pass_def.name);
        continue;
      }

      const glm::ivec2 size = pass_size(pass_def);
      auto builder = graph->start_pass(pass_def.name, shader_handle, pass_def.pass_type, size, pass_def.create_framebuffer);
      build_pass(pass_def, builder);
      builder.pass.clear_flags = pass_def.clear_flags;
      builder.pass.override_fb_clear = pass_def.override_fb_clear;
      builder.end_pass();
    }
  }

  void render_pipeline::validate() {
    for (resource_tag tag : definition.required_tags) {
      if (!tagged_buffer_handles.contains(tag) && !tagged_texture_handles.contains(tag)) {
        CORE_LOG_ERROR("Pipeline [{}] requires tag [{}] but no resource provides it.", definition.name, tag.value());
        valid = false;
        return;
      }
    }

    valid = graph->is_valid();
    if (!valid) {
      CORE_LOG_ERROR("Pipeline [{}] has valid resources but render graph is invalid.", definition.name);
    }
  }

  void render_pipeline::destroy_resources() {
    PROFILE_SECTION("render_pipeline::destroy_resources");
    for (const auto& [hash, res] : texture_resources) {
      if (std::ranges::find(borrowed_textures, hash) == borrowed_textures.end()) {
        get_renderer()->destroy_resource(res.handle);
      }
    }
    borrowed_textures.clear();
    /// a twin's own are its window-sized pictures alone
    if (!is_twin()) {
      for (const auto& [hash, res] : buffer_resources) {
        get_renderer()->destroy_resource(res.handle);
      }
      destroy_surface_twins(0);
      for (const auto& [name, handle] : shader_handles) {
        get_renderer()->destroy_resource(handle);
      }
      if (quad_mesh_handle.has_value()) {
        get_renderer()->destroy_resource(*quad_mesh_handle);
      }
    }
    quad_mesh_handle = std::nullopt;

    buffer_resources.clear();
    texture_resources.clear();
    shader_handles.clear();
    tagged_buffer_handles.clear();
    tagged_texture_handles.clear();
    screen_texture_handle = std::nullopt;
  }

  void render_pipeline::build_pass(const pipeline_pass_definition& pass_def, render_graph::pass_builder& builder) {
    PROFILE_SECTION("render_pipeline::build_pass");
    if (pass_def.clear_color.has_value()) {
      CORE_LOG_DEBUG(" - setting clear color: {}", *pass_def.clear_color);
      builder.set_clear_color(*pass_def.clear_color);
    }

    for (const auto& ref : pass_def.inputs) {
      const bool is_buffer = is_buffer_resource(ref.resource_name);
      CORE_LOG_DEBUG(" - input resource: {}, type: {}", ref.resource_name, is_buffer ? "buffer" : "texture");
      if (is_buffer) {
        auto handle = find_buffer_by_name(ref.resource_name);
        OTHER_ASSERT(handle.has_value(), "Input resource [{}] for pass [{}] not found as either buffer or texture.", ref.resource_name, pass_def.name);
        builder.buffer_resource(*handle, ref.binding, ref.access);
      } else {
        auto handle = find_texture_by_name(ref.resource_name);
        OTHER_ASSERT(handle.has_value(), "Input resource [{}] for pass [{}] not found as either buffer or texture.", ref.resource_name, pass_def.name);
        builder.texture_resource(*handle, ref.uniform_name, ref.binding, ref.attachment, ref.access, ref.mip_level);
      }
    }

    for (const auto& ref : pass_def.outputs) {
      const bool is_buffer = is_buffer_resource(ref.resource_name);
      CORE_LOG_DEBUG(" - output resource: {}, attachment: {}, type: {}", ref.resource_name, ref.attachment, is_buffer ? "buffer" : "texture");
      if (is_buffer) {
        auto handle = find_buffer_by_name(ref.resource_name);
        OTHER_ASSERT(handle.has_value(), "Output resource [{}] for pass [{}] not found as either buffer or texture.", ref.resource_name, pass_def.name);
        builder.buffer_resource(*handle, ref.binding, ref.access);
      } else {
        auto handle = find_texture_by_name(ref.resource_name);
        OTHER_ASSERT(handle.has_value(), "Output resource [{}] for pass [{}] not found as either buffer or texture.", ref.resource_name, pass_def.name);
        /// a framebuffer is drawn into only where all it holds reach. a depth of another
        ///  size than the picture (the scene's, under an unscaled picture at a render scale)
        ///  would cut the picture down to it, so the pass goes without
        const bool is_depth = ref.attachment == framebuffer::DEPTH || ref.attachment == framebuffer::DEPTH_STENCIL;
        if (is_depth && pass_def.use_window_size && glm::ivec2(get_renderer()->get_resource<texture>(*handle).get_size()) != builder.pass.size) {
          CORE_LOG_DEBUG(" - depth [{}] is not the size of pass [{}] and is left off it", ref.resource_name, pass_def.name);
          continue;
        }
        builder.texture_resource(*handle, ref.uniform_name, ref.binding, ref.attachment, ref.access, ref.mip_level);
      }
    }

    for (const auto& [id, uniform] : pass_def.uniforms) {
      builder.add_uniform(uniform.name, uniform.val);
    }

    /// add depends_on tags
    for (const auto& depends_on_str : pass_def.depends_on) {
      builder.depends_on(depends_on_str);
    }

    /// set up executor and check for runtime override
    auto executor = make_executor(pass_def);
    if (executor == nullptr) {
      CORE_LOG_ERROR("Failed to create render pass executor for pass {}! invalid executor: {}", pass_def.name, pass_def.executor.name);
      return;
    }
    CORE_LOG_DEBUG(" - setting up executor: {}", pass_def.executor.name);

    auto override_itr = executor_overrides.find(pass_def.name);
    if (override_itr != executor_overrides.end()) {
      executor = override_itr->second;
    }

    builder.execution_callback(std::move(executor));
  }

  renderer* render_pipeline::get_renderer() const {
    OTHER_ASSERT(graph != nullptr, "Render graph is not initialized. Cannot retrieve renderer.");
    return graph->get_renderer();
  }

  glm::ivec2 render_pipeline::pass_size(const pipeline_pass_definition& pass_def) const {
    if (!pass_def.use_window_size) {
      return pass_def.fixed_size;
    }
    for (const auto& ref : pass_def.outputs) {
      const auto written = std::ranges::find(definition.textures, ref.resource_name, &pipeline_texture_definition::name);
      if (written != definition.textures.end() && written->use_window_size && (written->unscaled || written->divide > 1)) {
        const glm::ivec2 whole = written->unscaled ? get_window_size() : get_render_size();
        return glm::max(whole / static_cast<int32_t>(written->divide), glm::ivec2(1));
      }
    }
    return get_render_size();
  }

  bool render_pipeline::is_buffer_resource(const std::string_view name) const {
    return buffer_resources.contains(FNV(name));
  }

  render_pipeline::executor_fn render_pipeline::make_executor(const pipeline_pass_definition& pass) {
    OTHER_ASSERT(renderer_ptr != nullptr, "Renderer is null in make_executor!");

    const std::string& name = pass.executor.name;
    OTHER_ASSERT(!name.empty(), "pipeline '{}' / pass '{}': executor name is empty", definition.name, pass.name);

    // per-pipeline override wins
    if (auto it = executor_overrides.find(pass.name); it != executor_overrides.end()) {
      return it->second;
    }

    if (name.contains(":")) {
      return renderer_ptr->attempt_executor_resolution(name, pass, this);
    }

    auto& reg = renderer_ptr->get_executor_registry();
    auto factory = reg.find(name);
    OTHER_ASSERT(factory, "pipeline '{}' / pass '{}': no executor registered for '{}'", definition.name, pass.name, name);
    return (factory)(pass, this);
  }

  opt<resource_handle> render_pipeline::get_shader_handle(const std::string_view shader_name) const {
    if (auto shader_itr = shader_handles.find(FNV(shader_name)); shader_itr != shader_handles.end()) {
      return shader_itr->second;
    }
    return std::nullopt;
  }

  pass_runtime& render_pipeline::build_pass_runtime(pass_runtime& runtime, render_pass* pass, const pipeline_pass_definition& pass_def) {
    OTHER_ASSERT(pass != nullptr, "Cannot build pass runtime for null pass pointer.");
    PROFILE_SECTION("render_pipeline::build_pass_runtime");

    runtime.pass_id = pass->id;
    runtime.def = &pass_def;
    runtime.state.per_frame_handles.resize(pass_def.bindings.size());

    auto& reg = renderer_ptr->get_binding_registry();
    for (size_t i = 0; i < pass_def.bindings.size(); ++i) {
      const auto& bd = pass_def.bindings[i];

      bool ok = true;
      switch (bd.scope) {
        case binding_scope::PER_PIPELINE:
          ok = true;
          break;
        case binding_scope::PER_FRAME:
          /// the material tag is filled by the pipeline itself when it declares a layout,
          ///  and the visible list and the lights' lists always
          ok = !bd.tag.is_none() &&
            ((bd.tag.value() == resource_tag::kMaterialTag && definition.materials.has_value()) || bd.tag.value() == resource_tag::kVisibleTag ||
             bd.tag.value() == resource_tag::kLightListsTag ||
             reg.find(bd.tag) != nullptr || renderer_ptr->frame_binder_resolves(bd.tag));
          break;
        default:
          OTHER_ASSERT(false, "Unsupported binding scope {} for pass '{}', binding '{}'", bd.scope, pass_def.name, bd.name);
      }

      if (!ok) {
        // clang-format off
          CORE_LOG_ERROR("pipeline '{}' pass '{}': no producer for binding '{}' (scope={}, tag={})",
                         definition.name, pass_def.name, bd.name, bd.scope, bd.tag.value());
        // clang-format on
        valid = false;
      }
    }

    return runtime;
  }

}  // namespace other