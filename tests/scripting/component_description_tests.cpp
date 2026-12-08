/**
 * \file tests/scripting/component_description_tests.cpp
 *
 * the one description of a component: every field of every registered component as the
 * compiler has it, an enum's values and the names they are shown by, what a field is
 * beyond its bytes, a list reached through its description, what a component needs
 * beside it, and an enum written into a scene's text by its name
 **/
#include <functional>

#include <gtest/gtest.h>

#include "serialization/scene_serializer.hpp"

#include "object/animation_component.hpp"
#include "object/audio_listener_component.hpp"
#include "object/audio_source_component.hpp"
#include "object/camera_component.hpp"
#include "object/character_controller_component.hpp"
#include "object/grid_component.hpp"
#include "object/light_component.hpp"
#include "object/physics_component.hpp"
#include "object/physics_joint_component.hpp"
#include "object/render_component.hpp"
#include "object/transform.hpp"
#include "object/ui_button_component.hpp"
#include "object/ui_canvas_component.hpp"
#include "object/ui_image_component.hpp"
#include "object/ui_rect_component.hpp"
#include "object/ui_text_component.hpp"
#include "scene/scene.hpp"

#include "scripting/binding_descriptor.hpp"
#include "scripting/dotnet_bindings/scene_bindings.hpp"
#include "scripting/enum_description.hpp"
#include "scripting/other_abi.hpp"

#include "other_test.hpp"

namespace other {

  namespace {

    /// "other::ui_rect_component" as the registry knows it: "ui_rect_component"
    template <typename T>
    std::string registered_name() {
      const std::string full{ refl::reflect<T>().name };
      const size_t scope = full.rfind("::");
      return scope == std::string::npos ? full : full.substr(scope + 2);
    }

    template <typename T>
    const component_binding_descriptor* described() {
      return abi::oe_get_registry().find_component(FNV(registered_name<T>()));
    }

    template <typename T>
    size_t saved_members() {
      size_t count = 0;
      refl::util::for_each(refl::reflect<T>().members, [&](auto member) {
        if constexpr (!refl::descriptor::is_function(member)) {
          if constexpr (refl::descriptor::has_attribute<attr::serializable>(member) && !refl::descriptor::has_attribute<attr::native_only>(member)) {
            ++count;
          }
        }
      });
      return count;
    }

    /// a struct's fields, as they are described, held against what the compiler says of
    ///  the struct: every saved member is there, the size it is and where it is, with a
    ///  label; an enum has its values, a struct inside its own fields, a list what one
    ///  of it is
    template <typename T>
    void expect_fields_as_compiled(const ostd::vector<field_binding_descriptor>& fields, const std::string& of) {
      EXPECT_EQ(fields.size(), saved_members<T>()) << of;
      refl::util::for_each(refl::reflect<T>().members, [&](auto member) {
        if constexpr (!refl::descriptor::is_function(member)) {
          if constexpr (refl::descriptor::has_attribute<attr::serializable>(member) && !refl::descriptor::has_attribute<attr::native_only>(member)) {
            using member_t = std::remove_cvref_t<decltype(member(std::declval<T&>()))>;
            const std::string name{ member.name };
            const std::string what = of + "." + name;
            const auto found = std::ranges::find(fields, name, &field_binding_descriptor::name);
            ASSERT_NE(found, fields.end()) << what;
            EXPECT_EQ(found->size, sizeof(member_t)) << what;
            T probe{};
            const auto* base = reinterpret_cast<const uint8_t*>(&probe);
            const auto* at = reinterpret_cast<const uint8_t*>(&member(probe));
            EXPECT_EQ(found->offset, static_cast<size_t>(at - base)) << what;
            EXPECT_EQ(found->address_in(&probe), static_cast<const void*>(&member(probe))) << what;
            EXPECT_FALSE(found->label.empty()) << what;

            if constexpr (std::is_enum_v<member_t>) {
              ASSERT_NE(found->enumeration, nullptr) << what;
              EXPECT_EQ(found->enumeration->values.size(), magic_enum::enum_count<member_t>()) << what;
              EXPECT_EQ(found->type, get_value_type<std::underlying_type_t<member_t>>()) << what;
            } else if constexpr (detail::described_struct<member_t>) {
              expect_fields_as_compiled<member_t>(found->fields, what);
            } else if constexpr (detail::described_list<member_t>) {
              EXPECT_TRUE(found->is_list) << what;
              ASSERT_EQ(found->element.size(), 1u) << what;
              EXPECT_EQ(found->element[0].size, sizeof(typename member_t::value_type)) << what;
              EXPECT_NE(found->list_size_fn, nullptr) << what;
            } else {
              EXPECT_TRUE(found->fields.empty()) << what;
              EXPECT_FALSE(found->is_list) << what;
            }
          }
        }
      });
    }

