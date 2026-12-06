/**
 * \file tests/scripting/lua_device_bindings_tests.cpp
 *
 * the devices' rows as Lua's functions and as the command language's, off one list, and a
 * component's fields by their names from Lua
 **/
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>

#include "math/euler.hpp"

#include "script/behavior_fields.hpp"

#include "object/grid_component.hpp"
#include "object/transform.hpp"
#include "scene/scene.hpp"

#include "project/project_lua.hpp"
#include "scripting/binding_descriptor.hpp"
#include "scripting/bindings.hpp"
#include "scripting/component_fields.hpp"
#include "scripting/dotnet_bindings/scene_bindings.hpp"
#include "scripting/enum_description.hpp"
#include "scripting/lua_device_bindings.hpp"
#include "scripting/lua_environment_info.hpp"
#include "scripting/other_abi.hpp"
#include "vm/builtin_command_devices.hpp"
#include "vm/command_bus.hpp"
#include "vm/command_device.hpp"
#include "vm/command_files/ocmd_toolchain.hpp"
#include "vm/command_language/command_lowering.hpp"
#include "vm/diagnostics/diagnostic_engine.hpp"
#include "vm/other_device.hpp"
#include "vm/vm.hpp"
#include "vm/vm_error.hpp"

#include "other_test.hpp"

namespace other {
  namespace {

    using field_kind = behavior_field_kind;

    /// what the probe's rows were last told
    struct probe_record {
      std::string noted;
      int64_t marked = 0;
      size_t waits = 0;
    };

    probe_record& record() {
      static probe_record kept;
      return kept;
    }

    constexpr value_descriptor kNothing = { device_value_kind::NOTHING, "nothing" };
    constexpr value_descriptor kTwoNumbers[] = { { device_value_kind::INTEGER, "a" }, { device_value_kind::INTEGER, "b" } };
    constexpr value_descriptor kNumber[] = { { device_value_kind::INTEGER, "value" } };
    constexpr value_descriptor kDecimal[] = { { device_value_kind::DECIMAL, "value" } };
    constexpr value_descriptor kFlag[] = { { device_value_kind::BOOLEAN, "flag" } };
    constexpr value_descriptor kText[] = { { device_value_kind::TEXT, "text" } };
    constexpr value_descriptor kVec2[] = { { device_value_kind::VEC2, "value" } };
    constexpr value_descriptor kVec3[] = { { device_value_kind::VEC3, "value" } };
    constexpr value_descriptor kVec4[] = { { device_value_kind::VEC4, "value" } };
    constexpr value_descriptor kQuat[] = { { device_value_kind::QUAT, "value" } };
    constexpr value_descriptor kObject[] = { { device_value_kind::OBJECT, "object" } };
    constexpr value_descriptor kAsset[] = { { device_value_kind::ASSET, "asset" } };
    constexpr value_descriptor kLevel[] = { { device_value_kind::INTEGER, "level", "ProbeLevel" } };

    /// a device nothing but these tests has: a row for every kind of value there is
    class probe_device : public command_device {
     public:
      enum function : uint8_t {
        PLUS,
        HALF,
        FLIP,
        ECHO,
        TWICE2,
        TWICE3,
        TWICE4,
        SAME_TURN,
        SAME_OBJECT,
        SAME_ASSET,
        FIRST_OBJECTS,
        NOTE,
        MARK,
        REFUSE,
        LEVEL,
        WAIT,
        NUM_FUNCTIONS
      };

      std::string_view device_name() const override { return "probe"; }
      uint8_t device_id() const override { return builtin_command_device_id::OTHER_DEVICE_USER_RANGE_START; }

      std::span<const function_descriptor> functions() const override {
        constexpr static function_descriptor kFunctions[] = {
          { PLUS, "plus", kTwoNumbers, { device_value_kind::INTEGER, "sum" }, &plus },
          { HALF, "half", kDecimal, { device_value_kind::DECIMAL, "half" }, &half },
          { FLIP, "flip", kFlag, { device_value_kind::BOOLEAN, "flipped" }, &flip },
          { ECHO, "echo", kText, { device_value_kind::TEXT, "said" }, &echo },
          { TWICE2, "twice2", kVec2, { device_value_kind::VEC2, "twice" }, &twice<device_value_kind::VEC2> },
          { TWICE3, "twice3", kVec3, { device_value_kind::VEC3, "twice" }, &twice<device_value_kind::VEC3> },
          { TWICE4, "twice4", kVec4, { device_value_kind::VEC4, "twice" }, &twice<device_value_kind::VEC4> },
          { SAME_TURN, "same_turn", kQuat, { device_value_kind::QUAT, "turn" }, &same_turn },
          { SAME_OBJECT, "same_object", kObject, { device_value_kind::OBJECT, "object" }, &same_object },
          { SAME_ASSET, "same_asset", kAsset, { device_value_kind::ASSET, "asset" }, &same_asset },
          { FIRST_OBJECTS, "first_objects", kNumber, { device_value_kind::OBJECT_LIST, "objects" }, &first_objects },
          { NOTE, "note", kText, kNothing, &note },
          { MARK, "mark", kNumber, kNothing, &mark },
          { REFUSE, "refuse", {}, kNothing, &refuse },
          { LEVEL, "level", kLevel, { device_value_kind::INTEGER, "level" }, &level },
          { WAIT, "wait", {}, kNothing, &wait, VM_SE_PURE, true },
        };
        return kFunctions;
      }

      std::span<const enum_descriptor> enums() const override {
        constexpr static enum_value_descriptor kLevels[] = { { "LOW", 1 }, { "HIGH", 0xF123456789ABCDEFull } };
        constexpr static enum_descriptor kEnums[] = { { "ProbeLevel", kLevels } };
        return kEnums;
      }

