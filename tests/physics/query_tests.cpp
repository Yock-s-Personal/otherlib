/**
 * \file tests/physics/query_tests.cpp
 *  what a line or a shape meets and what a shape is in, against boxes in known places;
 *  layers that do and do not collide; a body's settings changed while it moves; a body put
 *  somewhere; and what the scene keeps to tell of contacts. each in jolt and in box3d
 **/
#include <functional>

#include "physics/physics_environment.hpp"
#include "physics/physics_layers.hpp"
#include "physics_world/physics_body.hpp"
#include "physics_world/physics_shape.hpp"
#include "physics_world/physics_world.hpp"

#include "object/physics_component.hpp"
#include "object/physics_joint_component.hpp"
#include "scene/scene.hpp"

#include "other_test.hpp"

namespace other {
  namespace {

    constexpr uint32_t kDefault = 1u << 0;
    constexpr uint32_t kRed = 1u << 1;
    constexpr uint32_t kBlue = 1u << 2;

    constexpr glm::vec3 kAlongX = { 1.f, 0.f, 0.f };
    constexpr glm::vec3 kOrigin = { 0.f, 0.f, 0.f };

  }  // namespace

  class physics_query_tests : public other_test {
   protected:
    bool script_and_physics() const override { return true; }

    void SetUp() override {
      other_test::SetUp();
      /// default, then red and blue, each of which collides with itself alone
      physics_layers layers;
      layers.add("red", kRed);
      layers.add("blue", kBlue);
      subsystem<physics_environment>::get()->set_layers(layers);
    }

    void TearDown() override {
      subsystem<physics_environment>::get()->set_layers({});
      other_test::TearDown();
    }

    static void swap_to(const std::string_view config_text) {
      auto* env = subsystem<physics_environment>::get();
      opt<config_table> config = parse_string_config(config_text);
      OTHER_ASSERT(config.has_value(), "Failed to parse backend swap config.");
      env->unload_backend();
      env->load_backend(*config);
    }

    /// the same thing in each backend. a scene lives inside what is run: a world is its backend's
    static void in_each_backend(const std::function<void(std::string_view)>& run) {
      {
        SCOPED_TRACE("jolt");
        run("jolt");
      }
      swap_to("[physics]\nbackend = \"box3d\"\n");
      {
        SCOPED_TRACE("box3d");
        run("box3d");
      }
      swap_to("[physics]\nbackend = \"jolt\"\n");
    }

    static physics_component& add_body(scene& s, scene_object& obj, const physics_body::settings& settings) {
      return s.add_component<physics_component>(&obj, settings);
    }

    static physics_body::settings box(const physics_body::type type, const glm::vec3& half_extents = glm::vec3(0.5f), const uint32_t layers = kDefault) {
      physics_body::settings settings;
      settings.body_type = type;
      settings.layers = layers;
      settings.shape.half_extents = half_extents;
      return settings;
    }

    static void tick(scene& s, int n = 1) {
      scope<asset_handler> assets = nullptr;
      const double step = subsystem<physics_environment>::get()->get_fixed_step();
      for (int i = 0; i < n; ++i) {
        s.update(step, assets);
      }
    }

    /// unit boxes along +x that nothing moves: a trigger at 2, one at 4 in the first
    ///  layer, one at 7 in red
    struct row_of_boxes {
      scene s{ "RowOfBoxes" };
      natural_t gate = 0;
      natural_t middle = 0;
      natural_t far_one = 0;

      row_of_boxes() {
        physics_body::settings sensor = box(physics_body::STATIC);
        sensor.is_trigger = true;
        scene_object& gate_object = s.create_object("Gate", glm::vec3(2.f, 0.f, 0.f));
        gate = gate_object.id;
        add_body(s, gate_object, sensor);

        scene_object& middle_object = s.create_object("Middle", glm::vec3(4.f, 0.f, 0.f));
        middle = middle_object.id;
        add_body(s, middle_object, box(physics_body::STATIC));

        scene_object& far_object = s.create_object("Far", glm::vec3(7.f, 0.f, 0.f));
        far_one = far_object.id;
        add_body(s, far_object, box(physics_body::STATIC, glm::vec3(0.5f), kRed));

        s.play();
        tick(s);
      }
      ~row_of_boxes() { s.stop(); }

      physics_world& world() { return *s.physics(); }
    };

