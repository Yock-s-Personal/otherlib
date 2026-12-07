/**
 * \file tests/scene/prefab_tests.cpp
 *
 * a prefab and its instances: a prefab made from an object and what is under it; laid down
 * as objects of its own that name each other; an instance saved as what differs and read
 * back whole; a prefab changed under its instances; an instance that lost what its prefab
 * has; a scene's bytes; cutting loose and copying; what differs, field by field
 **/
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

#include "event/event_system.hpp"
#include "file/filesystem.hpp"
#include "math/matrix.hpp"
#include "serialization/component_codec.hpp"
#include "serialization/prefab_library.hpp"
#include "serialization/prefab_link.hpp"
#include "serialization/scene_field_codec.hpp"
#include "serialization/scene_serializer.hpp"

#include "script/behavior_fields.hpp"
#include "script/scripting_environment.hpp"

#include "object/light_component.hpp"
#include "object/physics_component.hpp"
#include "object/script_component.hpp"
#include "object/transform.hpp"
#include "scene/scene.hpp"

#include "other_test.hpp"

namespace other {

  using namespace serialization;

  class prefab_tests : public other_test {
   protected:
    bool script_and_physics() const override { return true; }

    constexpr static std::string_view kEnemy = "prefabs/enemy.oprefab";

    void SetUp() override {
      other_test::SetUp();
      env = subsystem<scripting_environment>::get();
      ASSERT_NE(env, nullptr);
      /// the prefabs of a test are the documents it has made, by the paths it gave them
      held_services = default_codec_services();
      default_codec_services().prefab_of = [this](const std::string& path) -> const scene_document* {
        const auto found = library.find(path);
        return found != library.end() ? &found->second : nullptr;
      };
    }

    void TearDown() override {
      default_codec_services() = held_services;
      other_test::TearDown();
    }

    const prefab_source_fn& prefab_of() { return default_codec_services().prefab_of; }

    integer_t script_of(scene& s, natural_t object_id) {
      const script_component* script = s.try_get_component<script_component>(object_id);
      return script != nullptr ? script->script_object_id : -1;
    }

    /// gives a behaviour's field a value, as a scene gives it: an id is an object of s
    template <typename T>
    void set_field(scene& s, natural_t object_id, const std::string_view field, behavior_field_kind kind, const T& value) {
      behavior_fields::writer given = {};
      given.add_value(field, kind, value);
      const behavior_object_resolver resolve = [this, &s](natural_t named) -> void* {
        return env->get_object_instance(script_of(s, named));
      };
      env->apply_behavior_fields(script_of(s, object_id), "FieldsBehavior", given.take(), resolve);
    }

    template <typename T>
    T field_of(scene& s, natural_t object_id, const std::string_view field) {
      const ostd::vector<uint8_t> stream = env->capture_behavior_fields(script_of(s, object_id), "FieldsBehavior");
      ostd::vector<behavior_fields::field> fields = {};
      T value = {};
      if (behavior_fields::read(stream, fields)) {
        if (const auto found = std::ranges::find(fields, field, &behavior_fields::field::name); found != fields.end()) {
          found->value(value);
        }
      }
      return value;
    }

    static natural_t id_of(scene& s, const std::string_view name) {
      const scene_object* object = s.find_object(name);
      return object != nullptr ? object->id : 0;
    }

    static natural_t child_named(scene& s, natural_t parent, const std::string_view name) {
      for (const natural_t child : s.get_children_ids(parent)) {
        if (s.find_object(child)->name == name) {
          return child;
        }
      }
      return 0;
    }

    /// an enemy: a body of its own, a script that names its hand, an arm with a body
    ///  under it, and a hand under the arm
    natural_t make_enemy(scene& s) {
      scene_object& enemy = s.create_object("Enemy", glm::vec3{ 1.f, 2.f, 3.f });
      scene_object& arm = s.create_object("Arm", glm::vec3{ 1.f, 3.f, 3.f }, &enemy);
      scene_object& hand = s.create_object("Hand", glm::vec3{ 1.f, 4.f, 3.f }, &arm);
      physics_body::settings heavy;
      heavy.mass = 2.f;
      heavy.friction = 0.25f;
      s.add_component<physics_component>(&arm, heavy);
      s.get_component<script_component>(&enemy)->add_behavior("FieldsBehavior");
      set_field<int32_t>(s, enemy.id, "whole", behavior_field_kind::INT32, 3);
      set_field<natural_t>(s, enemy.id, "target", behavior_field_kind::OBJECT, hand.id);
      return enemy.id;
    }

    /// the prefab an enemy makes, kept under kEnemy
    const scene_document& make_enemy_prefab() {
      scene made("Prefab Makers");
      const natural_t enemy = make_enemy(made);
      library[std::string{ kEnemy }] = make_prefab_document(capture_object_subtree(made, enemy, default_codec_services()));
      return library.at(std::string{ kEnemy });
    }

    scripting_environment* env = nullptr;
    codec_services held_services = {};
    ostd::map<std::string, scene_document> library = {};
  };

  TEST_F(prefab_tests, a_prefab_is_one_object_and_what_is_under_it_with_ids_of_its_own) {
    const scene_document& prefab = make_enemy_prefab();
    ASSERT_EQ(prefab.objects.size(), 3u);
    EXPECT_EQ(prefab.name, "Enemy");
    for (size_t i = 0; i < prefab.objects.size(); ++i) {
      EXPECT_EQ(prefab.objects[i].file_id, i + 1);
      EXPECT_EQ(prefab.objects[i].parent_file_id, i);
      EXPECT_TRUE(prefab.objects[i].prefab.empty());
      EXPECT_EQ(prefab.objects[i].prefab_object, 0u);
    }
    EXPECT_EQ(find_prefab_object(prefab, 3)->name, "Hand");
    EXPECT_EQ(find_prefab_object(prefab, 9), nullptr);

    /// its text is a scene's, and reads back as it was
    const std::string text = write_scene_toml(prefab);
    EXPECT_EQ(text.find("prefab"), std::string::npos) << text;
    EXPECT_NE(text.find("target = { object = 3 }"), std::string::npos) << text;
    const scene_parse_result parsed = parse_scene_toml(text);
    ASSERT_TRUE(parsed.success()) << parsed.error;
    /// a text scene written from what a text scene gave is that text again
    const std::string again = write_scene_toml(*parsed.document);
    const scene_parse_result parsed_again = parse_scene_toml(again);
    ASSERT_TRUE(parsed_again.success()) << parsed_again.error;
    EXPECT_EQ(write_scene_toml(*parsed_again.document), again);
    EXPECT_EQ(parsed_again.document->objects.size(), 3u);
  }

