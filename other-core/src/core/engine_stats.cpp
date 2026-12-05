/**
 * \file core/engine_stats.cpp
 **/
#include "core/engine_stats.hpp"

namespace other {

  engine_stats& engine_stats::get() {
    static engine_stats table;
    return table;
  }

  engine_stats::stat_id engine_stats::find(const std::string_view name) const {
    const size_t count = size();
    for (size_t i = 0; i < count; ++i) {
      if (slots[i].name == name) {
        return static_cast<stat_id>(i);
      }
    }
    return kNone;
  }

  engine_stats::stat_id engine_stats::find_or_add(const std::string_view name, kind what) {
    std::lock_guard lock(adding);
    if (const stat_id found = find(name); found != kNone) {
      return found;
    }
    const size_t at = used.load(std::memory_order_relaxed);
    if (at >= kMost) {
      return kNone;
    }
    slots[at].name = name;
    slots[at].what = what;
    /// said to be there only once it is whole: another thread may be reading
    used.store(at + 1, std::memory_order_release);
    return static_cast<stat_id>(at);
  }

  void engine_stats::add_seconds(stat_id id, double seconds) {
    if (id >= size() || seconds <= 0.0) {
      return;
    }
    slots[id].sum.fetch_add(static_cast<uint64_t>(seconds * 1e9), std::memory_order_relaxed);
  }

  void engine_stats::add_count(stat_id id, uint64_t count) {
    if (id >= size()) {
      return;
    }
    slots[id].sum.fetch_add(count, std::memory_order_relaxed);
  }

  void engine_stats::set_value(stat_id id, double value) {
    if (id >= size()) {
      return;
    }
    slots[id].value.store(value, std::memory_order_relaxed);
  }

  void engine_stats::end_frame() {
    frames.fetch_add(1, std::memory_order_relaxed);
  }

  void engine_stats::summarize() {
    const uint64_t over = frames.exchange(0, std::memory_order_relaxed);
    const size_t count = size();
    for (size_t i = 0; i < count; ++i) {
      slot& one = slots[i];
      if (one.what == kind::VALUE) {
        continue;
      }
      const double sum = static_cast<double>(one.sum.exchange(0, std::memory_order_relaxed));
      const double each = over > 0 ? sum / static_cast<double>(over) : 0.0;
      one.value.store(one.what == kind::TIME ? each / 1e6 : each, std::memory_order_relaxed);
    }
    summaries.fetch_add(1, std::memory_order_relaxed);
  }

  std::string_view engine_stats::name_at(stat_id id) const {
    return id < size() ? std::string_view{ slots[id].name } : std::string_view{};
  }

  engine_stats::kind engine_stats::kind_at(stat_id id) const {
    return id < size() ? slots[id].what : kind::VALUE;
  }

  double engine_stats::shown(stat_id id) const {
    return id < size() ? slots[id].value.load(std::memory_order_relaxed) : 0.0;
  }

  void engine_stats::reset() {
    const size_t count = size();
    for (size_t i = 0; i < count; ++i) {
      slots[i].sum.store(0, std::memory_order_relaxed);
      slots[i].value.store(0.0, std::memory_order_relaxed);
    }
    frames.store(0, std::memory_order_relaxed);
  }

}  // namespace other