    static ostd::vector<natural_t> owners(const ostd::vector<raycast_hit>& hits) {
      ostd::vector<natural_t> ids;
      for (const raycast_hit& hit : hits) {
        ids.push_back(hit.owner_object_id);
      }
      return ids;
    }
  };

  TEST_F(physics_query_tests, a_ray_meets_the_nearest_surface_its_mask_and_its_triggers_let_it) {
    in_each_backend([](std::string_view) {
      row_of_boxes at;

      const raycast_hit surface = at.world().cast_ray(kOrigin, kAlongX, 20.f);
      ASSERT_TRUE(surface.hit);
      EXPECT_EQ(surface.owner_object_id, at.middle) << "a trigger is no surface";
      EXPECT_NEAR(surface.distance, 3.5f, 1e-3f);
      EXPECT_NEAR(surface.point.x, 3.5f, 1e-3f);
      EXPECT_NEAR(surface.normal.x, -1.f, 1e-3f);

      const raycast_hit with_triggers = at.world().cast_ray(kOrigin, kAlongX, 20.f, { .triggers = true });
      ASSERT_TRUE(with_triggers.hit);
      EXPECT_EQ(with_triggers.owner_object_id, at.gate);
      EXPECT_NEAR(with_triggers.distance, 1.5f, 1e-3f);

      const raycast_hit red_only = at.world().cast_ray(kOrigin, kAlongX, 20.f, { .layers = kRed });
      ASSERT_TRUE(red_only.hit);
      EXPECT_EQ(red_only.owner_object_id, at.far_one);
      EXPECT_NEAR(red_only.distance, 6.5f, 1e-3f);

      EXPECT_FALSE(at.world().cast_ray(kOrigin, kAlongX, 20.f, { .layers = kBlue }).hit) << "nothing is in blue";
      EXPECT_FALSE(at.world().cast_ray(kOrigin, kAlongX, 3.f).hit) << "the line ends short of the first surface";
      EXPECT_FALSE(at.world().cast_ray(kOrigin, -kAlongX, 20.f).hit);
      EXPECT_FALSE(at.world().cast_ray(kOrigin, glm::vec3(0.f), 20.f).hit) << "a line of no direction meets nothing";
    });
  }

  TEST_F(physics_query_tests, every_hit_of_a_ray_is_given_once_and_nearest_first) {
    in_each_backend([](std::string_view) {
      row_of_boxes at;

      ostd::vector<raycast_hit> hits;
      at.world().cast_ray_all(kOrigin, kAlongX, 20.f, {}, hits);
      EXPECT_EQ(owners(hits), (ostd::vector<natural_t>{ at.middle, at.far_one }));
      ASSERT_EQ(hits.size(), 2u);
      EXPECT_NEAR(hits[0].distance, 3.5f, 1e-3f);
      EXPECT_NEAR(hits[1].distance, 6.5f, 1e-3f);

      at.world().cast_ray_all(kOrigin, kAlongX, 20.f, { .triggers = true }, hits);
      EXPECT_EQ(owners(hits), (ostd::vector<natural_t>{ at.gate, at.middle, at.far_one }));

      at.world().cast_ray_all(kOrigin, kAlongX, 20.f, { .layers = kDefault }, hits);
      EXPECT_EQ(owners(hits), (ostd::vector<natural_t>{ at.middle }));

      at.world().cast_ray_all(kOrigin, kAlongX, 5.f, {}, hits);
      EXPECT_EQ(owners(hits), (ostd::vector<natural_t>{ at.middle })) << "the far one is past the line's end";

      at.world().cast_ray_all(kOrigin, -kAlongX, 20.f, {}, hits);
      EXPECT_TRUE(hits.empty()) << "what was in the list before is not left in it";
    });
  }

