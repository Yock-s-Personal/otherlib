/**
 * \file tests/scripting/component_fields_tests.cpp
 *
 * a native component's fields in the form a behaviour's are: what they are as a
 * description, their values as one stream, and a stream of changes taken back, for every
 * registered component and for each kind of field
 **/
#include <algorithm>
#include <cstring>
#include <format>
#include <limits>

#include <gtest/gtest.h>

#include "script/behavior_fields.hpp"

#include "object/grid_component.hpp"
#include "object/physics_joint_component.hpp"
#include "object/render_component.hpp"
#include "object/transform.hpp"
#include "object/ui_button_component.hpp"
#include "scene/scene.hpp"

#include "scripting/binding_descriptor.hpp"
#include "scripting/component_fields.hpp"
#include "scripting/dotnet_bindings/inspector_bindings.hpp"
#include "scripting/dotnet_bindings/scene_bindings.hpp"
#include "scripting/enum_description.hpp"
#include "scripting/other_abi.hpp"

#include "other_test.hpp"

namespace other {

  namespace test {

    enum class fields_bits : uint32_t {
      NONE = 0,
      FIRST = 1,
      SECOND = 2,
      THIRD = 4,
    };

    struct every_part {
      float amount = 1.f;
      std::string name = "part";

      bool operator==(const every_part&) const = default;
    };

    /// a field of every type a component's field can be
    struct every_field {
      bool flag = false;
      int8_t tiny = -1;
      int16_t little = -2;
      int32_t whole = -3;
      int64_t big = -4;
      uint8_t utiny = 1;
      uint16_t ulittle = 2;
      uint32_t uwhole = 3;
      uint64_t ubig = 4;
      float ratio = 0.5f;
      double precise = 0.25;
      std::string label = "as made";
      grid_plane plane = GRID_PLANE_XZ;
      uint32_t bits = 0;
      glm::vec2 two{ 0.f, 0.f };
      glm::vec3 three{ 0.f, 0.f, 0.f };
      glm::vec4 tint{ 1.f, 1.f, 1.f, 1.f };
      glm::quat turn{ 1.f, 0.f, 0.f, 0.f };
      natural_t texture = 0;
      std::string target = "";
      every_part part = {};
      ostd::vector<int32_t> numbers = {};
      ostd::vector<every_part> parts = {};
      float limited = 0.f;
      float kept = 7.f;

      bool operator==(const every_field&) const = default;
    };

  }  // namespace test

  template <>
  struct enum_is_flags<test::fields_bits> : std::true_type {};

}  // namespace other

OTHER_REFLECT(
  other::test::every_part,
  field(amount, other::attr::serializable()),
  field(name, other::attr::serializable()))

OTHER_REFLECT(
  other::test::every_field,
  field(flag, other::attr::serializable()),
  field(tiny, other::attr::serializable()),
  field(little, other::attr::serializable()),
  field(whole, other::attr::serializable()),
  field(big, other::attr::serializable()),
  field(utiny, other::attr::serializable()),
  field(ulittle, other::attr::serializable()),
  field(uwhole, other::attr::serializable()),
  field(ubig, other::attr::serializable()),
  field(ratio, other::attr::serializable()),
  field(precise, other::attr::serializable()),
  field(label, other::attr::serializable()),
  field(plane, other::attr::serializable()),
  field(bits, other::attr::serializable(), other::attr::enum_of<other::test::fields_bits>()),
  field(two, other::attr::serializable()),
  field(three, other::attr::serializable()),
  field(tint, other::attr::serializable(), other::attr::color()),
  field(turn, other::attr::serializable()),
  field(texture, other::attr::serializable(), other::attr::asset_identifier_field(other::asset::TEXTURE)),
  field(target, other::attr::serializable(), other::attr::object_name()),
  field(part, other::attr::serializable()),
  field(numbers, other::attr::serializable()),
  field(parts, other::attr::serializable()),
  field(limited, other::attr::serializable(), other::attr::clamp<float>(0.f, 10.f)),
  field(kept, other::attr::serializable(false)))

namespace other {

  namespace {

    using kind = behavior_field_kind;

