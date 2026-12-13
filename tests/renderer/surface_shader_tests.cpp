/**
 * \file tests/renderer/surface_shader_tests.cpp
 *
 * contract: a material's own shader is read from its file as text: its two functions are
 *  found, its uniform lines are what a material gives, and it is put into a pass shader's
 *  source in the place of one line. building it is the renderer's, and is seen in a picture
 **/
#include <filesystem>
#include <fstream>

#include <gtest/gtest.h>

#include "core/fnv.hpp"

#include "gpu_resource/material.hpp"
#include "gpu_resource/surface_shader.hpp"

#include "other_test.hpp"

namespace other {
  namespace {

    constexpr std::string_view kWater = R"(// water: waves and a scrolling picture
uniform float height = 0.25;
uniform vec3 deep = vec3(0.0, 0.1, 0.3);
uniform int rings = 3;
uniform bool foam = true;
uniform sampler2D ripples;
uniform sampler2D flow_data;

void vertex(inout oe_vertex v) {
  v.position.y += sin(v.position.x + OE_time) * height;
}

/* void surface(in nothing) { } */
void surface(in oe_point at, inout oe_surface s) {
  if (foam) { s.color = mix(deep, texture(ripples, at.uv).rgb, 0.5); }
}
)";

    size_t lines_of(const std::string_view text) {
      return static_cast<size_t>(std::ranges::count(text, '\n'));
    }

  }  // namespace

  class surface_shader_tests : public other_test {
   protected:
    static surface_shader read(const std::string_view text) {
      const surface_parse_result result = read_surface_text(text, "test.surface");
      EXPECT_TRUE(result.success()) << result.error;
      EXPECT_TRUE(result.warnings.empty()) << (result.warnings.empty() ? "" : result.warnings.front());
      return result.success() ? *result.made : surface_shader{};
    }
  };

  TEST_F(surface_shader_tests, both_functions_are_found_and_its_uniform_lines_are_what_a_material_gives) {
    const surface_shader water = read(kWater);
    EXPECT_TRUE(water.moves_vertices());
    EXPECT_TRUE(water.fills_surface());
    EXPECT_EQ(water.text, kWater);

    /// its numbers in the file's order, and then its pictures
    ASSERT_EQ(water.params.size(), 6);
    EXPECT_EQ(water.params[0].name, "height");
    EXPECT_EQ(water.params[0].starting.value_kind, material_value::kind::F32);
    EXPECT_FLOAT_EQ(water.params[0].starting.data.x, 0.25f);
    EXPECT_EQ(water.params[1].name, "deep");
    EXPECT_EQ(water.params[1].starting.value_kind, material_value::kind::VEC3);
    EXPECT_FLOAT_EQ(water.params[1].starting.data.z, 0.3f);
    EXPECT_EQ(water.params[2].starting.value_kind, material_value::kind::I32);
    EXPECT_EQ(water.params[3].starting.value_kind, material_value::kind::B32);
    EXPECT_TRUE(water.params[4].picture);
    EXPECT_EQ(water.params[4].name, "ripples");
    EXPECT_TRUE(water.params[4].color);
    /// a picture whose name ends in _data is numbers, not a colour
    EXPECT_TRUE(water.params[5].picture);
    EXPECT_FALSE(water.params[5].color);

    ASSERT_NE(water.find(FNV("deep")), nullptr);
    EXPECT_EQ(water.find(FNV("deep"))->name, "deep");
    EXPECT_EQ(water.find(FNV("shallow")), nullptr);
  }

  TEST_F(surface_shader_tests, a_stage_is_given_the_file_without_the_other_stages_function_on_the_same_lines) {
    const surface_shader water = read(kWater);
    const std::string for_vertices = water.stage_text(true, false);
    const std::string for_pixels = water.stage_text(false, false);

    EXPECT_NE(for_vertices.find("void vertex(inout oe_vertex v)"), std::string::npos);
    EXPECT_EQ(for_vertices.find("s.color"), std::string::npos);
    EXPECT_NE(for_pixels.find("s.color = mix"), std::string::npos);
    EXPECT_EQ(for_pixels.find("v.position.y"), std::string::npos);
    /// both keep the uniform lines, and every line is where the file has it
    EXPECT_NE(for_vertices.find("uniform float height"), std::string::npos);
    EXPECT_NE(for_pixels.find("uniform float height"), std::string::npos);
    EXPECT_EQ(lines_of(for_vertices), lines_of(kWater));
    EXPECT_EQ(lines_of(for_pixels), lines_of(kWater));
    EXPECT_EQ(for_pixels.find("void surface(in oe_point"), kWater.find("void surface(in oe_point"));
  }

  TEST_F(surface_shader_tests, a_file_with_one_function_has_only_that_one) {
    const surface_shader glow = read("void surface(in oe_point at, inout oe_surface s) {\n  s.lit = false;\n}\n");
    EXPECT_FALSE(glow.moves_vertices());
    EXPECT_TRUE(glow.fills_surface());
    EXPECT_TRUE(glow.params.empty());

    const surface_shader sway = read("void vertex(inout oe_vertex v)\n{\n  v.position.x += 1.0;\n}\n");
    EXPECT_TRUE(sway.moves_vertices());
    EXPECT_FALSE(sway.fills_surface());
  }

  TEST_F(surface_shader_tests, a_file_that_is_no_surface_shader_is_an_error_that_names_it) {
    const auto error_of = [](const std::string_view text) -> std::string {
      const surface_parse_result result = read_surface_text(text, "bad.surface");
      EXPECT_FALSE(result.success());
      return result.error;
    };
    EXPECT_NE(error_of("uniform float only = 1.0;\n").find("none of"), std::string::npos);
    EXPECT_NE(error_of("vec3 light(in oe_point at, in oe_surface s, in oe_light l) { return l.color; }\nvec3 light(in oe_point at, in oe_surface s, in oe_light l) { return l.color; }\n").find("twice"),
              std::string::npos);
    EXPECT_NE(error_of("void surface(in oe_point at, inout oe_surface s) {\n  if (true) {\n}\n").find("bad.surface"), std::string::npos);
    EXPECT_NE(error_of("void surface(in oe_point at, inout oe_surface s) {}\nvoid surface(in oe_point at, inout oe_surface s) {}\n").find("twice"), std::string::npos);
    EXPECT_NE(error_of("uniform float a;\nuniform vec2 a;\nvoid surface(in oe_point at, inout oe_surface s) {}\n").find("declared twice"), std::string::npos);
    EXPECT_NE(error_of("}\nvoid surface(in oe_point at, inout oe_surface s) {}\n").find("closes nothing"), std::string::npos);
    /// a function in a comment is no function
    EXPECT_NE(error_of("// void surface(in oe_point at, inout oe_surface s) {}\n").find("none of"), std::string::npos);
  }

  TEST_F(surface_shader_tests, a_line_a_material_cannot_give_is_a_warning_and_the_shader_is_still_read) {
    const surface_parse_result result = read_surface_text(
      "uniform float many[4];\n"
      "uniform float OE_mine;\n"
      "uniform mat4 turn;\n"
      "uniform sampler2D a;\nuniform sampler2D b;\nuniform sampler2D c;\nuniform sampler2D d;\nuniform sampler2D e;\n"
      "uniform float fine = 2.0;\n"
      "void surface(in oe_point at, inout oe_surface s) {}\n",
      "odd.surface");
    ASSERT_TRUE(result.success()) << result.error;
    EXPECT_EQ(result.warnings.size(), 4);
    /// what is left is what a material gives: the one number and the first four pictures
    ASSERT_EQ(result.made->params.size(), 1 + kMostSurfacePictures);
    EXPECT_EQ(result.made->params[0].name, "fine");
    EXPECT_EQ(result.made->params[4].name, "d");
  }

  TEST_F(surface_shader_tests, a_number_is_the_materials_where_it_gives_one_that_fits_and_else_the_lines_own) {
    const surface_shader water = read(kWater);
    const surface_param& height = *water.find(FNV("height"));
    const surface_param& deep = *water.find(FNV("deep"));
    EXPECT_FLOAT_EQ(surface_value_of(height, nullptr).data.x, 0.25f);

    material mat;
    EXPECT_FLOAT_EQ(surface_value_of(height, &mat).data.x, 0.25f);
    mat.params[FNV("height")] = material_value::from(2.f);
    EXPECT_FLOAT_EQ(surface_value_of(height, &mat).data.x, 2.f);
    /// a file's 3 is a whole number, and is the number all the same
    mat.params[FNV("height")] = material_value::from(int32_t{ 3 });
    EXPECT_EQ(surface_value_of(height, &mat).value_kind, material_value::kind::F32);
    EXPECT_FLOAT_EQ(surface_value_of(height, &mat).data.x, 3.f);
    /// one number is not three
    mat.params[FNV("deep")] = material_value::from(1.f);
    EXPECT_EQ(surface_value_of(deep, &mat).value_kind, material_value::kind::VEC3);
    EXPECT_FLOAT_EQ(surface_value_of(deep, &mat).data.z, 0.3f);
  }

  TEST_F(surface_shader_tests, it_is_put_in_the_place_of_one_line_and_its_lines_are_numbered_as_its_file_has_them) {
    const surface_shader water = read(kWater);
    const std::string_view module = "#version 460 core\nstruct oe_vertex { vec3 position; };\n#pragma oe_surface_text\nvoid main() {}\n";

    const opt<std::string> vertex = with_surface_text(module, water, true, false);
    ASSERT_TRUE(vertex.has_value());
    EXPECT_EQ(vertex->find(kSurfaceTextLine), std::string::npos);
    EXPECT_NE(vertex->find("#define OE_IN_VERTEX 1\n#line 1 99\n// water"), std::string::npos) << *vertex;
    EXPECT_EQ(vertex->find("s.color"), std::string::npos);
    /// the module's own lines go on from where they were
    EXPECT_NE(vertex->find("\n#line 4 0\nvoid main() {}\n"), std::string::npos) << *vertex;
    EXPECT_TRUE(vertex->starts_with("#version 460 core\nstruct oe_vertex"));

    const opt<std::string> pixels = with_surface_text(module, water, false, false);
    ASSERT_TRUE(pixels.has_value());
    EXPECT_NE(pixels->find("#define OE_IN_SURFACE 1"), std::string::npos);
    EXPECT_NE(pixels->find("s.color = mix"), std::string::npos);

    /// a source with no such line is not one a surface goes into
    EXPECT_FALSE(with_surface_text("#version 460 core\nvoid main() {}\n", water, true, false).has_value());
  }

  TEST_F(surface_shader_tests, a_light_function_is_found_and_is_kept_only_in_a_stage_that_lights) {
    constexpr std::string_view kBands =
      "uniform float bands = 3.0;\nvoid surface(in oe_point at, inout oe_surface s) {\n  s.mirror = 0.0;\n}\nvec3 light(in oe_point at, in oe_surface s, in oe_light l) {\n  return "
      "oe_light_default(s, l) * bands;\n}\n";
    const surface_shader banded = read(kBands);
    EXPECT_TRUE(banded.lights());
    EXPECT_TRUE(banded.fills_surface());
    EXPECT_FALSE(banded.moves_vertices());
    EXPECT_TRUE(banded.sets_mirror);
    EXPECT_FALSE(banded.reads_behind);

    /// the vertex stage, and a fragment stage that does not light, have its lines empty
    EXPECT_EQ(banded.stage_text(true, true).find("oe_light_default"), std::string::npos);
    EXPECT_EQ(banded.stage_text(false, false).find("oe_light_default"), std::string::npos);
    EXPECT_NE(banded.stage_text(false, false).find("s.mirror"), std::string::npos);
    EXPECT_NE(banded.stage_text(false, true).find("oe_light_default"), std::string::npos);
    EXPECT_EQ(lines_of(banded.stage_text(false, false)), lines_of(kBands));
    EXPECT_EQ(banded.stage_text(false, true), kBands);

    const std::string module = "#version 460 core\n#pragma oe_surface_text\nvoid main() {}\n";
    const opt<std::string> lit = with_surface_text(module, banded, false, true);
    const opt<std::string> unlit = with_surface_text(module, banded, false, false);
    ASSERT_TRUE(lit.has_value());
    ASSERT_TRUE(unlit.has_value());
    EXPECT_NE(lit->find("vec3 light("), std::string::npos);
    EXPECT_EQ(unlit->find("vec3 light("), std::string::npos);

    /// a light function alone is a surface shader
    const surface_shader only = read("vec3 light(in oe_point at, in oe_surface s, in oe_light l) {\n  return l.color * l.reach;\n}\n");
    EXPECT_TRUE(only.lights());
    EXPECT_FALSE(only.fills_surface());
    EXPECT_FALSE(only.sets_mirror);
    /// one of another name is not it, nor is one of its name that gives nothing back
    const surface_shader helped = read("vec3 lightly(vec3 c) {\n  return c;\n}\nvoid light(float x) {\n}\nvoid surface(in oe_point at, inout oe_surface s) {\n  s.through = lightly(s.color);\n}\n");
    EXPECT_FALSE(helped.lights());
    EXPECT_TRUE(helped.reads_behind);
    EXPECT_TRUE(read("void surface(in oe_point at, inout oe_surface s) {\n  s.alpha = clamp(at.depth_behind, 0.0, 1.0);\n}\n").reads_behind);
  }

  TEST_F(surface_shader_tests, a_file_is_read_from_disk_and_one_that_is_not_there_is_an_error) {
    const filepath folder = std::filesystem::temp_directory_path() / "other-surface-shader-tests";
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder);
    {
      std::ofstream file(folder / "water.surface", std::ios::binary | std::ios::trunc);
      file << kWater;
    }
    const surface_parse_result read_back = read_surface_file(folder / "water.surface");
    ASSERT_TRUE(read_back.success()) << read_back.error;
    EXPECT_EQ(read_back.made->params.size(), 6);
    EXPECT_NE(read_back.made->name.find("water.surface"), std::string::npos);

    const surface_parse_result none = read_surface_file(folder / "nothing.surface");
    EXPECT_FALSE(none.success());
    EXPECT_FALSE(none.error.empty());
    std::error_code ec;
    std::filesystem::remove_all(folder, ec);
  }

}  // namespace other
