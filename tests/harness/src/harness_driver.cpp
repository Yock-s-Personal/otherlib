/**
 * \file tests/harness/src/harness_driver.cpp
 **/
#include "harness_driver.hpp"

#include <filesystem>
#include <format>
#include <fstream>
#include <string>

#include <nlohmann/json.hpp>

#include "core/logger.hpp"

#include "renderer/render_pipeline.hpp"

#include "soak_scenario.hpp"
#include "stress_scenario.hpp"

namespace other {
  namespace {

    /// stands in for a scenario the harness does not have: it runs nothing and writes a
    ///  failing report where the config says, so the gate that asked for it fails by name
    class refused_scenario : public harness_scenario {
     public:
      explicit refused_scenario(const std::string_view asked)
          : asked_for(asked) {}

      std::string_view name() const override { return asked_for; }

      void initialize(driver&, const config_table& config) override {
        report_path = config.get_value<std::string>(std::format("harness.{}.report-path", asked_for), std::format("logs/{}-report.json", asked_for));
      }

      bool update(driver&) override { return false; }

      bool finalize(driver&) override {
        const std::string reason = std::format("the harness has no scenario named '{}'", asked_for);
        nlohmann::json report;
        report["scenario"] = asked_for;
        report["pass"] = false;
        report["reason"] = reason;

        const filepath out_path{ report_path };
        if (out_path.has_parent_path()) {
          std::error_code ec;
          std::filesystem::create_directories(out_path.parent_path(), ec);
        }
        std::ofstream out(out_path);
        out << report.dump(2);
        out.close();

        CORE_LOG_ERROR("[HARNESS] FAIL - {}; report written to '{}'", reason, report_path);
        return false;
      }

     private:
      std::string asked_for;
      std::string report_path;
    };

  }  // namespace

  scope<harness_scenario> harness_driver::create_scenario(std::string_view scenario_name) {
    if (scenario_name == "soak") {
      return make_scope<soak_scenario>();
    }
    if (scenario_name == "stress") {
      return make_scope<stress_scenario>();
    }

    /// a scenario that is not here was once run as the soak in its place, and its gate
    ///  then read the soak's verdict or none
    CORE_LOG_ERROR("[HARNESS] unknown scenario '{}'", scenario_name);
    return make_scope<refused_scenario>(scenario_name);
  }

  void harness_driver::on_initialize() {
    std::string scenario_name = configuration().get_value<std::string>("harness.scenario", "soak");
    active_scenario = create_scenario(scenario_name);
    CORE_LOG_INFO("[HARNESS] running scenario '{}'", active_scenario->name());
    active_scenario->initialize(*this, configuration());
  }

  void harness_driver::update_running() {
    if (active_scenario == nullptr || shutdown_requested_by_scenario) {
      return;
    }

    if (!active_scenario->update(*this)) {
      shutdown_requested_by_scenario = true;
      CORE_LOG_INFO("[HARNESS] scenario '{}' finished, requesting shutdown", active_scenario->name());
      request_shutdown();
    }
  }

  void harness_driver::on_scene_activated(natural_t scene_id) {
    if (active_scenario != nullptr) {
      active_scenario->scene_activated(*this, scene_id);
    }
  }

  void harness_driver::on_rendering_pipeline_loaded(natural_t asset_id, render_pipeline* pipeline) {
    /// asked here: get_screen_texture asserts on a pipeline with no display texture
    if (pipeline->get_name() == main_pipeline_name && pipeline->get_final_output_texture().has_value()) {
      main_pipeline = pipeline;
    }
  }

  void harness_driver::on_rendering_pipeline_unloaded(natural_t asset_id, render_pipeline* pipeline) {
    if (pipeline == main_pipeline) {
      main_pipeline = nullptr;
    }
  }

  void harness_driver::on_begin_frame(render_data* frame_data) {
    frame_presentable = false;
    if (frame_data == nullptr || frame_data->primary_camera == nullptr) {
      return;
    }

    /// zero while minimised
    const glm::ivec2 window_size = get_renderer().get_window_size();
    if (window_size.x <= 0 || window_size.y <= 0) {
      return;
    }

    /// no viewport sizes the camera here, so the projection takes the window's shape
    frame_data->primary_camera->set_viewport_size(glm::vec2(window_size));
    frame_data->primary_camera->calculate_matrices(window_size);
    frame_presentable = true;
  }

  void harness_driver::on_render() {
    if (!frame_presentable || main_pipeline == nullptr || !main_pipeline->is_valid()) {
      return;
    }
    get_renderer().present_texture(main_pipeline->get_screen_texture());
  }

  void harness_driver::on_shutdown() {
    main_pipeline = nullptr;
    if (active_scenario == nullptr) {
      return;
    }

    bool passed = active_scenario->finalize(*this);
    CORE_LOG_INFO("[HARNESS] scenario '{}' result: {}", active_scenario->name(), passed ? "PASS" : "FAIL");
    active_scenario = nullptr;
  }

}  // namespace other

OTHER_DRIVER(other::harness_driver)
