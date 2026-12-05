/**
 * \file tests/harness/src/harness_driver.hpp
 *
 * a minimal static driver that hosts exactly one harness scenario (config key
 * `harness.scenario`). the driver stays generic; all behavior lives in scenarios.
 **/
#ifndef OTHER_TESTS_HARNESS_HARNESS_DRIVER_HPP
#define OTHER_TESTS_HARNESS_HARNESS_DRIVER_HPP

#include <string>

#include "driver/driver.hpp"

#include "harness_scenario.hpp"

namespace other {

  class OTHER_CLASS harness_driver : public driver {
   public:
    harness_driver(const command_line& cmd, const config_table& config)
        : driver(cmd, config), main_pipeline_name(config.get_value<std::string>("rendering.main-pipeline", "default-instancing")) {}
    ~harness_driver() override {}

    void on_initialize() override;
    void update_running() override;
    void on_scene_activated(natural_t scene_id) override;
    void on_rendering_pipeline_loaded(natural_t asset_id, render_pipeline* pipeline) override;
    void on_rendering_pipeline_unloaded(natural_t asset_id, render_pipeline* pipeline) override;
    void on_begin_frame(render_data* frame_data) override;
    void on_render() override;
    void on_shutdown() override;

   private:
    /// the picture reaches the window as a game's does (the runtime's driver), so a run
    ///  costs what drawing the scene costs and what is measured can be looked at
    std::string main_pipeline_name;
    render_pipeline* main_pipeline = nullptr;  /// the renderer owns it
    bool frame_presentable = false;

    scope<harness_scenario> active_scenario = nullptr;
    bool shutdown_requested_by_scenario = false;

    static scope<harness_scenario> create_scenario(std::string_view scenario_name);
  };

}  // namespace other

#endif  // OTHER_TESTS_HARNESS_HARNESS_DRIVER_HPP
