/**
 * \file tests/renderer/material_tests.cpp
 *
 * contract: material_layout computes std430 offsets/element size, and packing folds
 *  defaults, values, warnings, tints. reading a material is in material_declarations_tests
 **/
#include <filesystem>
#include <fstream>

#include <gtest/gtest.h>

#include "gpu_resource/material.hpp"
#include "renderer/material_layout.hpp"
#include "renderer/pipeline_definition.hpp"

#include "render/pipeline_declarations.hpp"

#include "other_test.hpp"

namespace other {

  class material_tests : public other_test {
   protected:
    filepath temp_dir;

    void SetUp() override {
      other_test::SetUp();
      temp_dir = std::filesystem::temp_directory_path() / "other-material-tests";
      std::filesystem::remove_all(temp_dir);
      std::filesystem::create_directories(temp_dir);
    }

    void TearDown() override {
      other_test::TearDown();
      std::error_code ec;
      std::filesystem::remove_all(temp_dir, ec);
    }

    /// the standard layout as the default pipeline declares it
    static material_layout standard_layout() {
      material_layout layout;
      layout.params = {
        { .name = "base_color", .kind = material_value::kind::VEC4, .default_value = material_value::from(glm::vec4(1.f)) },
        { .name = "emissive_color", .kind = material_value::kind::VEC3, .default_value = material_value::from(glm::vec3(0.f)) },
        { .name = "roughness", .kind = material_value::kind::F32, .default_value = material_value::from(1.f) },
        { .name = "metalness", .kind = material_value::kind::F32, .default_value = material_value::from(0.f) },
      };
      layout.texture_slots = {
        { .name = "base_color", .uniform = "OE_mat_base_color_map", .unit = 8 },
        { .name = "normal", .uniform = "OE_mat_normal_map", .unit = 9 },
      };
      layout.finalize();
      return layout;
    }

    static float float_at(std::span<const uint8_t> blob, uint32_t offset) {
      float v = 0.f;
      std::memcpy(&v, blob.data() + offset, sizeof(float));
      return v;
    }
  };

  TEST_F(material_tests, layout_std430_offsets) {
    const material_layout layout = standard_layout();

    /// vec4 @0, vec3 aligns to 16, roughness packs into the vec3 pad @28, metalness @32,
    /// struct rounds to the max member alignment -> 48-byte stride
    ASSERT_EQ(layout.params.size(), 4u);
    EXPECT_EQ(layout.params[0].offset, 0u);
    EXPECT_EQ(layout.params[1].offset, 16u);
    EXPECT_EQ(layout.params[2].offset, 28u);
    EXPECT_EQ(layout.params[3].offset, 32u);
    EXPECT_EQ(layout.element_size, 48u);
    ASSERT_TRUE(layout.base_color_offset.has_value());
    EXPECT_EQ(*layout.base_color_offset, 0u);

    /// scalars pack to 4, vec2 aligns to 8
    material_layout mixed;
    mixed.params = {
      { .name = "a", .kind = material_value::kind::F32, .default_value = material_value::from(0.f) },
      { .name = "b", .kind = material_value::kind::VEC2, .default_value = material_value::from(glm::vec2(0.f)) },
      { .name = "c", .kind = material_value::kind::F32, .default_value = material_value::from(0.f) },
    };
    mixed.finalize();
    EXPECT_EQ(mixed.params[0].offset, 0u);
    EXPECT_EQ(mixed.params[1].offset, 8u);
    EXPECT_EQ(mixed.params[2].offset, 16u);
    EXPECT_EQ(mixed.element_size, 24u);
    EXPECT_FALSE(mixed.base_color_offset.has_value());
  }

  TEST_F(material_tests, pack_defaults_then_values) {
    const material_layout layout = standard_layout();
    ostd::vector<uint8_t> blob(layout.element_size);

    layout.pack(nullptr, blob);
    EXPECT_FLOAT_EQ(float_at(blob, 0), 1.f);   // base_color.r default
    EXPECT_FLOAT_EQ(float_at(blob, 16), 0.f);  // emissive.r default
    EXPECT_FLOAT_EQ(float_at(blob, 28), 1.f);  // roughness default
    EXPECT_FLOAT_EQ(float_at(blob, 32), 0.f);  // metalness default

    material mat;
    mat.params[FNV("base_color")] = material_value::from(glm::vec4(0.25f, 0.5f, 0.75f, 1.f));
    mat.params[FNV("roughness")] = material_value::from(0.35f);
    layout.pack(&mat, blob);
    EXPECT_FLOAT_EQ(float_at(blob, 0), 0.25f);
    EXPECT_FLOAT_EQ(float_at(blob, 4), 0.5f);
    EXPECT_FLOAT_EQ(float_at(blob, 28), 0.35f);
    /// params the material doesn't set keep the layout defaults
    EXPECT_FLOAT_EQ(float_at(blob, 32), 0.f);
  }

