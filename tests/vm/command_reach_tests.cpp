/**
 * \file tests/vm/command_reach_tests.cpp
 *
 * what a script reaches past its own numbers: a field of a component by its dotted name, a
 * component's enums, and a text built from parts while the program runs
 **/
#include <array>
#include <bit>
#include <format>
#include <string>
#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "object/character_controller_component.hpp"
#include "object/grid_component.hpp"
#include "object/physics_component.hpp"
#include "object/transform.hpp"
#include "object/ui_text_component.hpp"
#include "scene/scene.hpp"

#include "scripting/binding_descriptor.hpp"
#include "scripting/bindings.hpp"
#include "scripting/component_reach.hpp"
#include "scripting/other_abi.hpp"
#include "scripting/scene_for_bindings.hpp"
#include "vm/builtin_command_devices.hpp"
#include "vm/command_bus.hpp"
#include "vm/command_device.hpp"
#include "vm/command_files/callable_blocks.hpp"
#include "vm/command_files/ocmd_toolchain.hpp"
#include "vm/command_language/command_lowering.hpp"
#include "vm/diagnostics/diagnostic_engine.hpp"
#include "vm/diagnostics/diagnostic_sink.hpp"
#include "vm/other_device.hpp"
#include "vm/vm.hpp"
#include "vm/vm_error.hpp"

#include "other_test.hpp"

namespace other {
  namespace {

    /// a run test ends in out(...) or outf(...): rf still holds the argument when the program stops
    constexpr std::string_view kPrelude = "fn out(value) { return value }\nfn float outf(float value) { return value }\n";

    /// what the probe's rows were last told
    struct probe_record {
      std::vector<std::string> said;
      std::vector<std::array<float, 4>> seen;
      std::vector<double> noted;
    };

    probe_record& record() {
      static probe_record kept;
      return kept;
    }

    constexpr value_descriptor kNothing = { device_value_kind::NOTHING, "nothing" };
    constexpr value_descriptor kNumber[] = { { device_value_kind::INTEGER, "value" } };
    constexpr value_descriptor kDecimal[] = { { device_value_kind::DECIMAL, "value" } };
    constexpr value_descriptor kText[] = { { device_value_kind::TEXT, "text" } };
    constexpr value_descriptor kVec4[] = { { device_value_kind::VEC4, "value" } };

    /// a device nothing but these tests has: it makes an object and an asset of a number, and
    ///  keeps what it is told
    class probe_device : public command_device {
     public:
      enum function : uint8_t {
        OBJECT,
        ASSET,
        SAY,
        ECHO,
        LENGTH,
        SEE,
        NOTE,
        NUM_FUNCTIONS
      };

      std::string_view device_name() const override { return "probe"; }
      uint8_t device_id() const override { return builtin_command_device_id::OTHER_DEVICE_USER_RANGE_START; }

      std::span<const function_descriptor> functions() const override {
        constexpr static function_descriptor kFunctions[] = {
          { OBJECT, "object", kNumber, { device_value_kind::OBJECT, "object" }, &object },
          { ASSET, "asset", kNumber, { device_value_kind::ASSET, "asset" }, &asset },
          { SAY, "say", kText, kNothing, &say },
          { ECHO, "echo", kText, { device_value_kind::TEXT, "said" }, &echo },
          { LENGTH, "length", kText, { device_value_kind::INTEGER, "length" }, &length },
          { SEE, "see", kVec4, kNothing, &see },
          { NOTE, "note", kDecimal, kNothing, &note },
        };
        return kFunctions;
      }

     private:
      static void object(command_device&, device_call& call) { call.give_object(static_cast<natural_t>(call.integer(0))); }
      static void asset(command_device&, device_call& call) { call.give_asset(static_cast<natural_t>(call.integer(0))); }
      static void say(command_device&, device_call& call) { record().said.emplace_back(call.text(0)); }
      static void echo(command_device&, device_call& call) { call.give_text(std::format("<{}>", call.text(0))); }
      static void length(command_device&, device_call& call) { call.give_integer(static_cast<int64_t>(call.text(0).size())); }
      static void note(command_device&, device_call& call) { record().noted.push_back(call.decimal(0)); }

      static void see(command_device&, device_call& call) {
        const auto& parts = call.arguments[0].components;
        record().seen.push_back({ parts[0], parts[1], parts[2], parts[3] });
      }
    };

    class telling_sink : public diagnostic_sink {
     public:
      explicit telling_sink(std::string& said) : said(said) {}

      void handle(diagnostic& diag) override {
        said += diag.final_message + "\n";
      }

     private:
      std::string& said;
    };

    /// a scene the bindings act on for as long as it lives, with one object in it
    struct bound_scene {
      scene s{ "Reach Scene" };
      natural_t door = 0;

      bound_scene() {
        detail::set_scene_for_bindings(&s);
        door = s.create_object("Door").id;
      }
      ~bound_scene() { detail::set_scene_for_bindings(nullptr); }
      bound_scene(const bound_scene&) = delete;
      bound_scene& operator=(const bound_scene&) = delete;

      /// the line that gives a program the object
      std::string held() const { return std::format("let door = probe object {}\n", door); }
    };

    struct program_end {
      uint64_t rf = 0;
      uint64_t flag = 0;
      uint16_t scratch_used = 0;
    };

  }  // namespace

  class command_reach_tests : public other_test {
   protected:
    bool script_and_physics() const override { return true; }

    void SetUp() override {
      other_test::SetUp();
      record() = {};
      said.clear();
      describe_native_components();
    }

    static void fill(command_bus& bus) {
      register_builtin_command_devices(bus);
      bus.register_device(make_scope<probe_device>());
    }

