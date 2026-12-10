/**
 * \file tests/editor/material_editor_service_tests.cpp
 *
 * a material as the editor changes it: a copy of what its file holds that is the editor's
 * own until it is saved, with an undo of its own; and a material written back as text in
 * either of the forms a file has, read by the engine's own readers as what was written
 **/
#include <filesystem>
#include <fstream>

#include "core/fnv.hpp"

#include "render/material_declarations.hpp"
#include "render/pipeline_declarations.hpp"

#include "other_test.hpp"
#include "services/material_editor_service.hpp"

namespace other {
  namespace {

    constexpr std::string_view kGoldDeclared = R"(# a comment, which a file written by the editor does not keep
material gold {
  base_color = [1.0, 0.766, 0.336, 1.0]
  roughness = 0.3
  metalness = 1.0
  set sheen 0.25
  map base_color "../textures/wall.png"
}
)";

    material_layout standard_layout() {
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
      for (material_layout::param& param : layout.params) {
        param.name_hash = FNV(param.name);
      }
      for (material_layout::texture_slot& slot : layout.texture_slots) {
        slot.name_hash = FNV(slot.name);
      }
      layout.finalize();
      return layout;
    }

    float number_of(const material& mat, const std::string_view name) {
      const auto found = mat.params.find(FNV(name));
      return found != mat.params.end() ? found->second.data.x : -1.f;
    }

  }  // namespace

  class material_editor_service_tests : public other_test {
   protected:
    void SetUp() override {
      other_test::SetUp();
      register_declaration_readers();
      const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
      sandbox = std::filesystem::temp_directory_path() / "other-material-editor-tests" / info->name();
      std::filesystem::remove_all(sandbox);
      std::filesystem::create_directories(sandbox);

      layout = standard_layout();
      service.layout = [this]() -> const material_layout* {
        return &layout;
      };
      service.show = [this](const material& mat) {
        ++shown;
        last_shown = mat;
      };
      service.apply = [this](const filepath& file, const material& mat) {
        ++applied;
        last_applied = mat;
        applied_to = file;
      };
      /// a file's time is what the test says it is: two writes in one moment are two times
      service.written_at = [this](const filepath&) -> int64_t {
        return clock;
      };
    }

    void TearDown() override {
      std::error_code ec;
      std::filesystem::remove_all(sandbox, ec);
      other_test::TearDown();
    }

    filepath write_file(const std::string_view name, const std::string_view text) {
      const filepath path = sandbox / name;
      std::ofstream file(path, std::ios::binary | std::ios::trunc);
      file << text;
      ++clock;
      return path;
    }

    static std::string text_of(const filepath& path) {
      std::ifstream file(path, std::ios::binary);
      return std::string{ std::istreambuf_iterator<char>{ file }, std::istreambuf_iterator<char>{} };
    }

    filepath sandbox;
    material_layout layout;
    material_editor_service service;
    int32_t shown = 0;
    int32_t applied = 0;
    material last_shown;
    material last_applied;
    filepath applied_to;
    int64_t clock = 1;
  };

  TEST_F(material_editor_service_tests, a_material_is_written_back_and_read_as_what_was_written) {
    const filepath source = write_file("gold.oass", kGoldDeclared);
    const material_parse_result read = read_material_file(source);
    ASSERT_TRUE(read.success()) << read.error;

    /// a whole number, a truth and a pair, which the file above has none of
    material mat = *read.mat;
    mat.params[FNV("layers")] = material_value::from(int32_t{ 3 });
    mat.param_names[FNV("layers")] = "layers";
    mat.params[FNV("two_sided")] = material_value::from(true);
    mat.param_names[FNV("two_sided")] = "two_sided";
    mat.params[FNV("tiling")] = material_value::from(glm::vec2{ 2.f, 4.f });
    mat.param_names[FNV("tiling")] = "tiling";
    /// a float that happens to be whole stays a float: written without a point it
    ///  would come back a whole number, which is another kind and is not drawn
    mat.params[FNV("metalness")] = material_value::from(1.f);

    const filepath written = sandbox / "written-gold.oass";
    const std::vector<std::string> order = { "base_color", "emissive_color", "roughness", "metalness" };
    ASSERT_EQ(write_material_file(written, mat, order), "");
    const material_parse_result again = read_material_file(written);
    ASSERT_TRUE(again.success()) << again.error << "\n"
                                 << text_of(written);
    EXPECT_TRUE(again.warnings.empty()) << (again.warnings.empty() ? "" : again.warnings.front()) << "\n"
                                        << text_of(written);
    EXPECT_TRUE(same_material_values(mat, *again.mat)) << text_of(written);
    EXPECT_EQ(again.mat->name, "gold");
    EXPECT_EQ(again.mat->params.at(FNV("metalness")).value_kind, material_value::kind::F32);
    EXPECT_EQ(again.mat->params.at(FNV("layers")).value_kind, material_value::kind::I32);
    EXPECT_EQ(again.mat->params.at(FNV("two_sided")).value_kind, material_value::kind::B32);
    EXPECT_EQ(again.mat->texture_paths.at(FNV("base_color")), "../textures/wall.png");

    /// the layout's parameters come first, in its order, in what is written
    const std::string text = text_of(written);
    EXPECT_LT(text.find("base_color"), text.find("roughness"));
    EXPECT_LT(text.find("roughness"), text.find("metalness"));
    EXPECT_LT(text.find("metalness"), text.find("layers"));

    /// a material is written as a declaration whatever its file is called, and a file
    ///  with the ending a TOML material had is not read back
    const filepath old_name = sandbox / "written-gold.omat";
    ASSERT_EQ(write_material_file(old_name, mat, order), "");
    EXPECT_EQ(text_of(old_name), text);
    EXPECT_FALSE(read_material_file(old_name).success());
  }

  TEST_F(material_editor_service_tests, materials_are_the_same_by_their_values_and_textures_alone) {
    material one;
    one.params[FNV("roughness")] = material_value::from(0.5f);
    material other_one = one;
    other_one.name = "another name";
    other_one.key = 7;
    other_one.revision = 9;
    EXPECT_TRUE(same_material_values(one, other_one));

    other_one.params[FNV("roughness")] = material_value::from(0.6f);
    EXPECT_FALSE(same_material_values(one, other_one));
    other_one = one;
    other_one.params[FNV("roughness")] = material_value::from(int32_t{ 0 });
    EXPECT_FALSE(same_material_values(one, other_one));
    other_one = one;
    other_one.texture_paths[FNV("normal")] = "n.png";
    EXPECT_FALSE(same_material_values(one, other_one));
    /// a slot with no path is a slot the material does not have
    other_one.texture_paths[FNV("normal")] = "";
    EXPECT_TRUE(same_material_values(one, other_one));
  }

  TEST_F(material_editor_service_tests, opening_takes_a_copy_and_lists_the_layouts_parameters_first) {
    const filepath file = write_file("gold.oass", kGoldDeclared);
    ASSERT_EQ(service.open(file), "");
    EXPECT_TRUE(service.is_open());
    EXPECT_FALSE(service.dirty());
    EXPECT_EQ(shown, 1);

    const ostd::vector<material_editor_service::row> rows = service.rows();
    ASSERT_EQ(rows.size(), 5u);
    EXPECT_EQ(rows[0].name, "base_color");
    EXPECT_TRUE(rows[0].set);
    EXPECT_TRUE(rows[0].in_layout);
    EXPECT_FLOAT_EQ(rows[0].value.data.y, 0.766f);
    /// what the material leaves unsaid is the layout's
    EXPECT_EQ(rows[1].name, "emissive_color");
    EXPECT_FALSE(rows[1].set);
    EXPECT_EQ(rows[1].kind, material_value::kind::VEC3);
    EXPECT_EQ(rows[2].name, "roughness");
    EXPECT_FLOAT_EQ(rows[2].value.data.x, 0.3f);
    EXPECT_FLOAT_EQ(rows[2].otherwise.data.x, 1.f);
    /// and what it has that the layout does not is there, last
    EXPECT_EQ(rows[4].name, "sheen");
    EXPECT_FALSE(rows[4].in_layout);
    EXPECT_TRUE(rows[4].set);

    const ostd::vector<material_editor_service::slot> slots = service.slots();
    ASSERT_EQ(slots.size(), 2u);
    EXPECT_EQ(slots[0].name, "base_color");
    EXPECT_EQ(slots[0].path, "../textures/wall.png");
    EXPECT_EQ(slots[1].name, "normal");
    EXPECT_EQ(slots[1].path, "");

    EXPECT_NE(service.open(sandbox / "not-there.oass"), "");
    EXPECT_EQ(service.file(), file);
    /// a material written as TOML is not opened, and what it should be is said
    const std::string refused = service.open(write_file("old.omat", "asset-type = \"material\"\nname = \"old\"\n\n[params]\nroughness = 0.3\n"));
    EXPECT_TRUE(refused.contains("write it as a file of declarations (.oass)")) << refused;
    EXPECT_EQ(service.file(), file);
  }

  TEST_F(material_editor_service_tests, a_change_is_the_copys_alone_until_it_is_saved) {
    const filepath file = write_file("gold.oass", kGoldDeclared);
    ASSERT_EQ(service.open(file), "");
    const std::string before = text_of(file);

    ASSERT_EQ(service.set_value("roughness", material_value::from(0.8f)), "");
    EXPECT_TRUE(service.dirty());
    EXPECT_EQ(shown, 2);
    EXPECT_FLOAT_EQ(number_of(last_shown, "roughness"), 0.8f);
    /// the file is as it was, and nothing was handed to what holds the loaded material
    EXPECT_EQ(text_of(file), before);
    EXPECT_EQ(applied, 0);

    /// a value of another kind than the layout's is refused, and one that is the same
    ///  as what is there is no change
    EXPECT_NE(service.set_value("roughness", material_value::from(int32_t{ 1 })), "");
    const uint64_t revision = service.revision();
    EXPECT_EQ(service.set_value("roughness", material_value::from(0.8f)), "");
    EXPECT_EQ(service.revision(), revision);

    ASSERT_EQ(service.save(), "");
    EXPECT_FALSE(service.dirty());
    EXPECT_EQ(applied, 1);
    EXPECT_EQ(applied_to, file);
    EXPECT_FLOAT_EQ(number_of(last_applied, "roughness"), 0.8f);
    const material_parse_result saved = read_material_file(file);
    ASSERT_TRUE(saved.success()) << saved.error;
    EXPECT_FLOAT_EQ(number_of(*saved.mat, "roughness"), 0.8f);
    /// what the layout does not have was kept, and what the material did not say is
    ///  still unsaid
    EXPECT_FLOAT_EQ(number_of(*saved.mat, "sheen"), 0.25f);
    EXPECT_FALSE(saved.mat->params.contains(FNV("emissive_color")));
    EXPECT_EQ(saved.mat->texture_paths.at(FNV("base_color")), "../textures/wall.png");
    /// written as a declaration, without the comment it had
    EXPECT_NE(text_of(file).find("material gold {"), std::string::npos);
    EXPECT_EQ(text_of(file).find("# a comment"), std::string::npos);
  }

  TEST_F(material_editor_service_tests, a_declared_material_is_saved_as_a_declaration) {
    const filepath file = write_file("gold.oass", kGoldDeclared);
    ASSERT_EQ(service.open(file), "");
    ASSERT_EQ(service.set_value("base_color", material_value::from(glm::vec4{ 0.1f, 0.2f, 0.3f, 1.f })), "");
    ASSERT_EQ(service.save(), "");

    const std::string text = text_of(file);
    EXPECT_NE(text.find("material gold {"), std::string::npos) << text;
    EXPECT_NE(text.find("set sheen 0.25"), std::string::npos) << text;
    const material_parse_result saved = read_material_file(file);
    ASSERT_TRUE(saved.success()) << saved.error;
    EXPECT_FLOAT_EQ(saved.mat->params.at(FNV("base_color")).data.z, 0.3f);
    EXPECT_FLOAT_EQ(number_of(*saved.mat, "sheen"), 0.25f);
  }

  TEST_F(material_editor_service_tests, the_copy_has_an_undo_of_its_own_and_a_drag_is_one_step) {
    ASSERT_EQ(service.open(write_file("gold.oass", kGoldDeclared)), "");
    EXPECT_FALSE(service.can_undo());

    ASSERT_EQ(service.set_value("roughness", material_value::from(0.5f)), "");
    EXPECT_TRUE(service.can_undo());
    EXPECT_EQ(service.undo_name(), "Change roughness");

    /// a slider dragged: many values, one step
    service.begin_step("Change metalness");
    for (const float value : { 0.9f, 0.7f, 0.5f, 0.2f }) {
      ASSERT_EQ(service.set_value("metalness", material_value::from(value)), "");
    }
    service.end_step();
    EXPECT_EQ(service.undo_name(), "Change metalness");
    /// a step in which nothing changed is no step
    service.begin_step("Nothing");
    service.end_step();
    EXPECT_EQ(service.undo_name(), "Change metalness");

    service.undo();
    EXPECT_FLOAT_EQ(number_of(service.copy(), "metalness"), 1.f);
    EXPECT_FLOAT_EQ(number_of(service.copy(), "roughness"), 0.5f);
    EXPECT_FLOAT_EQ(number_of(last_shown, "metalness"), 1.f);
    service.undo();
    EXPECT_FLOAT_EQ(number_of(service.copy(), "roughness"), 0.3f);
    EXPECT_FALSE(service.can_undo());
    EXPECT_FALSE(service.dirty());

    service.redo();
    service.redo();
    EXPECT_FLOAT_EQ(number_of(service.copy(), "metalness"), 0.2f);
    EXPECT_FALSE(service.can_redo());
    /// a change made after steps were undone lets go of what was undone
    service.undo();
    ASSERT_EQ(service.set_value("roughness", material_value::from(0.1f)), "");
    EXPECT_FALSE(service.can_redo());
  }

  TEST_F(material_editor_service_tests, a_value_is_unsaid_and_a_texture_given_and_taken_away) {
    const filepath file = write_file("gold.oass", kGoldDeclared);
    ASSERT_EQ(service.open(file), "");

    ASSERT_EQ(service.unset_value("roughness"), "");
    ostd::vector<material_editor_service::row> rows = service.rows();
    EXPECT_FALSE(rows[2].set);
    EXPECT_FLOAT_EQ(rows[2].value.data.x, 1.f);

    ASSERT_EQ(service.set_texture("normal", "../textures/bumps.png"), "");
    ASSERT_EQ(service.set_texture("base_color", ""), "");
    const ostd::vector<material_editor_service::slot> slots = service.slots();
    EXPECT_EQ(slots[0].path, "");
    EXPECT_EQ(slots[1].path, "../textures/bumps.png");

    ASSERT_EQ(service.save(), "");
    const material_parse_result saved = read_material_file(file);
    ASSERT_TRUE(saved.success()) << saved.error;
    EXPECT_FALSE(saved.mat->params.contains(FNV("roughness")));
    EXPECT_FALSE(saved.mat->texture_paths.contains(FNV("base_color")));
    EXPECT_EQ(saved.mat->texture_paths.at(FNV("normal")), "../textures/bumps.png");

    /// each was one step
    service.undo();
    service.undo();
    service.undo();
    EXPECT_FLOAT_EQ(number_of(service.copy(), "roughness"), 0.3f);
    EXPECT_EQ(service.copy().texture_paths.at(FNV("base_color")), "../textures/wall.png");
  }

  TEST_F(material_editor_service_tests, a_file_written_by_something_else_is_followed_or_said) {
    const filepath file = write_file("gold.oass", kGoldDeclared);
    ASSERT_EQ(service.open(file), "");

    /// nothing changed on the disk: nothing is read
    EXPECT_FALSE(service.check_disk());
    EXPECT_EQ(shown, 1);

    /// with no changes of the editor's own, the copy follows the file
    std::string outside{ kGoldDeclared };
    outside.replace(outside.find("roughness = 0.3"), 15, "roughness = 0.9");
    write_file("gold.oass", outside);
    EXPECT_FALSE(service.check_disk());
    EXPECT_FLOAT_EQ(number_of(service.copy(), "roughness"), 0.9f);
    EXPECT_FALSE(service.dirty());
    EXPECT_FALSE(service.changed_on_disk());

    /// with some, it is said, and the copy is kept
    ASSERT_EQ(service.set_value("metalness", material_value::from(0.4f)), "");
    outside.replace(outside.find("roughness = 0.9"), 15, "roughness = 0.6");
    write_file("gold.oass", outside);
    EXPECT_TRUE(service.check_disk());
    EXPECT_TRUE(service.changed_on_disk());
    EXPECT_FLOAT_EQ(number_of(service.copy(), "roughness"), 0.9f);
    EXPECT_FLOAT_EQ(number_of(service.copy(), "metalness"), 0.4f);

    /// kept: the next save writes the copy over what the file has
    service.keep_copy();
    EXPECT_FALSE(service.changed_on_disk());
    ASSERT_EQ(service.save(), "");
    ++clock;
    EXPECT_FLOAT_EQ(number_of(*read_material_file(file).mat, "roughness"), 0.9f);
    /// the editor's own write is not something else's
    EXPECT_FALSE(service.check_disk());

    /// or read again: the copy's changes go
    ASSERT_EQ(service.set_value("metalness", material_value::from(0.1f)), "");
    write_file("gold.oass", outside);
    EXPECT_TRUE(service.check_disk());
    ASSERT_EQ(service.reload(), "");
    EXPECT_FALSE(service.changed_on_disk());
    EXPECT_FALSE(service.dirty());
    EXPECT_FLOAT_EQ(number_of(service.copy(), "roughness"), 0.6f);
    EXPECT_FLOAT_EQ(number_of(service.copy(), "metalness"), 1.f);
  }

  TEST_F(material_editor_service_tests, a_new_material_says_what_the_layout_would_decide) {
    const filepath file = sandbox / "new-paint.oass";
    ASSERT_EQ(service.create(file), "");
    const material_parse_result made = read_material_file(file);
    ASSERT_TRUE(made.success()) << made.error << "\n"
                                << text_of(file);
    EXPECT_EQ(made.mat->name, "new-paint");
    EXPECT_FLOAT_EQ(number_of(*made.mat, "roughness"), 1.f);
    EXPECT_EQ(made.mat->params.at(FNV("base_color")).value_kind, material_value::kind::VEC4);
    EXPECT_EQ(made.mat->params.at(FNV("emissive_color")).value_kind, material_value::kind::VEC3);

    /// a file that is there is not written over, and a name is a name
    EXPECT_NE(service.create(file), "");
    EXPECT_NE(service.create(sandbox / "2 paints.oass"), "");
    EXPECT_NE(service.create(sandbox / ".oass"), "");
    EXPECT_FALSE(std::filesystem::exists(sandbox / "2 paints.oass"));
    /// and a material is a file of declarations: no other ending is made
    EXPECT_NE(service.create(sandbox / "paint.omat"), "");
    EXPECT_FALSE(std::filesystem::exists(sandbox / "paint.omat"));

    /// and it opens as any material does
    ASSERT_EQ(service.open(file), "");
    EXPECT_EQ(service.rows().size(), 4u);
    EXPECT_TRUE(service.rows()[0].set);
  }

  TEST_F(material_editor_service_tests, its_own_shaders_numbers_and_pictures_are_rows_of_their_own) {
    const surface_parse_result parsed = read_surface_text(
      "uniform float height = 0.25;\nuniform sampler2D ripples;\nvoid surface(in oe_point at, inout oe_surface s) {}\n", "water.surface");
    ASSERT_TRUE(parsed.success()) << parsed.error;
    /// whoever starts it reads the file: here a file of that name is the shader above
    service.resolve_textures = [](material& mat, const filepath&) {
      mat.surface_hash = mat.surface_path == "water.surface" ? 7 : 0;
    };
    service.surface_of = [&parsed](natural_t hash) -> const surface_shader* {
      return hash == 7 ? &*parsed.made : nullptr;
    };

    ASSERT_EQ(service.open(write_file("gold.oass", kGoldDeclared)), "");
    const size_t rows_before = service.rows().size();
    const size_t slots_before = service.slots().size();

    ASSERT_EQ(service.set_surface("water.surface"), "");
    EXPECT_TRUE(service.dirty());
    ASSERT_EQ(service.rows().size(), rows_before + 1);
    /// after the pipeline's own, and before what neither has
    const material_editor_service::row height = service.rows()[rows_before - 1];
    EXPECT_EQ(height.name, "height");
    EXPECT_EQ(service.rows().back().name, "sheen");
    EXPECT_TRUE(height.in_surface);
    EXPECT_FALSE(height.in_layout);
    EXPECT_FALSE(height.set);
    EXPECT_FLOAT_EQ(height.value.data.x, 0.25f);
    ASSERT_EQ(service.slots().size(), slots_before + 1);
    EXPECT_EQ(service.slots().back().name, "ripples");
    EXPECT_TRUE(service.slots().back().in_surface);

    /// a number given is the material's own, and is written with the shader's path
    ASSERT_EQ(service.set_value("height", material_value::from(0.75f)), "");
    EXPECT_TRUE(service.rows()[rows_before - 1].set);
    EXPECT_FLOAT_EQ(service.rows()[rows_before - 1].value.data.x, 0.75f);
    ASSERT_EQ(service.save(), "");
    const std::string written = text_of(service.file());
    EXPECT_TRUE(written.contains("surface = \"water.surface\"")) << written;
    EXPECT_TRUE(written.contains("set height 0.75")) << written;

    /// a file that is no shader is said, and the path is kept as it was typed
    EXPECT_NE(service.set_surface("nothing.surface"), "");
    EXPECT_EQ(service.copy().surface_path, "nothing.surface");
    /// taking it away is one step, and undone it is back
    service.undo();
    EXPECT_EQ(service.copy().surface_path, "water.surface");
    ASSERT_EQ(service.set_surface(""), "");
    EXPECT_EQ(service.rows().size(), rows_before + 1) << "the number it was given is kept, as what the pipeline has not";
    service.undo();
    EXPECT_EQ(service.copy().surface_path, "water.surface");
  }

  TEST_F(material_editor_service_tests, closed_it_holds_nothing_and_changes_nothing) {
    EXPECT_NE(service.set_value("roughness", material_value::from(0.5f)), "");
    EXPECT_NE(service.save(), "");
    EXPECT_TRUE(service.rows().empty());

    ASSERT_EQ(service.open(write_file("gold.oass", kGoldDeclared)), "");
    ASSERT_EQ(service.set_value("roughness", material_value::from(0.5f)), "");
    service.close();
    EXPECT_FALSE(service.is_open());
    EXPECT_FALSE(service.dirty());
    EXPECT_FALSE(service.can_undo());
    EXPECT_TRUE(service.rows().empty());
  }

}  // namespace other