     private:
      static void plus(command_device&, device_call& call) { call.give_integer(call.integer(0) + call.integer(1)); }
      static void half(command_device&, device_call& call) { call.give_decimal(call.decimal(0) / 2.0); }
      static void flip(command_device&, device_call& call) { call.give_boolean(!call.boolean(0)); }
      static void echo(command_device&, device_call& call) { call.give_text(std::format("{} {}", call.text(0), call.text(0))); }
      static void same_object(command_device&, device_call& call) { call.give_object(call.id(0)); }
      static void same_asset(command_device&, device_call& call) { call.give_asset(call.id(0)); }
      static void note(command_device&, device_call& call) { record().noted = std::string{ call.text(0) }; }
      static void mark(command_device&, device_call& call) { record().marked = call.integer(0); }
      static void refuse(command_device&, device_call& call) { call.fail(VM_BAD_ARGUMENT); }
      static void level(command_device&, device_call& call) { call.give_integer(call.integer(0)); }
      static void wait(command_device&, device_call&) { ++record().waits; }

      template <device_value_kind Kind>
      static void twice(command_device&, device_call& call) {
        call.result = { .kind = Kind };
        for (size_t i = 0; i < 4; ++i) {
          call.result.components[i] = call.arguments[0].components[i] * 2.f;
        }
      }

      static void same_turn(command_device&, device_call& call) {
        call.result = call.arguments[0];
      }

      static void first_objects(command_device&, device_call& call) {
        ostd::vector<natural_t> objects;
        for (int64_t id = 1; id <= call.integer(0); ++id) {
          objects.push_back(static_cast<natural_t>(id));
        }
        call.give_objects(std::move(objects));
      }
    };

    /// a row of the engine's whose name a function of Lua's own files has, and why that
    ///  function stays: it does more than the row. every other row is the row itself
    struct shim_over_row {
      std::string_view device;
      std::string_view row;
      std::string_view why;
    };
    constexpr shim_over_row kShimsOverRows[] = {
      { "project", "load", "Lua's asks by the event, which is taken up after the frame: the row loads at once, under the Lua that called it" },
      { "event", "trigger", "Lua's sends a value with the event, of any kind Lua has: the row sends the kinds a program has" },
      { "scene", "active", "Lua's gives the active scene's name and whether it plays beside its id: the row gives the id alone" },
      { "scene", "id", "Lua's with no name gives the active scene's id, and with a name calls the row" },
    };

    /// what a program or Lua writes for an argument of a kind, when any will do
    std::string any_argument(const value_descriptor& param, const bool for_lua) {
      switch (param.kind) {
        case device_value_kind::TEXT: return "\"x\"";
        case device_value_kind::BOOLEAN: return "false";
        case device_value_kind::DECIMAL: return for_lua ? "0.5" : "0";
        case device_value_kind::VEC2: return for_lua ? "Vec2.new(0, 0)" : "[0.0, 0.0]";
        case device_value_kind::VEC3: return for_lua ? "Vec3.new(0, 0, 0)" : "[0.0, 0.0, 0.0]";
        case device_value_kind::VEC4: return for_lua ? "Vec4.new(0, 0, 0, 0)" : "[0.0, 0.0, 0.0, 0.0]";
        /// a program has a turn only from a row that gives one
        case device_value_kind::QUAT: return for_lua ? "Quat.new(1, 0, 0, 0)" : "component.get_quat(0, 0, 0)";
        default: return "0";
      }
    }

    struct component_at {
      scene* in = nullptr;
      natural_t object = 0;
      const component_binding_descriptor* described = nullptr;
    };

  }  // namespace

  class lua_device_bindings_tests : public other_test {
   protected:
    bool script_and_physics() const override { return true; }

    void SetUp() override {
      other_test::SetUp();
      record() = {};
      /// a state as a project's is, bound as a driver binds one, with no driver. it is made
      ///  for a file, so there is one
      folder = std::filesystem::temp_directory_path() / "other-lua-device-bindings-tests" / ::testing::UnitTest::GetInstance()->current_test_info()->name();
      std::error_code ec;
      std::filesystem::remove_all(folder, ec);
      std::filesystem::create_directories(folder);
      const filepath main = folder / "main.lua";
      std::ofstream{ main, std::ios::binary | std::ios::trunc } << "-- nothing of its own\n";

      project.emplace(environment->config);
      project->set_files(std::span{ &main, 1 });
      project->add_binder([](project_lua& made) {
        bind_component_fields_lua(made.state(), nullptr);
        bind_command_devices_lua(made.state(), bus(), nullptr);
      });
      ASSERT_TRUE(project->open()) << project->error();
    }

    void TearDown() override {
      project.reset();
      std::error_code ec;
      std::filesystem::remove_all(folder, ec);
      other_test::TearDown();
    }

    /// a scene the bindings act on for as long as it lives
    struct bound_scene {
      scene s{ "Lua Scene" };

      bound_scene() { detail::set_scene_for_bindings(&s); }
      ~bound_scene() { detail::set_scene_for_bindings(nullptr); }
      bound_scene(const bound_scene&) = delete;
      bound_scene& operator=(const bound_scene&) = delete;
    };

    sol::state& engine() {
      return project->state();
    }

    /// the engine's devices and the probe. kept for the whole run: Lua's functions hold its devices
    static command_bus& bus() {
      static command_bus devices;
      static bool filled = false;
      if (!filled) {
        register_builtin_command_devices(devices);
        devices.register_device(make_scope<probe_device>());
        filled = true;
      }
      return devices;
    }

