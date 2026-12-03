/**
 * \file tests/editor/prefab_edits_tests.cpp
 *
 * what the editor does with prefabs: an object made one, a prefab laid down, what an
 * instance has that its prefab does not, that put back and written into the prefab, a
 * prefab's file changed under an open scene, and a scene saved
 **/
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <string>

#include "file/path_helpers.hpp"
#include "serialization/component_codec.hpp"
#include "serialization/prefab_library.hpp"
#include "serialization/prefab_link.hpp"
#include "serialization/scene_serializer.hpp"

#include "object/light_component.hpp"
#include "object/physics_component.hpp"
#include "object/transform.hpp"
#include "scene/scene.hpp"

#include "other_test.hpp"
#include "services/editor_services.hpp"
#include "services/prefab_edits.hpp"

namespace other {

  using namespace serialization;

  class prefab_edits_tests : public other_test {
   protected:
    bool script_and_physics() const override { return true; }

    void SetUp() override {
      other_test::SetUp();
      const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
      sandbox = std::filesystem::temp_directory_path() / "other-prefab-edits-tests" / info->name();
      std::filesystem::remove_all(sandbox);
      std::filesystem::create_directories(sandbox);

      /// a prefab is read from its file, as the engine's asset system has it read
      held_services = default_codec_services();
      default_codec_services().prefab_of = [](const std::string& path) -> const scene_document* {
        const asset_path found = find_asset_path(path);
        return found.found() ? prefabs().get(found.resolved) : nullptr;
      };
      prefabs().clear();
      made_world = make_scope<world>();
      editor().current_selection.scene_ptr = &s();
    }

    void TearDown() override {
      made_world = nullptr;
      default_codec_services() = held_services;
      prefabs().clear();
      prefabs().keep_replaced(false);
      std::error_code ec;
      std::filesystem::remove_all(sandbox, ec);
      other_test::TearDown();
    }

    natural_t child_named(natural_t parent, const std::string_view name) {
      for (const natural_t child : s().get_children_ids(parent)) {
        if (s().find_object(child)->name == name) {
          return child;
        }
      }
      return 0;
    }

    physics_body::settings& body_of(natural_t top) {
      return s().get_component<physics_component>(s().find_object(child_named(top, "Arm")))->settings;
    }

    /// an enemy with an arm that has a body, and a hand under the arm; made a prefab,
    ///  so that it is the prefab's first instance. the top's id
    natural_t make_enemy_prefab() {
      scene_object& enemy = s().create_object("Enemy", glm::vec3{ 1.f, 2.f, 3.f });
      scene_object& arm = s().create_object("Arm", glm::vec3{ 1.f, 3.f, 3.f }, &enemy);
      s().create_object("Hand", glm::vec3{ 1.f, 4.f, 3.f }, &arm);
      physics_body::settings heavy;
      heavy.mass = 2.f;
      heavy.friction = 0.25f;
      s().add_component<physics_component>(&arm, heavy);
      const std::string refusal = prefab_edits::make(editor(), enemy.id, sandbox, &prefab_file);
      EXPECT_EQ(refusal, "");
      return s().find_object("Enemy") != nullptr ? s().find_object("Enemy")->id : 0;
    }

    /// whether an object's differences name a field of a component
    static bool differs_in(const prefab_edits::instance_state& state, natural_t object, const std::string_view component, const std::string_view field) {
      return std::ranges::any_of(state.differs, [&](const prefab_edits::difference& one) -> bool {
        return one.object == object && one.component == component && one.field == field;
      });
    }

    /// frames enough for the editor to look at the prefabs' files again
    void frames() {
      for (uint32_t i = 0; i < 64; ++i) {
        prefab_edits::tick(editor());
      }
    }

    filepath sandbox;
    filepath prefab_file;
    codec_services held_services = {};
    /// made in SetUp: a scene and the editor's services need the engine's subsystems
    struct world {
      scene s{ "Prefab Edits" };
      editor_services editor;
    };
    scope<world> made_world = nullptr;
    scene& s() { return made_world->s; }
    editor_services& editor() { return made_world->editor; }
  };

