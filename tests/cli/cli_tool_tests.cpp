/**
 * \file tests/cli/cli_tool_tests.cpp
 *   Exercises the other-cli tool library end to end against temporary directories and a
 *   fake environment root; nothing here touches the real environment or spawns processes.
 **/
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>
#include <toml++/toml.hpp>

#include "cli/tool_registry.hpp"

namespace {

  using other::filepath;
  using other::cli::default_tool_registry;
  using other::cli::environment_paths;
  using other::cli::locate_environment;
  using other::cli::register_dev_tools;
  using other::cli::split_command_line;
  using other::cli::tool_context;
  using other::cli::tool_registry;
  using other::cli::tool_result;

  class cli_tool_tests : public ::testing::Test {
   protected:
    void SetUp() override {
      /// the fixture exercises the developer workflow too, which is opt-in on the
      ///  default registry since the user cli split (idempotent across tests)
      register_dev_tools(default_tool_registry());

      const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
      sandbox = std::filesystem::temp_directory_path() / "other-cli-tests" / info->name();
      std::filesystem::remove_all(sandbox);
      std::filesystem::create_directories(sandbox);

      ctx.working_directory = sandbox;
      ctx.out = [this](std::string_view message) {
        captured_out += std::format("{}\n", message);
      };
      ctx.err = [this](std::string_view message) {
        captured_err += std::format("{}\n", message);
      };
    }

    void TearDown() override {
      std::error_code ec;
      std::filesystem::remove_all(sandbox, ec);
    }

    /// lays down the marker files locate_environment() checks for a source tree, plus a
    ///  fake editor build for the configs given
    filepath make_fake_environment_root(const std::vector<std::string>& editor_configs = {}) {
      const filepath root = sandbox / "fake-env";
      std::filesystem::create_directories(root / "otherlib");
      std::filesystem::create_directories(root / "resources");
      std::filesystem::create_directories(root / "cmake");
      write_file(root / "resources" / "editor-config.toml", "[application]\n");
      write_file(root / "cmake" / "other_driver.cmake", "## marker\n");
      for (const std::string& config : editor_configs) {
        const filepath bin_dir = root / "build" / "other-editor" / config;
        std::filesystem::create_directories(bin_dir);
        write_file(bin_dir / "other_editor.exe", "stub");
      }
      return root;
    }

    static void write_file(const filepath& path, std::string_view contents) {
      std::ofstream file(path, std::ios::binary);
      ASSERT_TRUE(file.is_open()) << "failed to create " << path.string();
      file.write(contents.data(), static_cast<std::streamsize>(contents.size()));
    }

    tool_result execute(std::string_view line) {
      return default_tool_registry().execute_line(ctx, line);
    }

    filepath sandbox;
    tool_context ctx;
    std::string captured_out = "";
    std::string captured_err = "";
  };

  TEST(cli_command_line_tests, split_handles_quotes_and_whitespace) {
    const std::vector<std::string> expected = { "create", "my game", "--dir", "C:/a b/c" };
    EXPECT_EQ(split_command_line("  create \"my game\"   --dir 'C:/a b/c'  "), expected);
    EXPECT_TRUE(split_command_line("").empty());
    EXPECT_TRUE(split_command_line("   \t  ").empty());
    EXPECT_EQ(split_command_line("open"), std::vector<std::string>{ "open" });
  }

  TEST(cli_registry_tests, builtin_tools_are_registered) {
    /// the project workflow is builtin; the developer workflow layers on top through
    ///  register_dev_tools (this is the dev/user cli flavor split)
    auto& registry = default_tool_registry();
    EXPECT_NE(registry.find_tool("create"), nullptr);
    EXPECT_NE(registry.find_tool("open"), nullptr);
    register_dev_tools(registry);
    EXPECT_NE(registry.find_tool("run"), nullptr);
    EXPECT_NE(registry.find_tool("build"), nullptr);
    EXPECT_NE(registry.find_tool("test"), nullptr);
    EXPECT_NE(registry.find_tool("install"), nullptr);
    EXPECT_NE(registry.find_tool("package"), nullptr);
    EXPECT_EQ(registry.find_tool("does-not-exist"), nullptr);
  }