    /// the OASM for text as the only file of a build; empty when it has errors
    std::string lower(const std::string_view text) {
      command_bus bus;
      fill(bus);
      diagnostic_engine diag;
      telling_sink sink{ said };
      const scoped_diagnostic_sink sink_scope(&diag, "telling-sink", &sink);
      const opt<command_file> file = ocmd_toolchain{}.parse_command_source("test.ocmd", text, &diag);
      if (!file.has_value()) {
        return {};
      }
      return command_lowering{ bus, "test.ocmd", {}, {} }.lower(*file, &diag).oasm;
    }

    /// text with kPrelude in front, as the one file of a program. what went wrong is in said
    obin_build_result build(const std::string_view text, ocmd_link_options options = {}) {
      command_bus bus;
      fill(bus);
      diagnostic_engine diag;
      telling_sink sink{ said };
      const scoped_diagnostic_sink sink_scope(&diag, "telling-sink", &sink);
      ocmd_toolchain toolchain;

      opt<command_file> file = toolchain.parse_command_source("test.ocmd", std::format("{}{}", kPrelude, text), &diag);
      if (!file.has_value()) {
        return {};
      }
      const command_unit unit = { .name = "test.ocmd", .file = std::move(*file) };
      const ostd::vector<oasm_source> sources = toolchain.lower_command_units(bus, std::span{ &unit, 1 }, &diag);
      if (sources.empty()) {
        return {};
      }
      return toolchain.build_obin(bus, sources, &diag, std::move(options));
    }

    /// builds and runs text to its end. none when it did not build or did not stop
    opt<program_end> finish(const std::string_view text, const size_t most_steps = 8192) {
      const obin_build_result built = build(text);
      if (!built.success) {
        ADD_FAILURE() << "did not build:\n"
                      << text << "\n"
                      << said;
        return std::nullopt;
      }
      other_command_device device;
      vm::initialize_device(&device);
      fill(*device.bus);
      vm::load_program_from_bytes(&device, built.bytes);
      for (size_t step = 0; step < most_steps && !vm::has_flag(&device, other_command_device::STOPPED); ++step) {
        vm::step(&device);
      }
      const bool stopped = vm::has_flag(&device, other_command_device::STOPPED);
      const program_end end = { .rf = device.read_register_as_u64(vm_register_idx::VM_RF), .flag = device.read_flag_register(), .scratch_used = device.scratch_used };
      vm::shutdown_device(&device);
      return stopped ? opt<program_end>{ end } : std::nullopt;
    }

    /// the last value handed to out
    opt<int64_t> whole(const std::string_view text) {
      const opt<program_end> end = finish(text);
      return end.has_value() ? opt<int64_t>{ static_cast<int64_t>(end->rf) } : std::nullopt;
    }

    /// the last value handed to outf
    opt<double> decimal(const std::string_view text) {
      const opt<program_end> end = finish(text);
      return end.has_value() ? opt<double>{ std::bit_cast<double>(end->rf) } : std::nullopt;
    }

    /// what the program told 'probe say', in order
    std::vector<std::string> told(const std::string_view text) {
      record().said.clear();
      const opt<program_end> end = finish(text);
      EXPECT_TRUE(end.has_value()) << text;
      return record().said;
    }

    /// the text does not build, and what it is told has the part
    ::testing::AssertionResult refused(const std::string_view text, const std::string_view part) {
      said.clear();
      if (build(text).success) {
        return ::testing::AssertionFailure() << "built, and should not have:\n"
                                             << text;
      }
      if (said.find(part) == std::string::npos) {
        return ::testing::AssertionFailure() << "was not told \"" << part << "\" for:\n"
                                             << text << "\nit was told:\n"
                                             << said;
      }
      return ::testing::AssertionSuccess();
    }

    /// what the builds of a test said went wrong
    std::string said;
  };

  TEST_F(command_reach_tests, a_field_of_a_component_is_read_by_its_name) {
    bound_scene bound;
    bound.s.get_component<transform>(bound.door)->local_position = { 1.f, 2.5f, 3.f };
    grid_component& grid = bound.s.add_component<grid_component>(bound.door);
    grid.major_line_every = 7;
    grid.cell_size = 0.25f;
    grid.visible = false;
    grid.plane = GRID_PLANE_YZ;
    grid.line_color = { 0.5f, 0.25f, 0.125f, 1.f };
    const std::string door = bound.held();

    EXPECT_EQ(whole(door + "out(door.grid.major_line_every)\n"), 7);
    EXPECT_EQ(decimal(door + "outf(door.grid.cell_size)\n"), 0.25);
    /// a yes or no is one, and an enum its number
    EXPECT_EQ(whole(door + "let seen = 0\nif (!door.grid.visible) {\n  seen = 1\n}\nout(seen)\n"), 1);
    EXPECT_EQ(whole(door + "out(door.grid.plane)\n"), 2);
    EXPECT_EQ(whole(door + "out(door.grid.plane == GridPlane.YZ)\n"), 1);

    /// a vector whole, into a variable and straight to a row
    ASSERT_TRUE(finish(door + "let colour = door.grid.line_color\nprobe see colour\nprobe see door.grid.major_line_color\n").has_value());
    ASSERT_EQ(record().seen.size(), 2);
    EXPECT_EQ(record().seen[0], (std::array<float, 4>{ 0.5f, 0.25f, 0.125f, 1.f }));
    EXPECT_EQ(record().seen[1], (std::array<float, 4>{ grid.major_line_color.r, grid.major_line_color.g, grid.major_line_color.b, grid.major_line_color.a }));

    /// one number of a vector, and a field where a number goes
    EXPECT_EQ(decimal(door + "outf(door.transform.local_position.y)\n"), 2.5);
    EXPECT_EQ(decimal(door + "let up = door.transform.local_position.y\noutf(up)\n"), 2.5);
    EXPECT_EQ(decimal(door + "outf(door.transform.local_position.y * 2.0 + door.grid.cell_size)\n"), 5.25);
    EXPECT_EQ(decimal(door + "let place = door.transform.local_position\noutf(place.x + place.z)\n"), 4.0);
    ASSERT_TRUE(finish(door + "probe note door.grid.cell_size\n").has_value());
    ASSERT_EQ(record().noted.size(), 1);
    EXPECT_EQ(record().noted[0], 0.25);

    /// a parameter that says it is an object is one
    EXPECT_EQ(whole(door + "fn lines(object of) {\n  return of.grid.major_line_every\n}\nout(lines(door))\n"), 7);
  }