    template <typename T>
    const component_binding_descriptor* described() {
      const std::string full{ refl::reflect<T>().name };
      const size_t scope = full.rfind("::");
      return abi::oe_get_registry().find_component(FNV(scope == std::string::npos ? full : full.substr(scope + 2)));
    }

    const behavior_fields::field* find(const ostd::vector<behavior_fields::field>& fields, const std::string_view name) {
      const auto found = std::ranges::find(fields, name, &behavior_fields::field::name);
      return found != fields.end() ? &*found : nullptr;
    }

    const behavior_field_description* find(const ostd::vector<behavior_field_description>& fields, const std::string_view name) {
      const auto found = std::ranges::find_if(fields, [name](const behavior_field_description& field) -> bool { return field.name == name; });
      return found != fields.end() ? &*found : nullptr;
    }

    /// what a field's description says under a name the engine's own reader does not keep
    std::string said(std::span<const uint8_t> description, const std::string_view field, const std::string_view what) {
      ostd::vector<behavior_fields::field> fields;
      ostd::vector<behavior_fields::field> about;
      if (!behavior_fields::read(description, fields)) {
        return "<unreadable>";
      }
      const behavior_fields::field* of = find(fields, field);
      if (of == nullptr || !behavior_fields::read(of->body, about)) {
        return "<no such field>";
      }
      const behavior_fields::field* is = find(about, what);
      return is != nullptr ? std::string{ is->text() } : "<not said>";
    }

    /// a list's body, from what each of it holds
    ostd::vector<uint8_t> list_of(kind of, std::initializer_list<ostd::vector<uint8_t>> bodies) {
      ostd::vector<uint8_t> body;
      const auto put = [&body](const auto& value) {
        const auto* bytes = reinterpret_cast<const uint8_t*>(&value);
        body.insert(body.end(), bytes, bytes + sizeof(value));
      };
      put(static_cast<uint32_t>(bodies.size()));
      for (const ostd::vector<uint8_t>& one : bodies) {
        put(static_cast<uint8_t>(of));
        put(static_cast<uint32_t>(one.size()));
        body.insert(body.end(), one.begin(), one.end());
      }
      return body;
    }

    ostd::vector<uint8_t> function_named(const std::string_view language, const std::string_view name) {
      behavior_fields::writer function;
      if (!language.empty()) {
        function.add_text("written_in", kind::ENUM, language);
      }
      function.add_text("name", kind::TEXT, name);
      return function.take();
    }

    const component_fields::asset_paths kNoAssets = {};

  }  // namespace

  class component_fields_tests : public other_test {
   protected:
    bool script_and_physics() const override { return true; }

    /// a scene the bindings act on for as long as it lives
    struct bound_scene {
      scene s{ "Fields Scene" };

      bound_scene() { detail::set_scene_for_bindings(&s); }
      ~bound_scene() { detail::set_scene_for_bindings(nullptr); }
      bound_scene(const bound_scene&) = delete;
      bound_scene& operator=(const bound_scene&) = delete;
    };

    static ostd::vector<uint8_t> captured(natural_t object_id, natural_t component_id) {
      ostd::vector<uint8_t> bytes(static_cast<size_t>(bindings::native_component_capture(object_id, component_id, nullptr, 0)));
      EXPECT_EQ(bindings::native_component_capture(object_id, component_id, bytes.data(), static_cast<int32_t>(bytes.size())), static_cast<int32_t>(bytes.size()));
      return bytes;
    }
  };

