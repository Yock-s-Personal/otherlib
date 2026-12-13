/**
 * \file tests/renderer/material_declarations_tests.cpp
 **/
#include <filesystem>
#include <fstream>

#include "core/fnv.hpp"

#include "render/material_declarations.hpp"
#include "render/pipeline_declarations.hpp"

#include "other_test.hpp"

namespace other {
  namespace {

    /// everything a material is before it is registered, one thing to a line, so two are the
    ///  same material when their lines are and a difference names itself
    ostd::vector<std::string> lines_of(const material& mat) {
      ostd::vector<std::string> lines = { std::format("name {}", mat.name) };
      for (const auto& [hash, value] : mat.params) {
        const auto name = mat.param_names.find(hash);
        lines.push_back(std::format("param {} ({}): kind {} ({}, {}, {}, {})", name != mat.param_names.end() ? name->second : "<no name>", hash, static_cast<int>(value.value_kind), value.data.x,
                                    value.data.y, value.data.z, value.data.w));
      }
      for (const auto& [slot, path] : mat.texture_paths) {
        lines.push_back(std::format("texture {}: '{}'", slot, path));
      }
      lines.push_back(std::format("names {} hashes {}", mat.param_names.size(), mat.texture_hashes.size()));
      return lines;
    }

    /// reads a file of declarations as the engine does, and counts how often it is asked to
    int files_described = 0;
    opt<asset::declared> counting_describer(const filepath& path) {
      ++files_described;
      return describe_declarations(path);
    }

  }  // namespace

  class material_declarations_tests : public other_test {
   protected:
    void SetUp() override {
      other_test::SetUp();
      register_declaration_readers();
      const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
      sandbox = std::filesystem::temp_directory_path() / "other-material-declaration-tests" / info->name();
      std::filesystem::remove_all(sandbox);
      std::filesystem::create_directories(sandbox);
    }

    void TearDown() override {
      std::error_code ec;
      std::filesystem::remove_all(sandbox, ec);
      other_test::TearDown();
    }

    filepath write_file(const std::string_view name, const std::string_view text) const {
      const filepath path = sandbox / name;
      std::ofstream file(path, std::ios::binary | std::ios::trunc);
      file << text;
      return path;
    }

    /// the material a declaration makes; the test fails when it makes none
    material declared(const std::string_view name, const std::string_view text) const {
      const material_parse_result result = read_material_declarations(write_file(name, text));
      EXPECT_TRUE(result.success()) << result.error;
      EXPECT_TRUE(result.warnings.empty()) << (result.warnings.empty() ? "" : result.warnings.front());
      return result.success() ? *result.mat : material{};
    }

    filepath sandbox;
  };

  TEST_F(material_declarations_tests, each_of_test_projects_four_is_packed_by_the_default_pipeline) {
    const pipeline_definition pipeline = read_pipeline_definition_from_file("resources/editor-assets/default-pipeline.oass");
    ASSERT_TRUE(pipeline.materials.has_value());

    /// what each says: its colour, how rough it is, and whether it has a picture
    struct said {
      std::string_view name;
      glm::vec4 base_color;
      float roughness;
      size_t params;
      size_t textures;
    };
    const said four[] = {
      { "gold", { 1.f, 0.766f, 0.336f, 1.f }, 0.3f, 3, 0 },
      { "glass", { 0.55f, 0.78f, 0.86f, 0.5f }, 0.1f, 3, 0 },
      { "donut", { 0.01f, 0.01f, 0.22f, 1.f }, 0.45f, 3, 0 },
      { "floor", { 0.2f, 0.2f, 0.2f, 1.f }, 0.7f, 2, 1 },
    };
    for (const said& expected : four) {
      SCOPED_TRACE(expected.name);
      const material_parse_result read = read_material_file(filepath{ "test-project/assets/materials" } / std::format("{}.oass", expected.name));
      ASSERT_TRUE(read.success()) << read.error;
      EXPECT_TRUE(read.warnings.empty());
      EXPECT_EQ(read.mat->name, expected.name);
      EXPECT_EQ(read.mat->params.size(), expected.params);
      EXPECT_EQ(read.mat->texture_paths.size(), expected.textures);
      ASSERT_TRUE(read.mat->params.contains(FNV("base_color")));
      EXPECT_EQ(read.mat->params.at(FNV("base_color")).data, expected.base_color);
      ASSERT_TRUE(read.mat->params.contains(FNV("roughness")));
      EXPECT_FLOAT_EQ(read.mat->params.at(FNV("roughness")).data.x, expected.roughness);

      /// and the layout takes every value it has: the bytes the shader is given are its own
      ostd::vector<uint8_t> packed(pipeline.materials->element_size);
      size_t complaints = 0;
      const auto count = [&complaints](std::string_view, std::string_view) -> void {
        ++complaints;
      };
      pipeline.materials->pack(&*read.mat, packed, count);
      EXPECT_EQ(complaints, 0);
      ASSERT_TRUE(pipeline.materials->base_color_offset.has_value());
      glm::vec4 base_color{ 0.f };
      std::memcpy(&base_color, packed.data() + *pipeline.materials->base_color_offset, sizeof(base_color));
      EXPECT_EQ(base_color, expected.base_color);
    }
  }