    sol::protected_function_result lua(const std::string& code) {
      return engine().safe_script(code, sol::script_pass_on_error);
    }

    /// true when the code ran and gave true
    ::testing::AssertionResult holds(const std::string& code) {
      const sol::protected_function_result result = lua("return (" + code + ")");
      if (!result.valid()) {
        return ::testing::AssertionFailure() << code << " raised: " << result.get<sol::error>().what();
      }
      if (result.get_type() != sol::type::boolean || !result.get<bool>()) {
        return ::testing::AssertionFailure() << code << " is not true";
      }
      return ::testing::AssertionSuccess();
    }

    /// what Lua said when the code raised an error; empty when it raised none
    std::string error_of(const std::string& code) {
      const sol::protected_function_result result = lua(code);
      return result.valid() ? std::string{} : std::string{ result.get<sol::error>().what() };
    }

    static bool said(const std::string& text, const std::string_view part) {
      return text.find(part) != std::string::npos;
    }

    /// a script built against the engine's devices and the probe, and run to its end
    static bool run_program(const std::string_view text) {
      diagnostic_engine diag;
      ocmd_toolchain toolchain;
      opt<command_file> file = toolchain.parse_command_source("test.ocmd", text, &diag);
      if (!file.has_value()) {
        return false;
      }
      const command_unit unit = { .name = "test.ocmd", .file = std::move(*file) };
      const ostd::vector<oasm_source> sources = toolchain.lower_command_units(bus(), std::span{ &unit, 1 }, &diag);
      if (sources.empty()) {
        return false;
      }
      const obin_build_result built = toolchain.build_obin(bus(), sources, &diag);
      if (!built.success) {
        return false;
      }

      other_command_device device;
      vm::initialize_device(&device);
      register_builtin_command_devices(*device.bus);
      device.bus->register_device(make_scope<probe_device>());
      vm::load_program_from_bytes(&device, built.bytes);
      for (size_t step = 0; step < 4096 && !vm::has_flag(&device, other_command_device::STOPPED); ++step) {
        vm::step(&device);
      }
      const bool stopped = vm::has_flag(&device, other_command_device::STOPPED);
      vm::shutdown_device(&device);
      return stopped;
    }

    static std::string lowered(const std::string_view text) {
      diagnostic_engine diag;
      const opt<command_file> file = ocmd_toolchain{}.parse_command_source("test.ocmd", text, &diag);
      if (!file.has_value()) {
        return {};
      }
      return command_lowering{ bus(), "test.ocmd", {}, {} }.lower(*file, &diag).oasm;
    }