  TEST_F(component_fields_tests, every_component_says_its_fields_and_holds_them_in_one_stream) {
    bound_scene bound;
    size_t looked_at = 0;
    for (const uint64_t id : abi::oe_get_registry().get_component_order()) {
      const component_binding_descriptor* component = abi::oe_get_registry().find_component(id);
      ASSERT_NE(component, nullptr);
      /// an object's scripts say their own fields
      if (component->name == "script_component") {
        continue;
      }
      SCOPED_TRACE(component->name);

      ostd::vector<behavior_field_description> says;
      ASSERT_TRUE(behavior_fields::read_description(component_fields::describe(component->fields), says));
      for (const behavior_field_description& field : says) {
        EXPECT_NE(field.kind, kind::NONE) << field.name;
        EXPECT_FALSE(field.label.empty()) << field.name;
        if (field.kind == kind::ENUM) {
          EXPECT_FALSE(field.members.empty()) << field.name;
        }
        if (field.kind == kind::STRUCT) {
          EXPECT_FALSE(field.fields.empty()) << field.name;
        }
        if (field.kind == kind::LIST) {
          ASSERT_EQ(field.element.size(), 1u) << field.name;
          EXPECT_NE(field.element[0].kind, kind::NONE) << field.name;
        }
      }

      scene_object& object = bound.s.create_object(component->name);
      ASSERT_NE(component->add_fn(&bound.s, object.id), nullptr);
      const ostd::vector<uint8_t> values = captured(object.id, id);
      ostd::vector<behavior_fields::field> fields;
      ASSERT_TRUE(behavior_fields::read(values, fields));

      /// the stream has the fields the description has, each of the kind it says
      ASSERT_EQ(fields.size(), says.size());
      for (size_t i = 0; i < fields.size(); ++i) {
        EXPECT_EQ(fields[i].name, says[i].name);
        EXPECT_EQ(fields[i].kind, says[i].kind) << says[i].name;
      }

      /// what it holds given back to it leaves it holding the same
      bindings::native_component_apply(object.id, id, values.data(), static_cast<int32_t>(values.size()));
      EXPECT_EQ(captured(object.id, id), values);
      ++looked_at;
    }
    EXPECT_GE(looked_at, 15u);
  }

  TEST_F(component_fields_tests, a_field_of_every_type_goes_out_and_comes_back) {
    const component_binding_descriptor made = make_component_descriptor<test::every_field>("every_field");
    const ostd::vector<field_binding_descriptor>& fields = made.fields;

    /// each is of the kind its type is, a number of any width as one of 32 bits or 64
    const std::pair<std::string_view, kind> expected[] = {
      { "flag", kind::BOOL },
      { "tiny", kind::INT32 },
      { "little", kind::INT32 },
      { "whole", kind::INT32 },
      { "big", kind::INT64 },
      { "utiny", kind::UINT32 },
      { "ulittle", kind::UINT32 },
      { "uwhole", kind::UINT32 },
      { "ubig", kind::UINT64 },
      { "ratio", kind::FLOAT },
      { "precise", kind::DOUBLE },
      { "label", kind::TEXT },
      { "plane", kind::ENUM },
      { "bits", kind::ENUM },
      { "two", kind::VEC2 },
      { "three", kind::VEC3 },
      { "tint", kind::VEC4 },
      { "turn", kind::QUAT },
      { "texture", kind::ASSET },
      { "target", kind::TEXT },
      { "part", kind::STRUCT },
      { "numbers", kind::LIST },
      { "parts", kind::LIST },
      { "limited", kind::FLOAT },
      { "kept", kind::FLOAT },
    };
    ostd::vector<behavior_field_description> says;
    ASSERT_TRUE(behavior_fields::read_description(component_fields::describe(fields), says));
    ASSERT_EQ(says.size(), std::size(expected));
    for (size_t i = 0; i < says.size(); ++i) {
      EXPECT_EQ(says[i].name, expected[i].first);
      EXPECT_EQ(says[i].kind, expected[i].second) << expected[i].first;
    }
    EXPECT_TRUE(find(says, "tint")->color);
    EXPECT_TRUE(find(says, "kept")->read_only);
    EXPECT_TRUE(find(says, "limited")->has_range);
    EXPECT_EQ(find(says, "numbers")->element[0].kind, kind::INT32);
    EXPECT_EQ(find(says, "parts")->element[0].kind, kind::STRUCT);

    const component_fields::asset_paths assets = {
      .path_of = [](natural_t asset_id) -> std::string { return std::format("textures/{}.png", asset_id); },
      .id_of = [](const std::string& path) -> natural_t { return path == "textures/42.png" ? 42 : 0; },
    };

    test::every_field filled;
    filled.flag = true;
    filled.tiny = -100;
    filled.little = -30000;
    filled.whole = -2000000000;
    filled.big = -9000000000000000000;
    filled.utiny = 200;
    filled.ulittle = 60000;
    filled.uwhole = 4000000000u;
    filled.ubig = std::numeric_limits<uint64_t>::max() - 5;
    filled.ratio = 0.1f;
    filled.precise = 0.1;
    filled.label = "h\xC3\xA9ro \"quoted\"";
    filled.plane = GRID_PLANE_YZ;
    filled.bits = 6;
    filled.two = { 1.f, 2.f };
    filled.three = { 0.f, 1.5f, -3.f };
    filled.tint = { 0.25f, 0.5f, 0.75f, 1.f };
    filled.turn = glm::quat{ 0.5f, 0.5f, 0.5f, 0.5f };
    filled.texture = 42;
    filled.target = "Held";
    filled.part = { .amount = 3.f, .name = "inside" };
    filled.numbers = { 3, -1, 4 };
    filled.parts = { { .amount = 1.f, .name = "first" }, { .amount = 2.f, .name = "second" } };
    filled.limited = 6.f;
    filled.kept = 9.f;
    const ostd::vector<uint8_t> stream = component_fields::capture(fields, &filled, assets);

    /// into one as it is made: every field has what the stream has, but the one nobody edits
    test::every_field taken;
    EXPECT_TRUE(component_fields::apply(fields, &taken, stream, assets));
    EXPECT_FLOAT_EQ(taken.kept, 7.f);
    taken.kept = 9.f;
    EXPECT_EQ(taken, filled);
    EXPECT_EQ(component_fields::capture(fields, &taken, assets), stream);

    /// a number is held to its range, and one too wide for its field does not spill past it
    behavior_fields::writer change;
    change.add_value<float>("limited", kind::FLOAT, 50.f);
    change.add_value<int32_t>("tiny", kind::INT32, 300);
    change.add_value<uint32_t>("ulittle", kind::UINT32, 70000u);
    EXPECT_TRUE(component_fields::apply(fields, &taken, change.take(), assets));
    EXPECT_FLOAT_EQ(taken.limited, 10.f);
    EXPECT_EQ(taken.tiny, static_cast<int8_t>(300));
    EXPECT_EQ(taken.ulittle, static_cast<uint16_t>(70000u));
    EXPECT_EQ(taken.little, filled.little);
    EXPECT_EQ(taken.uwhole, filled.uwhole);
    EXPECT_EQ(taken.flag, filled.flag);
  }