  TEST_F(command_reach_tests, a_field_of_a_component_is_written_by_its_name) {
    bound_scene bound;
    const natural_t hinge = bound.s.create_object("Hinge").id;
    transform& at = *bound.s.get_component<transform>(bound.door);
    grid_component& grid = bound.s.add_component<grid_component>(bound.door);
    ui_text_component& label = bound.s.add_component<ui_text_component>(bound.door);
    const std::string door = bound.held();

    ASSERT_TRUE(finish(door + "door.transform.local_position = [4.0, 5.0, 6.0]\n").has_value());
    EXPECT_EQ(at.local_position, glm::vec3(4.f, 5.f, 6.f));
    /// one number of it, and the others are what they were
    ASSERT_TRUE(finish(door + "door.transform.local_position.y = 9.5\n").has_value());
    EXPECT_EQ(at.local_position, glm::vec3(4.f, 9.5f, 6.f));
    ASSERT_TRUE(finish(door + "door.transform.local_position.x = door.transform.local_position.z * 2\n").has_value());
    EXPECT_EQ(at.local_position, glm::vec3(12.f, 9.5f, 6.f));
    /// a field from a field
    ASSERT_TRUE(finish(door + "door.transform.local_scale = door.transform.local_position\n").has_value());
    EXPECT_EQ(at.local_scale, glm::vec3(12.f, 9.5f, 6.f));

    ASSERT_TRUE(finish(door + "door.grid.major_line_every = 3\ndoor.grid.visible = false\ndoor.grid.plane = GridPlane.XY\n").has_value());
    EXPECT_EQ(grid.major_line_every, 3u);
    EXPECT_FALSE(grid.visible);
    EXPECT_EQ(grid.plane, GRID_PLANE_XY);
    /// a whole number where a float is kept, and an enum's number from a variable
    ASSERT_TRUE(finish(door + "let plane = GridPlane.YZ\ndoor.grid.cell_size = 2\ndoor.grid.plane = plane\ndoor.grid.visible = 3 > 2\n").has_value());
    EXPECT_EQ(grid.cell_size, 2.f);
    EXPECT_EQ(grid.plane, GRID_PLANE_YZ);
    EXPECT_TRUE(grid.visible);
    ASSERT_TRUE(finish(door + "door.grid.line_color = [0.5, 0.25, 0.125, 1.0]\ndoor.grid.line_color.w = 0.75\n").has_value());
    EXPECT_EQ(grid.line_color, glm::vec4(0.5f, 0.25f, 0.125f, 0.75f));

    /// a quat is handed from one field to another whole
    bound.s.get_component<transform>(hinge)->local_rotation_quat = glm::quat{ 0.5f, -0.5f, 0.25f, 0.75f };
    ASSERT_TRUE(finish(std::format("{}let hinge = probe object {}\ndoor.transform.local_rotation_quat = hinge.transform.local_rotation_quat\n", door, hinge)).has_value());
    EXPECT_EQ(at.local_rotation_quat, (glm::quat{ 0.5f, -0.5f, 0.25f, 0.75f }));
    ASSERT_TRUE(finish(std::format("{}let hinge = probe object {}\nlet turn = hinge.transform.local_rotation_quat\nhinge.transform.local_rotation_quat = turn\n", door, hinge)).has_value());
    EXPECT_EQ(bound.s.get_component<transform>(hinge)->local_rotation_quat, (glm::quat{ 0.5f, -0.5f, 0.25f, 0.75f }));

    /// a text, written and built, and an asset
    ASSERT_TRUE(finish(door + "door.ui_text.text = \"Score\"\n").has_value());
    EXPECT_EQ(label.text, "Score");
    ASSERT_TRUE(finish(door + "door.ui_text.text = \"score: \" + 3\ndoor.ui_text.font_asset_id = probe.asset(9)\n").has_value());
    EXPECT_EQ(label.text, "score: 3");
    EXPECT_EQ(label.font_asset_id, 9u);
    EXPECT_EQ(whole(door + "out(door.ui_text.font_asset_id == probe.asset(9))\n"), 1);
    EXPECT_EQ(told(door + "probe say door.ui_text.text\nprobe say door.ui_text.text + \"!\"\n"), (std::vector<std::string>{ "score: 3", "score: 3!" }));
    /// a field's float in a text is the number that was put in it
    label.size = 1.2f;
    EXPECT_EQ(told(door + "probe say \"size \" + door.ui_text.size\n"), (std::vector<std::string>{ "size 1.2" }));
    EXPECT_EQ(whole(door + "out(door.ui_text.text == \"score: 3\")\n"), 1);
  }