    template <typename T>
    void expect_described_as_compiled() {
      const std::string name = registered_name<T>();
      const component_binding_descriptor* desc = described<T>();
      ASSERT_NE(desc, nullptr) << name;
      expect_fields_as_compiled<T>(desc->fields, name);
    }

    const enum_value_description* value_named(const enum_description& of, const std::string_view name) {
      return of.find(name);
    }

    /// a field by the way to it through the structs it is inside: "settings.shape.radius"
    const field_binding_descriptor* field_at(const component_binding_descriptor& of, const std::string_view path) {
      const size_t first = path.find('.');
      const field_binding_descriptor* found = of.find_field(path.substr(0, first));
      size_t at = first;
      while (found != nullptr && at != std::string_view::npos) {
        const size_t next = path.find('.', at + 1);
        found = found->find_field(path.substr(at + 1, next == std::string_view::npos ? next : next - at - 1));
        at = next;
      }
      return found;
    }

    const field_binding_descriptor* field_of(const std::string_view component, const std::string_view path) {
      const component_binding_descriptor* desc = abi::oe_get_registry().find_component(component);
      return desc != nullptr ? field_at(*desc, path) : nullptr;
    }

    /// every field of a component, and of the structs inside it, with the way to it
    void each_field(const ostd::vector<field_binding_descriptor>& fields, const std::string& under, const std::function<void(const field_binding_descriptor&, const std::string&)>& tell) {
      for (const field_binding_descriptor& field : fields) {
        const std::string path = under + "." + field.name;
        tell(field, path);
        each_field(field.fields, path, tell);
        if (!field.element.empty()) {
          each_field(field.element[0].fields, path + "[]", tell);
        }
      }
    }

  }  // namespace

  class component_description_tests : public other_test {
   protected:
    bool script_and_physics() const override { return true; }

    /// a scene the bindings act on for as long as it lives
    struct bound_scene {
      scene s{ "Described Scene" };

      bound_scene() { detail::set_scene_for_bindings(&s); }
      ~bound_scene() { detail::set_scene_for_bindings(nullptr); }
      bound_scene(const bound_scene&) = delete;
      bound_scene& operator=(const bound_scene&) = delete;
    };

    template <typename T>
    static uint64_t id_of() {
      return FNV(registered_name<T>());
    }
  };

  TEST_F(component_description_tests, every_field_of_every_component_is_described_as_the_compiler_has_it) {
    expect_described_as_compiled<transform>();
    expect_described_as_compiled<render_component>();
    expect_described_as_compiled<physics_component>();
    expect_described_as_compiled<physics_joint_component>();
    expect_described_as_compiled<character_controller_component>();
    expect_described_as_compiled<grid_component>();
    expect_described_as_compiled<point_light_component>();
    expect_described_as_compiled<direction_light_component>();
    expect_described_as_compiled<spot_light_component>();
    expect_described_as_compiled<animation_component>();
    expect_described_as_compiled<audio_source_component>();
    expect_described_as_compiled<audio_listener_component>();
    expect_described_as_compiled<camera_component>();
    expect_described_as_compiled<ui_canvas_component>();
    expect_described_as_compiled<ui_rect_component>();
    expect_described_as_compiled<ui_image_component>();
    expect_described_as_compiled<ui_text_component>();
    expect_described_as_compiled<ui_button_component>();
  }