  TEST_F(component_fields_tests, what_a_field_is_reaches_its_description) {
    const ostd::vector<uint8_t> grid = component_fields::describe(described<grid_component>()->fields);
    ostd::vector<behavior_field_description> says;
    ASSERT_TRUE(behavior_fields::read_description(grid, says));

    const behavior_field_description* width = find(says, "line_width");
    ASSERT_NE(width, nullptr);
    EXPECT_EQ(width->kind, kind::FLOAT);
    EXPECT_EQ(width->label, "Line Width");
    EXPECT_FALSE(width->tooltip.empty());
    EXPECT_TRUE(width->has_range);
    EXPECT_FLOAT_EQ(width->range_min, 0.5f);
    EXPECT_FLOAT_EQ(width->range_max, 16.f);

    const behavior_field_description* color = find(says, "line_color");
    ASSERT_NE(color, nullptr);
    EXPECT_TRUE(color->color);

    /// an enum's values by the names the code has, and beside them the names to show;
    ///  the count of them is no value to choose
    const behavior_field_description* plane = find(says, "plane");
    ASSERT_NE(plane, nullptr);
    EXPECT_EQ(plane->kind, kind::ENUM);
    EXPECT_EQ(plane->members, (ostd::vector<std::string>{ "GRID_PLANE_XZ", "GRID_PLANE_XY", "GRID_PLANE_YZ" }));
    EXPECT_EQ(said(grid, "plane", "shown"), "XZ\nXY\nYZ");

    /// an asset says of what kind, a text that it names an object
    const ostd::vector<uint8_t> render = component_fields::describe(described<render_component>()->fields);
    uint32_t asset_kind = 0;
    const std::string kind_bytes = said(render, "model_asset_id", "asset-kind");
    ASSERT_EQ(kind_bytes.size(), sizeof(asset_kind));
    std::memcpy(&asset_kind, kind_bytes.data(), sizeof(asset_kind));
    EXPECT_EQ(asset_kind, static_cast<uint32_t>(asset::MODEL_SOURCE));
    ASSERT_TRUE(behavior_fields::read_description(render, says));
    ASSERT_NE(find(says, "model_asset_id"), nullptr);
    EXPECT_EQ(find(says, "model_asset_id")->kind, kind::ASSET);
    /// what only the engine uses is no row
    EXPECT_EQ(find(says, "obj_model"), nullptr);

    const ostd::vector<uint8_t> joint = component_fields::describe(described<physics_joint_component>()->fields);
    ostd::vector<behavior_fields::field> joint_fields;
    ASSERT_TRUE(behavior_fields::read(joint, joint_fields));
    EXPECT_TRUE(std::ranges::any_of(joint_fields, [&joint](const behavior_fields::field& field) -> bool { return said(joint, field.name, "names-object") == std::string(1, '\x01'); }));

    /// a list says what one of it is, and what is inside a field nobody edits is not
    ///  edited either
    ASSERT_TRUE(behavior_fields::read_description(component_fields::describe(described<ui_button_component>()->fields), says));
    const behavior_field_description* on_click = find(says, "on_click");
    ASSERT_NE(on_click, nullptr);
    EXPECT_EQ(on_click->kind, kind::LIST);
    ASSERT_EQ(on_click->element.size(), 1u);
    EXPECT_EQ(on_click->element[0].kind, kind::STRUCT);
    ASSERT_EQ(on_click->element[0].fields.size(), 2u);
    EXPECT_EQ(on_click->element[0].fields[0].kind, kind::ENUM);
    EXPECT_EQ(on_click->element[0].fields[1].kind, kind::TEXT);

    ASSERT_TRUE(behavior_fields::read_description(component_fields::describe(described<transform>()->fields), says));
    const behavior_field_description* basis = find(says, "local_basis");
    if (basis != nullptr) {
      EXPECT_TRUE(basis->read_only);
      for (const behavior_field_description& inside : basis->fields) {
        EXPECT_TRUE(inside.read_only) << inside.name;
      }
    }
    ASSERT_NE(find(says, "local_rotation_quat"), nullptr);
    EXPECT_EQ(find(says, "local_rotation_quat")->kind, kind::QUAT);
    EXPECT_EQ(find(says, "local_rotation_quat")->label, "Rotation");
  }