  TEST_F(physics_query_tests, a_shape_swept_along_a_line_stops_where_it_first_touches) {
    in_each_backend([](std::string_view) {
      row_of_boxes at;

      /// each is a quarter wide along the line, so its middle has gone 3.25 when it touches
      const query_shape shapes[] = {
        { .shape_kind = query_shape::SPHERE, .radius = 0.25f },
        { .shape_kind = query_shape::BOX, .half_extents = glm::vec3(0.25f) },
        { .shape_kind = query_shape::CAPSULE, .radius = 0.25f, .half_height = 0.5f },
      };
      for (const query_shape& swept : shapes) {
        SCOPED_TRACE(static_cast<int>(swept.shape_kind));
        const raycast_hit hit = at.world().cast_shape(swept, kOrigin, kAlongX, 20.f);
        ASSERT_TRUE(hit.hit);
        EXPECT_EQ(hit.owner_object_id, at.middle);
        EXPECT_NEAR(hit.distance, 3.25f, 2e-2f);
        EXPECT_NEAR(hit.point.x, 3.5f, 2e-2f);
        EXPECT_NEAR(hit.normal.x, -1.f, 2e-2f);

        const raycast_hit triggers_too = at.world().cast_shape(swept, kOrigin, kAlongX, 20.f, { .triggers = true });
        ASSERT_TRUE(triggers_too.hit);
        EXPECT_EQ(triggers_too.owner_object_id, at.gate);
        EXPECT_NEAR(triggers_too.distance, 1.25f, 2e-2f);

        const raycast_hit red_only = at.world().cast_shape(swept, kOrigin, kAlongX, 20.f, { .layers = kRed });
        ASSERT_TRUE(red_only.hit);
        EXPECT_EQ(red_only.owner_object_id, at.far_one);

        EXPECT_FALSE(at.world().cast_shape(swept, kOrigin, kAlongX, 2.f).hit);

        ostd::vector<raycast_hit> hits;
        at.world().cast_shape_all(swept, kOrigin, kAlongX, 20.f, { .triggers = true }, hits);
        EXPECT_EQ(owners(hits), (ostd::vector<natural_t>{ at.gate, at.middle, at.far_one }));
        at.world().cast_shape_all(swept, kOrigin, kAlongX, 20.f, {}, hits);
        EXPECT_EQ(owners(hits), (ostd::vector<natural_t>{ at.middle, at.far_one }));
      }

      /// a box turned an eighth of a turn about the line's own up reaches further along it
      const query_shape turned = { .shape_kind = query_shape::BOX,
                                   .half_extents = glm::vec3(0.25f),
                                   .rotation = glm::angleAxis(glm::radians(45.f), glm::vec3(0.f, 1.f, 0.f)) };
      const raycast_hit hit = at.world().cast_shape(turned, kOrigin, kAlongX, 20.f);
      ASSERT_TRUE(hit.hit);
      EXPECT_NEAR(hit.distance, 3.5f - 0.25f * std::sqrt(2.f), 2e-2f);

      /// a point swept is a ray
      const raycast_hit point = at.world().cast_shape({ .shape_kind = query_shape::POINT }, kOrigin, kAlongX, 20.f);
      ASSERT_TRUE(point.hit);
      EXPECT_NEAR(point.distance, 3.5f, 1e-3f);
    });
  }

  TEST_F(physics_query_tests, what_a_shape_is_in_is_every_body_its_mask_and_its_triggers_let_it_see) {
    in_each_backend([](std::string_view) {
      row_of_boxes at;
      ostd::vector<natural_t> found;
      const auto sorted = [](ostd::vector<natural_t> ids) -> ostd::vector<natural_t> {
        std::ranges::sort(ids);
        return ids;
      };

      const query_shape ball = { .shape_kind = query_shape::SPHERE, .radius = 1.2f };
      at.world().overlap_shape(ball, { 5.5f, 0.f, 0.f }, {}, found);
      EXPECT_EQ(sorted(found), sorted({ at.middle, at.far_one }));
      at.world().overlap_shape(ball, { 5.5f, 0.f, 0.f }, { .layers = kRed }, found);
      EXPECT_EQ(found, (ostd::vector<natural_t>{ at.far_one }));
      at.world().overlap_shape(ball, { 5.5f, 3.f, 0.f }, {}, found);
      EXPECT_TRUE(found.empty());

      at.world().overlap_shape({ .shape_kind = query_shape::SPHERE, .radius = 0.25f }, { 2.f, 0.f, 0.f }, {}, found);
      EXPECT_TRUE(found.empty()) << "a trigger is not found unless asked for";
      at.world().overlap_shape({ .shape_kind = query_shape::SPHERE, .radius = 0.25f }, { 2.f, 0.f, 0.f }, { .triggers = true }, found);
      EXPECT_EQ(found, (ostd::vector<natural_t>{ at.gate }));

      const query_shape plank = { .shape_kind = query_shape::BOX, .half_extents = { 1.2f, 0.1f, 0.1f } };
      at.world().overlap_shape(plank, { 5.5f, 0.f, 0.f }, {}, found);
      EXPECT_EQ(sorted(found), sorted({ at.middle, at.far_one }));
      /// turned a quarter about up it lies across the row and reaches neither
      query_shape across = plank;
      across.rotation = glm::angleAxis(glm::radians(90.f), glm::vec3(0.f, 1.f, 0.f));
      at.world().overlap_shape(across, { 5.5f, 0.f, 0.f }, {}, found);
      EXPECT_TRUE(found.empty());

      const query_shape pill = { .shape_kind = query_shape::CAPSULE, .radius = 0.2f, .half_height = 0.5f };
      at.world().overlap_shape(pill, { 4.f, 1.f, 0.f }, {}, found);
      EXPECT_EQ(found, (ostd::vector<natural_t>{ at.middle })) << "its lower end is inside the box";
      at.world().overlap_shape(pill, { 4.f, 1.5f, 0.f }, {}, found);
      EXPECT_TRUE(found.empty());

      const query_shape point = { .shape_kind = query_shape::POINT };
      at.world().overlap_shape(point, { 4.2f, 0.3f, -0.1f }, {}, found);
      EXPECT_EQ(found, (ostd::vector<natural_t>{ at.middle }));
      at.world().overlap_shape(point, { 5.5f, 0.f, 0.f }, {}, found);
      EXPECT_TRUE(found.empty());
      at.world().overlap_shape(point, { 7.f, 0.f, 0.f }, { .layers = kDefault }, found);
      EXPECT_TRUE(found.empty()) << "the far one is in red";
    });
  }