  TEST_F(prefab_edits_tests, an_object_is_made_a_prefab_and_is_its_first_instance) {
    const natural_t enemy = make_enemy_prefab();
    ASSERT_NE(enemy, 0u);
    ASSERT_TRUE(std::filesystem::is_regular_file(prefab_file));
    EXPECT_EQ(prefab_file.filename().string(), "Enemy.oprefab");

    /// the file is a scene's text of the three objects, and names no prefab
    const scene_parse_result parsed = load_scene_document(prefab_file);
    ASSERT_TRUE(parsed.success()) << parsed.error;
    ASSERT_EQ(parsed.document->objects.size(), 3u);
    EXPECT_FALSE(has_linked_instances(*parsed.document));
    EXPECT_TRUE(parsed.document->objects[0].prefab.empty());

    const prefab_edits::instance_state top = prefab_edits::state_of(editor(), enemy);
    EXPECT_EQ(top.what, prefab_edits::part::TOP);
    EXPECT_EQ(top.top, enemy);
    EXPECT_TRUE(top.readable);
    EXPECT_TRUE(top.same_shape);
    EXPECT_TRUE(top.differs.empty());
    const natural_t arm = child_named(enemy, "Arm");
    const prefab_edits::instance_state part = prefab_edits::state_of(editor(), arm);
    EXPECT_EQ(part.what, prefab_edits::part::PART);
    EXPECT_EQ(part.top, enemy);
    EXPECT_EQ(part.prefab, top.prefab);

    /// a second of the same name is given another, and a part of an instance is refused
    scene_object& other_enemy = s().create_object("Enemy");
    filepath second;
    EXPECT_EQ(prefab_edits::make(editor(), other_enemy.id, sandbox, &second), "");
    EXPECT_EQ(second.filename().string(), "Enemy 2.oprefab");
    EXPECT_NE(prefab_edits::make(editor(), arm, sandbox), "");
    EXPECT_NE(prefab_edits::make(editor(), enemy, sandbox / "not-there"), "");

    /// making one is a step that is undone: the object is plain again, the file stays
    editor().undo_scene_edit();
    editor().undo_scene_edit();
    ASSERT_NE(s().find_object("Arm"), nullptr);
    EXPECT_EQ(prefab_edits::state_of(editor(), s().find_object("Arm")->id).what, prefab_edits::part::NONE);
    EXPECT_TRUE(std::filesystem::is_regular_file(prefab_file));
  }

  TEST_F(prefab_edits_tests, a_prefab_is_laid_down_under_a_name_of_its_own_and_what_differs_is_named) {
    const natural_t enemy = make_enemy_prefab();
    const natural_t second = prefab_edits::place(editor(), prefab_file.string(), 0, glm::vec3{ 8.f, 0.f, 0.f });
    const natural_t third = prefab_edits::place(editor(), prefab_file.string(), enemy);
    ASSERT_NE(second, 0u);
    ASSERT_NE(third, 0u);
    EXPECT_EQ(s().find_object(second)->name, "Enemy 2");
    EXPECT_EQ(s().find_object(third)->name, "Enemy 3");
    EXPECT_EQ(s().get_parent(third)->id, enemy);
    EXPECT_EQ(editor().active_selection(), third);
    EXPECT_FLOAT_EQ(s().get_transform(second).local_position.x, 8.f);
    EXPECT_EQ(prefab_edits::place(editor(), (sandbox / "none.oprefab").string(), 0), 0u);

    /// where it is and what it is called are an instance's own
    EXPECT_TRUE(prefab_edits::state_of(editor(), second).differs.empty());

    const natural_t arm = child_named(second, "Arm");
    const natural_t hand = child_named(arm, "Hand");
    body_of(second).mass = 5.f;
    s().get_transform(second).local_scale = { 2.f, 2.f, 2.f };
    s().rename_object(hand, "Fist");
    s().add_component<point_light_component>(s().find_object(hand));
    s().create_object("Extra", s().find_object(arm));

    const prefab_edits::instance_state state = prefab_edits::state_of(editor(), arm);
    EXPECT_TRUE(state.same_shape);
    EXPECT_EQ(state.differs.size(), 4u);
    EXPECT_TRUE(differs_in(state, arm, "Physics Object", "settings.mass"));
    EXPECT_TRUE(differs_in(state, second, "Transform", "local_scale"));
    EXPECT_TRUE(differs_in(state, hand, "", "name"));
    EXPECT_TRUE(std::ranges::any_of(state.differs, [hand](const prefab_edits::difference& one) -> bool {
      return one.object == hand && one.component == "Point Light" && one.added;
    }));
    /// the others are as the prefab is, and what was added under one is of no prefab
    EXPECT_TRUE(prefab_edits::state_of(editor(), enemy).differs.empty());
    EXPECT_EQ(prefab_edits::state_of(editor(), s().find_object("Extra")->id).what, prefab_edits::part::NONE);

    /// an instance that lost a part is said not to be the prefab's shape
    s().destroy_object(child_named(child_named(third, "Arm"), "Hand"));
    EXPECT_FALSE(prefab_edits::state_of(editor(), third).same_shape);
  }

