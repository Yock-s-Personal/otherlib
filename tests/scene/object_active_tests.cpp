/**
 * \file tests/scene/object_active_tests.cpp
 *
 * an object switched off: what is under it is off with it and keeps its own switch; one made
 * or put under it; hidden is not off; its body out of the world and back at rest; what rested
 * on it; the main camera; what its scripts are told and in what order; saved and read back
 **/
#include <initializer_list>
#include <string>

#include "serialization/component_codec.hpp"
#include "serialization/scene_serializer.hpp"

#include "physics/physics_environment.hpp"
#include "physics_world/physics_body.hpp"
#include "physics_world/physics_world.hpp"
#include "script/scripting_environment.hpp"

#include "object/camera_component.hpp"
#include "object/physics_component.hpp"
#include "object/script_component.hpp"
#include "object/transform.hpp"
#include "scene/object_tags.hpp"
#include "scene/scene.hpp"

#include "scripting/scene_for_bindings.hpp"

#include "other_test.hpp"

namespace other {

  using namespace serialization;

  namespace {

    /// FNV-1a over the notes joined by commas, as the probe sums the ones it holds
    int32_t notes_hash(std::initializer_list<std::string_view> notes) {
      uint32_t hash = 2166136261u;
      bool first = true;
      for (const std::string_view note : notes) {
        if (!first) {
          hash = (hash ^ static_cast<uint8_t>(',')) * 16777619u;
        }
        first = false;
        for (const char c : note) {
          hash = (hash ^ static_cast<uint8_t>(c)) * 16777619u;
        }
      }
      return static_cast<int32_t>(hash);
    }

    size_t times_in(const std::string_view text, const std::string_view part) {
      size_t count = 0;
      for (size_t at = text.find(part); at != std::string_view::npos; at = text.find(part, at + part.size())) {
        ++count;
      }
      return count;
    }

  }  // namespace

  class object_active_tests : public other_test {
   protected:
    bool script_and_physics() const override { return true; }

    void SetUp() override {
      other_test::SetUp();
      env = subsystem<scripting_environment>::get();
      ASSERT_NE(env, nullptr);
      probe("Clear");
    }

    /// the scene a script's own asking goes to, for as long as this lives
    struct bound {
      explicit bound(scene& s) { other::detail::set_scene_for_bindings(&s); }
      ~bound() { other::detail::set_scene_for_bindings(nullptr); }
      bound(const bound&) = delete;
      bound& operator=(const bound&) = delete;
    };

    static void tick(scene& s, const int n = 1) {
      scope<asset_handler> assets = nullptr;
      for (int i = 0; i < n; ++i) {
        s.update(subsystem<physics_environment>::get()->get_fixed_step(), assets);
      }
    }

    static physics_component& body_on(scene& s, scene_object& object, const physics_body::type type) {
      physics_body::settings settings;
      settings.body_type = type;
      return s.add_component<physics_component>(&object, settings);
    }

    static float height(const physics_component& body) {
      return body.body->get_current_position().y;
    }

    static natural_t named(scene& s, const std::string_view name) {
      const scene_object* object = s.find_object(name);
      return object != nullptr ? object->id : 0;
    }

    void record(scene& s, const natural_t id) {
      s.get_component<script_component>(s.find_object(id))->add_behavior("NamedRecorder");
    }

    int32_t probe(const std::string_view method) {
      return env->call_static_dotnet_method<int32_t>("BehaviorProbe", method);
    }

    /// what the recorders were told, in order, since the last time this was asked
    void expect_notes(std::initializer_list<std::string_view> notes) {
      const int32_t count = probe("Count");
      const int32_t hash = probe("Hash");
      if (count != static_cast<int32_t>(notes.size()) || hash != notes_hash(notes)) {
        probe("Say");
        ADD_FAILURE() << "the behaviours were told " << count << " things where " << notes.size() << " were expected, or others: their notes are in this test's log";
      }
      probe("Clear");
    }

    scripting_environment* env = nullptr;
  };