  TEST_F(command_reach_tests, a_component_and_a_field_are_named_as_the_code_names_them) {
    bound_scene bound;
    character_controller_component& walker = bound.s.add_component<character_controller_component>(bound.door);
    const std::string door = bound.held();

    ASSERT_TRUE(finish(door + "door.character-controller.step-height = 0.5\n").has_value());
    EXPECT_EQ(walker.step_height, 0.5f);
    EXPECT_EQ(decimal(door + "outf(door.character_controller.step_height)\n"), 0.5);
    EXPECT_EQ(decimal(door + "outf(door.character_controller_component.step-height)\n"), 0.5);

    /// each way of writing it is the one program
    const std::string dashes = lower(door + "door.character-controller.step-height = door.character-controller.slope-limit\n");
    ASSERT_FALSE(dashes.empty()) << said;
    EXPECT_EQ(dashes, lower(door + "door.character_controller.step_height = door.character_controller.slope_limit\n"));
    EXPECT_EQ(dashes, lower(door + "door.character_controller_component.step_height = door.character-controller-component.slope_limit\n"));
    /// and what it is made of is the component device's rows, by the ids the fields are described under
    EXPECT_TRUE(dashes.contains("syscall component.get_float")) << dashes;
    EXPECT_TRUE(dashes.contains("syscall component.set_float")) << dashes;
  }

  TEST_F(command_reach_tests, a_field_that_is_not_there_is_an_error_when_the_script_is_compiled) {
    constexpr std::string_view kDoor = "let door = probe object 5\n";
    const auto with_door = [&](const std::string_view text) -> std::string {
      return std::format("{}{}", kDoor, text);
    };

    EXPECT_TRUE(refused(with_door("door.gird.visible = true\n"), "'gird' is not a component. the components are: transform, script_component, render_component"));
    EXPECT_TRUE(refused(with_door("out(door.grid.visable)\n"), "'grid_component' has no field 'visable'; it has: visible, show_axes, coordinate_system"));
    EXPECT_TRUE(refused(with_door("let g = door.grid\n"), "'door.grid' is a component, not a value; name one of its fields: visible, show_axes"));
    /// of another kind
    EXPECT_TRUE(refused(with_door("door.grid.cell_size = \"wide\"\n"), "'grid_component.cell_size' is a float"));
    EXPECT_TRUE(refused(with_door("door.grid.major_line_every = 1.5\n"), "'grid_component.major_line_every' is a whole number"));
    EXPECT_TRUE(refused(with_door("door.transform.local_position = [1.0, 2.0]\n"), "'transform.local_position' is a vec3"));
    EXPECT_TRUE(refused(with_door("door.ui_text.text = 1.5\n"), "'ui_text_component.text' is a text, and was given a float"));
    EXPECT_TRUE(refused(with_door("door.ui_text.text = door\n"), "'ui_text_component.text' is a text, and was given an object"));
    EXPECT_TRUE(refused(with_door("out(door.grid.cell_size)\n"), "'out' takes a whole number as argument 1, and was given a float"));
    EXPECT_TRUE(refused(with_door("door.grid.plane = TextAlign.CENTER\n"), "'grid_component.plane' takes a value of 'GridPlane', and 'TextAlign.CENTER' is a value of 'TextAlign'"));
    /// a struct is no value, and says what is in it
    EXPECT_TRUE(refused(with_door("door.physics.settings = 1\n"), "'physics_component.settings' is a struct, not a value; name one of its fields: body_type, mass, friction"));
    EXPECT_TRUE(refused(with_door("outf(door.physics.settings.shape)\n"), "'physics_component.settings.shape' is a struct, not a value; name one of its fields: shape_kind, half_extents"));
    EXPECT_TRUE(refused(with_door("outf(door.physics.mass)\n"), "'physics_component' has no field 'mass'; it has: settings"));
    EXPECT_TRUE(refused(with_door("outf(door.physics.settings.mas)\n"), "'physics_component.settings' has no field 'mas'; it has: body_type, mass, friction"));
    EXPECT_TRUE(refused(with_door("outf(door.physics.settings.shape.raduis)\n"), "'physics_component.settings.shape' has no field 'raduis'; it has: shape_kind, half_extents, radius"));
    EXPECT_TRUE(refused(with_door("door.physics.settings.mass = \"heavy\"\n"), "'physics_component.settings.mass' is a float"));
    EXPECT_TRUE(refused(with_door("outf(door.physics.settings.mass.x)\n"), "'physics_component.settings.mass' is a float, which has no 'x'"));
    EXPECT_TRUE(refused(with_door("outf(door.physics.settings.shape.half_extents.w)\n"), "'physics_component.settings.shape.half_extents' is a vec3, which has x, y and z; it has no 'w'"));
    EXPECT_TRUE(refused(with_door("door.physics.settings.body_type = GridPlane.XY\n"), "'physics_component.settings.body_type' takes a value of '"));

    /// one deeper is a number of a vector, and nothing else
    EXPECT_TRUE(refused(with_door("outf(door.grid.cell_size.x)\n"), "'grid_component.cell_size' is a float, which has no 'x'"));
    EXPECT_TRUE(refused(with_door("outf(door.transform.local_position.w)\n"), "'transform.local_position' is a vec3, which has x, y and z; it has no 'w'"));
    EXPECT_TRUE(refused(with_door("door.transform.local_position.w = 1.0\n"), "'transform.local_position' is a vec3, which has x, y and z; it has no 'w'"));
    EXPECT_TRUE(refused(with_door("outf(door.transform.local_rotation_quat.x)\n"), "'transform.local_rotation_quat' is a quat: it is kept and handed on, and its numbers are not read or changed"));
    EXPECT_TRUE(refused(with_door("outf(door.transform.local_position.x.y)\n"), "'transform.local_position.x' is one value, and has no 'y'"));
    EXPECT_TRUE(refused(with_door("door.transform.local_position.y = \"up\"\n"), "'transform.local_position.y' is a float"));

    /// on what is not an object
    EXPECT_TRUE(refused("let n = 5\nout(n.grid.major_line_every)\n", "a field is reached on an object, and 'n' is a whole number: nothing says it holds an object. write 'object n' where it is a parameter"));
    EXPECT_TRUE(refused("let n = 1.5\nn.grid.visible = true\n", "a field is reached on an object, and 'n' is a float"));
    EXPECT_TRUE(refused("out(nobody.grid.major_line_every)\n", "'nobody' is not a variable, so 'nobody.grid.major_line_every' is not a field of anything"));
    EXPECT_TRUE(refused("nobody.grid.visible = true\n", "'nobody' is not a variable; declare it with 'let nobody = ...'"));
    EXPECT_TRUE(refused("let v = [1.0, 2.0]\noutf(v.x.y)\n", "'v' is a vec2: 'v.x' is one of its numbers, and a number has no 'y'"));
    EXPECT_TRUE(refused("fn lines(of) {\n  return of.grid.major_line_every\n}\n", "write 'object of' where it is a parameter"));

    /// a field is a value: it is not a line and not a call
    EXPECT_TRUE(refused(with_door("door.grid.visible\n"), "'door.grid.visible' reads a field, and on a line of its own that does nothing"));
    EXPECT_TRUE(refused(with_door("out(door.grid.visible())\n"), "'door.grid.visible' names a field, and a field is not called"));
  }

