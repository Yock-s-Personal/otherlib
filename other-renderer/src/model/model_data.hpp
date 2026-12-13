/**
 * \file model/model_data.hpp
 **/
#ifndef OTHER_RENDERER_MODEL_MODEL_DATA_HPP
#define OTHER_RENDERER_MODEL_MODEL_DATA_HPP

#include <glm/glm.hpp>

#include "gpu_resource/material.hpp"
#include "gpu_resource/texture_importer.hpp"
#include "model/animation_clip.hpp"
#include "model/skeleton.hpp"
#include "model/vertex.hpp"

namespace other {

  struct imported_material {
    std::string name;
    glm::vec4 base_color = glm::vec4(1.f);  // AI_MATKEY_COLOR_DIFFUSE / gltf baseColorFactor
    glm::vec3 emissive_color = glm::vec3(0.f);

    float roughness = 1.f;
    float metalness = 0.f;
    float emissive_strength = 1.f;
    float normal_strength = 1.f;
    float occlusion_strength = 1.f;
    /// kAuto where the file's format has no word for it
    alpha_mode alpha = alpha_mode::kAuto;
    float alpha_cutoff = 0.5f;
    bool two_sided = false;
    bool unlit = false;

    std::string base_color_texture;  // empty = none; gltf uri / fbx relative path
    std::string normal_texture;
    std::string metallic_roughness_texture;
    std::string emissive_texture;
    std::string occlusion_texture;
  };

  /// a run of the triangles of a mesh a script made, drawn with one material
  struct mesh_part {
    uint32_t first_triangle = 0;
    uint32_t triangle_count = 0;
    /// the asset id of its material. 0: the pipeline's own values
    natural_t material_asset = 0;
  };

  struct model_data {
    std::string name;

    ostd::vector<vertex> vertices;
    ostd::vector<index> indices;
    /// the triangles of every part's coarser levels (submesh::levels), a corner at a time.
    ///  apart from indices, which stays the model's own shape for whoever reads it
    ostd::vector<uint32_t> detail_indices;
    ostd::vector<submesh> submeshes;
    ostd::vector<mesh_node> nodes;

    ostd::vector<imported_material> materials;
    /// the images the file carries inside it, decoded. a material names one as
    ///  "embedded:N", N its place here; one that is no image is left empty
    ostd::vector<texture_importer::texture_data> embedded_textures;
    /// a mesh a script made in parts: the asset id of each submesh's material, 0 for
    ///  none. empty for a model from a file, whose materials are its own
    ostd::vector<natural_t> submesh_material_assets;

    skeleton skel;
    ostd::vector<animation_clip> clips;

    bounding_box bounds = bounding_box::empty;

    bool valid() const {  // texture_importer::texture_data::valid() pattern
      return !vertices.empty() && !indices.empty() && !submeshes.empty() && !nodes.empty();
    }
  };

}  // namespace other

#endif  // OTHER_RENDERER_MODEL_MODEL_DATA_HPP