    /// every field of a component, and of the structs inside it: written from Lua, read
    ///  back from Lua and looked for where the scene keeps it, then put back as it was
    void write_and_read(const component_at& at, const ostd::vector<field_binding_descriptor>& fields, void* owner, const std::string& lua_path, size_t& checked) {
      for (const field_binding_descriptor& field : fields) {
        const std::string path = std::format("{}.{}", lua_path, field.name);
        const std::string what = std::format("{} of {}", path, at.described->name);
        void* where = field.address_in(owner);
        ++checked;

        switch (component_fields::kind_of(field)) {
          case field_kind::BOOL: {
            const bool was = *static_cast<bool*>(where);
            ASSERT_EQ(error_of(std::format("{} = not {}", path, path)), "") << what;
            EXPECT_EQ(*static_cast<bool*>(where), !was) << what;
            EXPECT_TRUE(holds(std::format("{} == {}", path, was ? "false" : "true"))) << what;
            *static_cast<bool*>(where) = was;
          } break;

          case field_kind::INT32:
          case field_kind::UINT32:
          case field_kind::INT64:
          case field_kind::UINT64: {
            const int64_t was = component_fields::read_whole(field, where);
            const int64_t given = was == 3 ? 4 : 3;
            ASSERT_EQ(error_of(std::format("{} = {}", path, given)), "") << what;
            EXPECT_EQ(component_fields::read_whole(field, where), given) << what;
            EXPECT_TRUE(holds(std::format("{} == {}", path, given))) << what;
            component_fields::store_whole(field, where, was);
          } break;

          case field_kind::ENUM: {
            const int64_t was = component_fields::read_whole(field, where);
            EXPECT_TRUE(holds(std::format("{} == {}", path, was))) << what;
            ASSERT_NE(field.enumeration, nullptr) << what;
            for (const enum_value_description& value : field.enumeration->values) {
              if (!value.listed || value.value == was) {
                continue;
              }
              ASSERT_EQ(error_of(std::format("{} = {}", path, value.value)), "") << what;
              EXPECT_EQ(component_fields::read_whole(field, where), value.value) << what;
              break;
            }
            component_fields::store_whole(field, where, was);
          } break;

          case field_kind::FLOAT: {
            const float was = *static_cast<float*>(where);
            ASSERT_EQ(error_of(std::format("{} = 0.25", path)), "") << what;
            EXPECT_EQ(*static_cast<float*>(where), 0.25f) << what;
            EXPECT_TRUE(holds(std::format("{} == 0.25", path))) << what;
            *static_cast<float*>(where) = was;
          } break;

          case field_kind::DOUBLE: {
            const double was = *static_cast<double*>(where);
            ASSERT_EQ(error_of(std::format("{} = 0.125", path)), "") << what;
            EXPECT_EQ(*static_cast<double*>(where), 0.125) << what;
            EXPECT_TRUE(holds(std::format("{} == 0.125", path))) << what;
            *static_cast<double*>(where) = was;
          } break;

          case field_kind::TEXT: {
            const std::string was = *static_cast<std::string*>(where);
            ASSERT_EQ(error_of(std::format("{} = 'written from lua'", path)), "") << what;
            EXPECT_EQ(*static_cast<std::string*>(where), "written from lua") << what;
            EXPECT_TRUE(holds(std::format("{} == 'written from lua'", path))) << what;
            *static_cast<std::string*>(where) = was;
          } break;

          case field_kind::VEC2: {
            const glm::vec2 was = *static_cast<glm::vec2*>(where);
            ASSERT_EQ(error_of(std::format("{} = Vec2.new(1, 2)", path)), "") << what;
            EXPECT_EQ(*static_cast<glm::vec2*>(where), glm::vec2(1.f, 2.f)) << what;
            EXPECT_TRUE(holds(std::format("{0}.x == 1 and {0}.y == 2", path))) << what;
            *static_cast<glm::vec2*>(where) = was;
          } break;

          case field_kind::VEC3: {
            const glm::vec3 was = *static_cast<glm::vec3*>(where);
            ASSERT_EQ(error_of(std::format("{} = Vec3.new(1, 2, 3)", path)), "") << what;
            EXPECT_EQ(*static_cast<glm::vec3*>(where), glm::vec3(1.f, 2.f, 3.f)) << what;
            EXPECT_TRUE(holds(std::format("{0}.x == 1 and {0}.y == 2 and {0}.z == 3", path))) << what;
            *static_cast<glm::vec3*>(where) = was;
          } break;

          case field_kind::VEC4: {
            const glm::vec4 was = *static_cast<glm::vec4*>(where);
            ASSERT_EQ(error_of(std::format("{} = Vec4.new(1, 2, 3, 4)", path)), "") << what;
            EXPECT_EQ(*static_cast<glm::vec4*>(where), glm::vec4(1.f, 2.f, 3.f, 4.f)) << what;
            EXPECT_TRUE(holds(std::format("{0}.x == 1 and {0}.w == 4", path))) << what;
            *static_cast<glm::vec4*>(where) = was;
          } break;

          case field_kind::QUAT: {
            const glm::quat was = *static_cast<glm::quat*>(where);
            /// w first, as glm has it
            ASSERT_EQ(error_of(std::format("{} = Quat.new(0, 1, 0, 0)", path)), "") << what;
            EXPECT_EQ(*static_cast<glm::quat*>(where), glm::quat(0.f, 1.f, 0.f, 0.f)) << what;
            EXPECT_TRUE(holds(std::format("{0}.x == 1 and {0}.w == 0", path))) << what;
            *static_cast<glm::quat*>(where) = was;
          } break;

          case field_kind::OBJECT: {
            const natural_t was = *static_cast<natural_t*>(where);
            ASSERT_EQ(error_of(std::format("{} = __t_obj", path)), "") << what;
            EXPECT_EQ(*static_cast<natural_t*>(where), at.object) << what;
            EXPECT_TRUE(holds(std::format("{}.native_id == __t_obj.native_id", path))) << what;
            ASSERT_EQ(error_of(std::format("{} = nil", path)), "") << what;
            EXPECT_EQ(*static_cast<natural_t*>(where), 0u) << what;
            EXPECT_TRUE(holds(std::format("{} == nil", path))) << what;
            *static_cast<natural_t*>(where) = was;
          } break;

          /// its path, which with no assets to ask is no path. nothing given is no asset
          case field_kind::ASSET: {
            const natural_t was = *static_cast<natural_t*>(where);
            EXPECT_TRUE(holds(std::format("type({}) == 'string'", path))) << what;
            ASSERT_EQ(error_of(std::format("{} = nil", path)), "") << what;
            EXPECT_EQ(*static_cast<natural_t*>(where), 0u) << what;
            *static_cast<natural_t*>(where) = was;
          } break;

          case field_kind::STRUCT:
            EXPECT_TRUE(holds(std::format("type({}) == 'userdata'", path))) << what;
            write_and_read(at, field.fields, where, path, checked);
            break;
          /// a list waits: it reads as nothing and takes nothing
          case field_kind::LIST:
            EXPECT_TRUE(holds(std::format("{} == nil", path))) << what;
            EXPECT_TRUE(said(error_of(std::format("{} = {{}}", path)), "list")) << what;
            break;
          default:
            EXPECT_TRUE(holds(std::format("{} == nil", path))) << what;
            break;
        }
      }
    }

    opt<project_lua> project;
    filepath folder;
  };

  TEST_F(lua_device_bindings_tests, a_row_added_to_a_list_is_in_lua_and_in_the_command_language_with_nothing_else_written) {
    /// nothing but the probe's own list says it has a 'plus' or a 'note'. it is not 'add':
    ///  the assembler reads a row named as an instruction is named as that instruction
    EXPECT_TRUE(holds("Other:Probe():Plus(2, 3) == 5"));
    EXPECT_TRUE(holds("Other:Probe():Note('from lua') == true"));
    EXPECT_EQ(record().noted, "from lua");

    ASSERT_TRUE(run_program("let sum = probe plus 2 3\nprobe mark sum\nprobe note \"from a program\"\n"));
    EXPECT_EQ(record().marked, 5);
    EXPECT_EQ(record().noted, "from a program");

    /// a device Lua had no table for is given one named as it is, and its enums are Lua's
    EXPECT_TRUE(holds("type(Other:Probe()) == 'table'"));
    EXPECT_TRUE(holds("Other.Enums.ProbeLevel.LOW == 1"));
    EXPECT_TRUE(holds("math.type(Other.Enums.ProbeLevel.HIGH) == 'integer'"));
    EXPECT_TRUE(holds("Other:Probe():Level(Other.Enums.ProbeLevel.HIGH) == Other.Enums.ProbeLevel.HIGH"));
    ASSERT_TRUE(run_program("let level = probe level ProbeLevel.LOW\nprobe mark level\n"));
    EXPECT_EQ(record().marked, 1);

    /// and the engine's own state is bound by the same two calls
    sol::state& engines = subsystem<scripting_environment>::get()->get_lua_host().get_lua_state();
    bind_component_fields_lua(engines, nullptr);
    bind_command_devices_lua(engines, bus(), nullptr);
    const sol::protected_function_result sum = engines.safe_script("return Other:Probe():Plus(20, 22), Other:Scene().FindObject ~= nil, __other_native.__components.get ~= nil", sol::script_pass_on_error);
    ASSERT_TRUE(sum.valid());
    EXPECT_EQ(sum.get<int64_t>(0), 42);
    EXPECT_TRUE(sum.get<bool>(1));
    EXPECT_TRUE(sum.get<bool>(2));
  }