  TEST_F(component_description_tests, an_enums_values_are_named_as_the_code_has_them_and_as_they_are_shown) {
    /// what every value begins with is taken off, and a count is no choice
    const enum_description& planes = describe_enum<grid_plane>();
    ASSERT_EQ(planes.values.size(), 4u);
    const enum_value_description* xz = value_named(planes, "GRID_PLANE_XZ");
    ASSERT_NE(xz, nullptr);
    EXPECT_EQ(xz->display_name, "XZ");
    EXPECT_EQ(xz->value, 0);
    EXPECT_TRUE(xz->listed);
    const enum_value_description* count = value_named(planes, "NUM_GRID_PLANES");
    ASSERT_NE(count, nullptr);
    EXPECT_FALSE(count->listed);
    EXPECT_EQ(planes.find(int64_t{ 2 })->name, "GRID_PLANE_YZ");
    EXPECT_FALSE(planes.flags);

    /// words are words, two letters that stand for something stay, and two that are a
    ///  word do not
    const enum_description& layers = describe_enum<canvas_layer>();
    EXPECT_EQ(value_named(layers, "GAME_UI")->display_name, "Game UI");
    EXPECT_EQ(value_named(layers, "IN_WORLD")->display_name, "In World");
    EXPECT_EQ(value_named(describe_enum<canvas_space>(), "SCREEN")->display_name, "Screen");
    EXPECT_EQ(value_named(describe_enum<grid_coordinate_system>(), "GRID_COORDINATES_CYLINDRICAL")->display_name, "Cylindrical");

    /// an enum whose names do not make the names to show says them
    const enum_description& buses = describe_enum<audio_bus>();
    EXPECT_EQ(value_named(buses, "SFX")->display_name, "SFX");
    EXPECT_EQ(value_named(buses, "MASTER")->display_name, "Master");
    EXPECT_EQ(value_named(buses, "UI")->display_name, "UI");
    EXPECT_FALSE(value_named(buses, "NUM_BUSES")->listed);
    EXPECT_EQ(value_named(describe_enum<ui_function_language>(), "DOTNET")->display_name, "C#");

    EXPECT_EQ(detail::shared_enum_prefix(std::array<std::string_view, 1>{ "ONLY_ONE" }), 0u);
    EXPECT_EQ(detail::shown_enum_name("LEFT_TO_RIGHT", 0), "Left To Right");
  }

  TEST_F(component_description_tests, a_field_says_what_it_is_beyond_its_bytes) {
    /// the grid's plane is the enum it holds, and a script still reads 32 bits
    const component_binding_descriptor* grid = described<grid_component>();
    ASSERT_NE(grid, nullptr);
    const field_binding_descriptor* plane = grid->find_field("plane");
    ASSERT_NE(plane, nullptr);
    EXPECT_EQ(plane->type, value_type::UINT32);
    ASSERT_NE(plane->enumeration, nullptr);
    EXPECT_EQ(plane->enumeration, &describe_enum<grid_plane>());
    EXPECT_EQ(plane->label, "Plane");

    /// the bus is a number of 32 bits said to be an enum of 8
    const field_binding_descriptor* bus = described<audio_source_component>()->find_field("bus");
    ASSERT_NE(bus, nullptr);
    EXPECT_EQ(bus->type, value_type::UINT32);
    EXPECT_EQ(bus->size, sizeof(uint32_t));
    EXPECT_EQ(bus->enumeration, &describe_enum<audio_bus>());

    /// a colour with its range, an asset with its kind, a name of an object
    const field_binding_descriptor* tint = described<ui_image_component>()->find_field("tint");
    ASSERT_NE(tint, nullptr);
    EXPECT_TRUE(tint->is_color);
    EXPECT_TRUE(tint->has_range);
    EXPECT_DOUBLE_EQ(tint->range_min, 0.0);
    EXPECT_DOUBLE_EQ(tint->range_max, 1.0);
    const field_binding_descriptor* texture = described<ui_image_component>()->find_field("texture_asset_id");
    ASSERT_NE(texture, nullptr);
    EXPECT_EQ(texture->asset_kind, asset::TEXTURE);
    EXPECT_EQ(tint->asset_kind, asset::EMPTY);
    const field_binding_descriptor* target = described<physics_joint_component>()->find_field("target_object_name");
    ASSERT_NE(target, nullptr);
    EXPECT_TRUE(target->names_object);
    EXPECT_EQ(target->label, "Attached To");
    EXPECT_FALSE(tint->names_object);

    /// a field with no name given to show has one made from its own, and one that is
    ///  shown and not changed says so
    const field_binding_descriptor* basis = described<transform>()->find_field("local_basis");
    ASSERT_NE(basis, nullptr);
    EXPECT_TRUE(basis->read_only);
    EXPECT_FALSE(described<transform>()->find_field("local_position")->read_only);
    EXPECT_EQ(detail::label_from_field_name("anchor_min"), "Anchor Min");
    EXPECT_EQ(detail::label_from_field_name("x"), "X");

    /// what C# reads of a field is as it was
    const field_binding_descriptor* anchor = described<ui_rect_component>()->find_field("anchor_min");
    ASSERT_NE(anchor, nullptr);
    EXPECT_EQ(anchor->type, value_type::VEC2);
    EXPECT_EQ(anchor->display_name, "Anchor Min");
    EXPECT_EQ(anchor->field_id, FNV("anchor_min"));
    EXPECT_NE(anchor->read_fn, nullptr);
    EXPECT_NE(anchor->write_fn, nullptr);
  }

