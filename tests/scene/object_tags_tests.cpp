/**
 * \file tests/scene/object_tags_tests.cpp
 *
 * what a tag asks of its object and its scene: a tag with no rule on anything, the main
 * camera's and the sun's rules, a tag given by itself and taken off by itself, a scene that
 * is loaded left as it was saved, a rule for a tag of one's own, and what a script is told
 **/
#include <algorithm>
#include <string>

#include "serialization/scene_serializer.hpp"

#include "object/camera_component.hpp"
#include "object/light_component.hpp"
#include "object/physics_component.hpp"
#include "scene/object_tags.hpp"
#include "scene/scene.hpp"

#include "scripting/dotnet_bindings/scene_bindings.hpp"
#include "scripting/other_abi.hpp"

#include "other_test.hpp"

namespace other {

  class object_tags_tests : public other_test {
   protected:
    bool script_and_physics() const override { return true; }

    /// a scene the bindings act on for as long as it lives
    struct bound_scene {
      scene s{ "Tagged Scene" };

      bound_scene() { detail::set_scene_for_bindings(&s); }
      ~bound_scene() { detail::set_scene_for_bindings(nullptr); }
      bound_scene(const bound_scene&) = delete;
      bound_scene& operator=(const bound_scene&) = delete;
    };

    static uint64_t kind(const std::string& native_name) { return FNV(native_name); }

    static bool has(scene& s, const scene_object& object, const std::string_view tag) { return s.object_has_tag(object.id, tag); }
  };

  TEST_F(object_tags_tests, a_tag_with_no_rule_goes_on_anything_any_number_of_times_and_once_on_each) {
    bound_scene bound;
    scene& s = bound.s;
    scene_object& first = s.create_object("first");
    scene_object& second = s.create_object("second");

    EXPECT_EQ(s.can_tag_object(first.id, "enemy"), tag_answer::YES);
    EXPECT_TRUE(s.why_not_tag(first.id, "enemy").empty());
    EXPECT_TRUE(s.add_object_tag(first.id, "enemy"));
    EXPECT_TRUE(s.add_object_tag(second.id, "enemy"));
    EXPECT_TRUE(s.add_object_tag(second.id, "a tag with spaces"));
    EXPECT_EQ(s.count_objects_with_tag("enemy"), 2u);

    /// the same tag again is the tag it has
    EXPECT_EQ(s.can_tag_object(first.id, "enemy"), tag_answer::HAS_IT);
    EXPECT_TRUE(s.add_object_tag(first.id, "enemy"));
    EXPECT_EQ(s.get_object_tags(first.id), (ostd::vector<std::string>{ "enemy" }));
    EXPECT_EQ(s.tags_in_use(), (ostd::vector<std::string>{ "enemy", "a tag with spaces" }));

    /// what is nothing a tag can be
    for (const std::string& bad : { std::string{}, std::string{ " led" }, std::string{ "trailed " }, std::string{ "two\nlines" }, std::string(object_tags::kLongestName + 1, 'x') }) {
      EXPECT_EQ(s.can_tag_object(first.id, bad), tag_answer::NOT_A_TAG) << '[' << bad << ']';
      EXPECT_FALSE(s.add_object_tag(first.id, bad));
      EXPECT_FALSE(s.why_not_tag(first.id, bad).empty());
    }
    EXPECT_TRUE(s.add_object_tag(first.id, std::string(object_tags::kLongestName, 'x')));

    s.remove_object_tag(first.id, "enemy");
    EXPECT_FALSE(has(s, first, "enemy"));
    EXPECT_EQ(s.count_objects_with_tag("enemy"), 1u);
  }