  TEST_F(lua_device_bindings_tests, every_kind_of_value_goes_to_a_row_and_comes_back_as_luas_own) {
    EXPECT_TRUE(holds("Other:Probe():Plus(40, 2.0) == 42"));
    EXPECT_TRUE(holds("math.type(Other:Probe():Plus(1, 1)) == 'integer'"));
    EXPECT_TRUE(holds("Other:Probe():Half(5) == 2.5"));
    EXPECT_TRUE(holds("Other:Probe():Flip(true) == false"));
    EXPECT_TRUE(holds("Other:Probe():Echo('twice') == 'twice twice'"));

    EXPECT_TRUE(holds("Other:Probe():Twice2(Vec2.new(1, 2)).y == 4"));
    EXPECT_TRUE(holds("Other:Probe():Twice3(Vec3.new(1, 2, 3)).z == 6"));
    EXPECT_TRUE(holds("Other:Probe():Twice4(Vec4.new(1, 2, 3, 4)).w == 8"));
    ASSERT_EQ(error_of("__t_turn = Other:Probe():SameTurn(Quat.new(0.5, 1, 2, 3))"), "");
    EXPECT_TRUE(holds("__t_turn.w == 0.5 and __t_turn.x == 1 and __t_turn.y == 2 and __t_turn.z == 3"));

    /// an object is the table Lua has for one, taken as that or as its id; none is nil
    ASSERT_EQ(error_of("__t_obj = Other:Probe():SameObject(7)"), "");
    EXPECT_TRUE(holds("__t_obj.native_id == 7 and getmetatable(__t_obj) == Other:SceneObject()"));
    EXPECT_TRUE(holds("Other:Probe():SameObject(__t_obj).native_id == 7"));
    EXPECT_TRUE(holds("Other:Probe():SameObject(0) == nil"));
    ASSERT_EQ(error_of("__t_list = Other:Probe():FirstObjects(3)"), "");
    EXPECT_TRUE(holds("#__t_list == 3 and __t_list[3].native_id == 3 and __t_list[1].GetId ~= nil"));

    /// an id keeps every bit of it
    EXPECT_TRUE(holds("Other:Probe():SameAsset(Other.Enums.ProbeLevel.HIGH) == Other.Enums.ProbeLevel.HIGH"));
  }

  TEST_F(lua_device_bindings_tests, a_row_is_called_with_a_colon_or_a_dot) {
    EXPECT_TRUE(holds("Other:Probe():Plus(1, 2) == 3"));
    EXPECT_TRUE(holds("Other:Probe().Plus(1, 2) == 3"));
    ASSERT_EQ(error_of("__t_plus = Other:Probe().Plus"), "");
    EXPECT_TRUE(holds("__t_plus(4, 5) == 9"));
  }

  TEST_F(lua_device_bindings_tests, a_row_called_wrongly_says_what_it_takes) {
    const std::string too_few = error_of("Other:Probe():Plus(1)");
    EXPECT_TRUE(said(too_few, "Other:Probe():Plus")) << too_few;
    EXPECT_TRUE(said(too_few, "2 argument(s): a (whole number), b (whole number)")) << too_few;
    EXPECT_TRUE(said(too_few, "was given 1")) << too_few;

    const std::string not_a_number = error_of("Other:Probe():Plus(1, 'two')");
    EXPECT_TRUE(said(not_a_number, "as its b and was given a string")) << not_a_number;
    /// a number written as a text is a text, and half a thing is no whole number
    EXPECT_NE(error_of("Other:Probe():Plus(1, '2')"), "");
    EXPECT_NE(error_of("Other:Probe():Plus(1, 2.5)"), "");
    EXPECT_NE(error_of("Other:Probe():Echo(5)"), "");
    EXPECT_NE(error_of("Other:Probe():Flip(1)"), "");
    EXPECT_NE(error_of("Other:Probe():Twice3(Vec2.new(1, 2))"), "");
    EXPECT_NE(error_of("Other:Probe():SameObject('door')"), "");
    /// and Lua goes on after each of them
    EXPECT_TRUE(holds("Other:Probe():Plus(1, 2) == 3"));
  }

  TEST_F(lua_device_bindings_tests, a_row_that_could_not_says_why_after_what_it_gives) {
    ASSERT_EQ(error_of("__t_done, __t_why = Other:Probe():Refuse()"), "");
    EXPECT_TRUE(holds("__t_done == false"));
    EXPECT_EQ(engine().get<std::string>("__t_why"), get_vm_error_name(VM_BAD_ARGUMENT));
    ASSERT_EQ(error_of("__t_done, __t_why = Other:Probe():Note('x')"), "");
    EXPECT_TRUE(holds("__t_done == true and __t_why == nil"));
  }

