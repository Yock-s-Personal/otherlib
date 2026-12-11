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
#include <type_traits>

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

    /// a loop over [0, count) cut into pieces of grain and run by this thread and the
    ///  workers together: work(first, last, thread) for each piece, thread being which of
    ///  the loop's threads runs it, under loop_threads() and 0 for the caller. it is over
    ///  when this returns. pieces must not throw, and write only what is their own
    template <typename Work>
    void parallel_for(size_t count, size_t grain, Work&& work) {
      using work_type = std::remove_reference_t<Work>;
      run_loop(
        count, grain,
        [](void* given, size_t first, size_t last, uint32_t thread) { (*static_cast<work_type*>(given))(first, last, thread); },
        const_cast<void*>(static_cast<const void*>(&work)));
    }
    /// the most threads one loop is run by
    inline uint32_t loop_threads() const { return config.worker_count + 1; }

    /// until that job has ended, this thread running the workers' jobs meanwhile, and
    ///  the main thread its own as well
    void wait(const ref<job>& waited);

    /// the free parallel_for's loops are this one's from here to its shutdown
    void serve_loops();

    inline uint32_t get_num_workers() const { return config.worker_count; }
    /// every thread it has made since it started
    inline uint32_t threads_made() const { return made_threads.load(std::memory_order_acquire); }

   private:
    constexpr static size_t kNumPriorities = static_cast<size_t>(job::priority::NUM_JOB_PRIORITIES);
    using job_queues = std::array<ostd::deque<ref<job>>, kNumPriorities>;
    using piece_fn = void (*)(void* work, size_t first, size_t last, uint32_t thread);

    /// a loop being run: it is its caller's, on its stack, and is in the workers' list
    ///  only while the caller is inside parallel_for
    struct split_loop {
      std::atomic<size_t> next = 0;
      size_t count = 0;
      size_t grain = 1;
      piece_fn run = nullptr;
      void* work = nullptr;
      /// how many threads have been given a number in it: the caller's is 0
      std::atomic<uint32_t> threads = 1;
      /// workers still in it. one comes in under the workers' lock, which the caller
      ///  takes to close the loop: none comes in after that
      std::atomic<uint32_t> inside = 0;
    };

    /// kept threads and what they take their jobs from
    struct lane {
      std::mutex mutex;
      std::condition_variable wake;
      job_queues waiting;
      /// the loops with pieces left, the workers' only: they are taken before any job
      ostd::vector<split_loop*> loops;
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
    void run_loop(size_t count, size_t grain, piece_fn run, void* work);
    static void run_pieces(split_loop& loop, uint32_t thread);
    /// under the workers' lock: a loop with a piece left, entered, and the number in it
    split_loop* enter_loop(uint32_t& thread);
    void run(ref<job> ran);
    void finish(ref<job> ended, job::status last);
    void cancel_job(ref<job> cancelled);
    uint32_t run_main_jobs(std::chrono::steady_clock::time_point started);
    void pump_coroutines();
    bool over_budget(std::chrono::steady_clock::time_point started) const;
  };

  namespace detail {

    /// the job system that serves loops, or none
    OTHER_API job_system* loop_jobs();

  }  // namespace detail

  /// job_system::parallel_for on the job system that serves loops. with none (a tool, a
  ///  test with no driver) the whole loop is one piece, run here
  template <typename Work>
  void parallel_for(size_t count, size_t grain, Work&& work) {
    if (job_system* jobs = detail::loop_jobs(); jobs != nullptr) {
      jobs->parallel_for(count, grain, std::forward<Work>(work));
    } else if (count > 0) {
      work(size_t{ 0 }, count, uint32_t{ 0 });
    }
  }

  /// the most threads such a loop is run by: what a list a thread is sized by
  OTHER_API uint32_t parallel_threads();

}  // namespace other

#endif  // OTHER_CORE_CORE_JOB_SYSTEM_HPP
