/**
 * \file tests/renderer/model_importer_tests.cpp
 *
 * contract under test: model_importer::import is pure cpu (no gpu, no jobs), returns
 *  clean error results for bad inputs, and the skipped-mesh remap table keeps node,
 *  submesh, and rigging indices consistent when assimp meshes are rejected.
 **/
#include <filesystem>
#include <format>
#include <fstream>

#include <gtest/gtest.h>

#include "model/model_importer.hpp"

#include "other_test.hpp"

namespace other {

  class model_importer_tests : public other_test {
   protected:
    static const mesh_node* find_node(const model_data& data, const std::string_view name) {
      auto it = std::ranges::find_if(data.nodes, [&](const mesh_node& n) { return n.name == name; });
      return it == data.nodes.end() ? nullptr : &*it;
    }

    static bool any_warning_contains(const model_import_result& result, const std::string_view needle) {
      return std::ranges::any_of(result.warnings, [&](const std::string& w) { return w.find(needle) != std::string::npos; });
    }
  };

  TEST_F(model_importer_tests, import_fbx) {
    model_import_result result = import(filepath{ "tests/resources/models/suzanne3.fbx" });
    ASSERT_TRUE(result.data.has_value()) << result.error;
    const model_data& data = *result.data;

    EXPECT_TRUE(data.valid());
    EXPECT_EQ(data.name, "suzanne3");
    EXPECT_EQ(data.submeshes.size(), 3u);
    EXPECT_FALSE(data.nodes.empty());
    EXPECT_FALSE(data.materials.empty());
    EXPECT_LT(data.bounds.min.x, data.bounds.max.x);
    EXPECT_LT(data.bounds.min.y, data.bounds.max.y);

    /// submesh geometry ranges tile the shared vertex/index arrays without gaps
    uint32_t vertex_total = 0;
    uint32_t index_total = 0;
    for (const submesh& sm : data.submeshes) {
      EXPECT_EQ(sm.base_vertex, vertex_total);
      EXPECT_EQ(sm.base_idx, index_total);
      vertex_total += sm.vert_cnt;
      index_total += sm.idx_cnt;
    }
    EXPECT_EQ(vertex_total, data.vertices.size());
    EXPECT_EQ(index_total, data.indices.size() * 3);
  }

  TEST_F(model_importer_tests, import_gltf_binary_with_skeleton) {
    model_import_result result = import(filepath{ "tests/resources/models/bone-test-2-1.glb" });
    ASSERT_TRUE(result.data.has_value()) << result.error;
    const model_data& data = *result.data;

    EXPECT_TRUE(data.valid());
    ASSERT_EQ(data.submeshes.size(), 1u);
    EXPECT_TRUE(data.submeshes[0].rigged);
    EXPECT_EQ(data.skel.joints.size(), 2u);

    /// the rigging pass landed weights on the vertices through the remap table
    bool any_weighted = std::ranges::any_of(data.vertices, [](const vertex& v) {
      return v.bone_weights.x + v.bone_weights.y + v.bone_weights.z + v.bone_weights.w > 0.f;
    });
    EXPECT_TRUE(any_weighted);
  }

  /// regression anchor: a normals-less (points-only) mesh sits between two good meshes; before
  ///  the remap table, every consumer indexing submeshes by assimp mesh index desynced
  TEST_F(model_importer_tests, skipped_mesh_remap) {
    model_import_result result = import(filepath{ "tests/resources/models/skipped-mesh-remap.gltf" });
    ASSERT_TRUE(result.data.has_value()) << result.error;
    const model_data& data = *result.data;

    EXPECT_TRUE(any_warning_contains(result, "just_points"));
    ASSERT_EQ(data.submeshes.size(), 2u);
    EXPECT_EQ(data.submeshes[0].name, "tri_a");
    EXPECT_EQ(data.submeshes[1].name, "tri_b");
    EXPECT_EQ(data.vertices.size(), 6u);

    const mesh_node* good_a = find_node(data, "good_a");
    const mesh_node* good_b = find_node(data, "good_b");
    const mesh_node* degenerate = find_node(data, "degenerate");
    ASSERT_NE(good_a, nullptr);
    ASSERT_NE(good_b, nullptr);
    ASSERT_NE(degenerate, nullptr);

    ASSERT_EQ(good_a->sub_meshes.size(), 1u);
    ASSERT_EQ(good_b->sub_meshes.size(), 1u);
    EXPECT_TRUE(degenerate->sub_meshes.empty());
    EXPECT_EQ(data.submeshes[good_a->sub_meshes[0]].name, "tri_a");
    EXPECT_EQ(data.submeshes[good_b->sub_meshes[0]].name, "tri_b");
  }