  TEST_F(component_description_tests, every_field_a_user_edits_says_what_it_is) {
    /// what each field must say of itself, by the component it is in and the way to it.
    ///  a field that has an attribute taken from it fails here
    struct said {
      std::string_view component;
      std::string_view path;
    };

    constexpr said kColours[] = {
      { "render_component", "tint" },
      { "point_light_component", "light.color" },
      { "direction_light_component", "light.color" },
      { "spot_light_component", "color" },
      { "grid_component", "line_color" },
      { "grid_component", "major_line_color" },
      { "ui_image_component", "tint" },
      { "ui_text_component", "color" },
      { "ui_button_component", "normal" },
      { "ui_button_component", "hovered" },
      { "ui_button_component", "pressed" },
      { "ui_button_component", "focused" },
      { "ui_button_component", "disabled" },
    };
    for (const said& colour : kColours) {
      const field_binding_descriptor* field = field_of(colour.component, colour.path);
      ASSERT_NE(field, nullptr) << colour.component << "." << colour.path;
      EXPECT_TRUE(field->is_color) << colour.component << "." << colour.path;
    }

    /// a number that is one of an enum's values, and a member that is the enum
    struct of_enum {
      std::string_view component;
      std::string_view path;
      const enum_description* which;
      value_type held_as;
    };
    const of_enum kEnums[] = {
      { "audio_source_component", "bus", &describe_enum<audio_bus>(), value_type::UINT32 },
      { "physics_component", "settings.body_type", &describe_enum<physics_body::type>(), value_type::UINT32 },
      { "physics_component", "settings.shape.shape_kind", &describe_enum<physics_shape_kind>(), value_type::UINT32 },
      { "grid_component", "plane", &describe_enum<grid_plane>(), value_type::UINT32 },
      { "grid_component", "coordinate_system", &describe_enum<grid_coordinate_system>(), value_type::UINT32 },
      { "ui_canvas_component", "space", &describe_enum<canvas_space>(), value_type::UINT32 },
      { "ui_canvas_component", "layer", &describe_enum<canvas_layer>(), value_type::UINT32 },
      { "ui_text_component", "align", &describe_enum<text_align>(), value_type::UINT32 },
      { "ui_text_component", "vertical", &describe_enum<text_vertical_align>(), value_type::UINT32 },
    };
    for (const of_enum& expected : kEnums) {
      const field_binding_descriptor* field = field_of(expected.component, expected.path);
      ASSERT_NE(field, nullptr) << expected.component << "." << expected.path;
      EXPECT_EQ(field->enumeration, expected.which) << expected.component << "." << expected.path;
      EXPECT_EQ(field->type, expected.held_as) << expected.component << "." << expected.path;
    }
    EXPECT_EQ(value_named(describe_enum<physics_body::type>(), "DYNAMIC")->display_name, "Dynamic");
    EXPECT_FALSE(value_named(describe_enum<physics_body::type>(), "NUM_BODY_TYPES")->listed);
    EXPECT_EQ(value_named(describe_enum<physics_shape_kind>(), "PHYSICS_SHAPE_CONVEX_HULL")->display_name, "Convex Hull");
    EXPECT_EQ(value_named(describe_enum<physics_shape_kind>(), "PHYSICS_SHAPE_NONE")->display_name, "None");

    const field_binding_descriptor* target = field_of("physics_joint_component", "target_object_name");
    ASSERT_NE(target, nullptr);
    EXPECT_TRUE(target->names_object);

    /// a name to show where the one made from the field's own would not do
    EXPECT_EQ(field_of("camera_component", "camera.fov")->label, "Field Of View");
    EXPECT_EQ(field_of("camera_component", "camera.focus_dist")->label, "Focus Distance");
    EXPECT_EQ(field_of("transform", "local_rotation_quat")->label, "Rotation");
    EXPECT_EQ(field_of("physics_component", "settings.shape.half_extents")->label, "Half Extents");

    /// what is said to one who rests the pointer on the field
    constexpr said kTooltips[] = {
      { "transform", "local_basis" },
      { "transform", "local_position" },
      { "transform", "local_scale" },
      { "transform", "local_rotation_quat" },
      { "render_component", "tint" },
      { "render_component", "material_asset_id" },
      { "point_light_component", "light.position" },
      { "direction_light_component", "light.direction" },
      { "point_light_component", "light.range" },
      { "spot_light_component", "range" },
      { "spot_light_component", "angle" },
      { "spot_light_component", "inner_angle" },
      { "animation_component", "animation_asset_id" },
      { "animation_component", "clip_name" },
      { "animation_component", "speed" },
      { "animation_component", "time" },
      { "audio_listener_component", "active" },
      { "audio_source_component", "playing" },
      { "audio_source_component", "volume" },
      { "audio_source_component", "pitch" },
      { "audio_source_component", "bus" },
      { "audio_source_component", "spatial" },
      { "audio_source_component", "min_distance" },
      { "audio_source_component", "max_distance" },
      { "audio_source_component", "doppler_factor" },
      { "grid_component", "plane" },
      { "grid_component", "extent" },
      { "grid_component", "sector_count" },
      { "grid_component", "layer_extent" },
      { "grid_component", "layer_spacing" },
      { "grid_component", "line_width" },
      { "physics_joint_component", "target_object_name" },
      { "physics_joint_component", "break_force" },
      { "physics_component", "settings.body_type" },
      { "physics_component", "settings.restitution" },
      { "physics_component", "settings.linear_damping" },
      { "physics_component", "settings.angular_damping" },
      { "physics_component", "settings.gravity_factor" },
      { "physics_component", "settings.is_trigger" },
      { "physics_component", "settings.continuous_cd" },
      { "physics_component", "settings.shape.shape_kind" },
      { "physics_component", "settings.shape.half_extents" },
      { "physics_component", "settings.shape.radius" },
      { "physics_component", "settings.shape.half_height" },
      { "physics_component", "settings.shape.fit_render_bounds" },
      { "camera_component", "camera.position" },
      { "camera_component", "camera.direction" },
      { "camera_component", "camera.world_up" },
      { "camera_component", "camera.fov" },
      { "ui_canvas_component", "space" },
      { "ui_canvas_component", "size" },
      { "ui_canvas_component", "position" },
      { "ui_canvas_component", "reference_height" },
      { "ui_canvas_component", "layer" },
      { "ui_canvas_component", "local_position" },
      { "ui_canvas_component", "local_rotation" },
      { "ui_canvas_component", "local_scale" },
      { "ui_canvas_component", "order" },
      { "ui_rect_component", "anchor_min" },
      { "ui_rect_component", "anchor_max" },
      { "ui_rect_component", "offset_min" },
      { "ui_rect_component", "offset_max" },
      { "ui_image_component", "texture_asset_id" },
      { "ui_image_component", "tint" },
      { "ui_text_component", "font_asset_id" },
      { "ui_text_component", "size" },
      { "ui_text_component", "wrap" },
      { "ui_button_component", "interactable" },
      { "ui_button_component", "normal" },
      { "ui_button_component", "hovered" },
      { "ui_button_component", "pressed" },
      { "ui_button_component", "focused" },
      { "ui_button_component", "disabled" },
      { "ui_button_component", "on_click" },
    };
    for (const said& with_tip : kTooltips) {
      const field_binding_descriptor* field = field_of(with_tip.component, with_tip.path);
      ASSERT_NE(field, nullptr) << with_tip.component << "." << with_tip.path;
      EXPECT_FALSE(field->tooltip.empty()) << with_tip.component << "." << with_tip.path;
    }
    const component_binding_descriptor* button = described<ui_button_component>();
    EXPECT_FALSE(button->find_field("on_click")->element[0].find_field("name")->tooltip.empty());
  }