  TEST_F(material_declarations_tests, what_a_material_leaves_unsaid_is_not_in_it) {
    const material gold = declared("gold.oass", "material gold {\n  base_color = [1.0, 0.766, 0.336, 1.0]\n  roughness = 0.3\n  metalness = null\n}\n");
    EXPECT_EQ(gold.name, "gold");
    /// neither the one it never names nor the one it says null for: the layout decides both
    EXPECT_EQ(gold.params.size(), 2);
    EXPECT_TRUE(gold.params.contains(FNV("base_color")));
    EXPECT_TRUE(gold.params.contains(FNV("roughness")));
    EXPECT_FALSE(gold.params.contains(FNV("metalness")));
    EXPECT_FALSE(gold.params.contains(FNV("emissive_color")));
    EXPECT_TRUE(gold.texture_paths.empty());

    const material bare = declared("bare.oass", "material bare { }\n");
    EXPECT_TRUE(bare.params.empty());
  }

  TEST_F(material_declarations_tests, a_value_is_the_kind_it_is_written_as) {
    const material mat = declared("hull.oass", R"(material hull-plating {
  base_color = [0.82, 0.85, 0.9, 1]
  emissive_color = [0.1, 0.2, 0.3]
  roughness = 1
  set sector 3
  set glow true
  set offset [0.5, 0.25]
  set shine 0.4
  map base_color "../textures/hull_albedo.png"
  map normal "../textures/hull_n.png"
}
)");
    EXPECT_EQ(mat.name, "hull-plating");
    ASSERT_EQ(mat.params.size(), 7);
    EXPECT_EQ(mat.params.at(FNV("base_color")).value_kind, material_value::kind::VEC4);
    EXPECT_FLOAT_EQ(mat.params.at(FNV("base_color")).data.x, 0.82f);
    EXPECT_FLOAT_EQ(mat.params.at(FNV("base_color")).data.w, 1.f);
    EXPECT_EQ(mat.params.at(FNV("emissive_color")).value_kind, material_value::kind::VEC3);
    /// the struct says roughness is a float, so a whole number given for it is one
    EXPECT_EQ(mat.params.at(FNV("roughness")).value_kind, material_value::kind::F32);
    EXPECT_FLOAT_EQ(mat.params.at(FNV("roughness")).data.x, 1.f);
    /// a parameter the struct has no field for is as it is written
    EXPECT_EQ(mat.params.at(FNV("sector")).value_kind, material_value::kind::I32);
    EXPECT_EQ(mat.params.at(FNV("glow")).value_kind, material_value::kind::B32);
    EXPECT_EQ(mat.params.at(FNV("offset")).value_kind, material_value::kind::VEC2);
    EXPECT_EQ(mat.params.at(FNV("shine")).value_kind, material_value::kind::F32);
    EXPECT_EQ(mat.param_names.at(FNV("shine")), "shine");