  TEST_F(component_fields_tests, a_field_is_given_its_value_by_its_name) {
    const ostd::vector<field_binding_descriptor>& fields = described<grid_component>()->fields;
    grid_component grid;
    const grid_component as_made = grid;

    behavior_fields::writer change;
    change.add_value<float>("line_width", kind::FLOAT, 2.5f);
    change.add_text("plane", kind::ENUM, "GRID_PLANE_XY");
    EXPECT_TRUE(component_fields::apply(fields, &grid, change.take(), kNoAssets));
    EXPECT_FLOAT_EQ(grid.line_width, 2.5f);
    EXPECT_EQ(grid.plane, GRID_PLANE_XY);

    /// a number is held to the range its field has
    change.add_value<float>("line_width", kind::FLOAT, 400.f);
    EXPECT_TRUE(component_fields::apply(fields, &grid, change.take(), kNoAssets));
    EXPECT_FLOAT_EQ(grid.line_width, 16.f);

    /// an enum's value is its name, or the number it is
    change.add_text("plane", kind::ENUM, "2");
    EXPECT_TRUE(component_fields::apply(fields, &grid, change.take(), kNoAssets));
    EXPECT_EQ(grid.plane, GRID_PLANE_YZ);

    /// what is no member, a field there is none of and a value of another kind change nothing
    change.add_text("plane", kind::ENUM, "GRID_PLANE_SIDEWAYS");
    change.add_value<float>("no_such_field", kind::FLOAT, 1.f);
    change.add_value<int64_t>("line_width", kind::INT64, 3);
    EXPECT_FALSE(component_fields::apply(fields, &grid, change.take(), kNoAssets));
    EXPECT_EQ(grid.plane, GRID_PLANE_YZ);
    EXPECT_FLOAT_EQ(grid.line_width, 16.f);
    EXPECT_EQ(grid.line_color, as_made.line_color);

    /// a stream cut short changes nothing
    change.add_value<float>("line_width", kind::FLOAT, 1.f);
    ostd::vector<uint8_t> cut = change.take();
    cut.pop_back();
    EXPECT_FALSE(component_fields::apply(fields, &grid, cut, kNoAssets));
    EXPECT_FLOAT_EQ(grid.line_width, 16.f);
  }

