/**
 * \file tests/harness/src/stress_scenario.cpp
 **/
#include "stress_scenario.hpp"

#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>

#include <nlohmann/json.hpp>

#include "core/logger.hpp"
#include "core/profiler.hpp"

#include "physics_world/physics_world.hpp"

#include "driver/driver.hpp"
#include "driver/systems/scene_system.hpp"

namespace other {
  namespace {

    /// taken before main, so the load time has the engine's own start in it
    const std::chrono::steady_clock::time_point kLaunchTime = std::chrono::steady_clock::now();

    /// a frame rate that is still falling when the run ends is seen ten seconds at a time
    constexpr double kWindowSeconds = 10.0;

    double percentile(ostd::vector<double> sorted_ms, double p) {
      if (sorted_ms.empty()) {
        return 0.0;
      }
      const size_t index = std::min(sorted_ms.size() - 1, static_cast<size_t>(p * static_cast<double>(sorted_ms.size() - 1)));
      return sorted_ms[index];
    }

    /// the frames that ended in [from, to) seconds of the run
    json::json window_stats(const ostd::vector<double>& ms, const ostd::vector<double>& at, double from, double to) {
      ostd::vector<double> inside;
      double total = 0.0;
      for (size_t i = 0; i < ms.size(); ++i) {
        if (at[i] >= from && at[i] < to) {
          inside.push_back(ms[i]);
          total += ms[i];
        }
      }
      std::sort(inside.begin(), inside.end());
      const double avg = inside.empty() ? 0.0 : total / static_cast<double>(inside.size());
      return { { "from", from }, { "frames", inside.size() }, { "avg", avg }, { "p95", percentile(inside, 0.95) } };
    }

  }  // namespace

  void stress_scenario::initialize(driver& host, const config_table& config) {
    scene_name = config.get_value<std::string>("harness.stress.scene", scene_name);
    duration_seconds = config.get_value<double>("harness.stress.duration-seconds", duration_seconds);
    warmup_seconds = config.get_value<double>("harness.stress.warmup-seconds", warmup_seconds);
    sample_interval_seconds = config.get_value<double>("harness.stress.sample-interval-seconds", sample_interval_seconds);
    max_frame_stall_seconds = config.get_value<double>("harness.stress.max-frame-stall-seconds", max_frame_stall_seconds);
    frame_budget_ms = config.get_value<double>("harness.stress.frame-budget-ms", frame_budget_ms);
    max_live_allocation_growth = config.get_value<size_t>("harness.stress.max-live-allocation-growth", max_live_allocation_growth);
    max_used_memory_growth_bytes = config.get_value<size_t>("harness.stress.max-used-memory-growth-bytes", max_used_memory_growth_bytes);
    max_private_bytes_growth = config.get_value<size_t>("harness.stress.max-private-bytes-growth", max_private_bytes_growth);
    private_bytes_window_seconds = config.get_value<double>("harness.stress.private-bytes-window-seconds", private_bytes_window_seconds);
    report_path = config.get_value<std::string>("harness.stress.report-path", report_path);

    CORE_LOG_INFO("[STRESS] scene '{}' | duration {}s | warmup {}s | stall gate {}s | p95 budget {}ms",
                  scene_name, duration_seconds, warmup_seconds, max_frame_stall_seconds, frame_budget_ms);
  }