  TEST_F(prefab_tests, laid_down_it_is_objects_of_its_own_that_remember_the_prefab_and_name_each_other) {
    const scene_document& prefab = make_enemy_prefab();
    scene s("Laid");
    scene_object& room = s.create_object("Room");

    scene_object* first = s.instantiate_prefab(std::string{ kEnemy }, &room);
    scene_object* second = s.instantiate_prefab(std::string{ kEnemy });
    ASSERT_NE(first, nullptr);
    ASSERT_NE(second, nullptr);
    EXPECT_NE(first->id, second->id);
    EXPECT_EQ(s.get_parent(first->id)->id, room.id);
    EXPECT_EQ(first->prefab, kEnemy);
    EXPECT_EQ(first->prefab_object, 1u);

    for (scene_object* top : { first, second }) {
      const natural_t arm = child_named(s, top->id, "Arm");
      const natural_t hand = child_named(s, arm, "Hand");
      ASSERT_NE(hand, 0u);
      EXPECT_TRUE(s.find_object(arm)->prefab.empty());
      EXPECT_EQ(s.find_object(arm)->prefab_object, 2u);
      EXPECT_EQ(s.find_object(hand)->prefab_object, 3u);
      EXPECT_EQ(s.prefab_instance_of(hand), top);
      EXPECT_EQ(s.prefab_instance_members(top->id), (ostd::vector<natural_t>{ top->id, arm, hand }));
      /// what the prefab's object names inside the prefab, this one names inside itself
      EXPECT_EQ(field_of<natural_t>(s, top->id, "target"), hand);
      EXPECT_EQ(field_of<int32_t>(s, top->id, "whole"), 3);
      EXPECT_FLOAT_EQ(s.get_component<physics_component>(s.find_object(arm))->settings.mass, 2.f);
    }
    EXPECT_EQ(s.prefab_instance_of(room.id), nullptr);
    EXPECT_EQ(s.instantiate_prefab("prefabs/no-such.oprefab"), nullptr);
    EXPECT_EQ(prefab.objects.size(), 3u);
  }

  TEST_F(prefab_tests, a_link_written_through_the_working_directory_is_kept_and_saved_under_the_projects_mount) {
    make_enemy_prefab();
    /// an editor started in the project's own folder: the working directory's mount and
    ///  the project's are on one folder, and a scene saved before the project's mount
    ///  named its files has the link through the working directory
    const filepath folder = std::filesystem::temp_directory_path() / "other-prefab-tests" / "game";
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder / "prefabs");
    std::ofstream(folder / "prefabs" / "enemy.oprefab") << "a prefab's file";
    asio::io_context io;
    event_system events{ io };
    auto* fs = subsystem<file_system>::get();
    fs->initialize_file_events(events);
    if (fs->is_mounted(file_system::kCwd)) {
      fs->unmount(file_system::kCwd);
    }
    ASSERT_NE(fs->mount_directory(file_system::kCwd, folder), nullptr);
    ASSERT_NE(fs->mount_directory("game", folder, mount_scope::PROJECT), nullptr);

    const std::string old_link = "cwd://prefabs/enemy.oprefab";
    const std::string link = "game://prefabs/enemy.oprefab";
    library[old_link] = library.at(std::string{ kEnemy });
    library[link] = library.at(std::string{ kEnemy });

    scene s("Linked Before");
    scene_object* top = s.instantiate_prefab(old_link);
    ASSERT_NE(top, nullptr);
    EXPECT_EQ(top->prefab, link);
    const std::string text = write_scene_toml(link_instances(capture_scene(s, default_codec_services()), prefab_of()));
    EXPECT_NE(text.find(std::format("prefab = \"{}\"", link)), std::string::npos) << text;

    /// read from a file that still has the old link, and saved again
    std::string old_text = text;
    old_text.replace(old_text.find(link), link.size(), old_link);
    const scene_parse_result parsed = parse_scene_toml(old_text);
    ASSERT_TRUE(parsed.success()) << parsed.error;
    scene loaded("Loaded");
    instantiate_scene(loaded, *parsed.document, default_codec_services());
    const scene_object* again = loaded.find_object("Enemy");
    ASSERT_NE(again, nullptr);
    EXPECT_EQ(again->prefab, link);
    EXPECT_NE(child_named(loaded, again->id, "Arm"), 0u);
    const std::string saved_again = write_scene_toml(link_instances(capture_scene(loaded, default_codec_services()), prefab_of()));
    EXPECT_NE(saved_again.find(std::format("prefab = \"{}\"", link)), std::string::npos) << saved_again;
    EXPECT_EQ(saved_again.find(old_link), std::string::npos) << saved_again;

    /// a link that leads to no file is kept as it is
    const std::string gone = "cwd://prefabs/gone.oprefab";
    library[gone] = library.at(std::string{ kEnemy });
    scene_object* of_no_file = s.instantiate_prefab(gone);
    ASSERT_NE(of_no_file, nullptr);
    EXPECT_EQ(of_no_file->prefab, gone);

