/**
 * \file gpu_resource/gpu_buffer.hpp
 **/
#ifndef OTHER_RENDERER_GPU_RESOURCE_GPU_BUFFER_HPP
#define OTHER_RENDERER_GPU_RESOURCE_GPU_BUFFER_HPP

#include "gpu_resource/renderer_resource.hpp"

namespace other {

  struct gpu_buffer : public resource {
    // OTHER_REFLECTABLE(gpu_buffer);

    enum usage : uint8_t {
      STATIC = 0,
      DYNAMIC,
      STREAM,

      NUM_USAGE_TYPES
    };
    enum buf_type : uint8_t {
      VERTEX_BUFFER = 0,
      INDEX_BUFFER,

      UNIFORM_BUFFER,
      STORAGE_BUFFER,

      DRAW_INDIRECT_BUFFER,

      /// add more here...

      NUM_BUFFER_TYPES
    };

    gpu_buffer() = default;
    gpu_buffer(resource_handle handle)
        : resource(handle) {}
    virtual ~gpu_buffer() = default;

    resource_type type() const override { return resource_type::BUFFER; }
    usage get_usage() const { return buf_usage; }
    buf_type get_buffer_type() const { return buffer_type; }

    static resource_handle create(const std::string_view name, buf_type type = UNIFORM_BUFFER, usage buf_usage = usage::DYNAMIC);

    gpu_buffer& bind();
    gpu_buffer& set_binding_point(uint32_t point);
    gpu_buffer& set_binding_name(const std::string& name);
    gpu_buffer& set_shader_resource(const resource_handle& shader_handle);
    gpu_buffer& set_shader_resource(uint32_t point, const resource_handle& shader_handle);
    gpu_buffer& bind_to_shader();
    gpu_buffer& set_usage(usage new_usage);
    gpu_buffer& set_buffer_type(buf_type new_type);
    gpu_buffer& set_data(const void* data, size_t size);
    gpu_buffer& set_buffer_at(size_t offset, const void* data, size_t size);
    gpu_buffer& upload_range(size_t start, size_t size, const void* data);
    gpu_buffer& upload_buffer();

    void unbind();
    void finalize_buffer();

    /// how much of it is held on the CPU: all of it, or nothing once a mesh's static
    ///  bytes are sent
    size_t cpu_bytes() const { return buffer_data.size(); }
    /// the shader it was last tied to: it is bound to that one when it is filled
    const opt<resource_handle>& shader_resource() const { return shader_resource_handle; }

   private:
    size_t current_size = 0;
    uint32_t binding_point = 0;
    /// cpu store changed since last upload; binds skip re-upload when clear
    bool dirty = true;
    opt<std::string> binding_name;
    opt<resource_handle> shader_resource_handle;

    usage buf_usage = usage::STATIC;
    buf_type buffer_type = buf_type::UNIFORM_BUFFER;
    ostd::vector<uint8_t> buffer_data;

    /// a mesh's static bytes are read by nothing here once the GPU has them, and a model's
    ///  are in its source as well: a second copy of every model for as long as it is loaded
    bool sent_bytes_are_given_up() const { return buf_usage == usage::STATIC && (buffer_type == VERTEX_BUFFER || buffer_type == INDEX_BUFFER); }
    bool holds_bytes() const { return buffer_data.size() == current_size; }

    uint8_t* get_data();
    size_t get_data_size();
  };

}  // namespace other

// OTHER_REFLECT(
//   other::gpu_buffer,
//   field(current_size, other::attr::serializable()),
//   field(binding_point, other::attr::serializable()),
//   field(binding_name, other::attr::serializable()),
//   field(shader_resource_handle, other::attr::serializable()),
//   field(buf_usage, other::attr::serializable()),
//   field(buffer_type, other::attr::serializable()),
//   field(buffer_data, other::attr::serializable())
// )

#endif  // OTHER_RENDERER_GPU_RESOURCE_GPU_BUFFER_HPP