  TEST_F(object_active_tests, what_is_under_an_object_switched_off_is_off_and_keeps_its_own_switch) {
    scene s("Switched");
    scene_object& above = s.create_object("Above");
    scene_object& under = s.create_object("Under", &above);
    const natural_t a = above.id;
    const natural_t b = under.id;
    const natural_t c = s.create_object("Deep", s.find_object(b)).id;
    const natural_t d = s.create_object("Aside").id;
    for (const natural_t id : { a, b, c, d }) {
      EXPECT_TRUE(s.is_active(id));
      EXPECT_TRUE(s.is_active_in_scene(id));
    }

    s.set_object_active(b, false);
    EXPECT_TRUE(s.is_active_in_scene(a));
    EXPECT_FALSE(s.is_active(b));
    EXPECT_FALSE(s.is_active_in_scene(b));
    EXPECT_TRUE(s.is_active(c));
    EXPECT_FALSE(s.is_active_in_scene(c));
    EXPECT_TRUE(s.is_active_in_scene(d));

    s.set_object_active(a, false);
    EXPECT_FALSE(s.is_active_in_scene(a));
    EXPECT_FALSE(s.is_active_in_scene(c));

    /// on again above: what was switched off itself stays off, and so what is under that
    s.set_object_active(a, true);
    EXPECT_TRUE(s.is_active_in_scene(a));
    EXPECT_FALSE(s.is_active(b));
    EXPECT_FALSE(s.is_active_in_scene(b));
    EXPECT_FALSE(s.is_active_in_scene(c));

    s.set_object_active(b, true);
    EXPECT_TRUE(s.is_active_in_scene(b));
    EXPECT_TRUE(s.is_active_in_scene(c));

    /// it is still found, by its name and under its parent
    s.set_object_active(a, false);
    EXPECT_EQ(named(s, "Deep"), c);
    EXPECT_EQ(s.get_children_ids(a).size(), 1u);
  }

  TEST_F(object_active_tests, an_object_made_or_put_under_one_that_is_off_is_off_until_it_is_taken_out) {
    scene s("Put Under");
    const natural_t off = s.create_object("Off").id;
    s.set_object_active(off, false);

    const natural_t made = s.create_object("Made", s.find_object(off)).id;
    EXPECT_TRUE(s.is_active(made));
    EXPECT_FALSE(s.is_active_in_scene(made));

    const natural_t moved = s.create_object("Moved").id;
    EXPECT_TRUE(s.is_active_in_scene(moved));
    ASSERT_TRUE(s.reparent_object(moved, off));
    EXPECT_TRUE(s.is_active(moved));
    EXPECT_FALSE(s.is_active_in_scene(moved));
    ASSERT_TRUE(s.reparent_object(moved, s.root_object().id));
    EXPECT_TRUE(s.is_active_in_scene(moved));

    /// a copy of one that is off is off
    const scene_object* copy = s.duplicate_object(off);
    ASSERT_NE(copy, nullptr);
    EXPECT_FALSE(s.is_active(copy->id));
    ASSERT_EQ(s.get_children_ids(copy->id).size(), 1u);
    EXPECT_TRUE(s.is_active(s.get_children_ids(copy->id)[0]));
    EXPECT_FALSE(s.is_active_in_scene(s.get_children_ids(copy->id)[0]));
  }

  TEST_F(object_active_tests, hidden_hides_what_is_under_it_and_switches_nothing_off) {
    scene s("Hidden");
    const natural_t above = s.create_object("Above").id;
    const natural_t under = s.create_object("Under", s.find_object(above)).id;

    s.set_object_visible(above, false);
    EXPECT_FALSE(s.find_object(above)->visible_in_scene);
    EXPECT_TRUE(s.find_object(under)->visible);
    EXPECT_FALSE(s.find_object(under)->visible_in_scene);
    EXPECT_TRUE(s.is_active_in_scene(above));
    EXPECT_TRUE(s.is_active_in_scene(under));

    s.set_object_visible(above, true);
    EXPECT_TRUE(s.find_object(under)->visible_in_scene);

    /// and off does not hide: the two are told apart when it is on again
    s.set_object_active(above, false);
    EXPECT_TRUE(s.find_object(under)->visible_in_scene);
  }