  TEST_F(physics_query_tests, bodies_meet_only_when_each_is_in_a_layer_the_other_collides_with) {
    in_each_backend([](std::string_view) {
      /// the table as it is set up: this changes it at its end
      physics_layers as_set_up;
      as_set_up.add("red", kRed);
      as_set_up.add("blue", kBlue);
      subsystem<physics_environment>::get()->set_layers(as_set_up);

      scene s("LayeredFloors");
      /// a red floor over a blue one
      scene_object& upper = s.create_object("Upper", glm::vec3(0.f, 5.f, 0.f));
      add_body(s, upper, box(physics_body::STATIC, { 20.f, 0.5f, 20.f }, kRed));
      scene_object& lower = s.create_object("Lower", glm::vec3(0.f, 0.f, 0.f));
      add_body(s, lower, box(physics_body::STATIC, { 20.f, 0.5f, 20.f }, kBlue));

      const auto drop = [&s](const std::string_view name, const float x, const uint32_t layers) -> physics_component& {
        scene_object& ball = s.create_object(std::string{ name }, glm::vec3(x, 8.f, 0.f));
        return add_body(s, ball, box(physics_body::DYNAMIC, glm::vec3(0.5f), layers));
      };
      physics_component& red = drop("Red", -6.f, kRed);
      physics_component& blue = drop("Blue", -3.f, kBlue);
      physics_component& both = drop("Both", 0.f, kRed | kBlue);
      physics_component& neither = drop("Neither", 3.f, kDefault);
      /// in blue, and told by its own table to collide with nothing
      physics_body::settings alone = box(physics_body::DYNAMIC, glm::vec3(0.5f), kBlue);
      alone.own_collides_with = true;
      alone.collides_with = 0;
      scene_object& alone_object = s.create_object("Alone", glm::vec3(6.f, 8.f, 0.f));
      physics_component& ghost = add_body(s, alone_object, alone);

      s.play();
      tick(s, 240);

      EXPECT_NEAR(red.body->get_current_position().y, 6.f, 0.15f) << "red rests on the red floor";
      EXPECT_NEAR(blue.body->get_current_position().y, 1.f, 0.15f) << "blue falls through the red floor to its own";
      EXPECT_NEAR(both.body->get_current_position().y, 6.f, 0.15f) << "one in both rests on the first it meets";
      EXPECT_LT(neither.body->get_current_position().y, -5.f) << "the first layer collides with neither floor's";
      EXPECT_LT(ghost.body->get_current_position().y, -5.f) << "its own table is in the place of its layer's";

      /// its layers changed while it lies there: the floor under it is no longer one it meets
      red.settings.layers = kBlue;
      const integer_t same_body = red.body->id;
      tick(s, 180);
      EXPECT_EQ(red.body->id, same_body) << "the body is not made again for its layers";
      EXPECT_NEAR(red.body->get_current_position().y, 1.f, 0.15f);

      /// and the project's table changed under them all: blue no longer collides with itself
      physics_layers layers;
      layers.add("red", kRed);
      layers.add("blue", 0);
      subsystem<physics_environment>::get()->set_layers(layers);
      tick(s, 180);
      EXPECT_LT(blue.body->get_current_position().y, -5.f);
      EXPECT_NEAR(both.body->get_current_position().y, 6.f, 0.15f);

      s.stop();
    });
  }