  TEST(cli_registry_tests, dev_tools_register_separately_and_idempotently) {
    /// a fresh registry models the user cli surface: no developer tools until a host
    ///  explicitly opts in, and repeated opt-ins (dev cli front end + driver boot) are safe
    tool_registry registry;
    EXPECT_EQ(registry.find_tool("build"), nullptr);

    register_dev_tools(registry);
    register_dev_tools(registry);
    EXPECT_EQ(registry.tools().size(), 5u);
    for (const std::string_view name : { "run", "build", "test", "install", "package" }) {
      EXPECT_NE(registry.find_tool(name), nullptr) << name;
    }
    EXPECT_EQ(registry.find_tool("create"), nullptr);
  }

  TEST(cli_registry_tests, unknown_tool_reports_error) {
    tool_context ctx;
    const tool_result result = default_tool_registry().execute_line(ctx, "frobnicate now");
    EXPECT_FALSE(result.success());
    EXPECT_NE(result.message.find("unknown tool 'frobnicate'"), std::string::npos);

    const tool_result empty = default_tool_registry().execute_line(ctx, "   ");
    EXPECT_FALSE(empty.success());
  }

  TEST_F(cli_tool_tests, create_generates_project_without_environment) {
    const tool_result result = execute("create test-proj");
    ASSERT_TRUE(result.success()) << result.message;

    const filepath project_dir = sandbox / "test-proj";
    const filepath project_file = project_dir / "test-proj.toml";
    EXPECT_TRUE(std::filesystem::exists(project_file));
    EXPECT_TRUE(std::filesystem::exists(project_dir / "test-proj.lua"));
    EXPECT_TRUE(std::filesystem::is_directory(project_dir / "src"));

    toml::table table;
    ASSERT_NO_THROW(table = toml::parse_file(project_file.string()));
    /// a project's paths are written from the folder that holds its folder, which is where
    ///  the environment reads them from
    EXPECT_EQ(table.at_path("scripting.lua-files[0]").value_or<std::string>(""), "test-proj/test-proj.lua");
    EXPECT_EQ(table.at_path("scene-graph.scenes[0].path").value_or<std::string>(""), "test-proj/assets/scenes/main.oscn");
    EXPECT_EQ(table.at_path("scene-graph.starting-scene").value_or<std::string>(""), "main");
    /// no environment -> no C# project reference and no csproj on disk
    EXPECT_FALSE(table.at_path("scripting.cs_project"));
    EXPECT_FALSE(std::filesystem::exists(project_dir / "TestProj.csproj"));

    const auto* metadata = table.at_path("project.metadata").as_array();
    ASSERT_NE(metadata, nullptr);
    bool found_name = false;
    for (const auto& entry : *metadata) {
      const auto* entry_table = entry.as_table();
      ASSERT_NE(entry_table, nullptr);
      if (entry_table->at_path("key").value_or<std::string>("") == "name") {
        EXPECT_EQ(entry_table->at_path("value").value_or<std::string>(""), "test-proj");
        found_name = true;
      }
    }
    EXPECT_TRUE(found_name);
  }

