/**
 * \file renderer/pipeline_definition.cpp
 **/
#include "renderer/pipeline_definition.hpp"

#include <algorithm>

#include "core/profiler.hpp"

#include "gpu_resource/renderer_resource.hpp"
#include "renderer/gpu_structs.hpp"

namespace other {

  cull_against pass_cull_volume(const pipeline_definition& pipeline, const pipeline_pass_definition& pass, cull_against by_executor) {
    const bool listed = std::ranges::any_of(pass.bindings, [](const frame_binding_definition& bd) -> bool {
      return bd.scope == binding_scope::PER_FRAME && bd.tag.value() == resource_tag::kVisibleTag;
    });
    if (!listed) {
      return cull_against::NOTHING;
    }

    /// the pass that draws the sun's shadow map draws what the sun sees, which is not
    ///  what the camera does, and a lamp's what the lamp does
    if (writes_sun_shadow_map(pipeline, pass)) {
      return cull_against::SUN_SHADOW;
    }
    return writes_light_shadow_map(pipeline, pass) ? cull_against::LIGHT_SHADOW : by_executor;
  }

  namespace {

    /// the pass writes the texture some pass reads under a name
    bool writes_what_is_read_as(const pipeline_definition& pipeline, const pipeline_pass_definition& pass, const std::string_view read_as) {
      for (const pipeline_pass_definition& reader : pipeline.passes) {
        for (const pipeline_resource_reference& input : reader.inputs) {
          if (input.uniform_name != read_as) {
            continue;
          }
          for (const pipeline_resource_reference& output : pass.outputs) {
            if (output.resource_name == input.resource_name) {
              return true;
            }
          }
        }
      }
      return false;
    }

  }  // namespace

  bool writes_sun_shadow_map(const pipeline_definition& pipeline, const pipeline_pass_definition& pass) {
    return writes_what_is_read_as(pipeline, pass, "OE_shadow_map");
  }

  bool writes_light_shadow_map(const pipeline_definition& pipeline, const pipeline_pass_definition& pass) {
    return writes_what_is_read_as(pipeline, pass, "OE_light_shadow_map");
  }

  bool writes_sky_light(const pipeline_definition& pipeline, const pipeline_pass_definition& pass) {
    return writes_what_is_read_as(pipeline, pass, "OE_sky_cube") || writes_what_is_read_as(pipeline, pass, "OE_sky_round_cube");
  }

  bool writes_probe_capture(const pipeline_definition& pipeline, const pipeline_pass_definition& pass) {
    return writes_what_is_read_as(pipeline, pass, "OE_probe_capture");
  }

  bool writes_probe_light(const pipeline_definition& pipeline, const pipeline_pass_definition& pass) {
    return writes_what_is_read_as(pipeline, pass, "OE_probe_cubes") || writes_what_is_read_as(pipeline, pass, "OE_probe_round_cubes");
  }

  bool writes_grid_light(const pipeline_definition& pipeline, const pipeline_pass_definition& pass) {
    return writes_what_is_read_as(pipeline, pass, "OE_grid_cubes");
  }

  bool reads_texture_as(const pipeline_pass_definition& pass, const std::string_view read_as) {
    return std::ranges::any_of(pass.inputs, [read_as](const pipeline_resource_reference& input) -> bool { return input.uniform_name == read_as; });
  }

  executor_type executor_type_from_string(const std::string_view str) {
    natural_t hash = FNV(str);
    switch (hash) {
      case FNV("draw_scene"): return executor_type::DRAW_SCENE;
      case FNV("fullscreen_quad"): return executor_type::FULLSCREEN_QUAD;
      case FNV("compute_dispatch"): return executor_type::COMPUTE_DISPATCH;
      case FNV("window_sized_compute_dispatch"): return executor_type::WINDOW_SIZED_COMPUTE_DISPATCH;
      case FNV("voxelize"): return executor_type::VOXELIZE;
      case FNV("noop"): return executor_type::NOOP;
      case FNV("script"): return executor_type::SCRIPT;
      default: return executor_type::NOOP;
    }
  }