  TEST_F(component_fields_tests, a_rotation_is_x_y_z_w_and_what_nobody_edits_is_left) {
    const ostd::vector<field_binding_descriptor>& fields = described<transform>()->fields;
    transform placed;
    const orthonormal_basis basis_as_made = placed.local_basis;

    const float turn[4] = { 0.f, 0.7071068f, 0.f, 0.7071068f };
    behavior_fields::writer change;
    change.add_value("local_rotation_quat", kind::QUAT, turn);
    change.add_value("local_position", kind::VEC3, glm::vec3{ 1.f, 2.f, 3.f });
    /// the basis is said with its own fields, and is not to be set
    ostd::vector<behavior_fields::field> held;
    ASSERT_TRUE(behavior_fields::read(component_fields::capture(fields, &placed, kNoAssets), held));
    if (const behavior_fields::field* basis = find(held, "local_basis"); basis != nullptr) {
      behavior_fields::writer inside;
      ostd::vector<behavior_fields::field> axes;
      ASSERT_TRUE(behavior_fields::read(basis->body, axes));
      for (const behavior_fields::field& axis : axes) {
        const glm::vec3 other_way{ 9.f, 9.f, 9.f };
        inside.add_value(axis.name, axis.kind, other_way);
      }
      const ostd::vector<uint8_t> stream = inside.take();
      change.add("local_basis", kind::STRUCT, stream);
    }
    EXPECT_TRUE(component_fields::apply(fields, &placed, change.take(), kNoAssets));

    EXPECT_FLOAT_EQ(placed.local_rotation_quat.w, 0.7071068f);
    EXPECT_FLOAT_EQ(placed.local_rotation_quat.y, 0.7071068f);
    EXPECT_FLOAT_EQ(placed.local_rotation_quat.x, 0.f);
    EXPECT_EQ(placed.local_position, (glm::vec3{ 1.f, 2.f, 3.f }));
    EXPECT_EQ(std::memcmp(&placed.local_basis, &basis_as_made, sizeof(orthonormal_basis)), 0);

    ASSERT_TRUE(behavior_fields::read(component_fields::capture(fields, &placed, kNoAssets), held));
    const behavior_fields::field* rotation = find(held, "local_rotation_quat");
    ASSERT_NE(rotation, nullptr);
    ASSERT_EQ(rotation->body.size(), sizeof(turn));
    EXPECT_EQ(std::memcmp(rotation->body.data(), turn, sizeof(turn)), 0);
  }

  TEST_F(component_fields_tests, an_asset_is_its_path_in_the_stream) {
    const ostd::vector<field_binding_descriptor>& fields = described<render_component>()->fields;
    const component_fields::asset_paths assets = {
      .path_of = [](natural_t asset_id) -> std::string { return asset_id == 7 ? "models/crate.fbx" : ""; },
      .id_of = [](const std::string& path) -> natural_t { return path == "models/barrel.fbx" ? 9 : 0; },
    };

    render_component drawn;
    drawn.model_asset_id = 7;
    ostd::vector<behavior_fields::field> held;
    ASSERT_TRUE(behavior_fields::read(component_fields::capture(fields, &drawn, assets), held));
    const behavior_fields::field* model = find(held, "model_asset_id");
    ASSERT_NE(model, nullptr);
    EXPECT_EQ(model->kind, kind::ASSET);
    EXPECT_EQ(model->text(), "models/crate.fbx");
    ASSERT_NE(find(held, "material_asset_id"), nullptr);
    EXPECT_TRUE(find(held, "material_asset_id")->text().empty());

    behavior_fields::writer change;
    change.add_text("model_asset_id", kind::ASSET, "models/barrel.fbx");
    EXPECT_TRUE(component_fields::apply(fields, &drawn, change.take(), assets));
    EXPECT_EQ(drawn.model_asset_id, 9u);

    /// with nobody to say which asset a path is, it is left as it is
    change.add_text("model_asset_id", kind::ASSET, "models/crate.fbx");
    EXPECT_FALSE(component_fields::apply(fields, &drawn, change.take(), kNoAssets));
    EXPECT_EQ(drawn.model_asset_id, 9u);

    /// no path is no asset
    change.add_text("model_asset_id", kind::ASSET, "");
    EXPECT_TRUE(component_fields::apply(fields, &drawn, change.take(), assets));
    EXPECT_EQ(drawn.model_asset_id, 0u);
  }