  TEST_F(object_tags_tests, the_main_camera_needs_a_camera_and_one_object_has_it) {
    bound_scene bound;
    scene& s = bound.s;
    scene_object& plain = s.create_object("plain");
    scene_object& seen_from = s.create_object("seen from");
    scene_object& another = s.create_object("another");

    EXPECT_EQ(s.can_tag_object(plain.id, object_tags::kMainCamera), tag_answer::DOES_NOT_FIT);
    EXPECT_EQ(s.why_not_tag(plain.id, object_tags::kMainCamera), "It needs a camera.");
    EXPECT_FALSE(s.add_object_tag(plain.id, object_tags::kMainCamera));
    EXPECT_FALSE(has(s, plain, object_tags::kMainCamera));
    EXPECT_EQ(s.get_primary_camera(), nullptr);

    /// a component added by code brings no tag: only what a script or the editor adds does
    s.add_component<camera_component>(&seen_from);
    s.add_component<camera_component>(&another);
    EXPECT_FALSE(has(s, seen_from, object_tags::kMainCamera));
    EXPECT_EQ(s.can_tag_object(seen_from.id, object_tags::kMainCamera), tag_answer::YES);
    EXPECT_TRUE(s.add_object_tag(seen_from.id, object_tags::kMainCamera));
    EXPECT_EQ(s.get_primary_camera(), &s.get_component<camera_component>(&seen_from)->camera);

    EXPECT_EQ(s.can_tag_object(another.id, object_tags::kMainCamera), tag_answer::TOO_MANY);
    EXPECT_EQ(s.why_not_tag(another.id, object_tags::kMainCamera), "Only one object can have it, and 'seen from' does.");
    EXPECT_FALSE(s.add_object_tag(another.id, object_tags::kMainCamera));
    EXPECT_EQ(s.count_objects_with_tag(object_tags::kMainCamera), 1u);

    /// taken off the one, it can go on the other
    s.remove_object_tag(seen_from.id, object_tags::kMainCamera);
    EXPECT_TRUE(s.add_object_tag(another.id, object_tags::kMainCamera));
    EXPECT_EQ(s.get_primary_camera(), &s.get_component<camera_component>(&another)->camera);
  }

  TEST_F(object_tags_tests, a_camera_added_to_a_scene_with_none_is_the_main_camera_and_loses_the_tag_with_the_camera) {
    bound_scene bound;
    scene& s = bound.s;
    scene_object& first = s.create_object("first");
    scene_object& second = s.create_object("second");
    scene_object& third = s.create_object("third");
    ASSERT_TRUE(s.add_object_tag(first.id, "mine"));

    /// added as the Object Editor's list and a script add it
    ASSERT_TRUE(abi::oe_add_component(first.id, kind("camera_component")));
    EXPECT_TRUE(has(s, first, object_tags::kMainCamera));
    ASSERT_NE(s.get_primary_camera(), nullptr);

    /// the scene has its main camera: the next camera is only a camera
    ASSERT_TRUE(abi::oe_add_component(second.id, kind("camera_component")));
    EXPECT_FALSE(has(s, second, object_tags::kMainCamera));
    /// and a component that is no camera brings nothing
    ASSERT_TRUE(abi::oe_add_component(third.id, kind("point_light_component")));
    EXPECT_TRUE(s.get_object_tags(third.id).empty());

    /// the camera taken off, the tag that needed it goes; its own tag stays
    ASSERT_TRUE(abi::oe_remove_component(first.id, kind("camera_component")));
    EXPECT_FALSE(has(s, first, object_tags::kMainCamera));
    EXPECT_TRUE(has(s, first, "mine"));
    EXPECT_EQ(s.count_objects_with_tag(object_tags::kMainCamera), 0u);
    /// a camera that was there is not made the main one behind anyone's back
    EXPECT_FALSE(has(s, second, object_tags::kMainCamera));

    /// with none again, the next one added is
    ASSERT_TRUE(abi::oe_add_component(third.id, kind("camera_component")));
    EXPECT_TRUE(has(s, third, object_tags::kMainCamera));
    EXPECT_EQ(s.get_primary_camera(), &s.get_component<camera_component>(&third)->camera);
  }

