/**
 * \file tests/scripting/script_api_tests.hpp
 *
 * what a test of a script's API stands on: one thing asked of the engine from Lua, from the
 * command language and from C#, and the three answers side by side. Lua and a program say
 * their answers to a device that keeps them as text, and C# gives its own back as a number
 **/
#ifndef OTHER_TESTS_SCRIPTING_SCRIPT_API_TESTS_HPP
#define OTHER_TESTS_SCRIPTING_SCRIPT_API_TESTS_HPP

#include <filesystem>
#include <format>
#include <fstream>
#include <string>
#include <vector>

#include "script/scripting_environment.hpp"

#include "scene/scene.hpp"

#include "project/project_lua.hpp"
#include "scripting/bindings.hpp"
#include "scripting/lua_device_bindings.hpp"
#include "scripting/other_abi.hpp"
#include "scripting/scene_for_bindings.hpp"
#include "vm/builtin_command_devices.hpp"
#include "vm/command_bus.hpp"
#include "vm/command_device.hpp"
#include "vm/command_files/ocmd_toolchain.hpp"
#include "vm/command_language/command_lowering.hpp"
#include "vm/diagnostics/diagnostic_engine.hpp"
#include "vm/diagnostics/diagnostic_sink.hpp"
#include "vm/other_device.hpp"
#include "vm/vm.hpp"
#include "vm/vm_error.hpp"

#include "other_test.hpp"

namespace other {
  namespace script_api {

    /// what the two languages told the 'tell' device, in order, each as a text
    inline std::vector<std::string>& told() {
      static std::vector<std::string> kept;
      return kept;
    }

    inline std::string as_text(const double number) {
      return std::format("{:.4f}", number);
    }
    inline std::string as_text(const float* parts, const size_t count) {
      std::string text = "[";
      for (size_t i = 0; i < count; ++i) {
        text += std::format("{}{:.4f}", i == 0 ? "" : ", ", parts[i]);
      }
      return text + "]";
    }

    /// a device nothing but these tests has: a row for each kind of value, which keeps
    ///  what it is handed as a text. 'tell number 0.5' and Other:Tell():Number(0.5)
    class tell_device : public command_device {
     public:
      enum function : uint8_t {
        WHOLE,
        NUMBER,
        FLAG,
        TEXT,
        VEC2,
        VEC3,
        VEC4,
        QUAT,
        OBJECT,
        NUM_FUNCTIONS
      };

      std::string_view device_name() const override { return "tell"; }
      uint8_t device_id() const override { return builtin_command_device_id::OTHER_DEVICE_USER_RANGE_START + 1; }

      std::span<const function_descriptor> functions() const override {
        constexpr static value_descriptor kNothing = { device_value_kind::NOTHING, "nothing" };
        constexpr static value_descriptor kWhole[] = { { device_value_kind::INTEGER, "value" } };
        constexpr static value_descriptor kNumber[] = { { device_value_kind::DECIMAL, "value" } };
        constexpr static value_descriptor kFlag[] = { { device_value_kind::BOOLEAN, "value" } };
        constexpr static value_descriptor kText[] = { { device_value_kind::TEXT, "value" } };
        constexpr static value_descriptor kVec2[] = { { device_value_kind::VEC2, "value" } };
        constexpr static value_descriptor kVec3[] = { { device_value_kind::VEC3, "value" } };
        constexpr static value_descriptor kVec4[] = { { device_value_kind::VEC4, "value" } };
        constexpr static value_descriptor kQuat[] = { { device_value_kind::QUAT, "value" } };
        constexpr static value_descriptor kObject[] = { { device_value_kind::OBJECT, "value" } };
        constexpr static function_descriptor kFunctions[] = {
          { WHOLE, "whole", kWhole, kNothing, &whole },
          { NUMBER, "number", kNumber, kNothing, &number },
          { FLAG, "flag", kFlag, kNothing, &flag },
          { TEXT, "text", kText, kNothing, &text },
          { VEC2, "vec2", kVec2, kNothing, &parts<2> },
          { VEC3, "vec3", kVec3, kNothing, &parts<3> },
          { VEC4, "vec4", kVec4, kNothing, &parts<4> },
          { QUAT, "quat", kQuat, kNothing, &parts<4> },
          { OBJECT, "object", kObject, kNothing, &object },
        };
        return kFunctions;
      }

     private:
      static void whole(command_device&, device_call& call) { told().push_back(std::format("{}", call.integer(0))); }
      static void number(command_device&, device_call& call) { told().push_back(as_text(call.decimal(0))); }
      static void flag(command_device&, device_call& call) { told().push_back(call.boolean(0) ? "true" : "false"); }
      static void text(command_device&, device_call& call) { told().emplace_back(call.text(0)); }
      static void object(command_device&, device_call& call) { told().push_back(std::format("object {}", call.id(0))); }

