/**
 * \file tests/renderer/shader_source_tests.cpp
 *
 * contract: a shader's text is its file with the files it includes in their places, each
 *  marked so that a driver's line number is a file's own, and the list of those files is
 *  kept: what a driver says is said again by file and line. building is the renderer's
 **/
#include <filesystem>
#include <fstream>

#include <gtest/gtest.h>

#include "gpu_resource/shader_source.hpp"
#include "gpu_resource/surface_shader.hpp"

#include "other_test.hpp"

namespace other {

  class shader_source_tests : public other_test {
   protected:
    void SetUp() override {
      other_test::SetUp();
      folder = std::filesystem::temp_directory_path() / "other-shader-source-tests";
      std::filesystem::remove_all(folder);
      std::filesystem::create_directories(folder / "mods");
    }

    void TearDown() override {
      std::filesystem::remove_all(folder);
      other_test::TearDown();
    }

    void write(const std::string_view name, const std::string_view text) const {
      std::ofstream file(folder / name, std::ios::binary);
      file << text;
    }

    static opt<std::string> named(uint32_t number) {
      switch (number) {
        case 0: return std::string{ "a.vert" };
        case 1: return std::string{ "mods/b.glsl" };
        case 99: return std::string{ "water.surface" };
        default: return std::nullopt;
      }
    }

    filepath folder;
  };

  TEST_F(shader_source_tests, an_included_file_is_in_its_lines_place_and_every_line_is_numbered_as_its_file_has_it) {
    write("a.vert", "in vec3 p;\n#include \"mods/b.glsl\"\nvoid main() {}\n");
    write("mods/b.glsl", "float b();\n  #  include \"mods/c.glsl\"\nfloat after_c;\n");
    /// no line end after its last line, and it is found from the shader's folder
    write("mods/c.glsl", "float c;");

    ostd::vector<filepath> files;
    const shader_text made = expand_shader_file(folder / "a.vert", "#version 460 core\n#define MAX_LIGHTS 8\n", files);
    ASSERT_TRUE(made.success()) << made.error;
    EXPECT_EQ(made.text,
              "#version 460 core\n#define MAX_LIGHTS 8\n"
              "#line 1 0\nin vec3 p;\n"
              "#line 1 1\nfloat b();\n"
              "#line 1 2\nfloat c;\n"
              "#line 3 1\nfloat after_c;\n"
              "#line 3 0\nvoid main() {}\n");
    ASSERT_EQ(files.size(), 3);
    EXPECT_EQ(files[0].filename(), "a.vert");
    EXPECT_EQ(files[1].filename(), "b.glsl");
    EXPECT_EQ(files[2].filename(), "c.glsl");
    EXPECT_TRUE(files[2].is_absolute());
  }

  TEST_F(shader_source_tests, the_stages_of_a_shader_have_one_list_and_a_file_in_two_of_them_has_one_number) {
    write("a.vert", "#include \"mods/b.glsl\"\nvoid main() {}\n");
    write("a.frag", "out vec4 c;\n#include \"mods/b.glsl\"\n");
    write("mods/b.glsl", "float b;\n");

    ostd::vector<filepath> files;
    ASSERT_TRUE(expand_shader_file(folder / "a.vert", "", files).success());
    const shader_text pixels = expand_shader_file(folder / "a.frag", "", files);
    ASSERT_TRUE(pixels.success()) << pixels.error;
    ASSERT_EQ(files.size(), 3);
    EXPECT_EQ(files[2].filename(), "a.frag");
    EXPECT_EQ(pixels.text, "#line 1 2\nout vec4 c;\n#line 1 1\nfloat b;\n#line 3 2\n");
  }

  TEST_F(shader_source_tests, a_line_that_does_not_begin_with_the_include_is_left_as_it_is) {
    write("a.vert", "// #include \"mods/none.glsl\"\n * #include \"SMAA.h\"\n#included \"x\"\nvoid main() {}\n");
    ostd::vector<filepath> files;
    const shader_text made = expand_shader_file(folder / "a.vert", "", files);
    ASSERT_TRUE(made.success()) << made.error;
    EXPECT_EQ(files.size(), 1);
    EXPECT_NE(made.text.find(" * #include \"SMAA.h\"\n#included \"x\"\n"), std::string::npos) << made.text;
  }