  TEST_F(object_tags_tests, the_sun_needs_a_directional_light_and_is_not_given_by_itself) {
    bound_scene bound;
    scene& s = bound.s;
    scene_object& lamp = s.create_object("lamp");
    scene_object& other_lamp = s.create_object("other lamp");

    EXPECT_EQ(s.can_tag_object(lamp.id, object_tags::kSun), tag_answer::DOES_NOT_FIT);
    EXPECT_EQ(s.why_not_tag(lamp.id, object_tags::kSun), "It needs a directional light.");
    ASSERT_TRUE(abi::oe_add_component(lamp.id, kind("direction_light_component")));
    EXPECT_FALSE(has(s, lamp, object_tags::kSun));
    EXPECT_TRUE(s.add_object_tag(lamp.id, object_tags::kSun));

    ASSERT_TRUE(abi::oe_add_component(other_lamp.id, kind("direction_light_component")));
    EXPECT_EQ(s.can_tag_object(other_lamp.id, object_tags::kSun), tag_answer::TOO_MANY);
    ASSERT_TRUE(abi::oe_remove_component(lamp.id, kind("direction_light_component")));
    EXPECT_FALSE(has(s, lamp, object_tags::kSun));
    EXPECT_EQ(s.can_tag_object(other_lamp.id, object_tags::kSun), tag_answer::YES);
  }

  TEST_F(object_tags_tests, a_scene_that_is_loaded_is_as_it_was_saved) {
    using namespace serialization;
    bound_scene bound;
    scene& s = bound.s;
    /// what no rule would let be made: the tag on an object with no camera, and on two
    scene_object& bare = s.create_object("bare");
    scene_object& seen_from = s.create_object("seen from");
    s.add_component<camera_component>(&seen_from);
    s.restore_object_tag(bare.id, object_tags::kMainCamera);
    s.restore_object_tag(seen_from.id, object_tags::kMainCamera);
    s.restore_object_tag(seen_from.id, object_tags::kMainCamera);
    s.restore_object_tag(seen_from.id, "mine");
    EXPECT_EQ(s.get_object_tags(seen_from.id), (ostd::vector<std::string>{ "main-camera", "mine" }));

    const std::string text = write_scene_toml(capture_scene(s, default_codec_services()));
    const scene_parse_result parsed = parse_scene_toml(text);
    ASSERT_TRUE(parsed.success()) << parsed.error;
    scene loaded("Loaded");
    instantiate_scene(loaded, *parsed.document, default_codec_services());
    ASSERT_NE(loaded.find_object("bare"), nullptr);
    ASSERT_NE(loaded.find_object("seen from"), nullptr);
    EXPECT_EQ(loaded.get_object_tags(loaded.find_object("bare")->id), (ostd::vector<std::string>{ "main-camera" }));
    EXPECT_EQ(loaded.get_object_tags(loaded.find_object("seen from")->id), (ostd::vector<std::string>{ "main-camera", "mine" }));
    EXPECT_EQ(loaded.count_objects_with_tag(object_tags::kMainCamera), 2u);
  }

  TEST_F(object_tags_tests, a_tag_of_ones_own_can_have_a_rule) {
    object_tags::set_rule({
      .name = "tested-carrier",
      .says = "For the tests: what carries a thing.",
      .needs = "a body",
      .fits = +[](const scene& in, natural_t object) -> bool { return in.has_component<physics_component>(object); },
      .most = 2,
      .given = true,
    });
    const tag_rule* rule = object_tags::rule_of("tested-carrier");
    ASSERT_NE(rule, nullptr);
    EXPECT_EQ(rule->most, 2u);
    EXPECT_EQ(object_tags::rule_of("no-such-rule"), nullptr);
    /// the engine's own come first
    ASSERT_GE(object_tags::rules().size(), 3u);
    EXPECT_EQ(object_tags::rules()[0].name, object_tags::kMainCamera);
    EXPECT_EQ(object_tags::rules()[1].name, object_tags::kSun);

    bound_scene bound;
    scene& s = bound.s;
    scene_object& a = s.create_object("a");
    scene_object& b = s.create_object("b");
    scene_object& c = s.create_object("c");
    EXPECT_EQ(s.why_not_tag(a.id, "tested-carrier"), "It needs a body.");

    /// given to the first that comes to fit it, and to that one alone
    ASSERT_TRUE(abi::oe_add_component(a.id, kind("physics_component")));
    ASSERT_TRUE(abi::oe_add_component(b.id, kind("physics_component")));
    ASSERT_TRUE(abi::oe_add_component(c.id, kind("physics_component")));
    EXPECT_TRUE(has(s, a, "tested-carrier"));
    EXPECT_FALSE(has(s, b, "tested-carrier"));

    /// two can have it, and not three
    EXPECT_TRUE(s.add_object_tag(b.id, "tested-carrier"));
    EXPECT_EQ(s.can_tag_object(c.id, "tested-carrier"), tag_answer::TOO_MANY);
    EXPECT_EQ(s.why_not_tag(c.id, "tested-carrier"), "Only 2 objects can have it, and 2 do.");

    /// a rule given again takes the place of the one it had
    object_tags::set_rule({ .name = "tested-carrier", .says = "For the tests." });
    EXPECT_EQ(s.can_tag_object(c.id, "tested-carrier"), tag_answer::YES);
    EXPECT_EQ(object_tags::rule_of("tested-carrier")->most, 0u);
  }

