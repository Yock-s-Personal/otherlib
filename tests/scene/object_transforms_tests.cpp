/**
 * \file tests/scene/object_transforms_tests.cpp
 *
 * an object's place in the world, against matrices the test works out for itself: an object
 * three deep with a turn and a scale on each; a place and a turn set in the world and read
 * back; a point and a direction carried in and out; look at; moved by and turned by
 **/
#include <cmath>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include "object/transform.hpp"
#include "scene/object_transforms.hpp"
#include "scene/scene.hpp"

#include "other_test.hpp"

namespace other {
  namespace {

    constexpr float kNear = 1e-4f;

    glm::mat4 matrix_of(const glm::vec3& position, const glm::quat& rotation, const glm::vec3& scale) {
      return glm::translate(glm::mat4(1.f), position) * glm::mat4_cast(rotation) * glm::scale(glm::mat4(1.f), scale);
    }

    ::testing::AssertionResult close_to(const glm::vec3& got, const glm::vec3& wanted) {
      if (glm::length(got - wanted) <= kNear * std::max(1.f, glm::length(wanted))) {
        return ::testing::AssertionSuccess();
      }
      return ::testing::AssertionFailure() << "[" << got.x << ", " << got.y << ", " << got.z << "] where [" << wanted.x << ", " << wanted.y << ", " << wanted.z << "] was wanted";
    }

    /// the same turn: a quaternion and the one with every sign changed turn alike
    ::testing::AssertionResult same_turn(const glm::quat& got, const glm::quat& wanted) {
      if (std::abs(glm::dot(got, wanted)) >= 1.f - kNear) {
        return ::testing::AssertionSuccess();
      }
      return ::testing::AssertionFailure() << "(" << got.w << ", " << got.x << ", " << got.y << ", " << got.z << ") where (" << wanted.w << ", " << wanted.x << ", " << wanted.y << ", " << wanted.z << ") was wanted";
    }

  }  // namespace

  class object_transforms_tests : public other_test {
   protected:
    bool script_and_physics() const override { return true; }

    /// a top, a middle under it and a leaf under that, each placed, turned and sized. the
    ///  two above the leaf are sized alike along every axis, so nothing under them is sheared
    struct three_deep {
      scene s{ "Three Deep" };
      natural_t top = 0;
      natural_t middle = 0;
      natural_t leaf = 0;

      const glm::quat top_turn = glm::angleAxis(glm::radians(90.f), glm::vec3(0.f, 1.f, 0.f));
      const glm::quat middle_turn = glm::angleAxis(glm::radians(-35.f), glm::normalize(glm::vec3(1.f, 0.f, 1.f)));
      const glm::quat leaf_turn = glm::angleAxis(glm::radians(120.f), glm::normalize(glm::vec3(1.f, 2.f, -1.f)));
      const glm::mat4 top_matrix = matrix_of({ 10.f, 0.f, -4.f }, top_turn, glm::vec3(2.f));
      const glm::mat4 middle_matrix = matrix_of({ 0.f, 3.f, 1.f }, middle_turn, glm::vec3(0.5f));
      const glm::mat4 leaf_matrix = matrix_of({ -2.f, 1.f, 5.f }, leaf_turn, { 1.f, 2.f, 3.f });

      three_deep() {
        scene_object& a = s.create_object("Top");
        scene_object& b = s.create_object("Middle", &a);
        scene_object& c = s.create_object("Leaf", &b);
        top = a.id;
        middle = b.id;
        leaf = c.id;
        s.get_transform(top) = transform({ 10.f, 0.f, -4.f }, top_turn, glm::vec3(2.f));
        s.get_transform(middle) = transform({ 0.f, 3.f, 1.f }, middle_turn, glm::vec3(0.5f));
        s.get_transform(leaf) = transform({ -2.f, 1.f, 5.f }, leaf_turn, { 1.f, 2.f, 3.f });
      }

      glm::mat4 world() const { return top_matrix * middle_matrix * leaf_matrix; }
      glm::mat4 above() const { return top_matrix * middle_matrix; }
      glm::quat turn() const { return top_turn * middle_turn * leaf_turn; }
    };
  };