  TEST_F(material_tests, pack_unknown_param_warns_once) {
    const material_layout layout = standard_layout();
    ostd::vector<uint8_t> blob(layout.element_size);

    material mat;
    mat.params[FNV("sparkle")] = material_value::from(1.f);
    mat.param_names[FNV("sparkle")] = "sparkle";
    /// kind mismatch is skipped-with-warning too: the layout default wins
    mat.params[FNV("roughness")] = material_value::from(glm::vec3(1.f));
    mat.param_names[FNV("roughness")] = "roughness";

    ostd::vector<std::string> warned;
    layout.pack(&mat, blob, [&](std::string_view param, std::string_view) { warned.emplace_back(param); });

    ASSERT_EQ(warned.size(), 2u);
    EXPECT_TRUE(std::ranges::contains(warned, "sparkle"));
    EXPECT_TRUE(std::ranges::contains(warned, "roughness"));
    EXPECT_FLOAT_EQ(float_at(blob, 28), 1.f);  // roughness stayed default
  }

  TEST_F(material_tests, fold_base_color_tint) {
    const material_layout layout = standard_layout();
    ostd::vector<uint8_t> blob(layout.element_size);
    layout.pack(nullptr, blob);

    layout.fold_base_color_tint(blob, glm::vec4(0.5f, 0.25f, 1.f, 1.f));
    EXPECT_FLOAT_EQ(float_at(blob, 0), 0.5f);
    EXPECT_FLOAT_EQ(float_at(blob, 4), 0.25f);
    EXPECT_FLOAT_EQ(float_at(blob, 8), 1.f);
    /// non-base_color params never fold
    EXPECT_FLOAT_EQ(float_at(blob, 28), 1.f);
  }

  TEST_F(material_tests, how_a_draw_is_set_up_is_read_from_a_materials_parameters) {
    /// none, and one that says nothing: one-sided, and see-through by its alpha
    EXPECT_EQ(surface_of(nullptr).alpha, alpha_mode::kAuto);
    EXPECT_FALSE(surface_of(nullptr).two_sided);
    material mat;
    EXPECT_EQ(surface_of(&mat).alpha, alpha_mode::kAuto);
    EXPECT_FALSE(surface_of(&mat).two_sided);

    mat.params[FNV("alpha_mode")] = material_value::from(static_cast<int32_t>(alpha_mode::kCutout));
    mat.params[FNV("two_sided")] = material_value::from(true);
    EXPECT_EQ(surface_of(&mat).alpha, alpha_mode::kCutout);
    EXPECT_TRUE(surface_of(&mat).two_sided);

    /// a number that is no mode, and a value of another kind, are as if unsaid
    mat.params[FNV("alpha_mode")] = material_value::from(static_cast<int32_t>(9));
    mat.params[FNV("two_sided")] = material_value::from(1.f);
    EXPECT_EQ(surface_of(&mat).alpha, alpha_mode::kAuto);
    EXPECT_FALSE(surface_of(&mat).two_sided);
  }

  TEST_F(material_tests, default_pipeline_layout_derivation) {
    /// the shipped pipeline is the ABI anchor: its layout must derive the element size the
    ///  GLSL block was written against (64 std430) and size the per-draw binding from it
    register_declaration_readers();
    const pipeline_definition def = read_pipeline_definition_from_file(filepath{ "resources/editor-assets/default-pipeline.oass" });
    ASSERT_TRUE(def.materials.has_value());
    EXPECT_EQ(def.materials->element_size, 64u);
    EXPECT_EQ(def.materials->instance_capacity, 100u);

    /// basic-material.glsl has the three strengths in what was the block's padding, and
    ///  then how a surface's alpha and faces are taken
    const auto offset_of = [&def](const std::string_view name) -> opt<uint32_t> {
      const auto param = std::ranges::find(def.materials->params, name, &material_layout::param::name);
      return param != def.materials->params.end() ? opt<uint32_t>{ param->offset } : std::nullopt;
    };
    EXPECT_EQ(offset_of("metalness"), 32u);
    EXPECT_EQ(offset_of("emissive_strength"), 36u);
    EXPECT_EQ(offset_of("normal_strength"), 40u);
    EXPECT_EQ(offset_of("occlusion_strength"), 44u);
    EXPECT_EQ(offset_of("alpha_cutoff"), 48u);
    EXPECT_EQ(offset_of("alpha_mode"), 52u);
    EXPECT_EQ(offset_of("two_sided"), 56u);
    EXPECT_EQ(offset_of("unlit"), 60u);

    /// the slots a model's importer names, each at a unit of its own above a pass's inputs
    const std::string_view slots[] = { "base_color", "normal", "emissive", "metallic_roughness", "occlusion" };
    ASSERT_EQ(def.materials->texture_slots.size(), std::size(slots));
    for (size_t i = 0; i < std::size(slots); ++i) {
      EXPECT_EQ(def.materials->texture_slots[i].name, slots[i]);
      EXPECT_EQ(def.materials->texture_slots[i].unit, 8u + i);
    }

    const auto pass = std::ranges::find(def.passes, "geometry-pass", &pipeline_pass_definition::name);
    ASSERT_NE(pass, def.passes.end());
    const auto binding = std::ranges::find_if(pass->bindings, [](const frame_binding_definition& bd) {
      return bd.tag.value() == resource_tag::kMaterialTag;
    });
    ASSERT_NE(binding, pass->bindings.end());
    EXPECT_EQ(binding->element_size, def.materials->element_size * def.materials->instance_capacity);
  }

}  // namespace other