  TEST_F(lua_device_bindings_tests, a_row_only_a_program_can_call_is_not_luas) {
    EXPECT_TRUE(holds("Other:Probe().Wait == nil"));
    EXPECT_TRUE(holds("Other:Core().Yield == nil"));
    ASSERT_TRUE(run_program("probe wait\n"));
    EXPECT_EQ(record().waits, 1u);
  }

  TEST_F(lua_device_bindings_tests, every_row_of_the_engines_devices_is_luas_and_answers_where_no_driver_serves_it) {
    size_t rows = 0;
    for (uint16_t id = 0; id < builtin_command_device_id::OTHER_DEVICE_USER_RANGE_START; ++id) {
      const command_device* device = bus().find_device(static_cast<uint8_t>(id));
      if (device == nullptr) {
        continue;
      }
      const std::string table = std::format("Other:{}()", lua_device_table(device->device_name()));
      for (const function_descriptor& row : device->functions()) {
        if (row.program_only) {
          continue;
        }
        ++rows;
        const std::string function = std::format("{}.{}", table, lua_row_name(row.name));
        const auto shim = std::ranges::find_if(kShimsOverRows, [&](const shim_over_row& over) -> bool {
          return over.device == device->device_name() && over.row == row.name;
        });
        /// a function Lua's files have under a row's name is one this list says why of
        const sol::protected_function_result kind = lua(std::format("return debug.getinfo({}, 'S').what", function));
        ASSERT_TRUE(kind.valid()) << function << " is not there";
        if (shim != std::end(kShimsOverRows)) {
          EXPECT_EQ(kind.get<std::string>(), "Lua") << function << " is the row, and is listed as standing over it";
          EXPECT_FALSE(shim->why.empty());
          /// and the row is still Lua's, beside it
          const std::string kept = std::format("{}.Rows.{}", table, lua_row_name(row.name));
          const sol::protected_function_result kept_kind = lua(std::format("return debug.getinfo({}, 'S').what", kept));
          ASSERT_TRUE(kept_kind.valid()) << kept << " is not there";
          EXPECT_EQ(kept_kind.get<std::string>(), "C") << kept;
          continue;
        }
        ASSERT_EQ(kind.get<std::string>(), "C") << function << " is a function of Lua's files and nothing says why it stays";

        std::string arguments;
        for (const value_descriptor& param : row.params) {
          arguments += std::format("{}{}", arguments.empty() ? "" : ", ", any_argument(param, true));
        }
        const std::string call = std::format("__t_given, __t_why = {}({})", function, arguments);
        ASSERT_EQ(error_of(call), "") << call;
        if (!device->serves(nullptr)) {
          EXPECT_EQ(engine().get<std::string>("__t_why"), get_vm_error_name(VM_DEVICE_UNAVAILABLE)) << call;
        }
      }
    }
    EXPECT_GE(rows, 25u);

    /// and a shim that is listed stands over a row there is
    for (const shim_over_row& over : kShimsOverRows) {
      const command_device* device = bus().find_device_by_name(over.device);
      ASSERT_NE(device, nullptr) << over.device;
      EXPECT_NE(device->find_function(over.row), nullptr) << over.device << " " << over.row;
    }

    /// what needs no driver is done
    EXPECT_TRUE(holds("Other:Core():Log('said from a test', Other.Enums.Log.DEBUG) == true"));
    EXPECT_TRUE(holds("type(Other:Core():ErrorName(0)) == 'string'"));
    EXPECT_TRUE(holds("Other.Enums.SceneState.LOADED ~= nil"));
  }

  TEST_F(lua_device_bindings_tests, every_row_of_the_engines_devices_is_a_call_the_command_language_takes) {
    for (uint16_t id = 0; id < builtin_command_device_id::OTHER_DEVICE_USER_RANGE_START; ++id) {
      const command_device* device = bus().find_device(static_cast<uint8_t>(id));
      if (device == nullptr) {
        continue;
      }
      for (const function_descriptor& row : device->functions()) {
        std::string call = std::format("{} {}", device->device_name(), row.name);
        /// a row that takes a function of the script's is given one, by its bare name
        std::string functions;
        for (const value_descriptor& param : row.params) {
          if (param.names_function) {
            functions = "fn called() {\n}\n";
            call += " called";
            continue;
          }
          call += " " + any_argument(param, false);
        }
        const std::string oasm = lowered(functions + call + "\n");
        EXPECT_TRUE(said(oasm, std::format("syscall {}.{}", device->device_name(), row.name))) << call;
      }
    }

    /// the core device's rows need no driver under a program, and are run
    ASSERT_TRUE(run_program("core log \"said from a program\" Log.DEBUG && probe mark 7\n"));
    EXPECT_EQ(record().marked, 7);
    ASSERT_TRUE(run_program("let now = core epoch_time\nprobe mark now\n"));
    EXPECT_GT(record().marked, 0);
    /// a text a row makes holds until the program is next entered: a function keeps one,
    ///  and a variable outside every block does not
    EXPECT_TRUE(lowered("let name = core error_name 0\n").empty());
    EXPECT_FALSE(lowered("fn name_it() {\n  let name = core error_name 0\n  core log name Log.DEBUG\n}\n").empty());
    EXPECT_FALSE(lowered("core error_name 0\n").empty());
  }