      template <size_t Count>
      static void parts(command_device&, device_call& call) {
        told().push_back(as_text(call.arguments[0].components, Count));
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

  }  // namespace script_api

  class script_api_test : public other_test {
   protected:
    bool script_and_physics() const override { return true; }

    void SetUp() override {
      other_test::SetUp();
      script_api::told().clear();
      /// a state as a project's is, bound as a driver binds one, with no driver. it is made
      ///  for a file, so there is one
      folder = std::filesystem::temp_directory_path() / "other-script-api-tests" / ::testing::UnitTest::GetInstance()->current_test_info()->name();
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
      scene s{ "Script API Scene" };

      bound_scene() { detail::set_scene_for_bindings(&s); }
      ~bound_scene() { detail::set_scene_for_bindings(nullptr); }
      bound_scene(const bound_scene&) = delete;
      bound_scene& operator=(const bound_scene&) = delete;
    };

    /// the engine's devices and 'tell'. kept for the whole run: Lua's functions hold its devices
    static command_bus& bus() {
      static command_bus devices;
      static bool filled = false;
      if (!filled) {
        fill(devices);
        filled = true;
      }
      return devices;
    }

    static void fill(command_bus& devices) {
      register_builtin_command_devices(devices);
      devices.register_device(make_scope<script_api::tell_device>());
    }

    sol::protected_function_result lua(const std::string& code) {
      return project->state().safe_script(code, sol::script_pass_on_error);
    }

    /// what Lua said when the code raised an error; empty when it raised none
    std::string lua_error(const std::string& code) {
      const sol::protected_function_result result = lua(code);
      return result.valid() ? std::string{} : std::string{ result.get<sol::error>().what() };
    }

    /// what the Lua told 'tell'. an error it raised is the one thing told
    std::vector<std::string> lua_tells(const std::string& code) {
      script_api::told().clear();
      if (const std::string error = lua_error(code); !error.empty()) {
        return { "lua raised: " + error };
      }
      return script_api::told();
    }

    struct program_end {
      bool stopped = false;
      uint64_t flag = 0;
    };

    /// a script built against the engine's devices and 'tell', and run to its end. none
    ///  when it did not build, with why in said
    opt<program_end> run_program(const std::string_view text, const size_t most_steps = 100000) {
      said.clear();
      diagnostic_engine diag;
      script_api::telling_sink sink{ said };
      const scoped_diagnostic_sink sink_scope(&diag, "telling-sink", &sink);
      ocmd_toolchain toolchain;
      opt<command_file> file = toolchain.parse_command_source("test.ocmd", text, &diag);
      if (!file.has_value()) {
        return std::nullopt;
      }
      const command_unit unit = { .name = "test.ocmd", .file = std::move(*file) };
      const ostd::vector<oasm_source> sources = toolchain.lower_command_units(bus(), std::span{ &unit, 1 }, &diag);
      if (sources.empty()) {
        return std::nullopt;
      }
      const obin_build_result built = toolchain.build_obin(bus(), sources, &diag);
      if (!built.success) {
        return std::nullopt;
      }

      other_command_device device;
      vm::initialize_device(&device);
      fill(*device.bus);
      vm::load_program_from_bytes(&device, built.bytes);
      for (size_t step = 0; step < most_steps && !vm::has_flag(&device, other_command_device::STOPPED); ++step) {
        vm::step(&device);
      }
      const program_end end = { .stopped = vm::has_flag(&device, other_command_device::STOPPED), .flag = device.read_flag_register() };
      vm::shutdown_device(&device);
      return end;
    }

    /// what the program told 'tell'. one that did not build tells why
    std::vector<std::string> program_tells(const std::string_view text) {
      script_api::told().clear();
      const opt<program_end> end = run_program(text);
      if (!end.has_value()) {
        return { "did not build: " + said };
      }
      if (!end->stopped) {
        return { "did not come to its end" };
      }
      return script_api::told();
    }

    /// the text does not build, and what it is told has the part
    ::testing::AssertionResult refused(const std::string_view text, const std::string_view part) {
      if (run_program(text).has_value()) {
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

    /// a static method of a probe class of the tests' own assembly (script-testing)
    template <typename R, typename... Args>
    R csharp(const std::string_view type, const std::string_view method, Args... args) {
      return subsystem<scripting_environment>::get()->call_static_dotnet_method<R>(type, method, args...);
    }

    static std::string text_of(const double number) { return script_api::as_text(number); }
    static std::string text_of(const glm::vec3& v) { return script_api::as_text(&v.x, 3); }

    opt<project_lua> project;
    filepath folder;
    /// what the last build said went wrong
    std::string said;
  };

}  // namespace other

#endif  // OTHER_TESTS_SCRIPTING_SCRIPT_API_TESTS_HPP