  TEST_F(command_reach_tests, a_field_that_is_only_read_is_not_written) {
    /// whichever described field is read only and of a kind a script holds
    const binding_registry& registry = abi::oe_get_registry();
    size_t checked = 0;
    for (const uint64_t id : registry.get_component_order()) {
      const component_binding_descriptor* described = registry.find_component(id);
      ASSERT_NE(described, nullptr);
      for (const field_binding_descriptor& field : described->fields) {
        if (!field.read_only || !field.fields.empty() || field.is_list) {
          continue;
        }
        const std::string text = std::format("let door = probe object 5\ndoor.{0}.{1} = door.{0}.{1}\n", described->name, field.name);
        EXPECT_TRUE(refused(text, std::format("'{}.{}' is read and not written", described->name, field.name)));
        ++checked;
      }
    }
    /// what is inside a struct that is only read is only read: the transform's basis
    const component_binding_descriptor* described = component_reach::find_component("transform");
    ASSERT_NE(described, nullptr);
    const field_binding_descriptor* basis = component_reach::find_field(*described, "local-basis");
    ASSERT_NE(basis, nullptr);
    ASSERT_TRUE(basis->read_only);
    EXPECT_TRUE(refused("let door = probe object 5\ndoor.transform.local_basis.i = [1.0, 0.0, 0.0]\n", "'transform.local_basis.i' is read and not written"));
    EXPECT_TRUE(refused("let door = probe object 5\ndoor.transform.local_basis.k.y = 1.0\n", "'transform.local_basis.k' is read and not written"));

    /// the way down to it is found by its number, and says it is only read
    const field_binding_descriptor* inner = component_reach::find_field(*basis, "i");
    ASSERT_NE(inner, nullptr);
    const uint64_t way = component_reach::path_id(basis->field_id, inner->field_id);
    const opt<component_reach::field_path> found = component_reach::find_path(*described, way);
    ASSERT_TRUE(found.has_value());
    EXPECT_TRUE(found->read_only);
    EXPECT_EQ(found->field, inner);
    EXPECT_EQ(found->offset, basis->offset + inner->offset);
    EXPECT_FALSE(component_reach::find_path(*described, way + 1).has_value());

    /// a program built against other descriptions gets past the compiler, so the row is
    ///  asked itself: it refuses, and the basis is what it was
    bound_scene bound;
    transform& at = *bound.s.get_component<transform>(bound.door);
    const glm::vec3 before = at.local_basis.i;
    command_bus bus;
    fill(bus);
    command_device* component = bus.find_device_by_name("component");
    ASSERT_NE(component, nullptr);
    const function_descriptor* set_vec3 = component->find_function("set_vec3");
    ASSERT_NE(set_vec3, nullptr);
    const device_value given[] = {
      { .kind = device_value_kind::OBJECT, .integer = static_cast<int64_t>(bound.door) },
      { .kind = device_value_kind::INTEGER, .integer = static_cast<int64_t>(described->component_id) },
      { .kind = device_value_kind::INTEGER, .integer = static_cast<int64_t>(way) },
      { .kind = device_value_kind::VEC3, .components = { 9.f, 9.f, 9.f, 0.f } },
    };
    device_call call = { .arguments = given };
    set_vec3->run(*component, call);
    EXPECT_EQ(call.status, VM_BAD_ARGUMENT);
    EXPECT_EQ(at.local_basis.i, before);
    /// and reads it when asked to
    const function_descriptor* get_vec3 = component->find_function("get_vec3");
    ASSERT_NE(get_vec3, nullptr);
    device_call read = { .arguments = std::span{ given }.first(3) };
    get_vec3->run(*component, read);
    EXPECT_EQ(read.status, VM_OK);
    EXPECT_EQ(glm::vec3(read.result.components[0], read.result.components[1], read.result.components[2]), before);
    (void)checked;
  }