  TEST_F(model_importer_tests, submesh_material_indices) {
    model_import_result result = import(filepath{ "tests/resources/models/two-materials.gltf" });
    ASSERT_TRUE(result.data.has_value()) << result.error;
    const model_data& data = *result.data;

    ASSERT_EQ(data.submeshes.size(), 2u);
    EXPECT_EQ(data.submeshes[0].material_index, 0u);
    EXPECT_EQ(data.submeshes[1].material_index, 1u);
    /// assimp appends its own default material, so >= the two authored ones
    ASSERT_GE(data.materials.size(), 2u);
    EXPECT_LT(data.submeshes[0].material_index, data.materials.size());
    EXPECT_LT(data.submeshes[1].material_index, data.materials.size());

    EXPECT_EQ(data.materials[0].name, "mat_red");
    EXPECT_EQ(data.materials[0].base_color, glm::vec4(1.f, 0.f, 0.f, 1.f));
    EXPECT_FLOAT_EQ(data.materials[0].roughness, 0.5f);
    EXPECT_FLOAT_EQ(data.materials[0].metalness, 0.25f);
    EXPECT_EQ(data.materials[1].name, "mat_blue");
    EXPECT_EQ(data.materials[1].base_color, glm::vec4(0.f, 0.f, 1.f, 1.f));
  }

  TEST_F(model_importer_tests, imported_material_textures) {
    model_import_result result = import(filepath{ "tests/resources/models/textured.gltf" });
    ASSERT_TRUE(result.data.has_value()) << result.error;
    const model_data& data = *result.data;

    ASSERT_FALSE(data.materials.empty());
    /// the uri is captured verbatim; resolving it is the material system's job
    EXPECT_EQ(data.materials[0].name, "textured_mat");
    EXPECT_EQ(data.materials[0].base_color_texture, "../textures/checker4x4.png");
    /// what a file leaves unsaid
    EXPECT_TRUE(data.materials[0].occlusion_texture.empty());
    EXPECT_FLOAT_EQ(data.materials[0].emissive_strength, 1.f);
    EXPECT_FLOAT_EQ(data.materials[0].normal_strength, 1.f);
    EXPECT_FLOAT_EQ(data.materials[0].occlusion_strength, 1.f);
    /// glTF's own word for a material that has none
    EXPECT_EQ(data.materials[0].alpha, alpha_mode::kOpaque);
    EXPECT_FALSE(data.materials[0].two_sided);
    EXPECT_FALSE(data.materials[0].unlit);
  }

  TEST_F(model_importer_tests, an_image_inside_the_models_file_is_decoded_with_it) {
    model_import_result result = import(filepath{ "tests/resources/models/embedded-texture.gltf" });
    ASSERT_TRUE(result.data.has_value()) << result.error;

    /// the material names it by its place among the file's images
    ASSERT_FALSE(result.data->materials.empty());
    EXPECT_EQ(result.data->materials[0].base_color_texture, "embedded:0");

    ASSERT_EQ(result.data->embedded_textures.size(), 1u);
    const texture_importer::texture_data& inside = result.data->embedded_textures[0];
    ASSERT_TRUE(inside.valid());
    EXPECT_EQ(inside.width, 2);
    EXPECT_EQ(inside.height, 2);
    /// its first row first, as an image's file has it: red, then green
    ASSERT_EQ(inside.pixels.size(), 16u);
    EXPECT_EQ(inside.pixels[0], 255);
    EXPECT_EQ(inside.pixels[1], 0);
    EXPECT_EQ(inside.pixels[5], 255);
    EXPECT_EQ(inside.pixels[15], 128);

    /// a model whose images are files of their own carries none
    model_import_result apart = import(filepath{ "tests/resources/models/textured.gltf" });
    ASSERT_TRUE(apart.data.has_value()) << apart.error;
    EXPECT_TRUE(apart.data->embedded_textures.empty());
  }

