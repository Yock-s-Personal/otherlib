/**
 * \file core/job_system.hpp
 **/
#ifndef OTHER_CORE_CORE_JOB_SYSTEM_HPP
#define OTHER_CORE_CORE_JOB_SYSTEM_HPP

#include <array>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <span>
#include <thread>

#include "core/coroutine.hpp"
#include "core/job.hpp"
#include "data-structures/std_container.hpp"

namespace other {

  class config_table;

  /// work given to threads that are made once and kept: no job is given a thread of its
  ///  own. a job starts when what it waits for has ended, on the thread that ended it
  class OTHER_CLASS job_system {
   public:
    job_system() = default;
    ~job_system();
    job_system(const job_system&) = delete;
    job_system& operator=(const job_system&) = delete;

    void initialize(const config_table& cfg);
    /// the main thread's turn, once a frame: the main thread's jobs are run, for no longer
    ///  than the budget once one has run, and then the coroutines that do not sleep
    void poll();
    /// every job already given to a thread is run to its end first
    void shutdown();

    /// from any thread, a job's own work included
    ref<job> submit(job::descriptor desc, job::work_fn work);
    /// null, with an error, when a job named is not known: one is known from its submit
    ///  until the main thread's turn after it ended
    ref<job> submit(job::descriptor desc, job::work_fn work, std::span<const natural_t> dependencies);
    ref<job> submit(job::descriptor desc, job::work_fn work, std::span<const ref<job>> dependencies);
    ref<job> submit_deferred(natural_t trigger_id, job::descriptor desc, job::work_fn work);
    void post_coroutine(task&& coro);

    /// one that runs or has ended is left as it is. what waits for a cancelled job is cancelled
    void cancel(natural_t id);

    inline uint32_t get_num_workers() const { return config.worker_count; }
    /// every thread it has made since it started
    inline uint32_t threads_made() const { return made_threads.load(std::memory_order_acquire); }

   private:
    constexpr static size_t kNumPriorities = static_cast<size_t>(job::priority::NUM_JOB_PRIORITIES);
    using job_queues = std::array<ostd::deque<ref<job>>, kNumPriorities>;

    /// kept threads and what they take their jobs from
    struct lane {
      std::mutex mutex;
      std::condition_variable wake;
      job_queues waiting;
      ostd::vector<std::thread> threads;
      uint32_t most = 0;
      uint32_t idle = 0;
      bool stopping = false;
    };
    struct config_variables {
      uint32_t worker_count = 0;
      uint32_t blocking_count = 0;
      double main_budget_ms = 0.0;
    };
    struct live_coroutine {
      task handle;
    };

    config_variables config;

    /// the workers are all made at the start; a blocking thread when one is first needed
    lane workers;
    lane blocking;
    std::mutex main_mutex;
    job_queues main_waiting;

    std::atomic<natural_t> next_job_id = 1;
    std::atomic<uint32_t> made_threads = 0;

    /// every job from its submit until the main thread's turn after it ended, by its id
    std::mutex live_mutex;
    ostd::unordered_map<natural_t, ref<job>> live;
    ostd::vector<ref<job>> retired;

    bool running_coroutines = false;
    std::mutex pending_coroutines_mutex;
    std::mutex live_coroutines_mutex;
    ostd::queue<task> pending_coroutines;
    ostd::vector<live_coroutine> live_coroutines;

    ref<job> make_job(job::descriptor desc, job::work_fn work);
    void enqueue(ref<job> queued);
    void add_thread(lane& to);
    void stop(lane& stopped);
    void work_loop(lane& from);
    void run(ref<job> ran);
    void finish(ref<job> ended, job::status last);
    void cancel_job(ref<job> cancelled);
    uint32_t run_main_jobs(std::chrono::steady_clock::time_point started);
    void pump_coroutines();
    bool over_budget(std::chrono::steady_clock::time_point started) const;
  };

}  // namespace other

#endif  // OTHER_CORE_CORE_JOB_SYSTEM_HPP