    fs->unmount("game");
    std::error_code ec;
    std::filesystem::remove_all(folder.parent_path(), ec);
  }

  TEST_F(prefab_tests, an_instance_is_saved_as_what_differs_and_read_back_whole) {
    make_enemy_prefab();
    scene s("Saved");
    scene_object* top = s.instantiate_prefab(std::string{ kEnemy });
    ASSERT_NE(top, nullptr);
    const natural_t arm = child_named(s, top->id, "Arm");
    const natural_t hand = child_named(s, arm, "Hand");

    /// what this instance has that its prefab does not
    s.get_component<transform>(top)->local_position = { 9.f, 0.f, -4.f };
    s.get_component<physics_component>(s.find_object(arm))->settings.mass = 5.f;
    s.rename_object(hand, "Fist");
    ASSERT_TRUE(s.add_object_tag(arm, "left"));
    set_field<int32_t>(s, top->id, "whole", behavior_field_kind::INT32, 99);
    s.add_component<point_light_component>(s.find_object(hand));
    scene_object& extra = s.create_object("Extra", s.find_object(arm));

    link_report report = {};
    const scene_document linked = link_instances(capture_scene(s, default_codec_services()), prefab_of(), &report);
    EXPECT_TRUE(report.cut_loose.empty());
    ASSERT_EQ(linked.objects.size(), 2u);
    EXPECT_TRUE(linked.objects[0].linked);
    EXPECT_EQ(linked.objects[1].name, "Extra");
    EXPECT_EQ(linked.objects[1].parent_file_id, arm);

    const std::string text = write_scene_toml(linked);
    for (const std::string& expected : {
           std::string{ "schema-version = 4" },
           std::string{ "prefab = \"prefabs/enemy.oprefab\"" },
           std::format("prefab-objects = [ 2, {}, 3, {} ]", arm, hand),
           std::string{ "[objects.components.transform]\nlocal_position = [ 9.0, 0.0, -4.0 ]\n" },
           std::string{ "[objects.components.script.fields.FieldsBehavior]\nwhole = 99\n" },
           std::string{ "[[objects.differs]]\nobject = 2\ntags = [ \"left\" ]\n[objects.differs.components.physics]\n[objects.differs.components.physics.settings]\nmass = 5.0\n" },
           std::string{ "[[objects.differs]]\nobject = 3\nname = \"Fist\"\n[objects.differs.components.point-light]" },
         }) {
      EXPECT_NE(text.find(expected), std::string::npos) << "the text scene lacks: " << expected << "\n"
                                                        << text;
    }
    /// and of the instance, nothing the prefab already says. what was added under it is
    ///  a plain object after it, and says all it has
    const std::string of_instance = text.substr(0, text.find("name = \"Extra\""));
    for (const std::string_view unsaid : { "local_scale", "friction", "speed", "name = \"Arm\"", "name = \"Hand\"", "prefab-object =" }) {
      EXPECT_EQ(of_instance.find(unsaid), std::string::npos) << unsaid << " is said, though the prefab says it" << std::endl
                                                             << text;
    }

    const scene_parse_result parsed = parse_scene_toml(text);
    ASSERT_TRUE(parsed.success()) << parsed.error;
    EXPECT_TRUE(parsed.warnings.empty()) << (parsed.warnings.empty() ? "" : parsed.warnings.front());
    scene loaded("Loaded");
    instantiate_scene(loaded, *parsed.document, default_codec_services());

    scene_object* again = loaded.find_object("Enemy");
    ASSERT_NE(again, nullptr);
    const natural_t arm_again = child_named(loaded, again->id, "Arm");
    const natural_t fist = child_named(loaded, arm_again, "Fist");
    ASSERT_NE(fist, 0u);
    EXPECT_EQ(again->prefab, kEnemy);
    EXPECT_EQ(loaded.find_object(fist)->prefab_object, 3u);
    EXPECT_EQ(loaded.get_component<transform>(again)->local_position, (glm::vec3{ 9.f, 0.f, -4.f }));
    const physics_component* body = loaded.get_component<physics_component>(loaded.find_object(arm_again));
    EXPECT_FLOAT_EQ(body->settings.mass, 5.f);
    EXPECT_FLOAT_EQ(body->settings.friction, 0.25f);
    EXPECT_TRUE(loaded.object_has_tag(arm_again, "left"));
    EXPECT_TRUE(loaded.has_component<point_light_component>(loaded.find_object(fist)));
    EXPECT_EQ(field_of<int32_t>(loaded, again->id, "whole"), 99);
    EXPECT_EQ(field_of<natural_t>(loaded, again->id, "target"), fist);
    /// what was added under it is under it, and is of no prefab
    const natural_t extra_again = child_named(loaded, arm_again, "Extra");
    ASSERT_NE(extra_again, 0u);
    EXPECT_EQ(loaded.find_object(extra_again)->prefab_object, 0u);
    EXPECT_EQ(extra.name, "Extra");

    /// saved again, it is what it was saved as: the same things differ and nothing more
    const scene_document relinked = link_instances(capture_scene(loaded, default_codec_services()), prefab_of());
    ASSERT_EQ(relinked.objects.size(), 2u);
    ASSERT_EQ(relinked.objects[0].differs.size(), 2u);
    EXPECT_EQ(relinked.objects[0].components.size(), linked.objects[0].components.size());
    EXPECT_EQ(relinked.objects[0].differs[0].components.size(), 1u);
    EXPECT_EQ(relinked.objects[0].differs[1].name, opt<std::string>{ "Fist" });
  }

  TEST_F(prefab_tests, an_instance_keeps_a_switch_its_prefab_does_not_have) {
    make_enemy_prefab();
    scene s("Switched");
    scene_object* top = s.instantiate_prefab(std::string{ kEnemy });
    ASSERT_NE(top, nullptr);
    const natural_t arm = child_named(s, top->id, "Arm");
    s.set_object_active(arm, false);

    link_report report = {};
    const scene_document linked = link_instances(capture_scene(s, default_codec_services()), prefab_of(), &report);
    EXPECT_TRUE(report.cut_loose.empty());
    ASSERT_EQ(linked.objects.size(), 1u);
    /// one for each object of the prefab under its top: the arm's says its switch, the hand's nothing
    ASSERT_EQ(linked.objects[0].differs.size(), 2u);
    EXPECT_EQ(linked.objects[0].differs[0].active, opt<bool>{ false });
    EXPECT_FALSE(linked.objects[0].differs[1].active.has_value());

    const std::string text = write_scene_toml(linked);
    EXPECT_NE(text.find("[[objects.differs]]\nobject = 2\nactive = false\n"), std::string::npos) << text;

    const scene_parse_result parsed = parse_scene_toml(text);
    ASSERT_TRUE(parsed.success()) << parsed.error;
    scene loaded("Loaded");
    instantiate_scene(loaded, *parsed.document, default_codec_services());
    scene_object* again = loaded.find_object("Enemy");
    ASSERT_NE(again, nullptr);
    const natural_t arm_again = child_named(loaded, again->id, "Arm");
    const natural_t hand_again = child_named(loaded, arm_again, "Hand");
    EXPECT_TRUE(loaded.is_active_in_scene(again->id));
    EXPECT_FALSE(loaded.is_active(arm_again));
    EXPECT_TRUE(loaded.is_active(hand_again));
    EXPECT_FALSE(loaded.is_active_in_scene(hand_again));

    /// the same in a scene's bytes, which hold every object whole
    const scene_parse_result from_bytes = parse_scene_binary(write_scene_binary(expand_instances(linked, prefab_of())));
    ASSERT_TRUE(from_bytes.success()) << from_bytes.error;
    scene of_bytes("From Bytes");
    instantiate_scene(of_bytes, *from_bytes.document, default_codec_services());
    EXPECT_FALSE(of_bytes.is_active(child_named(of_bytes, of_bytes.find_object("Enemy")->id, "Arm")));

    /// switched on again, nothing differs
    loaded.set_object_active(arm_again, true);
    const scene_document relinked = link_instances(capture_scene(loaded, default_codec_services()), prefab_of());
    ASSERT_EQ(relinked.objects.size(), 1u);
    ASSERT_EQ(relinked.objects[0].differs.size(), 2u);
    EXPECT_FALSE(relinked.objects[0].differs[0].active.has_value());
    EXPECT_EQ(write_scene_toml(relinked).find("active"), std::string::npos);
  }

  TEST_F(prefab_tests, a_prefab_changed_is_changed_in_its_instances_and_what_differs_is_kept) {
    make_enemy_prefab();
    scene s("Before");
    scene_object* top = s.instantiate_prefab(std::string{ kEnemy });
    const natural_t arm = child_named(s, top->id, "Arm");
    s.get_component<physics_component>(s.find_object(arm))->settings.mass = 5.f;
    set_field<int32_t>(s, top->id, "whole", behavior_field_kind::INT32, 99);
    const scene_document linked = link_instances(capture_scene(s, default_codec_services()), prefab_of());

    /// the prefab made again: the arm slides less and is heavier, the script counts
    ///  higher and goes faster, and there is a tail
    {
      scene made("Prefab Makers");
      const natural_t enemy = make_enemy(made);
      const natural_t made_arm = child_named(made, enemy, "Arm");
      made.get_component<physics_component>(made.find_object(made_arm))->settings.mass = 7.f;
      made.get_component<physics_component>(made.find_object(made_arm))->settings.friction = 0.75f;
      set_field<int32_t>(made, enemy, "whole", behavior_field_kind::INT32, 4);
      set_field<float>(made, enemy, "speed", behavior_field_kind::FLOAT, 8.f);
      made.create_object("Tail", made.find_object(enemy));
      library[std::string{ kEnemy }] = make_prefab_document(capture_object_subtree(made, enemy, default_codec_services()));
    }

    ostd::vector<std::string> warnings = {};
    const scene_document whole = expand_instances(linked, prefab_of(), &warnings);
    EXPECT_TRUE(warnings.empty());
    ASSERT_EQ(whole.objects.size(), 4u);
    scene after("After");
    after.restore_document(whole);

    scene_object* again = after.find_object("Enemy");
    ASSERT_NE(again, nullptr);
    const natural_t arm_again = child_named(after, again->id, "Arm");
    const physics_component* body = after.get_component<physics_component>(after.find_object(arm_again));
    /// what this instance changed is its own still, and the rest is the prefab's new
    EXPECT_FLOAT_EQ(body->settings.mass, 5.f);
    EXPECT_FLOAT_EQ(body->settings.friction, 0.75f);
    EXPECT_EQ(field_of<int32_t>(after, again->id, "whole"), 99);
    EXPECT_FLOAT_EQ(field_of<float>(after, again->id, "speed"), 8.f);
    const natural_t tail = child_named(after, again->id, "Tail");
    ASSERT_NE(tail, 0u);
    EXPECT_EQ(after.find_object(tail)->prefab_object, 4u);
    EXPECT_EQ(after.prefab_instance_members(again->id).size(), 4u);

    /// a prefab that is gone leaves the top, with what the scene had for it, of no prefab
    library.clear();
    const scene_document orphaned = expand_instances(linked, prefab_of(), &warnings);
    EXPECT_EQ(warnings.size(), 1u);
    ASSERT_EQ(orphaned.objects.size(), 1u);
    EXPECT_FALSE(orphaned.objects[0].linked);
    EXPECT_TRUE(orphaned.objects[0].prefab.empty());
  }

  TEST_F(prefab_tests, an_instance_that_lost_what_its_prefab_has_is_cut_loose_when_saved) {
    make_enemy_prefab();
    scene s("Losing");
    scene_object* whole = s.instantiate_prefab(std::string{ kEnemy });
    scene_object* handless = s.instantiate_prefab(std::string{ kEnemy });
    scene_object* bodiless = s.instantiate_prefab(std::string{ kEnemy });
    scene_object* moved = s.instantiate_prefab(std::string{ kEnemy });
    s.rename_object(handless->id, "Handless");
    s.rename_object(bodiless->id, "Bodiless");
    s.rename_object(moved->id, "Moved");

    s.destroy_object(child_named(s, child_named(s, handless->id, "Arm"), "Hand"));
    s.remove_component<physics_component>(child_named(s, bodiless->id, "Arm"));
    const natural_t moved_hand = child_named(s, child_named(s, moved->id, "Arm"), "Hand");
    ASSERT_TRUE(s.reparent_object(moved_hand, moved->id));

    link_report report = {};
    const scene_document linked = link_instances(capture_scene(s, default_codec_services()), prefab_of(), &report);
    EXPECT_EQ(report.cut_loose, (ostd::vector<natural_t>{ handless->id, bodiless->id, moved->id }));
    EXPECT_EQ(report.notes.size(), 3u);

    /// the one that is whole is one record; the others are every object they have, plain
    ASSERT_EQ(linked.objects.size(), 1u + 2u + 3u + 3u);
    EXPECT_TRUE(linked.objects[0].linked);
    for (size_t i = 1; i < linked.objects.size(); ++i) {
      EXPECT_FALSE(linked.objects[i].linked) << linked.objects[i].name;
      EXPECT_TRUE(linked.objects[i].prefab.empty()) << linked.objects[i].name;
      EXPECT_EQ(linked.objects[i].prefab_object, 0u) << linked.objects[i].name;
    }
    EXPECT_EQ(whole->prefab, kEnemy);

    /// a prefab that cannot be read leaves its instances whole, link and all
    library.clear();
    report = {};
    const scene_document kept = link_instances(capture_scene(s, default_codec_services()), prefab_of(), &report);
    EXPECT_TRUE(report.cut_loose.empty());
    EXPECT_EQ(kept.objects.size(), 3u + 2u + 3u + 3u);
    EXPECT_FALSE(kept.objects[0].linked);
    EXPECT_EQ(kept.objects[0].prefab, kEnemy);
    EXPECT_EQ(kept.objects[1].prefab_object, 2u);
    const scene_parse_result parsed = parse_scene_toml(write_scene_toml(kept));
    ASSERT_TRUE(parsed.success()) << parsed.error;
    EXPECT_FALSE(parsed.document->objects[0].linked);
    EXPECT_EQ(parsed.document->objects[0].prefab, kEnemy);
    EXPECT_EQ(parsed.document->objects[0].prefab_object, 1u);
    EXPECT_EQ(parsed.document->objects[2].prefab_object, 3u);
  }

  TEST_F(prefab_tests, a_scenes_bytes_keep_which_prefab_an_object_is_of) {
    make_enemy_prefab();
    scene s("Bytes");
    scene_object* top = s.instantiate_prefab(std::string{ kEnemy });
    ASSERT_NE(top, nullptr);

    /// a snapshot, which a play and an undo put back, keeps the link
    const ostd::vector<uint8_t> snapshot = s.capture_snapshot();
    s.cut_loose_from_prefab(top->id);
    EXPECT_TRUE(s.find_object("Enemy")->prefab.empty());
    s.restore_snapshot(snapshot);
    scene_object* again = s.find_object("Enemy");
    ASSERT_NE(again, nullptr);
    EXPECT_EQ(again->prefab, kEnemy);
    EXPECT_EQ(s.find_object(child_named(s, again->id, "Arm"))->prefab_object, 2u);

    /// bytes written before any object was of a prefab are still read
    ostd::vector<uint8_t> old = { 'O', 'S', 'C', 'N' };
    field_codec::write_raw<uint16_t>(1, old);
    field_codec::write_raw<uint16_t>(0, old);
    field_codec::write_raw<uint32_t>(3, old);
    field_codec::write_sized_string("Old", old);
    field_codec::write_sized_string("", old);
    field_codec::write_raw(glm::vec4{ 0.f, 0.f, 0.f, 1.f }, old);
    field_codec::write_raw<uint32_t>(1, old);
    field_codec::write_raw<natural_t>(7, old);
    field_codec::write_raw<natural_t>(0, old);
    field_codec::write_sized_string("Alone", old);
    field_codec::write_raw<uint8_t>(1, old);
    field_codec::write_raw<uint16_t>(0, old);
    field_codec::write_raw<uint16_t>(0, old);
    const scene_parse_result parsed = parse_scene_binary(old);
    ASSERT_TRUE(parsed.success()) << parsed.error;
    ASSERT_EQ(parsed.document->objects.size(), 1u);
    EXPECT_EQ(parsed.document->objects[0].name, "Alone");
    EXPECT_TRUE(parsed.document->objects[0].prefab.empty());

    /// as are bytes written before an object said the id it keeps in its file
    ostd::vector<uint8_t> third = { 'O', 'S', 'C', 'N' };
    field_codec::write_raw<uint16_t>(3, third);
    field_codec::write_raw<uint16_t>(0, third);
    field_codec::write_raw<uint32_t>(4, third);
    field_codec::write_sized_string("Third", third);
    field_codec::write_sized_string("", third);
    field_codec::write_raw(glm::vec4{ 0.f, 0.f, 0.f, 1.f }, third);
    field_codec::write_raw<uint32_t>(1, third);
    field_codec::write_raw<natural_t>(7, third);
    field_codec::write_raw<natural_t>(0, third);
    field_codec::write_sized_string("Alone", third);
    field_codec::write_raw<uint8_t>(1, third);
    field_codec::write_sized_string("", third);
    field_codec::write_raw<natural_t>(0, third);
    field_codec::write_raw<uint16_t>(0, third);
    field_codec::write_raw<uint16_t>(0, third);
    const scene_parse_result of_third = parse_scene_binary(third);
    ASSERT_TRUE(of_third.success()) << of_third.error;
    ASSERT_EQ(of_third.document->objects.size(), 1u);
    EXPECT_EQ(of_third.document->objects[0].kept_id, 0u);
    /// and the id such bytes have is the one the object keeps
    scene of_old("Third");
    instantiate_scene(of_old, *of_third.document, default_codec_services());
    ASSERT_NE(of_old.find_object(std::string_view{ "Alone" }), nullptr);
    EXPECT_EQ(of_old.find_object(std::string_view{ "Alone" })->file_id, 7u);

    /// and bytes of a later kind are refused
    ostd::vector<uint8_t> later = s.capture_snapshot();
    later[4] = 9;
    EXPECT_FALSE(parse_scene_binary(later).success());
  }

  TEST_F(prefab_tests, an_instance_is_cut_loose_and_an_object_is_copied) {
    make_enemy_prefab();
    scene s("Copied");
    scene_object* top = s.instantiate_prefab(std::string{ kEnemy });
    const natural_t arm = child_named(s, top->id, "Arm");

    /// a copy of the top of an instance is an instance, beside it, under another name
    scene_object* copy = s.duplicate_object(top->id);
    ASSERT_NE(copy, nullptr);
    EXPECT_EQ(copy->name, "Enemy 2");
    EXPECT_EQ(copy->prefab, kEnemy);
    const natural_t copied_arm = child_named(s, copy->id, "Arm");
    const natural_t copied_hand = child_named(s, copied_arm, "Hand");
    EXPECT_EQ(s.find_object(copied_hand)->prefab_object, 3u);
    EXPECT_EQ(field_of<natural_t>(s, copy->id, "target"), copied_hand);
    EXPECT_EQ(s.duplicate_object(top->id)->name, "Enemy 3");

    /// a copy of a part of one is plain objects, under the same parent
    scene_object* second_arm = s.duplicate_object(arm);
    ASSERT_NE(second_arm, nullptr);
    EXPECT_EQ(second_arm->name, "Arm 2");
    EXPECT_EQ(s.get_parent(second_arm->id)->id, top->id);
    EXPECT_EQ(second_arm->prefab_object, 0u);
    EXPECT_EQ(s.find_object(child_named(s, second_arm->id, "Hand"))->prefab_object, 0u);
    EXPECT_FLOAT_EQ(s.get_component<physics_component>(second_arm)->settings.mass, 2.f);
    /// and the instance it was copied in is still whole when it is saved
    link_report report = {};
    link_instances(capture_scene(s, default_codec_services()), prefab_of(), &report);
    EXPECT_TRUE(report.cut_loose.empty());

    s.cut_loose_from_prefab(child_named(s, arm, "Hand"));
    EXPECT_TRUE(top->prefab.empty());
    EXPECT_EQ(s.find_object(arm)->prefab_object, 0u);
    EXPECT_EQ(s.prefab_instance_of(arm), nullptr);
    EXPECT_EQ(copy->prefab, kEnemy);
    EXPECT_EQ(s.duplicate_object(s.root_object().id), nullptr);
  }

  TEST_F(prefab_tests, a_copy_and_an_instance_get_a_name_no_object_has) {
    scene s("Names");
    EXPECT_EQ(s.free_object_name("Enemy"), "Enemy");
    const natural_t enemy = s.create_object("Enemy").id;
    EXPECT_EQ(s.free_object_name("Enemy"), "Enemy 2");
    /// a copy of a copy counts on, and does not grow a second number
    scene_object* second = s.duplicate_object(enemy);
    ASSERT_NE(second, nullptr);
    EXPECT_EQ(second->name, "Enemy 2");
    scene_object* third = s.duplicate_object(second->id);
    ASSERT_NE(third, nullptr);
    EXPECT_EQ(third->name, "Enemy 3");
    EXPECT_EQ(s.free_object_name("Enemy 2"), "Enemy 4");
    /// a number that is the whole name, or is not after a space, is part of the name
    s.create_object("7");
    s.create_object("Level2");
    EXPECT_EQ(s.free_object_name("7"), "7 2");
    EXPECT_EQ(s.free_object_name("Level2"), "Level2 2");
  }

  TEST_F(prefab_tests, a_body_under_a_parent_stretched_along_one_axis_is_made_again) {
    scene s("Stretched");
    scene_object& parent = s.create_object("Parent", glm::vec3{ 0.f, 1.f, 0.f });
    scene_object& child = s.create_object("Child", glm::vec3{ 1.7f, 0.15f, 1.7f }, &parent);
    s.get_transform(child.id).local_scale = { 0.55f, 0.55f, 0.55f };
    s.get_transform(child.id).local_rotation_quat = glm::quat{ 0.70710003f, -0.0030853604f, -0.004319476f, 0.7070936f };
    physics_body::settings moving;
    moving.body_type = physics_body::DYNAMIC;
    s.add_component<physics_component>(&child, moving);
    s.get_transform(parent.id).local_scale = { 1.f, 1.f, 17.f };

    /// what a matrix with shear in it is taken apart into is still a rotation
    glm::vec3 position = {};
    glm::vec3 scale = {};
    glm::quat rotation = {};
    decompose_mat4(s.get_world_transform(child.id), position, rotation, scale);
    EXPECT_NEAR(glm::length(rotation), 1.f, 1e-4f);

    /// a copy, and the whole scene put back, each make the body again where it is: this
    ///  stopped the engine, in the physics library's own check of the rotation it was given
    scene_object* copy = s.duplicate_object(parent.id);
    ASSERT_NE(copy, nullptr);
    s.restore_snapshot(s.capture_snapshot());
    EXPECT_NE(s.find_object("Parent 2"), nullptr);
  }

  TEST_F(prefab_tests, what_differs_is_said_field_by_field_and_merged_back) {
    scene s("Fields");
    const natural_t enemy = make_enemy(s);
    scene_object* arm = s.find_object(child_named(s, enemy, "Arm"));
    const component_codec* physics = find_component_codec(std::string_view{ "physics" });
    const component_codec* script = find_component_codec(std::string_view{ "script" });
    const component_codec* placed = find_component_codec(std::string_view{ "transform" });
    ASSERT_NE(physics, nullptr);
    ASSERT_NE(script, nullptr);
    ASSERT_NE(placed, nullptr);
    const auto names_of = [](const component_codec& codec, std::span<const uint8_t> payload) -> ostd::vector<std::string> {
      ostd::vector<std::string> names = {};
      codec.name_fields(payload, names);
      return names;
    };

    /// a number inside a struct inside a component is that number, and not the struct
    const ostd::vector<uint8_t> body_was = physics->capture(s, arm, default_codec_services());
    s.get_component<physics_component>(arm)->settings.mass = 5.f;
    s.get_component<physics_component>(arm)->settings.shape.radius = 0.75f;
    const ostd::vector<uint8_t> body_is = physics->capture(s, arm, default_codec_services());
    const ostd::vector<uint8_t> body_differs = payload_differs(*physics, body_was, body_is);
    EXPECT_EQ(names_of(*physics, body_differs), (ostd::vector<std::string>{ "settings.mass", "settings.shape.radius" }));
    EXPECT_LT(body_differs.size(), body_is.size() / 2);
    EXPECT_TRUE(payload_differs(*physics, body_is, body_is).empty());
    EXPECT_EQ(payload_merge(*physics, body_was, body_differs), body_is);
    EXPECT_EQ(names_of(*physics, physics->only_field(body_differs, "settings.mass")), (ostd::vector<std::string>{ "settings.mass" }));
    EXPECT_TRUE(physics->only_field(body_differs, "settings.friction").empty());
    /// applied, it changes what it names and leaves the rest
    s.get_component<physics_component>(arm)->settings.mass = 1.f;
    s.get_component<physics_component>(arm)->settings.friction = 0.9f;
    physics->apply(s, arm, physics->only_field(body_differs, "settings.mass"), default_codec_services());
    EXPECT_FLOAT_EQ(s.get_component<physics_component>(arm)->settings.mass, 5.f);
    EXPECT_FLOAT_EQ(s.get_component<physics_component>(arm)->settings.friction, 0.9f);

    const ostd::vector<uint8_t> at_was = placed->capture(s, arm, default_codec_services());
    s.get_component<transform>(arm)->local_scale = { 2.f, 2.f, 2.f };
    EXPECT_EQ(names_of(*placed, payload_differs(*placed, at_was, placed->capture(s, arm, default_codec_services()))), (ostd::vector<std::string>{ "local_scale" }));

    /// a script's fields are named by their behavior; an object it names is compared as
    ///  the other side would name it
    scene_object* top = s.find_object(enemy);
    const ostd::vector<uint8_t> script_was = script->capture(s, top, default_codec_services());
    set_field<int32_t>(s, enemy, "whole", behavior_field_kind::INT32, 42);
    const ostd::vector<uint8_t> script_is = script->capture(s, top, default_codec_services());
    const ostd::vector<uint8_t> script_differs = payload_differs(*script, script_was, script_is);
    EXPECT_EQ(names_of(*script, script_differs), (ostd::vector<std::string>{ "FieldsBehavior.whole" }));
    EXPECT_EQ(names_of(*script, script->only_field(script_differs, "FieldsBehavior.whole")), (ostd::vector<std::string>{ "FieldsBehavior.whole" }));
    EXPECT_TRUE(script->only_field(script_differs, "FieldsBehavior.speed").empty());
    EXPECT_EQ(payload_merge(*script, script_was, script_differs), script_is);

    const natural_t hand = child_named(s, arm->id, "Hand");
    const ostd::map<natural_t, natural_t> elsewhere = { { hand, 77 } };
    const ostd::vector<uint8_t> renamed = script->remap_objects(script_is, elsewhere, /*keep_others=*/true);
    EXPECT_EQ(names_of(*script, payload_differs(*script, renamed, script_is)), (ostd::vector<std::string>{ "FieldsBehavior.target" }));
    EXPECT_TRUE(payload_differs(*script, renamed, script_is, &elsewhere).empty());
  }

  TEST_F(prefab_tests, only_the_instances_asked_for_are_linked_and_one_that_lost_its_shape_can_be_left_whole) {
    make_enemy_prefab();
    scene s("Some");
    scene_object* first = s.instantiate_prefab(std::string{ kEnemy });
    scene_object* second = s.instantiate_prefab(std::string{ kEnemy });
    scene_object* handless = s.instantiate_prefab(std::string{ kEnemy });
    s.rename_object(second->id, "Second");
    s.rename_object(handless->id, "Handless");
    s.destroy_object(child_named(s, child_named(s, handless->id, "Arm"), "Hand"));
    const scene_document whole = capture_scene(s, default_codec_services());

    /// the one asked for is a record of what differs; the other keeps every record and its link
    const ostd::set<natural_t> only = { second->id };
    const scene_document some = link_instances(whole, prefab_of(), nullptr, { .only = &only });
    ASSERT_EQ(some.objects.size(), 3u + 1u + 2u);
    EXPECT_FALSE(some.objects[0].linked);
    EXPECT_EQ(some.objects[0].prefab, kEnemy);
    EXPECT_EQ(some.objects[1].prefab_object, 2u);
    EXPECT_TRUE(some.objects[3].linked);
    EXPECT_EQ(some.objects[3].name, "Second");
    /// made whole again it is the document it was
    EXPECT_EQ(write_scene_binary(expand_instances(some, prefab_of())), write_scene_binary(whole));

    /// one that lost its shape is cut loose for a save, and left as it is when asked
    link_report report = {};
    const scene_document for_a_save = link_instances(whole, prefab_of(), &report);
    EXPECT_EQ(report.cut_loose, (ostd::vector<natural_t>{ handless->id }));
    EXPECT_TRUE(for_a_save.objects[2].prefab.empty());
    report = {};
    const scene_document kept = link_instances(whole, prefab_of(), &report, { .keep_misshapen = true });
    EXPECT_TRUE(report.cut_loose.empty());
    ASSERT_EQ(kept.objects.size(), 4u);
    EXPECT_EQ(kept.objects[2].prefab, kEnemy);
    EXPECT_EQ(kept.objects[3].prefab_object, 2u);
    EXPECT_EQ(write_scene_binary(expand_instances(kept, prefab_of())), write_scene_binary(whole));

    /// what the editor asks of an instance in a whole document
    const ostd::map<natural_t, const object_record*> members = instance_members(whole, 0, library.at(std::string{ kEnemy }));
    EXPECT_EQ(members.size(), 3u);
    EXPECT_TRUE(instance_has_shape(library.at(std::string{ kEnemy }), members));
    EXPECT_FALSE(instance_has_shape(library.at(std::string{ kEnemy }), instance_members(whole, 6, library.at(std::string{ kEnemy }))));
  }

  TEST_F(prefab_tests, the_library_reads_a_prefab_once_and_keeps_what_it_was_for_whoever_asks) {
    const filepath folder = std::filesystem::temp_directory_path() / "other-prefab-library-tests";
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder);
    const filepath file = folder / "enemy.oprefab";
    const scene_document& prefab = make_enemy_prefab();
    ASSERT_TRUE(save_scene_document(prefab, file));

    prefab_library read;
    const scene_document* first = read.get(file);
    ASSERT_NE(first, nullptr);
    EXPECT_EQ(first->objects.size(), 3u);
    EXPECT_EQ(read.get(file), first);
    EXPECT_FALSE(read.stale(file));
    EXPECT_FALSE(read.read_stale());
    EXPECT_EQ(read.held(folder / "none.oprefab"), nullptr);
    EXPECT_EQ(read.get(folder / "none.oprefab"), nullptr);

    /// written again, with a hand less: read again when asked, and nothing kept unless asked
    scene_document smaller = prefab;
    smaller.objects.pop_back();
    ASSERT_TRUE(save_scene_document(smaller, file));
    std::filesystem::last_write_time(file, std::filesystem::last_write_time(file) + std::chrono::seconds(5));
    EXPECT_TRUE(read.stale(file));
    EXPECT_EQ(read.held(file)->objects.size(), 3u);
    EXPECT_TRUE(read.read_stale());
    EXPECT_EQ(read.get(file)->objects.size(), 2u);
    EXPECT_TRUE(read.replaced_files().empty());

    /// kept, the oldest is what is held until it is settled, however often it is written
    read.keep_replaced(true);
    read.put(file, prefab);
    smaller.objects.pop_back();
    read.put(file, smaller);
    ASSERT_EQ(read.replaced_files().size(), 1u);
    ASSERT_NE(read.replaced(file), nullptr);
    EXPECT_EQ(read.replaced(file)->objects.size(), 2u);
    EXPECT_EQ(read.get(file)->objects.size(), 1u);
    read.settle(file);
    EXPECT_TRUE(read.replaced_files().empty());
    EXPECT_EQ(read.replaced(file), nullptr);

    /// a file that is not a prefab is none, and is said once
    ASSERT_TRUE(save_scene_document(scene_document{}, file));
    std::filesystem::last_write_time(file, std::filesystem::last_write_time(file) + std::chrono::seconds(10));
    EXPECT_EQ(read.get(file), nullptr);
    std::filesystem::remove_all(folder);
  }

  TEST_F(prefab_tests, a_prefab_is_an_asset_of_a_kind_of_its_own_that_a_scene_reaches) {
    EXPECT_EQ(asset::get_type_from_extension(std::string{ kPrefabTomlExtension }), asset::PREFAB);
    EXPECT_EQ(asset::get_type_from_extension(std::string{ kPrefabBinaryExtension }), asset::PREFAB);
    EXPECT_EQ(get_asset_type_tag_name(asset::PREFAB), "prefab");
    EXPECT_EQ(kAssetTypeNames[static_cast<size_t>(asset::PREFAB)].display_name, "Prefab");
    EXPECT_EQ(asset::get_filesystem_directory(asset::PREFAB), "prefabs");
    EXPECT_TRUE(is_prefab_file_extension(".oprefab"));
    EXPECT_FALSE(is_prefab_file_extension(".oscn"));

    /// a scene reaches the prefab its instance names, in either form, and the path is
    ///  rewritten with the others
    make_enemy_prefab();
    scene s("Reaching");
    s.instantiate_prefab(std::string{ kEnemy });
    const scene_document whole = capture_scene(s, default_codec_services());
    scene_document linked = link_instances(whole, prefab_of());
    for (const scene_document* doc : std::initializer_list<const scene_document*>{ &whole, &linked }) {
      const ostd::vector<component_asset_ref> refs = collect_scene_asset_refs(*doc);
      EXPECT_TRUE(std::ranges::any_of(refs, [](const component_asset_ref& ref) -> bool {
        return ref.path == kEnemy && ref.type == asset::PREFAB;
      }));
    }
    EXPECT_GE(rewrite_scene_asset_refs(linked, [](const std::string& path) -> std::string {
                return path == kEnemy ? "packed/enemy.oprefab" : path;
              }),
              1u);
    EXPECT_EQ(linked.objects[0].prefab, "packed/enemy.oprefab");
  }

  TEST_F(prefab_tests, an_instance_says_none_where_its_prefab_has_an_asset) {
    const std::string text = R"(
[scene]
schema-version = 4
name = "None"

[[objects]]
id = 1
name = "Bare"
prefab = "prefabs/enemy.oprefab"
[objects.components.render]
model_asset_id = ""
)";
    const scene_parse_result parsed = parse_scene_toml(text);
    ASSERT_TRUE(parsed.success()) << parsed.error;
    ASSERT_EQ(parsed.document->objects.size(), 1u);
    EXPECT_TRUE(parsed.document->objects[0].linked);
    ASSERT_EQ(parsed.document->objects[0].components.size(), 1u);
    /// what the text says of the component is the one field, and it is written again
    const std::string again = write_scene_toml(*parsed.document);
    EXPECT_NE(again.find("[objects.components.render]\nmodel_asset_id = \"\"\n"), std::string::npos) << again;
    EXPECT_EQ(again.find("visible"), std::string::npos) << again;
  }

  TEST_F(prefab_tests, a_script_names_an_object_by_the_id_it_keeps_in_what_is_written_for_a_file) {
    scene s("Kept");
    const natural_t enemy_was = make_enemy(s);
    const natural_t hand_file_id = s.find_object(child_named(s, child_named(s, enemy_was, "Arm"), "Hand"))->file_id;

    /// made again, as a stop and an undo make it, the hand has another id and the file's
    s.restore_snapshot(s.capture_snapshot());
    const natural_t enemy = id_of(s, "Enemy");
    const natural_t hand = child_named(s, child_named(s, enemy, "Arm"), "Hand");
    ASSERT_NE(hand, hand_file_id);
    EXPECT_EQ(s.find_object(hand)->file_id, hand_file_id);
    EXPECT_EQ(field_of<natural_t>(s, enemy, "target"), hand);

    scene_document doc = capture_scene(s, default_codec_services());
    const ostd::map<natural_t, natural_t> ids = number_by_kept_ids(doc);
    ASSERT_TRUE(ids.contains(hand));
    EXPECT_EQ(ids.at(hand), hand_file_id);
    const std::string text = write_scene_toml(doc);
    EXPECT_NE(text.find(std::format("target = {{ object = {} }}", hand_file_id)), std::string::npos) << text;

    /// and read from that, the field is the hand
    const scene_parse_result parsed = parse_scene_toml(text);
    ASSERT_TRUE(parsed.success()) << parsed.error;
    scene loaded("Kept Again");
    instantiate_scene(loaded, *parsed.document, default_codec_services());
    const natural_t enemy_again = id_of(loaded, "Enemy");
    const natural_t hand_again = child_named(loaded, child_named(loaded, enemy_again, "Arm"), "Hand");
    EXPECT_EQ(loaded.find_object(hand_again)->file_id, hand_file_id);
    EXPECT_EQ(field_of<natural_t>(loaded, enemy_again, "target"), hand_again);

    /// a prefab is a file of its own: its objects keep no id of the scene they were in
    for (const object_record& record : make_enemy_prefab().objects) {
      EXPECT_EQ(record.kept_id, 0u) << record.name;
    }
  }

}  // namespace other