  TEST_F(model_importer_tests, every_map_of_a_material_and_how_strong_each_is) {
    model_import_result result = import(filepath{ "tests/resources/models/material-maps.gltf" });
    ASSERT_TRUE(result.data.has_value()) << result.error;

    ASSERT_FALSE(result.data->materials.empty());
    const imported_material& mat = result.data->materials[0];
    EXPECT_EQ(mat.name, "mapped_mat");
    EXPECT_EQ(mat.base_color_texture, "../textures/base.png");
    EXPECT_EQ(mat.metallic_roughness_texture, "../textures/rough-metal.png");
    EXPECT_EQ(mat.normal_texture, "../textures/normal.png");
    EXPECT_EQ(mat.occlusion_texture, "../textures/occlusion.png");
    EXPECT_EQ(mat.emissive_texture, "../textures/emissive.png");
    EXPECT_FLOAT_EQ(mat.roughness, 0.5f);
    EXPECT_FLOAT_EQ(mat.metalness, 0.75f);
    EXPECT_EQ(mat.emissive_color, glm::vec3(1.f, 0.5f, 0.25f));
    EXPECT_FLOAT_EQ(mat.emissive_strength, 4.f);
    EXPECT_FLOAT_EQ(mat.normal_strength, 0.5f);
    EXPECT_FLOAT_EQ(mat.occlusion_strength, 0.25f);
    EXPECT_EQ(mat.alpha, alpha_mode::kCutout);
    EXPECT_FLOAT_EQ(mat.alpha_cutoff, 0.3f);
    EXPECT_TRUE(mat.two_sided);
    EXPECT_FALSE(mat.unlit);
  }

  /// regression: at 138,256 points the list of them asked the arena for more than its
  ///  largest block, which ended the process. this is 70,000 triangles of three points each
  TEST_F(model_importer_tests, a_model_of_more_points_than_one_block_holds_is_imported) {
    constexpr uint32_t kSide = 100;
    constexpr uint32_t kTriangles = 70'000;
    const filepath dir = std::filesystem::temp_directory_path() / "other-model-importer-tests";
    std::filesystem::create_directories(dir);
    const filepath file = dir / "many-points.obj";
    {
      std::string text;
      text.reserve(4 * 1024 * 1024);
      for (uint32_t y = 0; y < kSide; ++y) {
        for (uint32_t x = 0; x < kSide; ++x) {
          text += std::format("v {} 0 {}\n", x, y);
        }
      }
      text += "vt 0 0\nvn 0 1 0\n";
      const uint32_t points = kSide * kSide;
      uint32_t written = 0;
      for (uint32_t step = 1; written < kTriangles; ++step) {
        for (uint32_t a = 0; a < points && written < kTriangles; ++a, ++written) {
          text += std::format("f {}/1/1 {}/1/1 {}/1/1\n", a + 1, (a + step) % points + 1, (a + 2 * step + 1) % points + 1);
        }
      }
      std::ofstream out(file, std::ios::binary | std::ios::trunc);
      out << text;
    }

    model_import_result result = import(file);
    ASSERT_TRUE(result.data.has_value()) << result.error;
    const model_data& data = *result.data;
    EXPECT_EQ(data.indices.size(), kTriangles);
    EXPECT_EQ(data.vertices.size(), size_t{ kTriangles } * 3);
    EXPECT_GT(data.vertices.size() * sizeof(vertex), arena::kLargestBlockRequest);
    /// held for as long as the model is loaded, so with no room to spare
    EXPECT_EQ(data.vertices.capacity(), data.vertices.size());
    EXPECT_EQ(data.indices.capacity(), data.indices.size());
    /// the last triangle is as it was written, with its points where they were written
    const index& last = data.indices.back();
    EXPECT_LT(last.v2, data.vertices.size());
    EXPECT_FLOAT_EQ(data.vertices[last.v0].position.y, 0.f);

    /// and what is made of the points for the GPU, which is asked for whole
    const ostd::vector<float> for_gpu = vertex::to_gpu_buffer(data.vertices);
    EXPECT_EQ(for_gpu.size(), data.vertices.size() * vertex::stride());
    EXPECT_GT(for_gpu.size() * sizeof(float), arena::kLargestBlockRequest);

    std::error_code ec;
    std::filesystem::remove(file, ec);
  }