  TEST_F(component_description_tests, no_registered_component_has_a_colour_that_does_not_say_so) {
    /// whatever is registered, and not only what the test above lists: a vector of three
    ///  or four named for a colour is a colour, and a field with an enum has its values
    size_t looked_at = 0;
    for (const auto& [id, desc] : abi::oe_get_registry().get_component_descriptors()) {
      each_field(desc.fields, desc.name, [&](const field_binding_descriptor& field, const std::string& path) {
        ++looked_at;
        const bool colour_by_name = field.name.find("color") != std::string::npos || field.name == "tint";
        if (colour_by_name && (field.type == value_type::VEC3 || field.type == value_type::VEC4)) {
          EXPECT_TRUE(field.is_color) << path << " is named for a colour and does not say it is one";
        }
        if (field.enumeration != nullptr) {
          EXPECT_FALSE(field.enumeration->values.empty()) << path;
          EXPECT_TRUE(std::ranges::any_of(field.enumeration->values, &enum_value_description::listed)) << path;
        }
        EXPECT_FALSE(field.label.empty()) << path;
      });
    }
    EXPECT_GT(looked_at, 100u);
  }

  TEST_F(component_description_tests, a_list_is_counted_reached_lengthened_and_shortened_through_its_description) {
    const field_binding_descriptor* on_click = described<ui_button_component>()->find_field("on_click");
    ASSERT_NE(on_click, nullptr);
    ASSERT_TRUE(on_click->is_list);
    ASSERT_EQ(on_click->element.size(), 1u);
    const field_binding_descriptor& one = on_click->element[0];
    /// one of it is a struct of a language and a name
    ASSERT_EQ(one.fields.size(), 2u);
    const field_binding_descriptor* language = one.find_field("written_in");
    const field_binding_descriptor* name = one.find_field("name");
    ASSERT_NE(language, nullptr);
    ASSERT_NE(name, nullptr);
    EXPECT_EQ(language->enumeration, &describe_enum<ui_function_language>());
    EXPECT_EQ(name->type, value_type::STRING);

    ui_button_component button;
    void* list = on_click->address_in(&button);
    EXPECT_EQ(list, static_cast<void*>(&button.on_click));
    EXPECT_EQ(on_click->list_size_fn(list), 0u);
    EXPECT_EQ(on_click->list_at_fn(list, 0), nullptr);

    void* first = on_click->list_insert_fn(list, 0);
    ASSERT_NE(first, nullptr);
    ASSERT_EQ(button.on_click.size(), 1u);
    /// a field of the one that was made, written through its own description
    const std::string begin = "Menu.Begin";
    ASSERT_TRUE(name->write_fn(first, &begin));
    EXPECT_EQ(button.on_click[0].name, "Menu.Begin");
    const ui_function_language lua = ui_function_language::LUA;
    ASSERT_TRUE(language->write_fn(first, &lua));
    EXPECT_EQ(button.on_click[0].written_in, ui_function_language::LUA);

    /// one put before it, one past the end refused, and the first taken out
    ASSERT_NE(on_click->list_insert_fn(list, 0), nullptr);
    EXPECT_EQ(on_click->list_insert_fn(list, 5), nullptr);
    ASSERT_EQ(on_click->list_size_fn(list), 2u);
    EXPECT_EQ(button.on_click[1].name, "Menu.Begin");
    EXPECT_EQ(on_click->list_at_fn(list, 1), static_cast<void*>(&button.on_click[1]));
    EXPECT_TRUE(on_click->list_erase_fn(list, 0));
    EXPECT_FALSE(on_click->list_erase_fn(list, 3));
    ASSERT_EQ(button.on_click.size(), 1u);
    EXPECT_EQ(button.on_click[0].name, "Menu.Begin");
  }