  TEST_F(prefab_edits_tests, what_differs_is_put_back_a_field_a_component_or_all_of_it) {
    make_enemy_prefab();
    natural_t second = prefab_edits::place(editor(), prefab_file.string(), 0, glm::vec3{ 8.f, 0.f, 0.f });
    /// changed as a window changes it: as a step the editor knows of
    editor().begin_edit("Change");
    body_of(second).mass = 5.f;
    body_of(second).friction = 0.9f;
    s().get_transform(second).local_scale = { 2.f, 2.f, 2.f };
    s().rename_object(child_named(child_named(second, "Arm"), "Hand"), "Fist");
    s().add_component<point_light_component>(s().find_object(child_named(second, "Arm")));
    editor().end_edit();
    editor().set_selection(second);

    /// one field: the other the instance changed stays
    EXPECT_EQ(prefab_edits::put_back(editor(), child_named(second, "Arm"), "Physics Object", "settings.mass"), "");
    second = s().find_object("Enemy 2")->id;
    EXPECT_EQ(editor().active_selection(), second);
    EXPECT_FLOAT_EQ(body_of(second).mass, 2.f);
    EXPECT_FLOAT_EQ(body_of(second).friction, 0.9f);
    EXPECT_EQ(prefab_edits::put_back(editor(), child_named(second, "Arm"), "Physics Object", "settings.mass"), "It is as its prefab has it already.");

    /// it is one step, and is undone
    editor().undo_scene_edit();
    second = s().find_object("Enemy 2")->id;
    EXPECT_FLOAT_EQ(body_of(second).mass, 5.f);
    editor().redo_scene_edit();
    second = s().find_object("Enemy 2")->id;
    EXPECT_FLOAT_EQ(body_of(second).mass, 2.f);

    /// a whole component, and one the prefab does not have
    EXPECT_EQ(prefab_edits::put_back(editor(), child_named(second, "Arm"), "Physics Object", ""), "");
    second = s().find_object("Enemy 2")->id;
    EXPECT_FLOAT_EQ(body_of(second).friction, 0.25f);
    EXPECT_TRUE(s().has_component<point_light_component>(child_named(second, "Arm")));
    EXPECT_EQ(prefab_edits::put_back(editor(), child_named(second, "Arm"), "Point Light", ""), "");
    second = s().find_object("Enemy 2")->id;
    EXPECT_FALSE(s().has_component<point_light_component>(child_named(second, "Arm")));

    /// all of it: everything but where the top is and what it is called
    EXPECT_EQ(prefab_edits::put_back(editor(), second, "", ""), "");
    second = s().find_object("Enemy 2")->id;
    EXPECT_FLOAT_EQ(s().get_transform(second).local_scale.x, 1.f);
    EXPECT_FLOAT_EQ(s().get_transform(second).local_position.x, 8.f);
    EXPECT_NE(child_named(child_named(second, "Arm"), "Hand"), 0u);
    EXPECT_TRUE(prefab_edits::state_of(editor(), second).differs.empty());

    /// an object of no prefab has nothing to be put back
    EXPECT_NE(prefab_edits::put_back(editor(), s().create_object("Plain").id, "", ""), "");
  }