  TEST_F(cli_tool_tests, create_wires_csproj_when_environment_found) {
    const filepath root = make_fake_environment_root();
    ctx.env = locate_environment(root);
    ASSERT_TRUE(ctx.env.found);
    ASSERT_TRUE(ctx.env.in_source_tree);

    const tool_result result = execute("create space-game --author Tester --description \"a demo\"");
    ASSERT_TRUE(result.success()) << result.message;

    const filepath project_dir = sandbox / "space-game";
    const filepath csproj = project_dir / "SpaceGame.csproj";
    ASSERT_TRUE(std::filesystem::exists(csproj));

    toml::table table;
    ASSERT_NO_THROW(table = toml::parse_file((project_dir / "space-game.toml").string()));
    EXPECT_EQ(table.at_path("scripting.cs_project").value_or<std::string>(""), "space-game/SpaceGame.csproj");

    std::ifstream file(csproj, std::ios::binary);
    const std::string contents((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    EXPECT_NE(contents.find("OtherCs.dll"), std::string::npos);
    /// the fake environment sits beside the project, so the reference is written relative
    ///  to the project directory; the absolute path of the creating machine never lands
    for (const std::string_view config : { "Debug", "Release" }) {
      const filepath assembly = ctx.env.othercs_assembly(config);
      EXPECT_NE(contents.find(assembly.lexically_normal().lexically_relative(project_dir).string()), std::string::npos) << config;
      EXPECT_EQ(contents.find(assembly.string()), std::string::npos) << config;
    }
  }

  TEST_F(cli_tool_tests, create_rejects_existing_directory_and_bad_names) {
    std::filesystem::create_directories(sandbox / "taken");
    const tool_result collision = execute("create taken");
    EXPECT_FALSE(collision.success());
    EXPECT_NE(collision.message.find("already exists"), std::string::npos);

    EXPECT_FALSE(execute("create 9lives").success());
    EXPECT_FALSE(execute("create 'bad name'").success());
    EXPECT_FALSE(execute("create").success());
    EXPECT_FALSE(execute("create ok-name --bogus-flag").success());
  }

  TEST_F(cli_tool_tests, open_dry_run_resolves_project_and_editor) {
    const filepath root = make_fake_environment_root({ "Debug" });
    ctx.env = locate_environment(root);
    ASSERT_TRUE(ctx.env.found);
    ASSERT_TRUE(execute("create my-proj").success());

    const filepath project_file = sandbox / "my-proj" / "my-proj.toml";
    const tool_result by_file = execute(std::format("open \"{}\" --dry-run --config Debug", project_file.string()));
    ASSERT_TRUE(by_file.success()) << by_file.message;
    EXPECT_NE(captured_out.find("other_editor"), std::string::npos);
    EXPECT_NE(captured_out.find("-f"), std::string::npos);
    EXPECT_NE(captured_out.find(project_file.string()), std::string::npos);

    /// resolving through the containing directory finds the same project file
    captured_out.clear();
    const tool_result by_dir = execute("open my-proj --dry-run");
    ASSERT_TRUE(by_dir.success()) << by_dir.message;
    EXPECT_NE(captured_out.find(project_file.string()), std::string::npos);
  }

  /// the folder passed, the folder of the project file passed, or the folder it is asked from
  TEST_F(cli_tool_tests, open_starts_an_installed_editor_in_the_projects_own_folder) {
    const filepath root = sandbox / "fake-sdk";
    std::filesystem::create_directories(root / "cmake");
    std::filesystem::create_directories(root / "resources");
    write_file(root / "cmake" / "otherlib-config.cmake", "## marker\n");
    write_file(root / "resources" / "editor-config.toml", "[application]\n");
    ctx.env = locate_environment(root);
    ASSERT_TRUE(ctx.env.found);
    ASSERT_FALSE(ctx.env.in_source_tree);
    const filepath editor = ctx.env.editor_executable("Release");
    std::filesystem::create_directories(editor.parent_path());
    write_file(editor, "stub");
    ASSERT_TRUE(execute("create my-proj").success());

    /// asked from inside the project, with no path and with a dot
    const std::string own_folder = std::format("from cwd: {}\n", (sandbox / "my-proj").string());
    ctx.working_directory = sandbox / "my-proj";
    for (const std::string_view line : { "open --dry-run --config Release", "open . --dry-run --config Release" }) {
      captured_out.clear();
      const tool_result opened = execute(line);
      ASSERT_TRUE(opened.success()) << opened.message;
      EXPECT_NE(captured_out.find(own_folder), std::string::npos) << line << "\n"
                                                                  << captured_out;
    }
    /// and from somewhere else, by its folder and by its file
    ctx.working_directory = sandbox;
    for (const std::string_view line : { "open my-proj --dry-run --config Release", "open my-proj/my-proj.toml --dry-run --config Release" }) {
      captured_out.clear();
      const tool_result opened = execute(line);
      ASSERT_TRUE(opened.success()) << opened.message;
      EXPECT_NE(captured_out.find(own_folder), std::string::npos) << line << "\n"
                                                                  << captured_out;
    }
  }

  TEST_F(cli_tool_tests, dev_tools_require_an_environment) {
    ctx.env = {};
    for (const std::string_view line : { "build --dry-run", "test --dry-run", "run --dry-run", "install --dry-run", "package --dry-run" }) {
      const tool_result result = execute(line);
      EXPECT_FALSE(result.success()) << line;
      EXPECT_NE(result.message.find("no Other Environment found"), std::string::npos) << line;
    }
  }

  TEST_F(cli_tool_tests, build_dry_run_emits_cmake_commands) {
    ctx.env = locate_environment(make_fake_environment_root());
    ASSERT_TRUE(ctx.env.in_source_tree);

    /// no build/other.sln in the fake tree -> project generation runs before the build
    const tool_result result = execute("build --dry-run --config Release");
    ASSERT_TRUE(result.success()) << result.message;
    EXPECT_NE(captured_out.find("would run:"), std::string::npos);
    EXPECT_NE(captured_out.find("-S"), std::string::npos);
    EXPECT_NE(captured_out.find("--parallel"), std::string::npos);

    EXPECT_FALSE(execute("build --config Bogus").success());
    EXPECT_FALSE(execute("build --frobnicate").success());
  }

  TEST_F(cli_tool_tests, test_dry_run_resolves_test_build) {
    const filepath root = make_fake_environment_root();
    ctx.env = locate_environment(root);

    const tool_result no_build = execute("test --dry-run");
    EXPECT_FALSE(no_build.success());
    EXPECT_NE(no_build.message.find("no test build found"), std::string::npos);

    const filepath tests_dir = root / "build" / "tests" / "Debug";
    std::filesystem::create_directories(tests_dir);
    write_file(tests_dir / "other_tests.exe", "stub");

    const tool_result result = execute("test --dry-run --config Debug --filter 'scene*'");
    ASSERT_TRUE(result.success()) << result.message;
    EXPECT_NE(captured_out.find("other_tests"), std::string::npos);
    EXPECT_NE(captured_out.find("--gtest_filter=scene*"), std::string::npos);
    EXPECT_NE(captured_out.find("--gtest_output=xml:other_test_results.windows.debug.xml"), std::string::npos);
  }

  TEST_F(cli_tool_tests, test_results_file_is_named_by_the_config) {
    const filepath root = make_fake_environment_root();
    ctx.env = locate_environment(root);

    /// the release run's four legs each look for their own
    for (const auto& [config, named] : { std::pair{ "Release", "release" }, std::pair{ "Profile", "profile" }, std::pair{ "ProfileD", "profiled" } }) {
      const filepath tests_dir = root / "build" / "tests" / config;
      std::filesystem::create_directories(tests_dir);
      write_file(tests_dir / "other_tests.exe", "stub");

      captured_out.clear();
      const tool_result result = execute(std::format("test --dry-run --config {}", config));
      ASSERT_TRUE(result.success()) << result.message;
      EXPECT_NE(captured_out.find(std::format("--gtest_output=xml:other_test_results.windows.{}.xml", named)), std::string::npos) << captured_out;
    }
  }

  TEST_F(cli_tool_tests, run_dry_run_launches_a_built_driver) {
    ctx.env = locate_environment(make_fake_environment_root({ "Debug" }));

    const tool_result editor = execute("run --dry-run --config Debug");
    ASSERT_TRUE(editor.success()) << editor.message;
    EXPECT_NE(captured_out.find("other_editor"), std::string::npos);
    EXPECT_NE(captured_out.find("editor-config.toml"), std::string::npos);

    EXPECT_FALSE(execute("run bogus --dry-run").success());
    const tool_result missing = execute("run runtime --dry-run");
    EXPECT_FALSE(missing.success());
    EXPECT_NE(missing.message.find("no other_runtime build found"), std::string::npos);
  }

  TEST_F(cli_tool_tests, install_and_package_need_a_configured_build) {
    const filepath root = make_fake_environment_root();
    ctx.env = locate_environment(root);

    EXPECT_NE(execute("install --dry-run").message.find("has not been configured"), std::string::npos);
    EXPECT_NE(execute("package --dry-run").message.find("has not been configured"), std::string::npos);

    std::filesystem::create_directories(root / "build");
    write_file(root / "build" / "CMakeCache.txt", "## fake cache\n");
    const tool_result install = execute("install --dry-run --prefix C:/other-sdk");
    ASSERT_TRUE(install.success()) << install.message;
    EXPECT_NE(captured_out.find("--install"), std::string::npos);
    EXPECT_NE(captured_out.find("C:/other-sdk"), std::string::npos);

    const tool_result package = execute("package --dry-run");
    ASSERT_TRUE(package.success()) << package.message;
    EXPECT_NE(captured_out.find("ZIP"), std::string::npos);
  }

  TEST_F(cli_tool_tests, open_reports_missing_projects_and_builds) {
    const filepath root = make_fake_environment_root({ "Debug" });
    ctx.env = locate_environment(root);

    const tool_result nothing = execute("open --dry-run");
    EXPECT_FALSE(nothing.success());
    EXPECT_NE(nothing.message.find("no project file found"), std::string::npos);

    ASSERT_TRUE(execute("create my-proj").success());
    const tool_result wrong_config = execute("open my-proj --dry-run --config Release");
    EXPECT_FALSE(wrong_config.success());
    EXPECT_NE(wrong_config.message.find("no Release editor build"), std::string::npos);

    ctx.env = {};
    const tool_result no_env = execute("open my-proj --dry-run");
    EXPECT_FALSE(no_env.success());
    EXPECT_NE(no_env.message.find("no Other Environment found"), std::string::npos);
  }

}  // namespace