  TEST_F(model_importer_tests, a_texture_coordinate_has_an_images_first_row_at_zero) {
    /// obj counts v up from an image's last row: the point at the top is given its first
    const filepath dir = std::filesystem::temp_directory_path() / "other-model-importer-tests";
    std::filesystem::create_directories(dir);
    const filepath file = dir / "one-triangle.obj";
    {
      std::ofstream out(file, std::ios::binary | std::ios::trunc);
      out << "v 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nf 1/1/1 2/2/1 3/3/1\n";
    }
    model_import_result written = import(file);
    ASSERT_TRUE(written.data.has_value()) << written.error;
    ASSERT_EQ(written.data->vertices.size(), 3u);
    for (const vertex& point : written.data->vertices) {
      EXPECT_FLOAT_EQ(point.tex_coord.x, point.position.x);
      EXPECT_FLOAT_EQ(point.tex_coord.y, 1.f - point.position.y);
    }
    std::error_code ec;
    std::filesystem::remove(file, ec);

    /// gltf counts v down from its first row, and the engine's box is written so: the top
    ///  of the face that looks along +z has v 0
    model_import_result box = import(filepath{ "resources/meshes/box.glb" });
    ASSERT_TRUE(box.data.has_value()) << box.error;
    size_t seen = 0;
    for (const vertex& point : box.data->vertices) {
      if (point.normal.z > 0.5f) {
        EXPECT_FLOAT_EQ(point.tex_coord.y, point.position.y > 0.f ? 0.f : 1.f);
        EXPECT_FLOAT_EQ(point.tex_coord.x, point.position.x > 0.f ? 1.f : 0.f);
        ++seen;
      }
    }
    EXPECT_EQ(seen, 4u);
  }

  TEST_F(model_importer_tests, missing_file_errors) {
    model_import_result result = import(filepath{ "tests/resources/models/does-not-exist.fbx" });
    EXPECT_FALSE(result.data.has_value());
    EXPECT_NE(result.error.find("does not exist"), std::string::npos) << result.error;
  }

  TEST_F(model_importer_tests, unsupported_extension_errors) {
    const filepath dir = std::filesystem::temp_directory_path() / "other-model-importer-tests";
    std::filesystem::create_directories(dir);
    const filepath bogus = dir / "not-a-model.xyz";
    {
      std::ofstream out(bogus);
      out << "payload";
    }

    model_import_result result = import(bogus);
    EXPECT_FALSE(result.data.has_value());
    EXPECT_NE(result.error.find("unsupported model format"), std::string::npos) << result.error;

    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
  }

  TEST_F(model_importer_tests, omdl_reports_unimplemented) {
    const filepath dir = std::filesystem::temp_directory_path() / "other-model-importer-tests";
    std::filesystem::create_directories(dir);
    const filepath baked = dir / "ship.omdl";
    {
      std::ofstream out(baked);
      out << "OMDL";
    }

    model_import_result result = import(baked);
    EXPECT_FALSE(result.data.has_value());
    EXPECT_NE(result.error.find("not implemented"), std::string::npos) << result.error;

    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
  }

}  // namespace other