    ASSERT_EQ(mat.texture_paths.size(), 2);
    EXPECT_EQ(mat.texture_paths.at(FNV("base_color")), "../textures/hull_albedo.png");
    EXPECT_EQ(mat.texture_paths.at(FNV("normal")), "../textures/hull_n.png");
    EXPECT_TRUE(mat.texture_hashes.empty());
  }

  TEST_F(material_declarations_tests, how_its_alpha_and_faces_are_taken_is_read_and_written_back) {
    const material leaf = declared("leaf.oass", "material leaf {\n  alpha_mode = cutout\n  alpha_cutoff = 0.3\n  two_sided = true\n  unlit = false\n}\n");
    ASSERT_EQ(leaf.params.size(), 4);
    /// a mode is kept as which of the words it is
    EXPECT_EQ(leaf.params.at(FNV("alpha_mode")).value_kind, material_value::kind::I32);
    EXPECT_EQ(surface_of(&leaf).alpha, alpha_mode::kCutout);
    EXPECT_TRUE(surface_of(&leaf).two_sided);
    EXPECT_EQ(leaf.params.at(FNV("alpha_cutoff")).value_kind, material_value::kind::F32);
    EXPECT_FLOAT_EQ(leaf.params.at(FNV("alpha_cutoff")).data.x, 0.3f);
    EXPECT_EQ(leaf.params.at(FNV("unlit")).value_kind, material_value::kind::B32);

    /// and each is written as a field again, the mode as its word
    const std::string written = material_declaration_text(leaf);
    EXPECT_NE(written.find("  alpha_mode = cutout\n"), std::string::npos) << written;
    EXPECT_NE(written.find("  alpha_cutoff = 0.3\n"), std::string::npos) << written;
    EXPECT_NE(written.find("  two_sided = true\n"), std::string::npos) << written;
    EXPECT_NE(written.find("  unlit = false\n"), std::string::npos) << written;
    EXPECT_EQ(written.find("set "), std::string::npos) << written;
    const material again = declared("leaf-again.oass", written);
    EXPECT_EQ(surface_of(&again).alpha, alpha_mode::kCutout);
    EXPECT_TRUE(surface_of(&again).two_sided);

    /// the default pipeline has a place for each of them
    const pipeline_definition pipeline = read_pipeline_definition_from_file("resources/editor-assets/default-pipeline.oass");
    ASSERT_TRUE(pipeline.materials.has_value());
    ostd::vector<uint8_t> packed(pipeline.materials->element_size);
    size_t complaints = 0;
    pipeline.materials->pack(&leaf, packed, [&complaints](std::string_view, std::string_view) -> void {
      ++complaints;
    });
    EXPECT_EQ(complaints, 0);
  }

  TEST_F(material_declarations_tests, its_own_shader_is_a_path_that_is_read_and_written_back) {
    const material water = declared("water.oass", "material water {\n  surface = \"shaders/water.surface\"\n  roughness = 0.1\n  set height 0.5\n  map ripples \"ripples.png\"\n}\n");
    EXPECT_EQ(water.surface_path, "shaders/water.surface");
    /// the path is no parameter: the shader's own numbers and pictures are, under their names
    EXPECT_EQ(water.params.size(), 2);
    EXPECT_FLOAT_EQ(water.params.at(FNV("height")).data.x, 0.5f);
    EXPECT_EQ(water.texture_paths.at(FNV("ripples")), "ripples.png");

    const std::string written = material_declaration_text(water);
    EXPECT_NE(written.find("  surface = \"shaders/water.surface\"\n"), std::string::npos) << written;
    const material again = declared("water-again.oass", written);
    EXPECT_EQ(again.surface_path, water.surface_path);
    EXPECT_TRUE(same_material_values(again, water));

    /// one with none writes no such line, and two that differ only in it are not the same
    material plain = water;
    plain.surface_path.clear();
    EXPECT_EQ(material_declaration_text(plain).find("surface"), std::string::npos);
    EXPECT_FALSE(same_material_values(plain, water));
  }

  TEST_F(material_declarations_tests, a_file_that_is_no_material_is_an_error_and_a_value_of_no_shape_a_warning) {
    EXPECT_FALSE(read_material_declarations(write_file("broken.oass", "material {\n")).success());
    EXPECT_FALSE(read_material_declarations("resources/editor-assets/default-pipeline.oass").success());
    EXPECT_FALSE(read_material_declarations(sandbox / "not-there.oass").success());
    /// the struct holds what it can: a colour is numbers, and a slot's texture a path in quotes
    EXPECT_FALSE(read_material_declarations(write_file("words.oass", "material m { base_color = red }\n")).success());
    EXPECT_FALSE(read_material_declarations(write_file("slot.oass", "material m { map base_color floor }\n")).success());
    EXPECT_FALSE(read_material_declarations(write_file("field.oass", "material m { shininess = 0.4 }\n")).success());

    /// what the struct cannot hold to a shape is the reader's to refuse, one parameter at a time
    const material_parse_result partial = read_material_declarations(write_file("odd.oass", "material m {\n  roughness = 0.5\n  base_color = [1.0, 0.0, 0.0, 1.0, 0.5]\n  set words \"not a value\"\n}\n"));
    ASSERT_TRUE(partial.success()) << partial.error;
    EXPECT_EQ(partial.mat->params.size(), 1);
    ASSERT_EQ(partial.warnings.size(), 2);
    EXPECT_TRUE(partial.warnings[0].contains("base_color"));
    EXPECT_TRUE(partial.warnings[1].contains("words"));
  }

  TEST_F(material_declarations_tests, the_engine_reads_a_material_from_a_file_of_declarations) {
    const filepath declaration = write_file("gold.oass", "material gold { roughness = 0.3 }\n");
    const material_parse_result from_declaration = read_material_file(declaration);
    ASSERT_TRUE(from_declaration.success()) << from_declaration.error;
    EXPECT_EQ(lines_of(*from_declaration.mat), lines_of(declared("same.oass", "material gold { roughness = 0.3 }\n")));

    /// and the asset handler is told it is a material
    EXPECT_EQ(asset::get_type_from_declaration(declaration), asset::MATERIAL);
    EXPECT_EQ(asset::get_name_from_declaration(declaration), "gold");
    EXPECT_EQ(asset::get_type_from_declaration("test-project/assets/materials/floor.oass"), asset::MATERIAL);

    set_material_declarations_reader(nullptr);
    const material_parse_result unread = read_material_file(declaration);
    EXPECT_FALSE(unread.success());
    EXPECT_FALSE(unread.error.empty());
    register_declaration_readers();
    EXPECT_TRUE(read_material_file(declaration).success());
  }

  TEST_F(material_declarations_tests, a_material_written_as_toml_is_refused_and_told_what_to_be) {
    /// what a material once was, under each of the names it had, and a declaration under one
    const std::string_view old = "asset-type = \"material\"\nname = \"gold\"\n\n[params]\nroughness = 0.3\n";
    for (const filepath& file : { write_file("gold.omat", old), write_file("gold.toml", old), write_file("declared.omat", "material gold { roughness = 0.3 }\n") }) {
      SCOPED_TRACE(file.filename().string());
      const material_parse_result refused = read_material_file(file);
      EXPECT_FALSE(refused.success());
      EXPECT_TRUE(refused.error.contains(".oass")) << refused.error;
      EXPECT_TRUE(refused.error.contains(file.filename().string())) << refused.error;
    }
    /// and neither ending is an asset's any more
    EXPECT_EQ(asset::get_type_of_file(sandbox / "gold.omat"), asset::EMPTY);
    EXPECT_EQ(asset::get_type_of_file(sandbox / "gold.toml"), asset::EMPTY);
  }

  TEST_F(material_declarations_tests, a_file_of_declarations_is_read_once_until_it_is_written_again) {
    const filepath file = write_file("gold.oass", "material gold { roughness = 0.3 }\n");
    files_described = 0;
    asset::set_declaration_describer(&counting_describer);

    for (int i = 0; i < 4; ++i) {
      EXPECT_EQ(asset::get_type_from_declaration(file), asset::MATERIAL);
      EXPECT_EQ(asset::get_name_from_declaration(file), "gold");
    }
    EXPECT_EQ(files_described, 2);  /// once for what it is, once for what it is called

    /// written again, it is read again. the time is set by hand: two writes close together
    ///  can have one time on a disk that keeps it coarsely
    write_file("gold.oass", "material silver { roughness = 0.1 }\n");
    std::filesystem::last_write_time(file, std::filesystem::last_write_time(file) + std::chrono::seconds(5));
    EXPECT_EQ(asset::get_name_from_declaration(file), "silver");
    EXPECT_EQ(asset::get_name_from_declaration(file), "silver");
    EXPECT_EQ(files_described, 3);

    /// one that cannot be read is not kept as nothing: it is asked for each time
    const filepath broken = write_file("broken.oass", "material {\n");
    files_described = 0;
    EXPECT_EQ(asset::get_type_from_declaration(broken), asset::EMPTY);
    EXPECT_EQ(asset::get_type_from_declaration(broken), asset::EMPTY);
    EXPECT_EQ(files_described, 2);

    register_declaration_readers();
  }

  TEST_F(material_declarations_tests, a_footprint_that_is_no_material_is_no_material) {
    const footprint_node pipeline = { .kind = asset_hash("pipeline"), .name = "default" };
    EXPECT_FALSE(material_from_footprint(pipeline, "p.oass").success());
    /// a material with no name is called after its file
    const footprint_node nameless = { .kind = asset_hash("material") };
    const material_parse_result named = material_from_footprint(nameless, "assets/chalk.oass");
    ASSERT_TRUE(named.success());
    EXPECT_EQ(named.mat->name, "chalk");
    /// a field the engine has no name for is passed over, and said
    footprint_node odd = { .kind = asset_hash("material"), .name = "odd" };
    odd.fields.push_back({ .name = asset_hash("shininess"), .value = { .kind = ASSET_VALUE_DECIMAL, .decimal = 0.4 } });
    const material_parse_result passed_over = material_from_footprint(odd, "odd.oass");
    ASSERT_TRUE(passed_over.success());
    EXPECT_TRUE(passed_over.mat->params.empty());
    EXPECT_EQ(passed_over.warnings.size(), 1);
  }

}  // namespace other