  TEST_F(object_active_tests, a_body_leaves_the_world_and_comes_back_at_rest_where_its_object_is) {
    scene s("Bodies");
    scene_object& made = s.create_object("faller", glm::vec3(0.f, 100.f, 0.f));
    const natural_t id = made.id;
    physics_component& body = body_on(s, made, physics_body::DYNAMIC);
    s.play();
    tick(s, 30);
    const float fell_to = height(body);
    ASSERT_LT(fell_to, 100.f);
    ASSERT_LT(s.physics()->get_linear_velocity(body.body).y, 0.f);

    s.set_object_active(id, false);
    EXPECT_FALSE(body.body->in_world);
    tick(s, 30);
    EXPECT_FLOAT_EQ(height(body), fell_to);

    /// moved while it is off, it stays where it was put: its body does not pull it back
    s.get_transform(id).local_position = { 5.f, 50.f, 5.f };
    tick(s, 5);
    EXPECT_EQ(s.get_transform(id).local_position, glm::vec3(5.f, 50.f, 5.f));

    s.set_object_active(id, true);
    EXPECT_TRUE(body.body->in_world);
    EXPECT_NEAR(height(body), 50.f, 1e-3f);
    EXPECT_EQ(s.physics()->get_linear_velocity(body.body), glm::vec3(0.f));

    /// and falls from there as it fell at first, from rest
    tick(s, 30);
    EXPECT_NEAR(50.f - height(body), 100.f - fell_to, 0.05f);
    s.stop();
  }

  TEST_F(object_active_tests, a_body_made_on_or_under_what_is_off_is_out_of_the_world) {
    scene s("Made Off");
    scene_object& off = s.create_object("Off");
    const natural_t off_id = off.id;
    s.set_object_active(off_id, false);
    physics_component& own = body_on(s, *s.find_object(off_id), physics_body::DYNAMIC);
    ASSERT_NE(own.body, nullptr);
    EXPECT_FALSE(own.body->in_world);

    scene_object& under = s.create_object("Under", glm::vec3(0.f, 20.f, 0.f), s.find_object(off_id));
    const natural_t under_id = under.id;
    physics_component& below = body_on(s, under, physics_body::DYNAMIC);
    ASSERT_NE(below.body, nullptr);
    EXPECT_FALSE(below.body->in_world);

    s.play();
    tick(s, 20);
    EXPECT_FLOAT_EQ(height(*s.try_get_component<physics_component>(under_id)), 20.f);

    s.set_object_active(off_id, true);
    EXPECT_TRUE(s.try_get_component<physics_component>(off_id)->body->in_world);
    EXPECT_TRUE(s.try_get_component<physics_component>(under_id)->body->in_world);
    tick(s, 20);
    EXPECT_LT(height(*s.try_get_component<physics_component>(under_id)), 20.f);
    s.stop();
  }

  TEST_F(object_active_tests, what_rested_on_a_body_that_is_switched_off_falls) {
    scene s("Rested");
    scene_object& floor = s.create_object("floor", glm::vec3(0.f, 0.f, 0.f));
    const natural_t floor_id = floor.id;
    body_on(s, floor, physics_body::STATIC);
    scene_object& box = s.create_object("box", glm::vec3(0.f, 2.f, 0.f));
    const natural_t box_id = box.id;
    body_on(s, box, physics_body::DYNAMIC);

    s.play();
    /// long enough to land, to come to rest and to be put to sleep
    tick(s, 300);
    const float rested_at = height(*s.try_get_component<physics_component>(box_id));
    ASSERT_GT(rested_at, 0.f);
    tick(s, 60);
    ASSERT_NEAR(height(*s.try_get_component<physics_component>(box_id)), rested_at, 1e-3f);

    s.set_object_active(floor_id, false);
    tick(s, 60);
    EXPECT_LT(height(*s.try_get_component<physics_component>(box_id)), rested_at - 0.5f);

    /// the floor back, the box is not held by where the floor was: it is under it by now
    s.stop();
  }

  TEST_F(object_active_tests, the_main_camera_is_not_one_that_is_off) {
    scene s("Seen From");
    const natural_t rig = s.create_object("rig").id;
    scene_object& eye = s.create_object("eye", s.find_object(rig));
    const natural_t eye_id = eye.id;
    s.add_component<camera_component>(&eye);
    ASSERT_TRUE(s.add_object_tag(eye_id, object_tags::kMainCamera));
    const camera* seen_from = s.get_primary_camera();
    ASSERT_NE(seen_from, nullptr);

    s.set_object_active(eye_id, false);
    EXPECT_EQ(s.get_primary_camera(), nullptr);
    s.set_object_active(eye_id, true);
    EXPECT_EQ(s.get_primary_camera(), seen_from);

    s.set_object_active(rig, false);
    EXPECT_EQ(s.get_primary_camera(), nullptr);
    s.set_object_active(rig, true);
    EXPECT_EQ(s.get_primary_camera(), seen_from);
  }