  TEST_F(physics_query_tests, a_setting_changed_while_a_body_moves_leaves_it_its_speed) {
    in_each_backend([](std::string_view) {
      scene s("LiveSettings");
      physics_body::settings floating = box(physics_body::DYNAMIC);
      floating.gravity_factor = 0.f;
      floating.linear_damping = 0.f;
      floating.angular_damping = 0.f;
      scene_object& object = s.create_object("Mover", glm::vec3(0.f, 0.f, 0.f));
      physics_component& mover = add_body(s, object, floating);

      s.play();
      tick(s);
      physics_world& world = *s.physics();
      world.set_linear_velocity(mover.body, { 3.f, 0.f, 0.f });
      tick(s, 5);
      const integer_t same_body = mover.body->id;

      mover.settings.friction = 0.9f;
      mover.settings.restitution = 0.4f;
      mover.settings.mass = 7.f;
      mover.settings.continuous_cd = true;
      tick(s, 5);
      EXPECT_EQ(mover.body->id, same_body);
      EXPECT_FLOAT_EQ(mover.body->applied_settings.friction, 0.9f);
      EXPECT_FLOAT_EQ(mover.body->applied_settings.mass, 7.f);
      EXPECT_NEAR(world.get_linear_velocity(mover.body).x, 3.f, 1e-2f);

      /// heavier, the same push moves it less: the mass is the live body's
      world.add_impulse(mover.body, { 0.f, 0.f, 7.f });
      tick(s);
      EXPECT_NEAR(world.get_linear_velocity(mover.body).z, 1.f, 5e-2f);
      world.set_linear_velocity(mover.body, { 3.f, 0.f, 0.f });

      /// damping set while it moves slows it from then on
      mover.settings.linear_damping = 2.f;
      tick(s, 30);
      const float slowed = world.get_linear_velocity(mover.body).x;
      EXPECT_LT(slowed, 2.f);
      EXPECT_GT(slowed, 0.2f);
      mover.settings.linear_damping = 0.f;
      tick(s);
      world.set_linear_velocity(mover.body, { 3.f, 0.f, 0.f });

      /// gravity given back to it: it falls, and still goes sideways as it did
      mover.settings.gravity_factor = 1.f;
      tick(s, 10);
      EXPECT_LT(world.get_linear_velocity(mover.body).y, -1.f);
      EXPECT_NEAR(world.get_linear_velocity(mover.body).x, 3.f, 1e-2f);
      mover.settings.gravity_factor = 0.f;
      tick(s);
      world.set_linear_velocity(mover.body, { 3.f, 0.f, 0.f });

      /// made a trigger and back: a line finds it only as what it is at the time
      mover.settings.is_trigger = true;
      tick(s, 2);
      const glm::vec3 above = mover.body->get_current_position() + glm::vec3(0.f, 5.f, 0.f);
      EXPECT_FALSE(world.cast_ray(above, { 0.f, -1.f, 0.f }, 10.f).hit);
      EXPECT_TRUE(world.cast_ray(above, { 0.f, -1.f, 0.f }, 10.f, { .triggers = true }).hit);
      EXPECT_NEAR(world.get_linear_velocity(mover.body).x, 3.f, 1e-2f);
      mover.settings.is_trigger = false;
      tick(s, 2);
      EXPECT_TRUE(world.cast_ray(mover.body->get_current_position() + glm::vec3(0.f, 5.f, 0.f), { 0.f, -1.f, 0.f }, 10.f).hit);
      EXPECT_NEAR(world.get_linear_velocity(mover.body).x, 3.f, 1e-2f);

      /// another type is another body, and it is given the speed the old one had
      mover.settings.body_type = physics_body::KINEMATIC;
      tick(s);
      mover.settings.body_type = physics_body::DYNAMIC;
      world.set_linear_velocity(mover.body, { 3.f, 0.f, 0.f });
      mover.settings.shape.half_extents = glm::vec3(0.25f);
      tick(s, 2);
      EXPECT_NEAR(world.get_linear_velocity(mover.body).x, 3.f, 5e-2f) << "a shape set again leaves the body its speed";

      s.stop();
    });
  }

