/**
 * \file core/engine_stats.hpp
 * numbers the engine keeps of its own work, by name: where a frame's time went, what was
 * counted in a frame, and what stands at some size. they are kept in every configuration,
 * for a window that shows them. the profiler's zones are apart, and are for a capture
 **/
#ifndef OTHER_CORE_CORE_ENGINE_STATS_HPP
#define OTHER_CORE_CORE_ENGINE_STATS_HPP

#include <array>
#include <atomic>
#include <chrono>
#include <mutex>
#include <string>
#include <string_view>

#include "core/defines.hpp"

namespace other {

  class engine_stats {
   public:
    /// what a number is
    enum class kind : uint8_t {
      /// milliseconds of the average frame
      TIME,
      /// how many in the average frame
      COUNT,
      /// as it stood when it was last set
      VALUE,
    };

    using stat_id = uint32_t;
    constexpr static stat_id kNone = ~0u;
    /// the numbers are in a table of this many, so that one can be added to from any thread
    ///  while another is made
    constexpr static size_t kMost = 1024;

    /// the one table. built when first asked for
    static engine_stats& get();

    /// the number of that name, made when there is none. kNone when the table is full
    stat_id find_or_add(const std::string_view name, kind what);
    stat_id find(const std::string_view name) const;

    /// from any thread. nothing is done for kNone
    void add_seconds(stat_id id, double seconds);
    void add_count(stat_id id, uint64_t count = 1);
    /// what a VALUE is now
    void set_value(stat_id id, double value);

    /// a frame is over
    void end_frame();
    /// what was added up over the frames since the last summary is what is shown from now
    ///  on, and the adding begins again
    void summarize();

    size_t size() const { return used.load(std::memory_order_acquire); }
    std::string_view name_at(stat_id id) const;
    kind kind_at(stat_id id) const;
    /// a TIME in milliseconds of the average frame, a COUNT in the average frame, a VALUE
    ///  as it was set. 0 for kNone
    double shown(stat_id id) const;
    double shown(const std::string_view name) const { return shown(find(name)); }
    /// another number each time a summary is made
    uint64_t revision() const { return summaries.load(std::memory_order_relaxed); }

    /// every number at nothing again. the names stay, since who adds to one keeps its id
    void reset();

   private:
    struct slot {
      std::string name;
      kind what = kind::VALUE;
      /// nanoseconds of a TIME, or how many of a COUNT, since the last summary
      std::atomic<uint64_t> sum = 0;
      std::atomic<double> value = 0.0;
    };

    /// \note a fixed table and not an arena one: it is added to from any thread and is
    ///  there before the arena is, for what is timed as the engine starts
    std::array<slot, kMost> slots;
    std::atomic<size_t> used = 0;
    mutable std::mutex adding;
    std::atomic<uint64_t> frames = 0;
    std::atomic<uint64_t> summaries = 0;
  };

  /// the time from where it is made to where it ends, added to a TIME
  class stat_timer {
   public:
    explicit stat_timer(engine_stats::stat_id id)
        : id(id), begun(std::chrono::steady_clock::now()) {}
    ~stat_timer() {
      engine_stats::get().add_seconds(id, std::chrono::duration<double>(std::chrono::steady_clock::now() - begun).count());
    }

    stat_timer(const stat_timer&) = delete;
    stat_timer& operator=(const stat_timer&) = delete;

   private:
    engine_stats::stat_id id;
    std::chrono::steady_clock::time_point begun;
  };

}  // namespace other

#define OTHER_STAT_JOIN_INNER(a, b) a##b
#define OTHER_STAT_JOIN(a, b) OTHER_STAT_JOIN_INNER(a, b)

/// the rest of the block is timed under that name. the name is looked up once
#define OTHER_STAT_TIME(name)                                                                                                                                          \
  static const ::other::engine_stats::stat_id OTHER_STAT_JOIN(stat_id_, __LINE__) = ::other::engine_stats::get().find_or_add(name, ::other::engine_stats::kind::TIME); \
  const ::other::stat_timer OTHER_STAT_JOIN(stat_timer_, __LINE__) {                                                                                                   \
    OTHER_STAT_JOIN(stat_id_, __LINE__)                                                                                                                                \
  }

/// that many more of what is counted under that name this frame
#define OTHER_STAT_COUNT(name, count)                                                                                                               \
  do {                                                                                                                                              \
    static const ::other::engine_stats::stat_id stat_count_id = ::other::engine_stats::get().find_or_add(name, ::other::engine_stats::kind::COUNT); \
    ::other::engine_stats::get().add_count(stat_count_id, static_cast<uint64_t>(count));                                                            \
  } while (false)

#endif  // OTHER_CORE_CORE_ENGINE_STATS_HPP
