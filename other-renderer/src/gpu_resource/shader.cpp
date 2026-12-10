/**
 * \file gpu_resource/shader.cpp
 **/
#include "gpu_resource/shader.hpp"

#include <algorithm>
#include <array>

#include "core/logger.hpp"
#include "core/profiler.hpp"

#include "gpu_resource/shader_source.hpp"
#include "gpu_resource/surface_shader.hpp"
#include "renderer/gpu_structs.hpp"
#include "renderer/renderer_backend.hpp"

namespace other {

  namespace {

    struct stage_file {
      filepath file;
      shader::source_type stage;
    };

    /// every stage's text is made before the driver is given one: what it says of any
    ///  names the files of all
    resource_handle create_from_files(const std::string_view name, const std::span<const stage_file> stages, const std::span<const shader::setting> settings) {
      ostd::vector<filepath> files;
      ostd::vector<std::string> texts;
      for (const stage_file& stage : stages) {
        std::string text = shader::preprocess_file(stage.file, settings, files);
        if (text.empty()) {
          CORE_LOG_ERROR("shader '{}' is not made: its file {} is not read", name, stage.file.generic_string());
          return { 0, resource_type::EMPTY };
        }
        texts.push_back(std::move(text));
      }
      const resource_handle handle = shader::create_handle(name);
      if (handle.id == 0) {
        return { 0, resource_type::EMPTY };
      }
      shader& made = *subsystem<renderer_backend>::get()->api()->get_resource_as<shader>(handle);
      made.files = std::move(files);
      for (size_t i = 0; i < stages.size(); ++i) {
        made.add_source(texts[i], stages[i].stage);
      }
      made.finalize_shader();
      CORE_LOG_DEBUG("Created shader resource with name: {}, handle ID: {}", name, handle.id);
      return handle;
    }

  }  // namespace

  void shader::setting::define(std::string& str) const {
    str.append("#define ");
    str.append(setting_name);
    if (value != "") {
      str.append(" ");
      str.append(value);
    }
    str.append("\n");
  }

  resource_handle shader::create(const std::string_view name, const filepath& filepath, const std::span<const setting> settings) {
    PROFILE_SECTION("shader::create");
    const stage_file stages[] = { { filepath, source_type::COMPUTE_SHADER } };
    return create_from_files(name, stages, settings);
  }

  resource_handle shader::create(const std::string_view name, const filepath& vertpath, const filepath& fragpath, const std::span<const setting> settings) {
    PROFILE_SECTION("shader::create");
    const stage_file stages[] = { { vertpath, source_type::VERTEX_SHADER }, { fragpath, source_type::FRAGMENT_SHADER } };
    return create_from_files(name, stages, settings);
  }

  resource_handle shader::create(const std::string_view name, const filepath& vertpath, const filepath& geompath, const filepath& fragpath, const std::span<const setting> settings) {
    PROFILE_SECTION("shader::create");
    const stage_file stages[] = { { vertpath, source_type::VERTEX_SHADER }, { geompath, source_type::GEOMETRY_SHADER }, { fragpath, source_type::FRAGMENT_SHADER } };
    return create_from_files(name, stages, settings);
  }

  resource_handle shader::create(const std::string_view name, const std::string_view source, source_type type) {
    PROFILE_SECTION("shader::create");
    resource_handle handle = create_handle(name);
    if (handle.id == 0) {
      return { 0, resource_type::EMPTY };
    }

    (*subsystem<renderer_backend>::get()->api()->get_resource_as<shader>(handle))
      .add_source(std::string{ source }, type)
      .finalize_shader();

    CORE_LOG_DEBUG("Created shader resource with name: {}, handle ID: {}", name, handle.id);
    return handle;
  }

  resource_handle shader::create(const std::string_view name, const std::string_view vert_source, const std::string_view frag_source) {
    PROFILE_SECTION("shader::create");
    if (name.empty() || vert_source.empty() || frag_source.empty()) {
      CORE_LOG_ERROR("Shader name or source is empty, cannot create shader.");
      return { 0, resource_type::EMPTY };
    }

    resource_handle handle = subsystem<renderer_backend>::get()->api()->create_resource(std::string{ name }, resource_type::SHADER);
    if (handle.id == 0) {
      CORE_LOG_ERROR("Failed to create shader resource with name: {}", name);
      return { 0, resource_type::EMPTY };
    }

    (*subsystem<renderer_backend>::get()->api()->get_resource_as<shader>(handle))
      .add_source(std::string{ vert_source }, shader::source_type::VERTEX_SHADER)
      .add_source(std::string{ frag_source }, shader::source_type::FRAGMENT_SHADER)
      .finalize_shader();

    CORE_LOG_DEBUG("Created shader resource with name: {}, handle ID: {}", name, handle.id);
    return handle;
  }