  TEST_F(component_fields_tests, a_list_goes_out_and_comes_back_whole) {
    const ostd::vector<field_binding_descriptor>& fields = described<ui_button_component>()->fields;
    ui_button_component button;
    button.on_click.push_back({ .written_in = ui_function_language::DOTNET, .name = "Menu.Open" });
    button.on_click.push_back({ .written_in = ui_function_language::LUA, .name = "menu.close" });

    ostd::vector<behavior_fields::field> held;
    ASSERT_TRUE(behavior_fields::read(component_fields::capture(fields, &button, kNoAssets), held));
    const behavior_fields::field* on_click = find(held, "on_click");
    ASSERT_NE(on_click, nullptr);
    ASSERT_EQ(on_click->kind, kind::LIST);
    ostd::vector<behavior_fields::field> functions;
    ASSERT_TRUE(behavior_fields::read_list(on_click->body, functions));
    ASSERT_EQ(functions.size(), 2u);
    EXPECT_EQ(functions[1].kind, kind::STRUCT);
    ostd::vector<behavior_fields::field> second;
    ASSERT_TRUE(behavior_fields::read(functions[1].body, second));
    ASSERT_NE(find(second, "name"), nullptr);
    EXPECT_EQ(find(second, "name")->text(), "menu.close");
    EXPECT_EQ(find(second, "written_in")->text(), "LUA");

    /// longer: one that says only its name has the language a new one has
    behavior_fields::writer change;
    change.add("on_click", kind::LIST,
               list_of(kind::STRUCT, { function_named("LUA", "first"), function_named("DOTNET", "second"), function_named("", "third") }));
    EXPECT_TRUE(component_fields::apply(fields, &button, change.take(), kNoAssets));
    ASSERT_EQ(button.on_click.size(), 3u);
    EXPECT_EQ(button.on_click[0], (ui_function{ .written_in = ui_function_language::LUA, .name = "first" }));
    EXPECT_EQ(button.on_click[1], (ui_function{ .written_in = ui_function_language::DOTNET, .name = "second" }));
    EXPECT_EQ(button.on_click[2], (ui_function{ .written_in = ui_function{}.written_in, .name = "third" }));

    /// shorter, and to nothing
    change.add("on_click", kind::LIST, list_of(kind::STRUCT, { function_named("LUA", "only") }));
    EXPECT_TRUE(component_fields::apply(fields, &button, change.take(), kNoAssets));
    ASSERT_EQ(button.on_click.size(), 1u);
    EXPECT_EQ(button.on_click[0].name, "only");

    /// a list cut short, and one that holds what is not a function, change nothing
    ostd::vector<uint8_t> cut = list_of(kind::STRUCT, { function_named("LUA", "a"), function_named("LUA", "b") });
    cut.resize(cut.size() - 3);
    change.add("on_click", kind::LIST, cut);
    EXPECT_FALSE(component_fields::apply(fields, &button, change.take(), kNoAssets));
    change.add("on_click", kind::LIST, list_of(kind::TEXT, { ostd::vector<uint8_t>{ 'a' } }));
    EXPECT_FALSE(component_fields::apply(fields, &button, change.take(), kNoAssets));
    ASSERT_EQ(button.on_click.size(), 1u);
    EXPECT_EQ(button.on_click[0].name, "only");

    change.add("on_click", kind::LIST, list_of(kind::STRUCT, {}));
    EXPECT_TRUE(component_fields::apply(fields, &button, change.take(), kNoAssets));
    EXPECT_TRUE(button.on_click.empty());
  }

