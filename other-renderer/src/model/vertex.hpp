/**
 * \file model/vertex.hpp
 **/
#ifndef OTHER_RENDERER_MODEL_VERTEX_HPP
#define OTHER_RENDERER_MODEL_VERTEX_HPP

#include <array>

#include <glm/glm.hpp>

#include "math/bounding_box.hpp"
#include "math/definitions.hpp"
#include "serialization/reflection.hpp"

namespace other {

  struct vertex_attribute {
    std::string name = "";
    value_type type = value_type::EMPTY_TYPE;

    size_t idx = 0;  // index of the attribute in the vertex buffer
    size_t size = 0;
    size_t offset = 0;

    size_t num_components();

    vertex_attribute() {}
    vertex_attribute(value_type type, const std::string& name)
        : name(name), type(type) {
      size = num_components();
    }
    vertex_attribute(value_type type, const std::string& name, size_t idx, size_t offset)
        : name(name), type(type), idx(idx), offset(offset) {
      size = num_components();
    }
  };

  struct buffer_layout {
    OTHER_REFLECTABLE(buffer_layout);

    buffer_layout() = default;
    buffer_layout(std::initializer_list<vertex_attribute> attributes);
    buffer_layout(const buffer_layout& layout);
    buffer_layout& operator=(const buffer_layout& layout);
    buffer_layout(buffer_layout&& layout) noexcept;
    buffer_layout& operator=(buffer_layout&& layout) noexcept;

    using attribute_list = ostd::vector<vertex_attribute>;

    uint32_t get_stride() const;
    const std::span<const vertex_attribute> get_elements() const;

    ostd::vector<uint32_t> raw_layout() const;
    uint32_t count() const;

    [[nodiscard]] attribute_list::iterator begin();
    [[nodiscard]] attribute_list::iterator end();
    [[nodiscard]] attribute_list::const_iterator begin() const;
    [[nodiscard]] attribute_list::const_iterator end() const;

    uint32_t stride = 0;
    ostd::vector<vertex_attribute> elements;

   private:
    ostd::vector<uint32_t> raw_layout_cache;

    void calculate_offsets();
  };

  struct vertex {
    glm::vec3 position = { 0, 0, 0 };
    glm::vec3 normal = { 0, 0, 1 };
    glm::vec3 tangent = { 1, 0, 0 };
    glm::vec3 bitangent = { 0, 1, 0 };
    glm::vec2 tex_coord = { 0, 0 };
    glm::ivec4 bone_ids = { 0, 0, 0, 0 };
    glm::vec4 bone_weights = { 0.f, 0.f, 0.f, 0.f };

    vertex() = default;

    /// the single authority on the gpu vertex layout; stride() and to_gpu_buffer() must match it
    static buffer_layout get_buffer_layout();
    static size_t stride();

    inline ostd::vector<float> to_gpu_buffer() const {
      ostd::vector<float> buffer{};
      buffer.reserve(stride());
      to_gpu_buffer(buffer, *this);
      return buffer;
    }
    static void to_gpu_buffer(ostd::vector<float>& buffer, const vertex& v);
    static ostd::vector<float> to_gpu_buffer(const std::span<const vertex> v);
  };

  /// the dotnet bindings memcpy vertex arrays into buffers sized Vertex.Stride == 22 floats
  ///  (render-component.cs), so this struct must stay a tightly-packed mirror of the gpu layout
  static_assert(sizeof(vertex) == 22 * sizeof(float), "vertex must remain a tightly-packed 22-float layout");

  struct index {
    uint32_t v0 = 0;
    uint32_t v1 = 0;
    uint32_t v2 = 0;

    static void to_gpu_buffer(ostd::vector<uint32_t>& buffer, const index& idx);
    static ostd::vector<uint32_t> to_gpu_buffer(const std::span<const index> indices);
  };

  /// the most coarser runs of triangles a part is given beside its own
  constexpr size_t kMostDetailLevels = 4;

  /// a coarser run of a part's triangles over the part's own vertices
  struct detail_level {
    /// where it is in the model's index buffer, which holds the levels after the model's own
    uint32_t base_idx = 0;
    uint32_t idx_cnt = 0;
    /// how far it is from the part's own shape, as a share of the part's size
    float error = 0.f;
  };

  struct submesh {
    uint32_t base_vertex = 0;
    uint32_t base_idx = 0;

    uint32_t idx_cnt = 0;
    uint32_t vert_cnt = 0;

    /// what a view draws in its place when it is small there, finest first
    std::array<detail_level, kMostDetailLevels> levels{};
    uint32_t level_count = 0;

    uint32_t material_index = 0;

    glm::mat4 local_transform{ 0.f };
    bounding_box bounds{};

    natural_t node_id;
    natural_t sub_mesh_id;

    ostd::vector<uint32_t> bone_ids;
    std::string name;

    bool rigged = false;
  };

  struct mesh_node {
    constexpr static uint32_t kNoParent = 0xFFFFFFFF;
    uint32_t parent = kNoParent;
    ostd::vector<uint32_t> children;
    ostd::vector<uint32_t> sub_meshes;

    std::string name;
    glm::mat4 local_transform;
    glm::mat4 inverse_local_transform;

    inline bool is_root() const {
      return parent == kNoParent;
    }
  };

}  // namespace other

OTHER_REFLECT(
  other::vertex,
  field(position, other::attr::serializable()),
  field(normal, other::attr::serializable()),
  field(tangent, other::attr::serializable()),
  field(bitangent, other::attr::serializable()),
  field(tex_coord, other::attr::serializable()),
  field(bone_ids, other::attr::serializable()),
  field(bone_weights, other::attr::serializable()))

OTHER_REFLECT(
  other::index,
  field(v0, other::attr::serializable()),
  field(v1, other::attr::serializable()),
  field(v2, other::attr::serializable()))

OTHER_REFLECT(
  other::vertex_attribute,
  field(name, other::attr::serializable()),
  field(type, other::attr::serializable()),
  field(size, other::attr::serializable()),
  field(offset, other::attr::serializable()))

OTHER_REFLECT(
  other::buffer_layout,
  field(stride, other::attr::serializable()))

OTHER_REFLECT(
  other::submesh,
  field(base_vertex, other::attr::serializable()),
  field(base_idx, other::attr::serializable()),
  field(idx_cnt, other::attr::serializable()),
  field(vert_cnt, other::attr::serializable()),
  // field(transform, other::attr::serializable()),
  // field(local_transform, other::attr::serializable()),
  field(bounds, other::attr::serializable()),
  field(sub_mesh_id, other::attr::serializable()),
  field(rigged, other::attr::serializable()))

OTHER_REFLECT(
  other::mesh_node,
  field(parent, other::attr::serializable()),
  // field(children, other::attr::serializable()),
  // field(sub_meshes, other::attr::serializable()),
  field(name, other::attr::serializable())
  // field(local_transform, other::attr::serializable())
)

#endif  // OTHER_RENDERER_MODEL_VERTEX_HPP