  shader::compute_barrier_type compute_barrier_type_from_string(const std::string_view str) {
    natural_t hash = FNV(str);
    switch (hash) {
      case FNV("shader_image_access"): return shader::compute_barrier_type::SHADER_IMAGE_ACCESS;
      case FNV("shader_storage"): return shader::compute_barrier_type::SHADER_STORAGE;
      case FNV("uniform"): return shader::compute_barrier_type::UNIFORM_BARRIER;
      case FNV("texture_fetch"): return shader::compute_barrier_type::TEXTURE_FETCH;
      case FNV("all"): return shader::compute_barrier_type::ALL_BARRIER;
      case FNV("none"): [[fallthrough]];
      default: return shader::compute_barrier_type::NONE;
    }
  }

  std::string_view executor_type_to_string(executor_type type) {
    switch (type) {
      case executor_type::DRAW_SCENE: return "draw_scene";
      case executor_type::FULLSCREEN_QUAD: return "fullscreen_quad";
      case executor_type::COMPUTE_DISPATCH: return "compute_dispatch";
      case executor_type::WINDOW_SIZED_COMPUTE_DISPATCH: return "window_sized_compute_dispatch";
      case executor_type::VOXELIZE: return "voxelize";
      case executor_type::NOOP: return "noop";
      case executor_type::SCRIPT: return "script";
      default: return "noop";
    }
  }

  gpu_buffer::buf_type buffer_type_from_binding(binding_type type) {
    switch (type) {
      case binding_type::UNIFORM_BUFFER: return gpu_buffer::buf_type::UNIFORM_BUFFER;
      case binding_type::STORAGE_BUFFER: return gpu_buffer::buf_type::STORAGE_BUFFER;
      case binding_type::DRAW_INDIRECT_BUFFER: return gpu_buffer::buf_type::DRAW_INDIRECT_BUFFER;
      default:
        OTHER_ASSERT(false, "Unsupported binding type {} for buffer resource", type);
        return gpu_buffer::buf_type::UNIFORM_BUFFER;
    }
  }

  resource_tag resource_tag_from_string(const std::string_view str) {
    return resource_tag(FNV(str));
  }

  namespace {

    constinit pipeline_declarations_reader declarations_reader = nullptr;

  }  // namespace

  void set_pipeline_declarations_reader(const pipeline_declarations_reader reader) {
    declarations_reader = reader;
  }

  pipeline_definition read_pipeline_definition_from_file(const filepath& pl_def_path) {
    OTHER_ASSERT(std::filesystem::exists(pl_def_path), "Rendering pipeline asset does not exist! {}", pl_def_path.string());
    PROFILE_SECTION("read_pipeline_definition_from_file");

    /// what the asset handler and the project compiler each take for "this is no pipeline"
    pipeline_definition none;
    none.name.clear();
    if (pl_def_path.extension() == ".toml") {
      CORE_LOG_ERROR("'{}' is a pipeline written as TOML, which is no longer read: write it as a file of declarations (.oass)", pl_def_path.string());
      return none;
    }
    if (declarations_reader == nullptr) {
      CORE_LOG_ERROR("'{}' is a file of declarations, and nothing that reads one has been started", pl_def_path.string());
      return none;
    }
    return declarations_reader(pl_def_path);
  }

  pipeline_definition get_empty_pipeline() {
    pipeline_definition def;
    def.name = "empty";
    def.version = kPipelineFormatVersion;
    /// no passes, no textures, no shaders
    ///     useful for UI-only
    return def;
  }

  detail::validation_result validate_pipeline_definition(const pipeline_definition& def) {
    detail::validation_result result;
    if (def.name.empty()) {
      result.valid = false;
      result.errors.push_back("Pipeline name cannot be empty");
    }
    if (def.passes.empty()) {
      result.valid = false;
      result.errors.push_back("Pipeline must contain at least one pass");
    }

    return result;
  }

}  // namespace other