  TEST_F(command_reach_tests, a_field_inside_a_struct_is_reached_by_one_name_more) {
    bound_scene bound;
    physics_component& body = bound.s.add_component<physics_component>(bound.door);
    const std::string door = bound.held();

    body.settings.mass = 2.5f;
    body.settings.shape.half_extents = glm::vec3(1.f, 2.f, 3.f);
    EXPECT_EQ(decimal(door + "outf(door.physics.settings.mass)\n"), 2.5);
    EXPECT_EQ(decimal(door + "outf(door.physics.settings.shape.half_extents.y)\n"), 2.0);
    EXPECT_EQ(decimal(door + "let size = door.physics.settings.shape.half_extents\noutf(size.x + size.z)\n"), 4.0);
    /// with '-' for '_', as a component's own fields are
    EXPECT_EQ(decimal(door + "outf(door.physics.settings.shape.half-extents.z)\n"), 3.0);

    ASSERT_TRUE(finish(door + "door.physics.settings.mass = 4\ndoor.physics.settings.is_trigger = true\n").has_value());
    EXPECT_EQ(body.settings.mass, 4.f);
    EXPECT_TRUE(body.settings.is_trigger);
    ASSERT_TRUE(finish(door + "door.physics.settings.shape.half_extents = [0.5, 0.25, 0.125]\ndoor.physics.settings.shape.half_extents.z = 8.0\n"
                              "door.physics.settings.shape.radius = door.physics.settings.mass * 2\n")
                  .has_value());
    EXPECT_EQ(body.settings.shape.half_extents, glm::vec3(0.5f, 0.25f, 8.f));
    EXPECT_EQ(body.settings.shape.radius, 8.f);
    /// what is beside it in the struct is what it was
    EXPECT_EQ(body.settings.friction, physics_body::settings{}.friction);

    /// an enum inside one is named as any is: the body's type, by the names a script has
    const component_binding_descriptor* described = component_reach::find_component("physics");
    ASSERT_NE(described, nullptr);
    const field_binding_descriptor* settings = component_reach::find_field(*described, "settings");
    ASSERT_NE(settings, nullptr);
    const field_binding_descriptor* type = component_reach::find_field(*settings, "body_type");
    ASSERT_NE(type, nullptr);
    ASSERT_NE(type->enumeration, nullptr);
    const component_reach::script_enum types = component_reach::enum_for_scripts(*type->enumeration);
    const component_reach::script_enum_value* kinematic = types.find("KINEMATIC");
    ASSERT_NE(kinematic, nullptr) << types.name;
    ASSERT_TRUE(finish(std::format("{}door.physics.settings.body_type = {}.KINEMATIC\n", door, types.name)).has_value());
    EXPECT_EQ(body.settings.body_type, static_cast<uint32_t>(physics_body::KINEMATIC));
    EXPECT_EQ(whole(std::format("{}out(door.physics.settings.body_type == {}.KINEMATIC)\n", door, types.name)), 1);

    /// on an object that has no body the row says so and the program goes on
    const natural_t bare = bound.s.create_object("Bare").id;
    const opt<program_end> end = finish(std::format("let bare = probe object {}\nbare.physics.settings.mass = 9.0\noutf(bare.physics.settings.mass)\n", bare));
    ASSERT_TRUE(end.has_value());
    EXPECT_EQ(std::bit_cast<double>(end->rf), 0.0);
  }

  TEST_F(command_reach_tests, a_field_of_what_is_not_there_when_the_program_runs_reads_nothing) {
    bound_scene bound;
    const std::string door = bound.held();

    /// an object with no such component, and no such object
    const opt<program_end> none = finish(door + "out(door.grid.major_line_every)\n");
    ASSERT_TRUE(none.has_value());
    EXPECT_EQ(none->rf, 0u);
    const opt<program_end> gone = finish("let door = probe object 987654\ndoor.transform.local_position.y = 2.0\n");
    ASSERT_TRUE(gone.has_value());
    EXPECT_EQ(gone->flag, static_cast<uint64_t>(VM_STALE_HANDLE));
    EXPECT_EQ(decimal(door + "outf(door.grid.cell_size)\n"), 0.0);
    EXPECT_EQ(told(door + "probe say \"[\" + door.ui_text.text + \"]\"\n"), (std::vector<std::string>{ "[]" }));
  }

  TEST_F(command_reach_tests, a_number_of_a_vector_a_variable_holds_is_given_a_value) {
    EXPECT_EQ(decimal("let v = [1.0, 2.0, 3.0]\nv.y = 7.5\noutf(v.y)\n"), 7.5);
    EXPECT_EQ(decimal("let v = [1.0, 2.0, 3.0]\nv.y = 7.5\noutf(v.x + v.z)\n"), 4.0);
    EXPECT_EQ(decimal("let v = [1.0, 2.0]\nv.x = 4\nv.y = v.x * 0.5\noutf(v.y)\n"), 2.0);
    EXPECT_EQ(decimal("fn float tall(vec3 v) {\n  v.y = v.y + 1.0\n  return v.y\n}\noutf(tall([0.0, 1.5, 0.0]))\n"), 2.5);

    EXPECT_TRUE(refused("let v = [1.0, 2.0]\nv.z = 1.0\n", "'v' is a vec2, which has x and y; it has no 'z'"));
    EXPECT_TRUE(refused("let v = [1.0, 2.0]\nv.x = \"wide\"\n", "'v.x' is a float"));
    EXPECT_TRUE(refused("let v = [1.0, 2.0]\nv.x.y = 1.0\n", "'v.x' is one number of a vec2, and a number has no 'y'"));
    EXPECT_TRUE(refused("let n = 1\nn.x = 2.0\n", "'n' is a whole number, which has no 'x': a vector has its numbers, x, y, z and w, and an object its components"));
    EXPECT_TRUE(refused("let door = probe object 5\nlet turn = door.transform.local_rotation_quat\nturn.x = 1.0\n", "'turn' is a quat: it is kept and handed on, and its numbers are not changed"));
  }