  TEST_F(physics_query_tests, a_body_put_somewhere_is_stopped_or_keeps_its_speed_and_is_woken_when_asked) {
    in_each_backend([](std::string_view) {
      scene s("Teleport");
      scene_object& floor = s.create_object("Floor", glm::vec3(0.f, 0.f, 0.f));
      add_body(s, floor, box(physics_body::STATIC, { 20.f, 0.5f, 20.f }));
      scene_object& object = s.create_object("Crate", glm::vec3(0.f, 1.01f, 0.f));
      physics_component& crate = add_body(s, object, box(physics_body::DYNAMIC));

      s.play();
      tick(s);
      physics_world& world = *s.physics();

      world.set_linear_velocity(crate.body, { 2.f, 0.f, 0.f });
      world.teleport_body(crate.body, glm::translate(glm::mat4(1.f), glm::vec3(5.f, 1.01f, 0.f)), { .wake = true, .keep_velocity = true });
      EXPECT_NEAR(world.get_linear_velocity(crate.body).x, 2.f, 1e-3f);
      EXPECT_NEAR(crate.body->get_current_position().x, 5.f, 1e-3f);

      world.teleport_body(crate.body, glm::translate(glm::mat4(1.f), glm::vec3(0.f, 1.01f, 0.f)));
      EXPECT_NEAR(glm::length(world.get_linear_velocity(crate.body)), 0.f, 1e-3f) << "as it stands it is stopped";

      /// left alone on the floor until it sleeps, then put in the air: one that is not
      ///  woken hangs there, and one that is falls
      tick(s, 300);
      world.teleport_body(crate.body, glm::translate(glm::mat4(1.f), glm::vec3(0.f, 6.f, 0.f)));
      tick(s, 30);
      const float hung = crate.body->get_current_position().y;
      world.teleport_body(crate.body, glm::translate(glm::mat4(1.f), glm::vec3(0.f, 6.f, 0.f)), { .wake = true });
      tick(s, 30);
      EXPECT_LT(crate.body->get_current_position().y, 5.5f) << "woken, it falls";
      EXPECT_NEAR(hung, 6.f, 1e-2f) << "asleep and not woken, it stays where it was put";

      s.stop();
    });
  }

  TEST_F(physics_query_tests, gravity_is_the_worlds_to_read_and_set) {
    in_each_backend([](std::string_view) {
      scene s("Gravity");
      scene_object& object = s.create_object("Crate", glm::vec3(0.f, 0.f, 0.f));
      physics_component& crate = add_body(s, object, box(physics_body::DYNAMIC));
      s.play();
      tick(s);
      physics_world& world = *s.physics();

      EXPECT_NEAR(world.get_gravity().y, -9.81f, 0.05f);
      world.set_gravity({ 4.f, 0.f, 0.f });
      EXPECT_NEAR(world.get_gravity().x, 4.f, 1e-4f);
      world.set_linear_velocity(crate.body, glm::vec3(0.f));
      tick(s, 30);
      const glm::vec3 speed = world.get_linear_velocity(crate.body);
      EXPECT_GT(speed.x, 1.f);
      EXPECT_NEAR(speed.y, 0.f, 0.05f);
      s.stop();
    });
  }