  TEST_F(prefab_edits_tests, a_field_written_into_the_prefab_reaches_every_instance_and_each_keeps_its_own) {
    natural_t first = make_enemy_prefab();
    natural_t second = prefab_edits::place(editor(), prefab_file.string(), 0, glm::vec3{ 8.f, 0.f, 0.f });
    body_of(first).mass = 5.f;
    body_of(second).friction = 0.9f;
    editor().set_selection(first);

    EXPECT_EQ(prefab_edits::write_into_prefab(editor(), child_named(first, "Arm"), "Physics Object", "settings.mass"), "");
    first = s().find_object("Enemy")->id;
    second = s().find_object("Enemy 2")->id;
    EXPECT_EQ(editor().active_selection(), first);
    EXPECT_FLOAT_EQ(body_of(first).mass, 5.f);
    EXPECT_FLOAT_EQ(body_of(second).mass, 5.f);
    EXPECT_FLOAT_EQ(body_of(second).friction, 0.9f);
    EXPECT_TRUE(prefab_edits::state_of(editor(), first).differs.empty());
    EXPECT_EQ(prefab_edits::state_of(editor(), second).differs.size(), 1u);
    EXPECT_FLOAT_EQ(s().get_transform(second).local_position.x, 8.f);

    /// the file has it, and where the prefab's top is was not moved by its instance
    const scene_parse_result parsed = load_scene_document(prefab_file);
    ASSERT_TRUE(parsed.success()) << parsed.error;
    const std::string text = write_scene_toml(*parsed.document);
    EXPECT_NE(text.find("mass = 5.0"), std::string::npos) << text;
    EXPECT_NE(text.find("friction = 0.25"), std::string::npos) << text;

    /// a file was written: no step leads back, and the scene is not as it was saved
    EXPECT_FALSE(editor().can_undo_scene_edit());
    EXPECT_TRUE(editor().has_unsaved_scene_edits());
    EXPECT_EQ(prefab_edits::write_into_prefab(editor(), child_named(first, "Arm"), "Physics Object", "settings.mass"), "The prefab has it so already.");
  }

  TEST_F(prefab_edits_tests, all_of_an_instance_written_takes_what_was_added_under_it) {
    natural_t first = make_enemy_prefab();
    natural_t second = prefab_edits::place(editor(), prefab_file.string(), 0, glm::vec3{ 8.f, 0.f, 0.f });
    body_of(second).friction = 0.9f;
    body_of(first).mass = 6.f;
    s().get_transform(first).local_position = { -3.f, 0.f, 0.f };
    s().add_component<point_light_component>(&s().create_object("Tail", s().find_object(child_named(first, "Arm"))));

    EXPECT_EQ(prefab_edits::write_into_prefab(editor(), first, "", ""), "");
    first = s().find_object("Enemy")->id;
    second = s().find_object("Enemy 2")->id;

    /// the instance it was written from is the prefab now, tail and all, and has one tail
    const natural_t tail = child_named(child_named(first, "Arm"), "Tail");
    ASSERT_NE(tail, 0u);
    EXPECT_EQ(s().get_children_ids(child_named(first, "Arm")).size(), 2u);
    EXPECT_EQ(prefab_edits::state_of(editor(), tail).what, prefab_edits::part::PART);
    EXPECT_TRUE(prefab_edits::state_of(editor(), first).differs.empty());
    EXPECT_FLOAT_EQ(s().get_transform(first).local_position.x, -3.f);

    /// the other has the tail and the mass, and keeps what it changed and where it is
    const natural_t other_tail = child_named(child_named(second, "Arm"), "Tail");
    ASSERT_NE(other_tail, 0u);
    EXPECT_TRUE(s().has_component<point_light_component>(other_tail));
    EXPECT_FLOAT_EQ(body_of(second).mass, 6.f);
    EXPECT_FLOAT_EQ(body_of(second).friction, 0.9f);
    EXPECT_FLOAT_EQ(s().get_transform(second).local_position.x, 8.f);

    /// the prefab's top stays where the prefab had it
    const scene_parse_result parsed = load_scene_document(prefab_file);
    ASSERT_TRUE(parsed.success()) << parsed.error;
    ASSERT_EQ(parsed.document->objects.size(), 4u);
    EXPECT_EQ(parsed.document->objects[0].name, "Enemy");
    const std::string text = write_scene_toml(*parsed.document);
    EXPECT_NE(text.find("local_position = [ 1.0, 2.0, 3.0 ]"), std::string::npos) << text;
  }

