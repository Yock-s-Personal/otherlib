/**
 * \file main.cpp
 *   Boots no engine subsystems (tools stay instant); OTHER_CLI_DEV_TOOLS differentiates
 *   the two flavors built from this file: oecli (dev workflow) vs oecli_user (SDK, ships without it).
 **/
#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <print>
#include <string>
#include <vector>

#include "core/profiler_backend.hpp"
#include "core/version.hpp"

#include "tools/scene_cli_tool.hpp"

#include "cli/tool_registry.hpp"

namespace {

#ifdef OTHER_CLI_DEV_TOOLS
  constexpr std::string_view kCliFlavor = "dev";
#else
  constexpr std::string_view kCliFlavor = "user";
  /// tool names that only exist in the developer cli, kept here so the user cli can
  ///  point at the real home of a mistyped developer workflow instead of "unknown tool"
  constexpr std::array<std::string_view, 5> kDevOnlyTools = { "run", "build", "test", "install", "package" };
#endif

  void print_usage(const other::cli::tool_registry& registry) {
    std::println("Other Environment CLI v{} [{}]", OTHER_ENVIRONMENT_VERSION_STRING, kCliFlavor);
    std::println("");
    std::println("usage: oecli <tool> [arguments...]");
    std::println("");
    std::println("tools:");
    for (const auto& tool : registry.tools()) {
      std::println("  {:<10} {}", tool->name(), tool->summary());
    }
    std::println("");
    std::println("run 'oecli help <tool>' for tool usage, 'oecli --version' for versions");
  }

}  // namespace

namespace other {

  struct command_line;
  class config_table;
  class driver;

}  // namespace other

/// the vm tool registers the builtin command devices, and their dispatch code links the
///  driver in. oecli is no driver and never creates one; these only satisfy that link,
///  as the test binary's do
extern "C" {
other::driver* otherlib_create_driver(const other::command_line* cmd, const other::config_table* config) { return nullptr; }
void otherlib_destroy_driver(other::driver* instance) {}
}

int main(int argc, char* argv[]) {
  auto& registry = other::cli::default_tool_registry();
#ifdef OTHER_CLI_DEV_TOOLS
  other::cli::register_dev_tools(registry);
#endif
  other::cli::register_environment_tools(registry);
  const std::vector<std::string> args(argv + 1, argv + argc);

  if (args.empty() || args[0] == "-h" || args[0] == "--help" || args[0] == "help") {
    // help <tool> case
    if (!args.empty() && args.size() > 1) {
      other::cli::tool* tool = registry.find_tool(args[1]);
      if (tool == nullptr) {
        std::println(stderr, "error: unknown tool '{}'", args[1]);
        print_usage(registry);
        return 1;
      }
      std::println("{} - {}", tool->name(), tool->summary());
      std::println("{}", tool->usage());
    } else {
      print_usage(registry);
    }
    return 0;
  }

  if (args[0] == "-v" || args[0] == "--version") {
    std::println("oecli v{} [{}]", OTHER_ENVIRONMENT_VERSION_STRING, kCliFlavor);
    return 0;
  }

#ifndef OTHER_CLI_DEV_TOOLS
  if (std::ranges::contains(kDevOnlyTools, args[0])) {
    std::println(stderr, "error: '{}' is a developer tool for working on the environment itself; it is only available in the developer oecli built inside a source tree (python cli.py bootstrap)", args[0]);
    return 1;
  }
#endif

  other::cli::tool_context ctx;
  ctx.working_directory = other::cli::get_working_directory(args);
  ctx.env = other::cli::locate_environment();
  ctx.out = [](std::string_view message) {
    std::println("{}", message);
  };
  ctx.err = [](std::string_view message) {
    std::println(stderr, "{}", message);
  };

  /// oecli is profiled only while it does the engine's work itself. when it starts a
  ///  driver (run, open, test) the driver is what a viewer connects to, and oecli must
  ///  not be the program that has the profiler's port
  if (const other::cli::tool* asked = registry.find_tool(args[0]); asked != nullptr && asked->profiled()) {
    other::profiling::initialize_host_backend();
  }

  const other::cli::tool_result result = registry.execute(ctx, args[0], std::span(args).subspan(1));
  if (!result.message.empty()) {
    if (result.success()) {
      std::println("{}", result.message);
    } else {
      std::println(stderr, "error: {}", result.message);
    }
  }
  return result.code;
}