  std::string shader::preprocess_file(const filepath& file, const std::span<const setting> setting_definitions, ostd::vector<filepath>& files) {
    PROFILE_SECTION("shader::preprocess_file");
    CORE_LOG_DEBUG(" - Attempting to preprocess shader source from file: {}", file.string());

    std::string head;
    head.append("#version 460 core\n");

    const auto builtin_settings = std::array{
      shader::setting{ "MAX_VERTEX_BONE_INFLUENCE", "4" },
      shader::setting{ "MAX_BONES", std::to_string(kMaxBones) },
      shader::setting{ "MAX_LIGHTS", std::to_string(gpu::kMaxLights) },
    };

    for (const auto& setting : setting_definitions) {
      setting.define(head);
    }
    for (const auto& setting : builtin_settings) {
      setting.define(head);
    }

    shader_text made = expand_shader_file(file, head, files);
    if (!made.success()) {
      CORE_LOG_ERROR("{}", made.error);
      return {};
    }
    return std::move(made.text);
  }

  void shader::report(const std::string_view what, const std::string_view driver_log) const {
    const std::string named = name_shader_log(driver_log, [this](uint32_t number) -> opt<std::string> {
      if (number == kSurfaceSourceNumber && !surface_file.empty()) {
        return shown_shader_file(surface_file);
      }
      return number < files.size() ? opt<std::string>{ shown_shader_file(files[number]) } : std::nullopt;
    });
    bool said = false;
    size_t at = 0;
    while (at < named.size()) {
      const size_t end = std::min(named.find('\n', at), named.size());
      const std::string_view line = std::string_view{ named }.substr(at, end - at);
      at = end + 1;
      if (line.find_first_not_of(" \t\r-") == std::string_view::npos) {
        continue;
      }
      CORE_LOG_ERROR("shader '{}' {}: {}", name, what, line);
      said = true;
    }
    if (!said) {
      CORE_LOG_ERROR("shader '{}' {}, and the driver does not say why", name, what);
    }
  }

  shader& shader::bind() {
    subsystem<renderer_backend>::get()->api()->bind_shader_resource(handle());
    return *this;
  }

  void shader::unbind() {
    subsystem<renderer_backend>::get()->api()->unbind_shader_resource(handle());
  }

  shader& shader::dispatch(const glm::ivec3& group_dims, compute_barrier_type barrier_type) {
    PROFILE_SECTION("shader::dispatch");
    if (!complete) {
      CORE_LOG_ERROR("Shader is not complete, cannot dispatch.");
      return *this;
    }

    if (final_type != source_type::COMPUTE_SHADER) {
      CORE_LOG_ERROR("Shader is not a compute shader, cannot dispatch.");
      return *this;
    }

    subsystem<renderer_backend>::get()->api()->dispatch_shader(handle(), group_dims, barrier_type);
    return *this;
  }

  shader& shader::add_source(const std::string_view source, source_type type) {
    PROFILE_SECTION("shader::add_source");
    if (complete) {
      CORE_LOG_ERROR("Shader already completed, cannot add more sources.");
      return *this;
    }

    if (source.empty()) {
      CORE_LOG_ERROR("Shader source is empty, cannot add.");
      return *this;
    }

    CORE_LOG_DEBUG("      Attaching shader source [{}], resource-handle = {}", type, handle().id);
    subsystem<renderer_backend>::get()->api()->compile_and_attach_source(handle(), source, type);

    sources.push_back(std::string(source));
    sources_attached.push_back(type);
    check_build_status();

    return *this;
  }

  void shader::finalize_shader() {
    PROFILE_SECTION("shader::finalize_shader");
    if (compiled) {
      CORE_LOG_ERROR("Shader already compiled, cannot finalize again.");
      return;
    }

    check_build_status();
    if (!complete) {
      CORE_LOG_ERROR("Shader is not complete, cannot finalize.");
      return;
    }

    if (final_type == source_type::INVALID) {
      CORE_LOG_ERROR("Shader has no valid type, cannot finalize.");
      return;
    }

    subsystem<renderer_backend>::get()->api()->finalize_shader(handle());
  }

  shader& shader::set_uniform(const std::string_view name, int8_t value) {
    subsystem<renderer_backend>::get()->api()->set_shader_uniform(handle(), name, value);
    return *this;
  }

  shader& shader::set_uniform(const std::string_view name, uint8_t value) {
    subsystem<renderer_backend>::get()->api()->set_shader_uniform(handle(), name, value);
    return *this;
  }