  TEST_F(lua_device_bindings_tests, an_object_has_its_components_by_their_names) {
    bound_scene bound;
    const natural_t id = bound.s.create_object("Door").id;
    engine()["__t_id"] = lua_id(id);
    ASSERT_EQ(error_of("__t_obj = __other_native.__components.object(__t_id)"), "");
    EXPECT_TRUE(holds("__t_obj.native_id == __t_id and getmetatable(__t_obj) == Other:SceneObject()"));

    /// its transform is its own, and the same thing Get gives: both write the scene
    ASSERT_EQ(error_of("__t_obj.Transform.local_position = Vec3.new(1, 2, 3)"), "");
    EXPECT_EQ(bound.s.get_component<transform>(id)->local_position, glm::vec3(1.f, 2.f, 3.f));
    EXPECT_TRUE(holds("__t_obj:Get('transform').local_position.y == 2"));
    ASSERT_EQ(error_of("__t_obj:Get('transform').local_scale = Vec3.new(2, 2, 2)"), "");
    EXPECT_EQ(bound.s.get_component<transform>(id)->local_scale, glm::vec3(2.f));
    EXPECT_TRUE(holds("__t_obj.Transform.local_scale.x == 2"));
    EXPECT_TRUE(holds("__t_obj.Scripts ~= nil"));

    /// a component under the name the code has for it, whole or without its ending
    EXPECT_TRUE(holds("__t_obj:Has('grid') == false and __t_obj:Get('grid') == nil"));
    ASSERT_EQ(error_of("__t_grid = __t_obj:AddComponent('grid')"), "");
    EXPECT_TRUE(holds("__t_grid ~= nil and __t_obj:Has('grid_component') and __t_obj:Has('grid')"));
    EXPECT_TRUE(holds("Other:Scene():CheckIfObjectHasComponent(__t_id, 'grid')"));
    EXPECT_TRUE(holds("__t_obj:GetComponent('grid').cell_size == __t_grid.cell_size"));

    /// an enum is its number, and its names are in a table
    ASSERT_EQ(error_of("__t_grid.plane = Other.Enums.GridPlane.YZ"), "");
    EXPECT_EQ(bound.s.get_component<grid_component>(id)->plane, GRID_PLANE_YZ);
    EXPECT_TRUE(holds("__t_grid.plane == Other.Enums.GridPlane.YZ and Other.Enums.GridPlane.XZ == 0"));
    EXPECT_TRUE(holds("Other.Enums.GridPlane.NUM_GRID_PLANES == nil and Other.Enums.GridPlane.NUM == nil"));

    /// what is asked wrongly says so, with what there is
    const std::string no_field = error_of("return __t_grid.cel_size");
    EXPECT_TRUE(said(no_field, "has no field 'cel_size'") && said(no_field, "cell_size")) << no_field;
    const std::string wrong_kind = error_of("__t_grid.cell_size = 'wide'");
    EXPECT_TRUE(said(wrong_kind, "'cell_size' of 'grid_component' is a number and was given a string")) << wrong_kind;
    EXPECT_TRUE(said(error_of("return __t_obj:Get('gird')"), "there is no component 'gird'"));
    /// a vector read is a copy: giving one of its numbers changes no scene
    ASSERT_EQ(error_of("__t_obj.Transform.local_position.x = 50"), "");
    EXPECT_EQ(bound.s.get_component<transform>(id)->local_position.x, 1.f);

    /// one that has gone answers nil, and the thing kept for it with it
    EXPECT_TRUE(holds("__t_obj:RemoveComponent('grid') == true"));
    EXPECT_FALSE(bound.s.has_component<grid_component>(id));
    EXPECT_TRUE(holds("__t_grid.cell_size == nil and __t_obj:Get('grid') == nil"));
    EXPECT_TRUE(said(error_of("__t_grid.cell_size = 2"), "its object no longer has"));
    /// and one every object keeps stays
    EXPECT_TRUE(holds("__t_obj:RemoveComponent('transform') == false"));

    ASSERT_EQ(error_of("Other:Scene():AddComponentToObject(__t_id, 'camera')"), "");
    EXPECT_TRUE(holds("__t_obj:Has('camera_component')"));
    EXPECT_TRUE(holds("Other:Scene():RemoveComponentFromObject(__t_id, 'camera') == true"));
  }

  TEST_F(lua_device_bindings_tests, every_field_of_every_described_component_is_read_and_written_from_lua) {
    bound_scene bound;
    const binding_registry& registry = abi::oe_get_registry();
    size_t components = 0;
    size_t checked = 0;
    for (const uint64_t id : registry.get_component_order()) {
      const component_binding_descriptor* described = registry.find_component(id);
      ASSERT_NE(described, nullptr);
      /// an object for each: what one needs comes with it, and gets in no other's way
      const natural_t object = bound.s.create_object(std::format("holds {}", described->name)).id;
      engine()["__t_id"] = lua_id(object);
      const std::string made = std::format("__t_obj = __other_native.__components.object(__t_id)\n__t_view = __t_obj:Get('{0}') or __t_obj:AddComponent('{0}')", described->name);
      ASSERT_EQ(error_of(made), "") << described->name;
      ASSERT_TRUE(holds("__t_view ~= nil")) << described->name << " could not be added to an object";

      void* owner = described->try_get_fn(&bound.s, object);
      ASSERT_NE(owner, nullptr) << described->name;
      ++components;
      write_and_read({ .in = &bound.s, .object = object, .described = described }, described->fields, owner, "__t_view", checked);
    }
    EXPECT_EQ(components, registry.get_component_order().size());
    EXPECT_GE(components, 20u);
    EXPECT_GE(checked, 100u);
  }