  TEST_F(component_description_tests, a_component_is_added_with_what_it_needs_and_what_is_needed_is_not_taken_off) {
    const component_binding_descriptor* joint = described<physics_joint_component>();
    ASSERT_NE(joint, nullptr);
    EXPECT_EQ(joint->needs, (ostd::vector<uint64_t>{ id_of<physics_component>() }));
    EXPECT_EQ(described<animation_component>()->needs, (ostd::vector<uint64_t>{ id_of<render_component>() }));
    EXPECT_TRUE(described<ui_rect_component>()->needs.empty());

    bound_scene bound;
    const natural_t weld = bound.s.create_object("Weld").id;
    EXPECT_FALSE(bound.s.has_component<physics_component>(weld));

    /// the joint brings a body with it
    ASSERT_TRUE(abi::oe_add_component(weld, id_of<physics_joint_component>()));
    EXPECT_TRUE(bound.s.has_component<physics_joint_component>(weld));
    EXPECT_TRUE(bound.s.has_component<physics_component>(weld));

    /// the body stays while the joint needs it, and goes once the joint has
    EXPECT_FALSE(abi::oe_remove_component(weld, id_of<physics_component>()));
    EXPECT_TRUE(bound.s.has_component<physics_component>(weld));
    ASSERT_TRUE(abi::oe_remove_component(weld, id_of<physics_joint_component>()));
    EXPECT_TRUE(abi::oe_remove_component(weld, id_of<physics_component>()));
    EXPECT_FALSE(bound.s.has_component<physics_component>(weld));

    /// what is there already is left as it is
    const natural_t heavy = bound.s.create_object("Heavy").id;
    ASSERT_TRUE(abi::oe_add_component(heavy, id_of<physics_component>()));
    bound.s.try_get_component<physics_component>(heavy)->settings.mass = 7.f;
    ASSERT_TRUE(abi::oe_add_component(heavy, id_of<physics_joint_component>()));
    EXPECT_FLOAT_EQ(bound.s.try_get_component<physics_component>(heavy)->settings.mass, 7.f);

    /// one with no needs is added and taken off as before
    ASSERT_TRUE(abi::oe_add_component(heavy, id_of<grid_component>()));
    EXPECT_TRUE(abi::oe_remove_component(heavy, id_of<grid_component>()));
  }

