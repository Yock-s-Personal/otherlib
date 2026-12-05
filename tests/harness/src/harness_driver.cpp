/**
 * \file tests/harness/src/harness_driver.cpp
 **/
#include "harness_driver.hpp"

#include "core/logger.hpp"

#include "renderer/render_pipeline.hpp"

#include "soak_scenario.hpp"
#include "stress_scenario.hpp"

namespace other {

  scope<harness_scenario> harness_driver::create_scenario(std::string_view scenario_name) {
    if (scenario_name == "soak") {
      return make_scope<soak_scenario>();
    }
    if (scenario_name == "stress") {
      return make_scope<stress_scenario>();
    }

    /// future scenarios (replay, ...) register here
    CORE_LOG_ERROR("[HARNESS] unknown scenario '{}', falling back to 'soak'", scenario_name);
    return make_scope<soak_scenario>();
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