  TEST_F(object_active_tests, scripts_are_told_when_their_object_goes_off_and_on_each_after_the_one_above_it) {
    scene s("Told");
    const bound asked(s);
    const natural_t above = s.create_object("Above", glm::vec3(1.f, 2.f, 3.f)).id;
    /// made under another, an object is placed from it
    const natural_t under = s.create_object("Under", glm::vec3(0.f, 1.f, 0.f), s.find_object(above)).id;
    const natural_t apart = s.create_object("Apart", glm::vec3(0.f, 2.f, 0.f), s.find_object(above)).id;
    record(s, above);
    record(s, under);
    /// one switched off before it is given a behaviour is still told it is awake
    s.set_object_active(apart, false);
    record(s, apart);
    expect_notes({ "Above awake at 1 2 3", "Under awake at 1 3 3", "Apart awake at 1 4 3" });

    /// play begins the two that are on, and nothing of the one that is off
    s.play();
    EXPECT_EQ(probe("Count"), 2);
    probe("Clear");
    tick(s);
    /// a start and an update each
    EXPECT_EQ(probe("Count"), 4);
    probe("Clear");

    s.set_object_active(above, false);
    expect_notes({ "Above disable", "Under disable" });
    tick(s, 3);
    expect_notes({});
    /// the same asked again tells nobody anything
    s.set_object_active(above, false);
    expect_notes({});

    s.set_object_active(above, true);
    expect_notes({ "Above enable", "Under enable" });
    tick(s);
    /// each begins again, as a behaviour that is enabled again does
    EXPECT_EQ(probe("Count"), 4);
    probe("Clear");

    /// the one that was off from the first begins when it is switched on
    s.set_object_active(apart, true);
    expect_notes({ "Apart enable" });
    tick(s);
    EXPECT_EQ(probe("Count"), 4);
    probe("Clear");

    /// off under one that is off, and on again: nothing is told until all above it are on
    s.set_object_active(above, false);
    expect_notes({ "Above disable", "Under disable", "Apart disable" });
    s.set_object_active(under, false);
    s.set_object_active(under, true);
    expect_notes({});

    s.stop();
    /// what was off is not told it stops
    expect_notes({});
    /// and stop puts the switches back as they were before play
    EXPECT_TRUE(s.is_active(named(s, "Above")));
    EXPECT_FALSE(s.is_active(named(s, "Apart")));
    EXPECT_TRUE(s.is_active_in_scene(named(s, "Under")));
  }

  TEST_F(object_active_tests, the_switch_is_saved_with_the_scene_and_read_back) {
    scene s("Saved");
    const natural_t above = s.create_object("Above").id;
    s.create_object("Under", s.find_object(above));
    const natural_t aside = s.create_object("Aside").id;
    s.create_object("On");
    s.set_object_active(above, false);
    s.set_object_active(aside, false);
    s.set_object_visible(aside, false);

    const scene_document doc = capture_scene(s, default_codec_services());

    /// in a text only what is off says so
    const std::string text = write_scene_toml(doc);
    EXPECT_EQ(times_in(text, "active = false"), 2u) << text;
    EXPECT_EQ(times_in(text, "active = true"), 0u) << text;

    const auto as_saved = [](scene& loaded) {
      EXPECT_FALSE(loaded.is_active(named(loaded, "Above")));
      EXPECT_TRUE(loaded.is_active(named(loaded, "Under")));
      EXPECT_FALSE(loaded.is_active_in_scene(named(loaded, "Under")));
      EXPECT_FALSE(loaded.is_active(named(loaded, "Aside")));
      EXPECT_FALSE(loaded.find_object(std::string_view{ "Aside" })->visible);
      EXPECT_TRUE(loaded.is_active_in_scene(named(loaded, "On")));
      EXPECT_TRUE(loaded.find_object(std::string_view{ "On" })->visible);
    };

    const scene_parse_result from_text = parse_scene_toml(text);
    ASSERT_TRUE(from_text.success()) << from_text.error;
    scene of_text("From Text");
    instantiate_scene(of_text, *from_text.document, default_codec_services());
    as_saved(of_text);

    const scene_parse_result from_bytes = parse_scene_binary(write_scene_binary(doc));
    ASSERT_TRUE(from_bytes.success()) << from_bytes.error;
    scene of_bytes("From Bytes");
    instantiate_scene(of_bytes, *from_bytes.document, default_codec_services());
    as_saved(of_bytes);
  }

}  // namespace other