  TEST_F(shader_source_tests, a_file_that_is_not_there_is_an_error_that_says_where_it_is_named) {
    ostd::vector<filepath> files;
    const shader_text none = expand_shader_file(folder / "none.vert", "", files);
    EXPECT_FALSE(none.success());
    EXPECT_TRUE(none.text.empty());
    EXPECT_NE(none.error.find("none.vert"), std::string::npos) << none.error;

    write("a.vert", "in vec3 p;\n#include \"mods/b.glsl\"\n");
    write("mods/b.glsl", "float b;\n\n#include \"mods/gone.glsl\"\n");
    const shader_text made = expand_shader_file(folder / "a.vert", "", files);
    EXPECT_FALSE(made.success());
    EXPECT_TRUE(made.text.empty());
    EXPECT_NE(made.error.find("b.glsl(3)"), std::string::npos) << made.error;
    EXPECT_NE(made.error.find("mods/gone.glsl"), std::string::npos) << made.error;
  }

  TEST_F(shader_source_tests, a_file_that_includes_itself_is_an_error_and_not_a_hang) {
    write("a.vert", "#include \"mods/b.glsl\"\n");
    write("mods/b.glsl", "float b;\n#include \"mods/b.glsl\"\n");
    ostd::vector<filepath> files;
    const shader_text made = expand_shader_file(folder / "a.vert", "", files);
    EXPECT_FALSE(made.success());
    EXPECT_NE(made.error.find("included from itself"), std::string::npos) << made.error;
    EXPECT_NE(made.error.find("b.glsl(2)"), std::string::npos) << made.error;
  }

  TEST_F(shader_source_tests, what_a_driver_says_is_said_by_file_and_line_in_each_of_the_drivers_ways) {
    const std::string_view said =
      "0(41) : error C1008: undefined variable \"shine\"\n"
      "1(7) : warning C7050: \"b\" might be used before being initialized\n"
      "ERROR: 1:12: 'y' : undeclared identifier\n"
      "0:3(4): error: syntax error\n"
      "99(5) : error C0000: syntax error\n"
      "Fragment info\n"
      "-------------\n"
      "7(1) : error C5145: must write to gl_Position\n"
      "2 errors";
    EXPECT_EQ(name_shader_log(said, named),
              "a.vert(41) : error C1008: undefined variable \"shine\"\n"
              "mods/b.glsl(7) : warning C7050: \"b\" might be used before being initialized\n"
              "ERROR: mods/b.glsl(12): 'y' : undeclared identifier\n"
              "a.vert(3)(4): error: syntax error\n"
              "water.surface(5) : error C0000: syntax error\n"
              "Fragment info\n"
              "-------------\n"
              /// a number no file has is left to be read as it is
              "7(1) : error C5145: must write to gl_Position\n"
              "2 errors");
    EXPECT_EQ(name_shader_log("", named), "");
  }

  TEST_F(shader_source_tests, a_surface_put_into_an_included_file_gives_the_lines_after_it_back_to_that_file) {
    const surface_parse_result water = read_surface_text("void vertex(inout oe_vertex v) {\n  v.position.y += 1.0;\n}\n", "water.surface");
    ASSERT_TRUE(water.success()) << water.error;
    write("a.vert", "in vec3 p;\n#include \"mods/b.glsl\"\nvoid main() {}\n");
    write("mods/b.glsl", "struct oe_vertex { vec3 position; };\n#pragma oe_surface_text\nfloat after;\n");
    ostd::vector<filepath> files;
    const shader_text made = expand_shader_file(folder / "a.vert", "#version 460 core\n", files);
    ASSERT_TRUE(made.success()) << made.error;

    const opt<std::string> placed = with_surface_text(made.text, *water.made, true, false);
    ASSERT_TRUE(placed.has_value());
    EXPECT_NE(placed->find("#line 1 99\nvoid vertex"), std::string::npos) << *placed;
    /// the pragma was line 2 of the file numbered 1
    EXPECT_NE(placed->find("\n#line 3 1\nfloat after;\n#line 3 0\nvoid main() {}\n"), std::string::npos) << *placed;
  }

}  // namespace other
