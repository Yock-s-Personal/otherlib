/**
 * \file scripting/dotnet_bindings/driver_bindings.hpp
 **/
#ifndef OTHERLIB_SCRIPTING_DOTNET_BINDINGS_DRIVER_BINDINGS_HPP
#define OTHERLIB_SCRIPTING_DOTNET_BINDINGS_DRIVER_BINDINGS_HPP

#include "dotnet/native_string.hpp"
#include "dotnet/types.hpp"

namespace other {

  class driver;

  namespace detail {

    driver* get_dotnet_native_driver_unchecked();
    driver* get_dotnet_native_driver();
    void set_dotnet_native_driver(driver* drv);

  }  // namespace detail
  namespace bindings {

    int32_t native_driver_get_state();
    void native_driver_request_shutdown();
    const char* native_driver_get_project_name();

    /// how long a script is told the frame took: what Time.DeltaTime gives
    float script_delta_time();

    /// \note FrameStat in C# is the same list in the same order
    enum class frame_stat : int32_t {
      FRAMES_A_SECOND,
      FRAME_MS,
      LONGEST_FRAME_MS,
      UPDATE_MS,
      RENDER_MS,
      WAIT_MS,
      ENGINE_SECONDS_A_SECOND,
      SCRIPT_SECONDS_A_SECOND,
      FIXED_STEPS_A_SECOND,
    };

    /// one number of the driver's frame statistics; 0 where there is no driver
    float native_frame_stats_value(int32_t which);
    /// the lengths of the last frames in milliseconds, oldest first. how many were written
    int32_t native_frame_stats_history(float* out_ms, int32_t capacity);

    /// the engine's own numbers (engine_stats) by their place in its table: how many there
    ///  are, and each one's name, what it is (engine_stats::kind) and what it is now
    int32_t native_engine_stats_count();
    const char* native_engine_stats_name(int32_t index);
    int32_t native_engine_stats_kind(int32_t index);
    double native_engine_stats_value(int32_t index);
    /// the place of the number of that name; -1 when there is none
    int32_t native_engine_stats_find(const char* name);
    /// another number each time they are made again, about twice a second
    natural_t native_engine_stats_revision();
    /// the physics backend's own profiler is asked for its chart, which it writes into the
    ///  working folder after the next step. false when it is off (physics.jolt-profiler)
    nbool32 native_physics_write_profile_chart();

    float native_time_get_delta_time();
    float native_time_get_unscaled_delta_time();
    float native_time_get_fixed_step();
    float native_time_get_scene_time();
    float native_time_get_scale();
    nbool32 native_time_set_scale(float scale);
    nbool32 native_time_get_paused();
    nbool32 native_time_set_paused(nbool32 paused);
    float native_time_get_elapsed_time();
    int64_t native_time_get_frame_count();

    const char* native_config_get_string(const char* section, const char* key, const char* default_value);
    int32_t native_config_get_int(const char* section, const char* key, int32_t default_value);
    float native_config_get_float(const char* section, const char* key, float default_value);
    nbool32 native_config_get_bool(const char* section, const char* key, nbool32 default_value);

  }  // namespace bindings
}  // namespace other

#endif  // OTHERLIB_SCRIPTING_DOTNET_BINDINGS_DRIVER_BINDINGS_HPP