  TEST_F(command_reach_tests, a_components_enum_is_an_enum_a_script_names) {
    EXPECT_EQ(whole("out(GridPlane.XZ)\n"), 0);
    EXPECT_EQ(whole("out(GridPlane.YZ)\n"), 2);
    EXPECT_EQ(whole("out(TextAlign.RIGHT)\n"), 2);
    EXPECT_EQ(whole("let plane = GridPlane.XY\nout(plane + 1)\n"), 2);
    EXPECT_EQ(whole("fn planes() {\n  return GridPlane.YZ\n}\nout(planes())\n"), 2);

    EXPECT_TRUE(refused("out(GridPlane.UP)\n", "the enum 'GridPlane' has no value 'UP'; it has: XZ, XY, YZ"));
    /// what the code calls it is not what a script does
    EXPECT_TRUE(refused("out(grid_plane.XZ)\n", "'grid_plane' is not an enum"));
    EXPECT_TRUE(refused("out(GridPlane.GRID_PLANE_XZ)\n", "the enum 'GridPlane' has no value 'GRID_PLANE_XZ'"));
    EXPECT_TRUE(refused("out(GridShape.ROUND)\n", "'GridShape' is not an enum, so 'GridShape.ROUND' is not a value"));

    /// every enum a described field is of is found by the name Lua has for it
    const binding_registry& registry = abi::oe_get_registry();
    size_t enums = 0;
    for (const uint64_t id : registry.get_component_order()) {
      const component_binding_descriptor* described = registry.find_component(id);
      ASSERT_NE(described, nullptr);
      for (const field_binding_descriptor& field : described->fields) {
        if (field.enumeration == nullptr) {
          continue;
        }
        const component_reach::script_enum named = component_reach::enum_for_scripts(*field.enumeration);
        ASSERT_FALSE(named.values.empty()) << named.name;
        const std::string text = std::format("out({}.{})\n", named.name, named.values.back().name);
        EXPECT_EQ(whole(text), named.values.back().number) << text;
        ++enums;
      }
    }
    EXPECT_GE(enums, 4u);
  }

  TEST_F(command_reach_tests, a_text_is_built_from_parts) {
    const std::vector<std::string> said_once = told(
      "let points = 12\n"
      "probe say \"score: \" + points\n"
      "probe say points + \" points\"\n"
      "probe say \"a\" + \"b\" + \"c\"\n"
      "probe say \"half: \" + 0.5\n"
      "probe say \"three: \" + 3.0\n"
      "probe say \"below: \" + (0 - 4)\n"
      "probe say \"open: \" + true + \", shut: \" + (1 > 2)\n"
      "probe.say(\"sum: \" + (1 + 2))\n"
      "probe say \"\" + \"\"\n");
    EXPECT_EQ(said_once, (std::vector<std::string>{ "score: 12", "12 points", "abc", "half: 0.5", "three: 3", "below: -4", "open: true, shut: false", "sum: 3", "" }));

    /// a float is written as the 32 bits a field keeps one in say it
    EXPECT_EQ(told("probe say \"\" + (0.1 + 0.2)\nprobe say \"\" + (1.0 / 3.0)\nprobe say \"\" + 1234567.891\nprobe say \"\" + (0.0 - 2.5)\n"),
              (std::vector<std::string>{ "0.3", "0.33333334", "1234567.9", "-2.5" }));

    /// kept in a variable of a block, handed to a function and given back by one
    EXPECT_EQ(told("fn text label(of) {\n  return \"n=\" + of\n}\n"
                   "fn tell() {\n  let first = label(1)\n  let second = label(2)\n  let both = first + \", \" + second\n  probe say both\n  probe say first\n}\n"
                   "tell()\n"),
              (std::vector<std::string>{ "n=1, n=2", "n=1" }));
    /// a text is still there after a function that made others
    EXPECT_EQ(told("fn text label(of) {\n  return \"n=\" + of\n}\nfn tell() {\n  probe say label(1) + label(2) + label(3)\n}\ntell()\n"), (std::vector<std::string>{ "n=1n=2n=3" }));
    EXPECT_EQ(whole("fn count(text of) {\n  return probe.length(of)\n}\nout(count(\"ab\" + \"cde\" + 100))\n"), 8);
    /// what a row gives back is a text like another
    EXPECT_EQ(told("probe say probe.echo(\"a\") + probe.echo(\"b\" + 1)\n"), (std::vector<std::string>{ "<a><b1>" }));
    EXPECT_EQ(told("fn tell() {\n  let name = core error_name 0\n  probe say \"status: \" + name\n}\ntell()\n").size(), 1u);

    /// each time round a loop is its own text
    EXPECT_EQ(told("let i = 0\nwhile (i < 3) {\n  probe say \"i\" + i\n  i = i + 1\n}\n"), (std::vector<std::string>{ "i0", "i1", "i2" }));

    EXPECT_TRUE(refused("probe say \"at \" + [1.0, 2.0]\n", "'+' joins a text to a text, a number or a yes or no, and was given a vec2; write its numbers one by one: 'v.x'"));
    EXPECT_TRUE(refused("probe say \"it \" + probe.object(5)\n", "'+' joins a text to a text, a number or a yes or no, and was given an object"));
    EXPECT_TRUE(refused("probe say \"a\" - \"b\"\n", "expected"));
    EXPECT_TRUE(refused("outf(\"a\" + 1)\n", "'outf' takes a float as argument 1, and was given a text"));
  }