  TEST_F(object_tags_tests, a_script_is_told_an_objects_tags_and_why_one_cannot_be_added) {
    bound_scene bound;
    scene& s = bound.s;
    scene_object& object = s.create_object("object");
    scene_object& seen_from = s.create_object("seen from");
    ASSERT_TRUE(abi::oe_add_component(seen_from.id, kind("camera_component")));

    EXPECT_TRUE(bindings::native_scene_add_object_tag(object.id, "enemy"));
    EXPECT_TRUE(bindings::native_scene_add_object_tag(object.id, "armed"));
    EXPECT_FALSE(bindings::native_scene_add_object_tag(object.id, "main-camera"));
    EXPECT_FALSE(bindings::native_scene_add_object_tag(0xDEAD, "enemy"));

    char text[512] = {};
    EXPECT_EQ(bindings::native_scene_object_tags(object.id, text, sizeof(text)), 11);
    EXPECT_STREQ(text, "enemy\narmed");
    /// its size is said and nothing written where it does not fit with its end
    char too_small[11];
    std::ranges::fill(too_small, '#');
    EXPECT_EQ(bindings::native_scene_object_tags(object.id, too_small, sizeof(too_small)), 11);
    EXPECT_EQ(too_small[0], '#');
    EXPECT_EQ(bindings::native_scene_object_tags(0xDEAD, text, sizeof(text)), 0);

    char why[256] = {};
    EXPECT_EQ(bindings::native_scene_can_tag_object(object.id, "main-camera", why, sizeof(why)), static_cast<uint32_t>(tag_answer::DOES_NOT_FIT));
    EXPECT_STREQ(why, "It needs a camera.");
    EXPECT_EQ(bindings::native_scene_can_tag_object(object.id, "enemy", why, sizeof(why)), static_cast<uint32_t>(tag_answer::HAS_IT));
    EXPECT_EQ(bindings::native_scene_can_tag_object(object.id, "friend", why, sizeof(why)), static_cast<uint32_t>(tag_answer::YES));
    EXPECT_STREQ(why, "");
    EXPECT_EQ(bindings::native_scene_can_tag_object(0xDEAD, "friend", why, sizeof(why)), static_cast<uint32_t>(tag_answer::NOT_A_TAG));

    /// the tags there are to choose: those with a rule, then those the scene uses
    char known[2048] = {};
    const int32_t size = bindings::native_scene_known_tags(known, sizeof(known));
    ASSERT_GT(size, 0);
    ASSERT_LT(size, static_cast<int32_t>(sizeof(known)));
    const std::string lines{ known };
    EXPECT_EQ(lines.find("main-camera\t1\tThe camera the scene is seen through."), 0u);
    EXPECT_NE(lines.find("\nsun\t1\t"), std::string::npos);
    EXPECT_NE(lines.find("\nenemy\t0\t"), std::string::npos);
    EXPECT_NE(lines.find("\narmed\t0\t"), std::string::npos);
    /// one with a rule is said once, though the scene uses it
    EXPECT_EQ(lines.find("main-camera"), lines.rfind("main-camera"));
  }

}  // namespace other