  TEST_F(lua_device_bindings_tests, what_was_broken_in_luas_own_files_is_mended) {
    EXPECT_TRUE(holds("DirectionLight ~= nil and DirectionLight.new ~= nil"));
    EXPECT_TRUE(holds("Other:Driver().State.NUM_DRIVER_STATES ~= nil"));
    EXPECT_TRUE(holds("Other:Driver().Event.NUM_DRIVER_EVENTS ~= nil"));
    /// what the scene's own functions used to do for these two, the rows do
    EXPECT_TRUE(holds("debug.getinfo(Other:Scene().Change, 'S').what == 'C'"));
    EXPECT_TRUE(holds("debug.getinfo(Other:Scene().Load, 'S').what == 'C'"));

    /// three angles are degrees in the engine's order, as they are everywhere else
    const glm::quat turned = quat_from_euler(glm::vec3(10.f, 20.f, 30.f));
    ASSERT_EQ(error_of("__t_turn = Quat.new(Vec3.new(10, 20, 30))"), "");
    const glm::quat made = engine().get<glm::quat>("__t_turn");
    EXPECT_NEAR(made.w, turned.w, 1e-6f);
    EXPECT_NEAR(made.x, turned.x, 1e-6f);
    EXPECT_NEAR(made.y, turned.y, 1e-6f);
    EXPECT_NEAR(made.z, turned.z, 1e-6f);
  }

  /// with no scripts started: nothing of .NET is there to describe them
  class component_descriptions_alone_tests : public other_test {};

  TEST_F(component_descriptions_alone_tests, the_components_are_described_with_no_scripting_started) {
    describe_native_components();
    const binding_registry& registry = abi::oe_get_registry();
    EXPECT_EQ(registry.get_component_order().size(), 21u);
    const component_binding_descriptor* described = registry.find_component("transform");
    ASSERT_NE(described, nullptr);
    EXPECT_NE(described->find_field("local_position"), nullptr);
    EXPECT_NE(registry.find_component("physics_component"), nullptr);
    /// asked again, they are the ones there are
    describe_native_components();
    EXPECT_EQ(registry.get_component_order().size(), 21u);
  }

}  // namespace other

namespace other {

  /// not part of the suite: what a call through the devices' list costs beside one bound by
  ///  hand. run by name, with --gtest_also_run_disabled_tests
  TEST_F(lua_device_bindings_tests, DISABLED_measure_a_row_against_a_call_bound_by_hand) {
    bound_scene bound;
    const natural_t id = bound.s.create_object("Measured").id;
    engine()["__t_id"] = lua_id(id);
    ASSERT_EQ(error_of("__t_obj = __other_native.__components.object(__t_id)\n__t_grid = __t_obj:AddComponent('grid')"), "");
    ASSERT_EQ(error_of("__t_v = Vec3.new(1, 2, 3)"), "");

    /// by hand, as the engine binds a function of its own, and as bare as Lua allows
    engine().set_function("__t_hand_plus", [](int64_t a, int64_t b) -> int64_t { return a + b; });
    lua_pushcfunction(engine().lua_state(), [](lua_State* lua) -> int {
      lua_pushinteger(lua, lua_tointeger(lua, 1) + lua_tointeger(lua, 2));
      return 1;
    });
    lua_setglobal(engine().lua_state(), "__t_bare_plus");
    engine().set_function("__t_hand_object", [](sol::this_state lua, int64_t object) -> sol::table {
      sol::table made = sol::state_view{ lua }.create_table();
      made["native_id"] = object;
      return made;
    });
    engine().set_function("__t_hand_echo", [](const std::string& text) -> std::string { return text + " " + text; });
    /// the component bound by hand: a copy of it, as Lua had them before
    grid_component by_hand;
    engine()["__t_hand_grid"] = &by_hand;

    const auto time = [&](const std::string& what, const std::string& made, const std::string& call, const int count) -> void {
      const std::string code = std::format("local f = {}\nlocal clock = os.clock\nlocal began = clock()\nlocal kept\nfor i = 1, {} do kept = {} end\nreturn (clock() - began) * 1e9 / {}", made, count, call, count);
      double best = 1e18;
      for (int round = 0; round < 5; ++round) {
        const sol::protected_function_result result = lua(code);
        ASSERT_TRUE(result.valid()) << what << ": " << result.get<sol::error>().what();
        best = std::min(best, result.get<double>());
      }
      std::cout << std::format("MEASURED {:<46} {:>8.1f} ns a call\n", what, best);
    };

    const int count = 200000;
    time("two numbers, bare C function", "__t_bare_plus", "f(i, 1)", count);
    time("two numbers, bound by hand (sol)", "__t_hand_plus", "f(i, 1)", count);
    time("two numbers, a row", "Other:Probe().Plus", "f(i, 1)", count);
    time("two numbers, a row with a colon", "Other:Probe()", "f:Plus(i, 1)", count);
    time("a text in and out, bound by hand (sol)", "__t_hand_echo", "f('door')", count);
    time("a text in and out, a row", "Other:Probe().Echo", "f('door')", count);
    time("an object out, bound by hand (sol)", "__t_hand_object", "f(7)", count);
    time("an object out, a row", "Other:Probe().SameObject", "f(7)", count);
    time("a vector in and out, a row", "Other:Probe().Twice3", "f(__t_v)", count / 4);
    time("a field read, bound by hand (sol usertype)", "__t_hand_grid", "f.cell_size", count);
    time("a field read, by its name", "__t_grid", "f.cell_size", count);
    time("a field written, bound by hand (sol usertype)", "__t_hand_grid", "nil; f.cell_size = 2.0", count);
    time("a field written, by its name", "__t_grid", "nil; f.cell_size = 2.0", count);
    time("a component of an object by its name", "__t_obj", "f:Get('grid')", count);
    time("a vector field read, by its name", "__t_obj.Transform", "f.local_position", count);
  }

}  // namespace other