  TEST_F(physics_query_tests, the_scene_keeps_what_met_parted_and_broke_only_while_it_is_asked_to) {
    in_each_backend([](std::string_view) {
      scene s("Notices");
      scene_object& floor = s.create_object("Floor", glm::vec3(0.f, 0.f, 0.f));
      add_body(s, floor, box(physics_body::STATIC, { 20.f, 0.5f, 20.f }));

      /// a ball that falls through a trigger and comes to rest on the floor
      physics_body::settings zone = box(physics_body::STATIC, { 2.f, 0.25f, 2.f });
      zone.is_trigger = true;
      scene_object& gate = s.create_object("Gate", glm::vec3(0.f, 4.f, 0.f));
      add_body(s, gate, zone);
      scene_object& ball = s.create_object("Ball", glm::vec3(0.f, 8.f, 0.f));
      add_body(s, ball, box(physics_body::DYNAMIC));

      /// and a load welded to an anchor by less than its weight
      scene_object& anchor = s.create_object("Anchor", glm::vec3(10.f, 10.f, 0.f));
      add_body(s, anchor, box(physics_body::STATIC));
      physics_body::settings heavy = box(physics_body::DYNAMIC);
      heavy.mass = 5.f;
      scene_object& load = s.create_object("Load", glm::vec3(10.f, 8.5f, 0.f));
      add_body(s, load, heavy);
      physics_joint_component& weld = s.add_component<physics_joint_component>(&load);
      weld.target_object_name = "Anchor";
      weld.break_force = 10.f;

      s.keep_physics_notices(true);
      s.play();
      tick(s, 330);
      int counts[5] = {};
      for (const physics_notice& notice : s.take_physics_notices()) {
        const bool ball_and_floor = (notice.object == ball.id && notice.other == floor.id) || (notice.object == floor.id && notice.other == ball.id);
        const bool ball_and_gate = (notice.object == ball.id && notice.other == gate.id) || (notice.object == gate.id && notice.other == ball.id);
        switch (notice.what) {
          case physics_notice::COLLISION_BEGAN:
            if (ball_and_floor) {
              ++counts[notice.what];
              EXPECT_NEAR(notice.point.y, 0.5f, 0.2f);
              EXPECT_NEAR(std::abs(notice.normal.y), 1.f, 0.05f);
            }
            break;
          case physics_notice::TRIGGER_ENTERED:
          case physics_notice::TRIGGER_LEFT:
            if (ball_and_gate) {
              ++counts[notice.what];
            }
            break;
          case physics_notice::JOINT_BROKEN:
            ++counts[notice.what];
            EXPECT_EQ(notice.object, load.id);
            EXPECT_EQ(notice.other, anchor.id);
            EXPECT_GT(notice.force, weld.break_force);
            break;
          default: break;
        }
      }
      EXPECT_EQ(counts[physics_notice::COLLISION_BEGAN], 1) << "a pair that meets is told once, and not once for each of the two";
      EXPECT_EQ(counts[physics_notice::TRIGGER_ENTERED], 1);
      EXPECT_EQ(counts[physics_notice::TRIGGER_LEFT], 1);
      EXPECT_EQ(counts[physics_notice::JOINT_BROKEN], 1);
      EXPECT_TRUE(weld.broken);
      EXPECT_TRUE(s.take_physics_notices().empty()) << "what was taken is not given again";

      /// lifted off the floor it parts from it, and that is told too
      s.physics()->teleport_body(s.get_component<physics_component>(&ball)->body, glm::translate(glm::mat4(1.f), glm::vec3(0.f, 2.f, 5.f)), { .wake = true });
      tick(s, 3);
      int parted = 0;
      for (const physics_notice& notice : s.take_physics_notices()) {
        parted += notice.what == physics_notice::COLLISION_ENDED ? 1 : 0;
      }
      EXPECT_EQ(parted, 1) << "and lying asleep on the floor was no parting";

      /// it lands again with nobody asking, and nothing is kept
      s.keep_physics_notices(false);
      tick(s, 120);
      EXPECT_NEAR(s.get_component<physics_component>(&ball)->body->get_current_position().y, 1.f, 0.15f);
      EXPECT_TRUE(s.take_physics_notices().empty());
      s.stop();
    });
  }

  TEST_F(physics_query_tests, a_weld_says_what_it_holds_while_it_holds) {
    scene s("WeldForce");
    scene_object& anchor = s.create_object("Anchor", glm::vec3(0.f, 10.f, 0.f));
    add_body(s, anchor, box(physics_body::STATIC));
    physics_body::settings heavy = box(physics_body::DYNAMIC);
    heavy.mass = 5.f;
    scene_object& load = s.create_object("Load", glm::vec3(0.f, 8.5f, 0.f));
    add_body(s, load, heavy);
    physics_joint_component& weld = s.add_component<physics_joint_component>(&load);
    weld.target_object_name = "Anchor";

    s.play();
    tick(s, 120);
    EXPECT_FALSE(weld.broken);
    EXPECT_NEAR(weld.force, 5.f * 9.81f, 5.f) << "it holds the load's weight";
    s.stop();
  }

}  // namespace other