  shader& shader::set_uniform(const std::string_view name, int16_t value) {
    subsystem<renderer_backend>::get()->api()->set_shader_uniform(handle(), name, value);
    return *this;
  }

  shader& shader::set_uniform(const std::string_view name, uint16_t value) {
    subsystem<renderer_backend>::get()->api()->set_shader_uniform(handle(), name, value);
    return *this;
  }

  shader& shader::set_uniform(const std::string_view name, int32_t value) {
    subsystem<renderer_backend>::get()->api()->set_shader_uniform(handle(), name, value);
    return *this;
  }

  shader& shader::set_uniform(const std::string_view name, uint32_t value) {
    subsystem<renderer_backend>::get()->api()->set_shader_uniform(handle(), name, value);
    return *this;
  }

  shader& shader::set_uniform(const std::string_view name, int64_t value) {
    subsystem<renderer_backend>::get()->api()->set_shader_uniform(handle(), name, value);
    return *this;
  }

  shader& shader::set_uniform(const std::string_view name, uint64_t value) {
    subsystem<renderer_backend>::get()->api()->set_shader_uniform(handle(), name, value);
    return *this;
  }

  shader& shader::set_uniform(const std::string_view name, real_t value) {
    subsystem<renderer_backend>::get()->api()->set_shader_uniform(handle(), name, value);
    return *this;
  }

  shader& shader::set_uniform(const std::string_view name, const glm::vec2& value) {
    subsystem<renderer_backend>::get()->api()->set_shader_uniform(handle(), name, value);
    return *this;
  }

  shader& shader::set_uniform(const std::string_view name, const glm::vec3& value) {
    subsystem<renderer_backend>::get()->api()->set_shader_uniform(handle(), name, value);
    return *this;
  }

  shader& shader::set_uniform(const std::string_view name, const glm::vec4& value) {
    subsystem<renderer_backend>::get()->api()->set_shader_uniform(handle(), name, value);
    return *this;
  }

  shader& shader::set_uniform(const std::string_view name, const glm::mat4& value, bool transpose) {
    subsystem<renderer_backend>::get()->api()->set_shader_uniform(handle(), name, value, transpose);
    return *this;
  }

  shader& shader::add_setting(const std::string_view setting, opt<std::string> value) {
    std::string defn = "#define " + std::string(setting);
    if (value.has_value()) {
      defn += " " + value.value();
    }
    defn += "\n";
    setting_definitions.push_back(defn);
    CORE_LOG_DEBUG("Added shader setting: {}", defn);
    return *this;
  }

  resource_handle shader::create_handle(const std::string_view name) {
    if (name.empty()) {
      CORE_LOG_ERROR("Shader name is empty, cannot create handle.");
      return { 0, resource_type::EMPTY };
    }

    resource_handle handle = subsystem<renderer_backend>::get()->api()->create_resource(std::string{ name }, resource_type::SHADER);
    if (handle.id == 0) {
      CORE_LOG_ERROR("Failed to create shader handle with name: {}", name);
      return { 0, resource_type::EMPTY };
    }

    CORE_LOG_DEBUG("Created shader handle with name: {}, ID: {}", name, handle.id);
    return handle;
  }

  void shader::check_build_status() {
    if (sources_attached.empty()) {
      CORE_LOG_ERROR("Shader has no sources attached, cannot check build status.");
      return;
    }
    if (compiled) {
      CORE_LOG_ERROR("Shader already compiled, cannot check build status again.");
      return;
    }

    bool has_vertex = false;
    bool has_geometry = false;
    bool has_fragment = false;
    for (const auto& source : sources_attached) {
      if (source == source_type::COMPUTE_SHADER) {
        if (sources_attached.size() == 1) {
          complete = true;  // Only compute shader, no vertex/fragment
          final_type = source_type::COMPUTE_SHADER;
          break;  // Only compute shader, no need for vertex/fragment
        } else {
          CORE_LOG_ERROR("Compute shader cannot be combined with other shader types.");
          return;
        }
      } else if (source == source_type::VERTEX_SHADER) {
        has_vertex = true;
      } else if (source == source_type::GEOMETRY_SHADER) {
        has_geometry = true;
      } else if (source == source_type::FRAGMENT_SHADER) {
        has_fragment = true;
      } else {
        CORE_LOG_ERROR("Unsupported shader type: {}", source);
        return;
      }
    }

    if (has_vertex && has_fragment) {
      complete = true;
      final_type = has_geometry ? source_type::RENDER_GEOM_SHADER : source_type::RENDER_SHADER;
    }
  }

}  // namespace other