  TEST_F(object_transforms_tests, a_place_a_turn_and_a_scale_in_the_world_are_those_of_the_matrix) {
    three_deep at;
    const glm::mat4 world = at.world();

    EXPECT_TRUE(close_to(object_transforms::world_position(at.s, at.leaf), glm::vec3(world[3])));
    EXPECT_TRUE(close_to(object_transforms::world_scale(at.s, at.leaf), glm::vec3(1.f, 2.f, 3.f)));
    EXPECT_TRUE(same_turn(object_transforms::world_rotation(at.s, at.leaf), at.turn()));

    /// forward is +z, right +x and up +y, as the object stands in the world
    EXPECT_TRUE(close_to(object_transforms::forward(at.s, at.leaf), glm::normalize(glm::vec3(world[2]))));
    EXPECT_TRUE(close_to(object_transforms::right(at.s, at.leaf), glm::normalize(glm::vec3(world[0]))));
    EXPECT_TRUE(close_to(object_transforms::up(at.s, at.leaf), glm::normalize(glm::vec3(world[1]))));

    /// one with nothing above it is where its own transform has it
    EXPECT_TRUE(close_to(object_transforms::world_position(at.s, at.top), { 10.f, 0.f, -4.f }));
    EXPECT_TRUE(close_to(object_transforms::forward(at.s, at.top), { 1.f, 0.f, 0.f }));
    EXPECT_TRUE(close_to(object_transforms::right(at.s, at.top), { 0.f, 0.f, -1.f }));
    EXPECT_TRUE(close_to(object_transforms::world_scale(at.s, at.middle), glm::vec3(1.f)));
  }

  TEST_F(object_transforms_tests, a_point_is_placed_turned_and_sized_and_a_direction_is_only_turned) {
    three_deep at;
    const glm::mat4 world = at.world();
    const glm::vec3 point = { 0.5f, -2.f, 4.f };
    const glm::vec3 in_world = glm::vec3(world * glm::vec4(point, 1.f));

    EXPECT_TRUE(close_to(object_transforms::point_to_world(at.s, at.leaf, point), in_world));
    EXPECT_TRUE(close_to(object_transforms::point_to_local(at.s, at.leaf, in_world), point));
    EXPECT_TRUE(close_to(object_transforms::point_to_world(at.s, at.leaf, glm::vec3(0.f)), glm::vec3(world[3])));

    const glm::vec3 direction = { 3.f, 0.f, -4.f };
    const glm::vec3 turned = at.turn() * direction;
    EXPECT_TRUE(close_to(object_transforms::direction_to_world(at.s, at.leaf, direction), turned));
    EXPECT_NEAR(glm::length(object_transforms::direction_to_world(at.s, at.leaf, direction)), 5.f, kNear);
    EXPECT_TRUE(close_to(object_transforms::direction_to_local(at.s, at.leaf, turned), direction));
  }

  TEST_F(object_transforms_tests, a_place_and_a_turn_set_in_the_world_are_read_back_under_any_parent) {
    three_deep at;
    const glm::vec3 place = { 7.f, -3.f, 12.f };
    object_transforms::set_world_position(at.s, at.leaf, place);
    EXPECT_TRUE(close_to(object_transforms::world_position(at.s, at.leaf), place));
    /// what it keeps is its place under its parent, which the test works out the other way
    EXPECT_TRUE(close_to(at.s.get_transform(at.leaf).local_position, glm::vec3(glm::inverse(at.above()) * glm::vec4(place, 1.f))));
    /// and its turn and its size are left
    EXPECT_TRUE(same_turn(object_transforms::world_rotation(at.s, at.leaf), at.turn()));
    EXPECT_TRUE(close_to(at.s.get_transform(at.leaf).local_scale, { 1.f, 2.f, 3.f }));

    const glm::quat turn = glm::angleAxis(glm::radians(50.f), glm::normalize(glm::vec3(-1.f, 4.f, 2.f)));
    object_transforms::set_world_rotation(at.s, at.leaf, turn);
    EXPECT_TRUE(same_turn(object_transforms::world_rotation(at.s, at.leaf), turn));
    EXPECT_TRUE(same_turn(at.s.get_transform(at.leaf).local_rotation_quat, glm::inverse(at.top_turn * at.middle_turn) * turn));
    EXPECT_TRUE(close_to(object_transforms::world_position(at.s, at.leaf), place));

    /// the ones above it were not moved by either
    EXPECT_TRUE(close_to(object_transforms::world_position(at.s, at.middle), glm::vec3(at.above()[3])));

    object_transforms::set_world_position(at.s, at.top, { 1.f, 2.f, 3.f });
    EXPECT_TRUE(close_to(at.s.get_transform(at.top).local_position, { 1.f, 2.f, 3.f }));
  }