  TEST_F(component_fields_tests, an_enum_whose_members_combine_is_the_names_of_those_it_has) {
    uint32_t bits = 5;
    field_binding_descriptor field;
    field.name = "bits";
    field.label = "Bits";
    field.type = value_type::UINT32;
    field.size = sizeof(bits);
    field.enumeration = &describe_enum<test::fields_bits>();
    ASSERT_TRUE(field.enumeration->flags);
    const ostd::vector<field_binding_descriptor> fields = { field };

    ostd::vector<behavior_fields::field> held;
    ASSERT_TRUE(behavior_fields::read(component_fields::capture(fields, &bits, kNoAssets), held));
    ASSERT_EQ(held.size(), 1u);
    EXPECT_EQ(held[0].kind, kind::ENUM);
    EXPECT_EQ(held[0].text(), "FIRST, THIRD");

    behavior_fields::writer change;
    change.add_text("bits", kind::ENUM, "SECOND, THIRD");
    EXPECT_TRUE(component_fields::apply(fields, &bits, change.take(), kNoAssets));
    EXPECT_EQ(bits, 6u);
    change.add_text("bits", kind::ENUM, "0");
    EXPECT_TRUE(component_fields::apply(fields, &bits, change.take(), kNoAssets));
    EXPECT_EQ(bits, 0u);
    change.add_text("bits", kind::ENUM, "FIRST, NO_SUCH_BIT");
    EXPECT_FALSE(component_fields::apply(fields, &bits, change.take(), kNoAssets));
    EXPECT_EQ(bits, 0u);

    /// it says its members combine, and one that is no bit is no member to tick
    const ostd::vector<uint8_t> description = component_fields::describe(fields);
    EXPECT_EQ(said(description, "bits", "flags"), std::string(1, '\x01'));
    EXPECT_EQ(said(description, "bits", "members"), "FIRST\nSECOND\nTHIRD");
  }

  TEST_F(component_fields_tests, the_bindings_answer_with_a_size_and_write_only_what_fits) {
    bound_scene bound;
    scene_object& object = bound.s.create_object("Gridded");
    const component_binding_descriptor* grid = described<grid_component>();
    ASSERT_NE(grid, nullptr);
    const natural_t id = grid->component_id;

    const int32_t described_size = bindings::native_component_describe(id, nullptr, 0);
    ASSERT_GT(described_size, 4);
    ostd::vector<uint8_t> bytes(static_cast<size_t>(described_size), 0xAB);
    EXPECT_EQ(bindings::native_component_describe(id, bytes.data(), described_size - 1), described_size);
    EXPECT_TRUE(std::ranges::all_of(bytes, [](uint8_t byte) -> bool { return byte == 0xAB; }));
    EXPECT_EQ(bindings::native_component_describe(id, bytes.data(), described_size), described_size);
    EXPECT_EQ(bytes, component_fields::describe(grid->fields));
    EXPECT_EQ(bindings::native_component_describe(0xDEAD, bytes.data(), described_size), 0);

    /// an object that has none of the kind has nothing to say, and takes nothing
    behavior_fields::writer change;
    change.add_value<float>("line_width", kind::FLOAT, 3.f);
    const ostd::vector<uint8_t> edit = change.take();
    EXPECT_EQ(bindings::native_component_capture(object.id, id, bytes.data(), described_size), 0);
    EXPECT_FALSE(bindings::native_component_apply(object.id, id, edit.data(), static_cast<int32_t>(edit.size())));

    ASSERT_NE(grid->add_fn(&bound.s, object.id), nullptr);
    EXPECT_TRUE(bindings::native_component_apply(object.id, id, edit.data(), static_cast<int32_t>(edit.size())));
    EXPECT_FLOAT_EQ(bound.s.get_component<grid_component>(&object)->line_width, 3.f);
    EXPECT_FALSE(bindings::native_component_apply(object.id, id, nullptr, 8));
    EXPECT_FALSE(bindings::native_component_apply(0xDEAD, id, edit.data(), static_cast<int32_t>(edit.size())));
    EXPECT_GT(captured(object.id, id).size(), 4u);
  }

}  // namespace other