  TEST_F(prefab_edits_tests, a_prefab_written_outside_the_editor_is_seen_and_its_instances_made_again) {
    natural_t first = make_enemy_prefab();
    body_of(first).friction = 0.9f;
    editor().set_selection(first);
    frames();

    /// another program writes the file: the arm is heavier and there is a tail
    scene_parse_result parsed = load_scene_document(prefab_file);
    ASSERT_TRUE(parsed.success()) << parsed.error;
    {
      scene made("Outside");
      instantiate_scene(made, *parsed.document, default_codec_services());
      scene_object* arm = made.find_object("Arm");
      ASSERT_NE(arm, nullptr);
      made.get_component<physics_component>(arm)->settings.mass = 7.f;
      made.create_object("Tail", made.find_object("Enemy"));
      ASSERT_TRUE(save_scene_document(make_prefab_document(capture_object_subtree(made, made.find_object("Enemy")->id, default_codec_services())), prefab_file));
    }
    /// a later time, whatever the clock's grain is
    std::filesystem::last_write_time(prefab_file, std::filesystem::last_write_time(prefab_file) + std::chrono::seconds(5));

    /// not while the scene plays
    s().play();
    frames();
    s().stop();
    first = s().find_object("Enemy")->id;
    EXPECT_FLOAT_EQ(body_of(first).mass, 2.f);
    editor().set_selection(first);

    frames();
    first = s().find_object("Enemy")->id;
    EXPECT_EQ(editor().active_selection(), first);
    EXPECT_FLOAT_EQ(body_of(first).mass, 7.f);
    EXPECT_FLOAT_EQ(body_of(first).friction, 0.9f);
    EXPECT_NE(child_named(first, "Tail"), 0u);
    EXPECT_EQ(prefab_edits::state_of(editor(), first).differs.size(), 1u);
    EXPECT_FALSE(editor().can_undo_scene_edit());
    /// and once: nothing is owed any more
    const uint64_t revision = s().revision();
    frames();
    EXPECT_EQ(s().revision(), revision);
  }

  TEST_F(prefab_edits_tests, a_scene_is_saved_with_its_instances_as_what_differs_and_one_that_lost_its_shape_cut_loose) {
    const natural_t first = make_enemy_prefab();
    const natural_t second = prefab_edits::place(editor(), prefab_file.string(), 0, glm::vec3{ 8.f, 0.f, 0.f });
    body_of(first).mass = 5.f;
    s().remove_component<physics_component>(child_named(second, "Arm"));

    const scene_document saved = prefab_edits::document_to_save(editor(), s());
    /// the first is one record of what differs; the second is its three objects, plain
    ASSERT_EQ(saved.objects.size(), 4u);
    EXPECT_TRUE(saved.objects[0].linked);
    ASSERT_EQ(saved.objects[0].differs.size(), 2u);
    EXPECT_FALSE(saved.objects[1].linked);
    EXPECT_TRUE(saved.objects[1].prefab.empty());
    const std::string text = write_scene_toml(saved);
    EXPECT_NE(text.find("[objects.differs.components.physics.settings]\nmass = 5.0\n"), std::string::npos) << text;

    /// and in the scene it is of no prefab from then on
    EXPECT_EQ(prefab_edits::state_of(editor(), second).what, prefab_edits::part::NONE);
    EXPECT_EQ(prefab_edits::state_of(editor(), first).what, prefab_edits::part::TOP);

    /// what was saved reads back as the scene is
    scene again("Again");
    instantiate_scene(again, saved, default_codec_services());
    ASSERT_NE(again.find_object("Enemy"), nullptr);
    EXPECT_FALSE(again.find_object("Enemy")->prefab.empty());
    EXPECT_TRUE(again.find_object("Enemy 2")->prefab.empty());

    /// cut loose by hand is one step
    prefab_edits::cut_loose(editor(), first);
    EXPECT_EQ(prefab_edits::state_of(editor(), first).what, prefab_edits::part::NONE);
    editor().undo_scene_edit();
    EXPECT_EQ(prefab_edits::state_of(editor(), s().find_object("Enemy")->id).what, prefab_edits::part::TOP);
  }

}  // namespace other