  TEST_F(object_transforms_tests, look_at_turns_forward_to_the_point_with_up_as_near_as_it_can_be) {
    EXPECT_TRUE(same_turn(object_transforms::look_rotation({ 0.f, 0.f, 3.f }, { 0.f, 1.f, 0.f }), glm::quat(1.f, 0.f, 0.f, 0.f)));
    const glm::quat to_x = object_transforms::look_rotation({ 2.f, 0.f, 0.f }, { 0.f, 1.f, 0.f });
    EXPECT_TRUE(close_to(to_x * glm::vec3(0.f, 0.f, 1.f), { 1.f, 0.f, 0.f }));
    EXPECT_TRUE(close_to(to_x * glm::vec3(0.f, 1.f, 0.f), { 0.f, 1.f, 0.f }));
    EXPECT_TRUE(close_to(to_x * glm::vec3(1.f, 0.f, 0.f), { 0.f, 0.f, -1.f }));
    /// no forward: no turn
    EXPECT_TRUE(same_turn(object_transforms::look_rotation(glm::vec3(0.f), { 0.f, 1.f, 0.f }), glm::quat(1.f, 0.f, 0.f, 0.f)));

    three_deep at;
    const glm::vec3 from = object_transforms::world_position(at.s, at.leaf);
    const glm::vec3 target = { 3.f, 9.f, -7.f };
    const glm::vec3 up = { 0.f, 1.f, 0.f };
    object_transforms::look_at(at.s, at.leaf, target, up);
    EXPECT_TRUE(close_to(object_transforms::forward(at.s, at.leaf), glm::normalize(target - from)));
    EXPECT_NEAR(glm::dot(object_transforms::right(at.s, at.leaf), up), 0.f, kNear);
    EXPECT_GT(glm::dot(object_transforms::up(at.s, at.leaf), up), 0.f);
    EXPECT_TRUE(close_to(object_transforms::world_position(at.s, at.leaf), from));

    /// another up rolls it about the same forward
    object_transforms::look_at(at.s, at.leaf, target, { 1.f, 0.f, 0.f });
    EXPECT_TRUE(close_to(object_transforms::forward(at.s, at.leaf), glm::normalize(target - from)));
    EXPECT_NEAR(glm::dot(object_transforms::right(at.s, at.leaf), glm::vec3(1.f, 0.f, 0.f)), 0.f, kNear);
    EXPECT_GT(glm::dot(object_transforms::up(at.s, at.leaf), glm::vec3(1.f, 0.f, 0.f)), 0.f);

    /// an up along the forward says nothing, and it still looks at the point
    object_transforms::look_at(at.s, at.leaf, from + glm::vec3(0.f, 5.f, 0.f), up);
    EXPECT_TRUE(close_to(object_transforms::forward(at.s, at.leaf), { 0.f, 1.f, 0.f }));

    /// one at the point is left as it is
    const glm::quat before = object_transforms::world_rotation(at.s, at.leaf);
    object_transforms::look_at(at.s, at.leaf, from, up);
    EXPECT_TRUE(same_turn(object_transforms::world_rotation(at.s, at.leaf), before));
  }

  TEST_F(object_transforms_tests, moved_by_is_in_the_world_and_turned_by_is_about_an_axis_of_the_world) {
    three_deep at;
    const glm::vec3 from = glm::vec3(at.world()[3]);
    object_transforms::move_by(at.s, at.leaf, { 1.f, -2.f, 3.f });
    EXPECT_TRUE(close_to(object_transforms::world_position(at.s, at.leaf), from + glm::vec3(1.f, -2.f, 3.f)));
    EXPECT_TRUE(same_turn(object_transforms::world_rotation(at.s, at.leaf), at.turn()));

    const glm::vec3 stands = object_transforms::world_position(at.s, at.leaf);
    object_transforms::turn_by(at.s, at.leaf, { 0.f, 4.f, 0.f }, 90.f);
    EXPECT_TRUE(same_turn(object_transforms::world_rotation(at.s, at.leaf), glm::angleAxis(glm::radians(90.f), glm::vec3(0.f, 1.f, 0.f)) * at.turn()));
    EXPECT_TRUE(close_to(object_transforms::world_position(at.s, at.leaf), stands));

    /// an axis of no length turns nothing
    const glm::quat before = object_transforms::world_rotation(at.s, at.leaf);
    object_transforms::turn_by(at.s, at.leaf, glm::vec3(0.f), 45.f);
    EXPECT_TRUE(same_turn(object_transforms::world_rotation(at.s, at.leaf), before));
  }

}  // namespace other