  double stress_scenario::elapsed_now() const {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start_time).count();
  }

  void stress_scenario::activate_stress_scene(driver& host) {
    auto& scenes = host.get_kernel().get_core_system<scene_system>();
    target_scene_id = scenes.get_id_of_scene(scene_name);
    if (!scenes.get_scene_graph().has_scene(target_scene_id)) {
      /// asking the scene system for a scene it does not have ends the process: fail the run instead
      failure = std::format("the project has no scene named '{}'", scene_name);
      finishing = true;
      return;
    }

    scene* active = scenes.get_active_scene();
    if (active != nullptr && active->id == target_scene_id) {
      begin_measuring(host);  /// already there (project starting scene IS the stress scene)
      return;
    }

    CORE_LOG_INFO("[STRESS] activating '{}' ({:#x})", scene_name, target_scene_id);
    scenes.set_scene_to_active(target_scene_id);
  }

  void stress_scenario::begin_measuring(driver& host) {
    measuring = true;
    start_time = std::chrono::steady_clock::now();
    last_frame_time = start_time;
    next_sample_at = 0.0;

    scene* active = host.get_kernel().get_core_system<scene_system>().get_active_scene();
    if (active != nullptr) {
      scene_objects = active->get_num_objects();
      steps_at_start = active->fixed_steps_taken();
    }
    /// a capture is read long after the run: it carries what it was a capture of
    const std::string what = std::format("stress: {} build, scene '{}', {} objects", get_environment_build_config_string(), scene_name, scene_objects);
    ADD_PROFILE_MESSAGE(what.c_str(), what.size());
    CORE_LOG_INFO("[STRESS] measuring - {}", what);
  }

  bool stress_scenario::update(driver& host) {
    if (finishing) {
      return false;
    }
    if (!scene_ready) {
      return true;  /// project still loading its starting scene
    }
    if (!switch_requested) {
      switch_requested = true;
      activate_stress_scene(host);
      return !finishing;
    }
    if (!measuring) {
      return true;  /// waiting for the stress scene activation callback
    }

    const auto now = std::chrono::steady_clock::now();
    const double dt_ms = std::chrono::duration<double, std::milli>(now - last_frame_time).count();
    last_frame_time = now;
    frame_index++;
    if (frame_index == 1) {
      load_seconds = std::chrono::duration<double>(now - kLaunchTime).count();
    }

    const double elapsed = elapsed_now();
    if (elapsed >= warmup_seconds) {
      frame_ms.push_back(dt_ms);
      frame_at.push_back(elapsed);
    }
    scene* active = host.get_kernel().get_core_system<scene_system>().get_active_scene();
    if (active != nullptr) {
      steps_at_end = active->fixed_steps_taken();
      most_contacts = std::max(most_contacts, active->last_contact_events().size());
      if (active->physics() != nullptr) {
        awake_last = active->physics()->awake_body_count();
        if (frame_index == 1) {
          awake_first = awake_last;
        }
      }
    }
    if (elapsed >= next_sample_at) {
      /// as the soak does: the lines the Console keeps are not growth. a slow build warns
      ///  of dropped simulation time many times a run, and each warning is a line
      host.get_event_system()->trigger_event("console.clear");
      samples.push_back(take_memory_sample(elapsed, frame_index));
      next_sample_at += sample_interval_seconds;
    }
    if (elapsed >= duration_seconds) {
      CORE_LOG_INFO("[STRESS] duration reached after {} frames", frame_index);
      host.get_event_system()->trigger_event("console.clear");
      samples.push_back(take_memory_sample(elapsed, frame_index));
      finishing = true;
      return false;
    }
    return true;
  }

  void stress_scenario::scene_activated(driver& host, natural_t scene_id) {
    scene_ready = true;
    if (switch_requested && scene_id == target_scene_id && !measuring) {
      begin_measuring(host);
    }
  }

  bool stress_scenario::finalize(driver& host) {
    ostd::vector<double> sorted = frame_ms;
    std::sort(sorted.begin(), sorted.end());

    const size_t frames = sorted.size();
    double total_ms = 0.0;
    for (const double ms : sorted) {
      total_ms += ms;
    }
    const double avg_ms = frames > 0 ? total_ms / static_cast<double>(frames) : 0.0;
    const double p50 = percentile(sorted, 0.50);
    const double p95 = percentile(sorted, 0.95);
    const double p99 = percentile(sorted, 0.99);
    const double max_ms = frames > 0 ? sorted.back() : 0.0;

    int64_t live_growth = 0;
    int64_t used_growth = 0;
    bool memory_ok = true;
    if (samples.size() >= 2) {
      /// counted from the first sample after warmup, as the soak's is: what a scene makes
      ///  when it is first drawn (probes, shaders, shadow maps) is not growth
      const memory_sample* baseline = &samples.front();
      for (const memory_sample& sample : samples) {
        if (sample.elapsed_seconds >= warmup_seconds) {
          baseline = &sample;
          break;
        }
      }
      live_growth = static_cast<int64_t>(samples.back().arena_live_allocations) - static_cast<int64_t>(baseline->arena_live_allocations);
      used_growth = static_cast<int64_t>(samples.back().arena_used_memory) - static_cast<int64_t>(baseline->arena_used_memory);
      memory_ok = live_growth <= static_cast<int64_t>(max_live_allocation_growth) &&
        used_growth <= static_cast<int64_t>(max_used_memory_growth_bytes);
    }
    const opt<int64_t> private_growth = private_bytes_growth(samples, warmup_seconds, private_bytes_window_seconds);
    const bool private_ok = private_growth.has_value() && *private_growth <= static_cast<int64_t>(max_private_bytes_growth);

    const bool completed = measuring && frames > 0;
    const bool stall_ok = max_ms <= max_frame_stall_seconds * 1000.0;
    const bool budget_ok = frame_budget_ms <= 0.0 || p95 <= frame_budget_ms;
    const bool pass = completed && stall_ok && budget_ok && memory_ok && private_ok;

    std::string reason;
    if (!failure.empty()) {
      reason = failure;
    } else if (!completed) {
      reason = "stress scene never activated or produced no frames";
    } else {
      reason = std::format("{} frames | avg {:.2f}ms p95 {:.2f}ms max {:.2f}ms | growth {} live / {} bytes / {} private{}{}{}",
                           frames, avg_ms, p95, max_ms, live_growth, used_growth, private_growth.value_or(0),
                           stall_ok ? "" : " | FRAME STALL", budget_ok ? "" : " | OVER BUDGET",
                           private_growth.has_value() ? "" : " | TOO SHORT TO JUDGE PRIVATE BYTES");
    }

    json::json report;
    report["scenario"] = "stress";
    report["pass"] = pass;
    report["reason"] = reason;
    report["scene"] = scene_name;
    report["build"] = get_environment_build_config_string();
    report["scene-objects"] = scene_objects;
    report["load-seconds"] = load_seconds;
    report["physics"] = {
      { "bodies-awake-first", awake_first },
      { "bodies-awake-last", awake_last },
      { "most-contacts-a-step", most_contacts },
      { "fixed-steps", steps_at_end - steps_at_start },
      { "fixed-steps-a-frame", frame_index > 0 ? static_cast<double>(steps_at_end - steps_at_start) / static_cast<double>(frame_index) : 0.0 },
    };
    report["config"] = {
      { "duration-seconds", duration_seconds },
      { "warmup-seconds", warmup_seconds },
      { "max-frame-stall-seconds", max_frame_stall_seconds },
      { "frame-budget-ms", frame_budget_ms },
      { "max-live-allocation-growth", max_live_allocation_growth },
      { "max-used-memory-growth-bytes", max_used_memory_growth_bytes },
      { "max-private-bytes-growth", max_private_bytes_growth },
      { "private-bytes-window-seconds", private_bytes_window_seconds },
    };
    report["frames"] = frames;
    report["frame-times-ms"] = { { "avg", avg_ms }, { "p50", p50 }, { "p95", p95 }, { "p99", p99 }, { "max", max_ms } };
    report["avg-fps"] = avg_ms > 0.0 ? 1000.0 / avg_ms : 0.0;
    report["first-ten-seconds"] = window_stats(frame_ms, frame_at, warmup_seconds, warmup_seconds + kWindowSeconds);
    report["last-ten-seconds"] = window_stats(frame_ms, frame_at, duration_seconds - kWindowSeconds, duration_seconds + kWindowSeconds);
    for (double from = warmup_seconds; from + kWindowSeconds <= duration_seconds; from += kWindowSeconds) {
      report["ten-second-windows"].push_back(window_stats(frame_ms, frame_at, from, from + kWindowSeconds));
    }
    report["live-allocation-growth"] = live_growth;
    report["used-memory-growth-bytes"] = used_growth;
    report["private-bytes-growth"] = private_growth.value_or(0);
    for (const auto& sample : samples) {
      report["memory-samples"].push_back({
        { "t", sample.elapsed_seconds },
        { "frame", sample.frame_index },
        { "arena-live-allocations", sample.arena_live_allocations },
        { "arena-used-memory", sample.arena_used_memory },
        { "process-working-set", sample.process_working_set },
        { "process-private-bytes", sample.process_private_bytes },
      });
    }

    filepath out_path{ report_path };
    if (out_path.has_parent_path()) {
      std::error_code ec;
      std::filesystem::create_directories(out_path.parent_path(), ec);
    }
    std::ofstream out(out_path);
    out << report.dump(2);

    if (pass) {
      CORE_LOG_INFO("[STRESS] PASS - {}", reason);
    } else {
      CORE_LOG_ERROR("[STRESS] FAIL - {}", reason);
    }
    return pass;
  }

}  // namespace other