  TEST_F(component_description_tests, a_scenes_text_has_an_enum_by_its_name_and_takes_its_number_too) {
    using namespace serialization;
    scene source("Named Enums");
    scene_object& object = source.create_object("Thing");
    grid_component grid = {};
    grid.plane = GRID_PLANE_XY;
    grid.coordinate_system = GRID_COORDINATES_POLAR;
    source.add_component<grid_component>(&object, std::move(grid));
    audio_source_component sound = {};
    sound.bus = static_cast<uint32_t>(audio_bus::MUSIC);
    source.add_component<audio_source_component>(&object, std::move(sound));
    ui_canvas_component canvas = {};
    canvas.space = canvas_space::WORLD;
    canvas.layer = canvas_layer::IN_WORLD;
    source.add_component<ui_canvas_component>(&object, std::move(canvas));
    ui_button_component button = {};
    button.on_click.push_back({ .written_in = ui_function_language::LUA, .name = "begin_game" });
    source.add_component<ui_button_component>(&object, std::move(button));
    physics_body::settings body = {};
    body.body_type = physics_body::DYNAMIC;
    body.shape.shape_kind = PHYSICS_SHAPE_CAPSULE;
    source.add_component<physics_component>(&object, physics_component{ body });

    const std::string text = write_scene_toml(capture_scene(source, default_codec_services()));
    EXPECT_NE(text.find("body_type = \"DYNAMIC\""), std::string::npos) << text;
    EXPECT_NE(text.find("shape_kind = \"PHYSICS_SHAPE_CAPSULE\""), std::string::npos) << text;
    EXPECT_NE(text.find("schema-version = 4"), std::string::npos);
    EXPECT_NE(text.find("plane = \"GRID_PLANE_XY\""), std::string::npos) << text;
    EXPECT_NE(text.find("coordinate_system = \"GRID_COORDINATES_POLAR\""), std::string::npos) << text;
    EXPECT_NE(text.find("bus = \"MUSIC\""), std::string::npos) << text;
    EXPECT_NE(text.find("space = \"WORLD\""), std::string::npos) << text;
    EXPECT_NE(text.find("layer = \"IN_WORLD\""), std::string::npos) << text;
    EXPECT_NE(text.find("written_in = \"LUA\""), std::string::npos) << text;

    const auto check = [](const std::string& from, const std::string_view form) {
      const scene_parse_result parsed = parse_scene_toml(from);
      ASSERT_TRUE(parsed.document.has_value()) << form << ": " << parsed.error;
      scene target("Named Enums Read");
      instantiate_scene(target, *parsed.document, default_codec_services());
      scene_object* thing = target.find_object("Thing");
      ASSERT_NE(thing, nullptr) << form;
      const grid_component* read_grid = target.get_component<grid_component>(thing);
      ASSERT_NE(read_grid, nullptr) << form;
      EXPECT_EQ(read_grid->plane, GRID_PLANE_XY) << form;
      EXPECT_EQ(read_grid->coordinate_system, GRID_COORDINATES_POLAR) << form;
      const audio_source_component* read_sound = target.get_component<audio_source_component>(thing);
      ASSERT_NE(read_sound, nullptr) << form;
      EXPECT_EQ(read_sound->bus, static_cast<uint32_t>(audio_bus::MUSIC)) << form;
      const ui_canvas_component* read_canvas = target.get_component<ui_canvas_component>(thing);
      ASSERT_NE(read_canvas, nullptr) << form;
      EXPECT_EQ(read_canvas->space, canvas_space::WORLD) << form;
      EXPECT_EQ(read_canvas->layer, canvas_layer::IN_WORLD) << form;
      const ui_button_component* read_button = target.get_component<ui_button_component>(thing);
      ASSERT_NE(read_button, nullptr) << form;
      ASSERT_EQ(read_button->on_click.size(), 1u) << form;
      EXPECT_EQ(read_button->on_click[0].written_in, ui_function_language::LUA) << form;
      const physics_component* read_body = target.get_component<physics_component>(thing);
      ASSERT_NE(read_body, nullptr) << form;
      EXPECT_EQ(read_body->settings.body_type, static_cast<uint32_t>(physics_body::DYNAMIC)) << form;
      EXPECT_EQ(read_body->settings.shape.shape_kind, static_cast<uint32_t>(PHYSICS_SHAPE_CAPSULE)) << form;
    };
    check(text, "names");

    /// the same scene as every file written before this has it: the numbers
    std::string numbers = text;
    const auto swap = [&numbers](const std::string_view name, const std::string_view number) {
      const size_t at = numbers.find(name);
      ASSERT_NE(at, std::string::npos) << name;
      numbers.replace(at, name.size(), number);
    };
    swap("\"GRID_PLANE_XY\"", "1");
    swap("\"GRID_COORDINATES_POLAR\"", "1");
    swap("\"MUSIC\"", "1");
    swap("\"WORLD\"", "1");
    swap("\"IN_WORLD\"", "1");
    swap("\"LUA\"", "1");
    swap("\"DYNAMIC\"", "2");
    swap("\"PHYSICS_SHAPE_CAPSULE\"", "3");
    check(numbers, "numbers");

    /// a name the enum has no value for is said, and the field keeps what it begins as
    std::string wrong = text;
    wrong.replace(wrong.find("\"GRID_PLANE_XY\""), std::string_view{ "\"GRID_PLANE_XY\"" }.size(), "\"GRID_PLANE_SIDEWAYS\"");
    const scene_parse_result parsed = parse_scene_toml(wrong);
    ASSERT_TRUE(parsed.document.has_value());
    EXPECT_TRUE(std::ranges::any_of(parsed.warnings, [](const std::string& warning) -> bool { return warning.find("plane") != std::string::npos; }));
  }

}  // namespace other