  TEST_F(command_reach_tests, two_texts_are_the_same_by_their_letters) {
    EXPECT_EQ(whole("out(\"ab\" + \"c\" == \"abc\")\n"), 1);
    EXPECT_EQ(whole("out(\"ab\" + \"c\" != \"abc\")\n"), 0);
    EXPECT_EQ(whole("out(\"abc\" == \"abd\")\n"), 0);
    EXPECT_EQ(whole("out(\"abc\" != \"ab\")\n"), 1);
    EXPECT_EQ(whole("out(\"n\" + 1 == \"n\" + 1)\n"), 1);
    EXPECT_EQ(whole("fn same(text a, text b) {\n  if (a == b) {\n    return 5\n  }\n  return 6\n}\nout(same(probe.echo(\"x\"), \"<x>\"))\n"), 5);
    EXPECT_EQ(whole("out(\"\" == \"\")\n"), 1);
  }

  TEST_F(command_reach_tests, a_built_text_is_not_kept_outside_every_block) {
    constexpr std::string_view kWhy = "is outside every block, and this text is made while the program runs: it holds only until the program is next entered";
    EXPECT_TRUE(refused("let label = \"score: \" + 3\n", kWhy));
    EXPECT_TRUE(refused("let label = probe echo \"a\"\n", kWhy));
    /// nor in one whose kind was never said, which a text fits
    EXPECT_TRUE(refused("let label = 0\nlabel = \"score: \" + 3\n", kWhy));
    EXPECT_TRUE(refused("let label = 0\nfn tell() {\n  label = \"score: \" + 3\n}\n", kWhy));
    EXPECT_TRUE(refused("let label = 0\nfn tell(text given) {\n  label = given\n}\n", kWhy));
    EXPECT_TRUE(refused("let door = probe object 5\nlet label = 0\nlabel = door.ui_text.text\n", kWhy));
    /// a text out there is what the program wrote, and is given no other, as before
    EXPECT_TRUE(refused("let label = \"\"\nlabel = \"score: \" + 3\n", "'label' is a file-level text and cannot be given a new value yet"));

    /// a text the program wrote is there for as long as the program, and so is what
    ///  another variable out there holds
    EXPECT_EQ(told("let label = \"first\"\nfn tell() {\n  probe say label + \"!\"\n}\ntell()\n"), (std::vector<std::string>{ "first!" }));
    EXPECT_EQ(told("let first = \"first\"\nlet label = 0\nlabel = first\nfn tell() {\n  label = first\n  probe say label\n}\ntell()\n"), (std::vector<std::string>{ "first" }));
    /// and a block's own variable holds one, wherever the block is
    EXPECT_EQ(told("if (true) {\n  let label = \"n\" + 1\n  probe say label\n}\n"), (std::vector<std::string>{ "n1" }));
  }

  TEST_F(command_reach_tests, the_room_a_built_text_takes_is_given_back) {
    /// a frame's run uses the room from its start
    const ostd::vector<callable_request> asked = { { .kind = callable_kind::FUNCTION, .key = "tell", .block = "f_tell" } };
    const obin_build_result built = build("fn tell(n) {\n  let label = \"number \" + n\n  probe say label\n  return probe.length(label)\n}\nprobe say \"frame \" + 1\n", { .callables = asked });
    ASSERT_TRUE(built.success) << said;
    other_command_device device;
    vm::initialize_device(&device);
    fill(*device.bus);
    vm::load_program_from_bytes(&device, built.bytes);
    EXPECT_EQ(device.scratch_used, 0u);
    for (size_t step = 0; step < 4096 && !vm::has_flag(&device, other_command_device::STOPPED); ++step) {
      vm::step(&device);
    }
    ASSERT_TRUE(vm::has_flag(&device, other_command_device::STOPPED));
    const uint16_t after_run = device.scratch_used;
    EXPECT_GT(after_run, 0u);

    /// and a call into the program leaves it as it found it, however many are made
    const opt<ostd::vector<callable_block>> table = obin_callables::decode(obin_callable_bytes(built.bytes));
    ASSERT_TRUE(table.has_value() && table->size() == 1);
    const uint16_t tell = table->front().address;
    for (uint64_t i = 0; i < 5000; ++i) {
      const uint64_t arguments[] = { i };
      const vm::call_result called = vm::call(&device, tell, arguments);
      ASSERT_TRUE(called.returned) << called.stopped_by;
      ASSERT_EQ(called.value, std::format("number {}", i).size());
      ASSERT_EQ(device.scratch_used, after_run);
    }
    EXPECT_EQ(record().said.back(), "number 4999");
    vm::shutdown_device(&device);
  }

  TEST_F(command_reach_tests, texts_that_outgrow_the_room_are_empty_and_the_program_goes_on) {
    /// 40 letters a time round, in a device of 64 KB
    record().said.clear();
    const opt<program_end> end = finish("let i = 0\nwhile (i < 1700) {\n  probe say \"0123456789012345678901234567890123456789\" + \"\"\n  i = i + 1\n}\nout(i)\n", 400000);
    ASSERT_TRUE(end.has_value());
    EXPECT_EQ(end->rf, 1700u);
    ASSERT_EQ(record().said.size(), 1700u);
    EXPECT_EQ(record().said.front().size(), 40u);
    EXPECT_TRUE(record().said.back().empty());
    EXPECT_LE(size_t{ end->scratch_used }, size_t{ other_command_device::kMemorySize });
  }

}  // namespace other
