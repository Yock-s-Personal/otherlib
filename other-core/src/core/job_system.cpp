/**
 * \file core/job_system.cpp
 **/
#include "core/job_system.hpp"

#include <algorithm>

#include "core/config_table.hpp"
#include "core/engine_stats.hpp"
#include "core/logger.hpp"
#include "core/profiler.hpp"
#include "thread/thread_safety.hpp"

namespace other {
  namespace {

    /// the one that serves the free parallel_for: the driver's, set from the main thread
    ///  before any loop and taken back at its shutdown
    std::atomic<job_system*> serving = nullptr;

    constexpr uint32_t kDefaultBlockingThreads = 4;
    /// a frame of a 120 Hz display: a load beside a scene costs it no more than one such
    constexpr double kDefaultMainBudgetMs = 8.0;

    template <size_t N>
    ref<job> take_next(std::array<ostd::deque<ref<job>>, N>& from) {
      for (size_t rank = N; rank > 0; --rank) {
        ostd::deque<ref<job>>& queue = from[rank - 1];
        if (!queue.empty()) {
          ref<job> next = std::move(queue.front());
          queue.pop_front();
          return next;
        }
      }
      return nullptr;
    }

    template <size_t N>
    bool none_waiting(const std::array<ostd::deque<ref<job>>, N>& in) {
      return std::ranges::all_of(in, [](const ostd::deque<ref<job>>& queue) -> bool { return queue.empty(); });
    }

  }  // namespace

  namespace detail {

    job_system* loop_jobs() {
      return serving.load(std::memory_order_acquire);
    }

  }  // namespace detail

  uint32_t parallel_threads() {
    const job_system* jobs = detail::loop_jobs();
    return jobs != nullptr ? jobs->loop_threads() : 1;
  }

  job_system::~job_system() {
    shutdown();
  }

  void job_system::initialize(const config_table& cfg) {
    PROFILE_SECTION("job_system::initialize");
    const uint32_t cores = std::max(1u, std::thread::hardware_concurrency());
    config.worker_count = std::max(1u, cfg.get_value<uint32_t>("application.async.worker_count", std::max(2u, cores - 1)));
    config.blocking_count = std::max(1u, cfg.get_value<uint32_t>("application.async.blocking-threads", kDefaultBlockingThreads));
    config.main_budget_ms = cfg.get_value<double>("application.async.main-budget-ms", kDefaultMainBudgetMs);

    workers.most = config.worker_count;
    blocking.most = config.blocking_count;
    std::lock_guard lock{ workers.mutex };
    workers.stopping = false;
    for (uint32_t i = 0; i < config.worker_count; ++i) {
      add_thread(workers);
    }
  }

  void job_system::poll() {
    PROFILE_SECTION("job_system::poll");
    /// what ended since the last turn is let go here: a job's work, and whatever it holds,
    ///  goes on the main thread
    ostd::vector<ref<job>> gone;
    {
      std::lock_guard lock{ live_mutex };
      gone.swap(retired);
      for (const ref<job>& ended : gone) {
        live.erase(ended->id);
      }
    }
    for (ref<job>& ended : gone) {
      ended->work = nullptr;
    }
    gone.clear();

    const auto started = std::chrono::steady_clock::now();
    uint32_t ran = 0;
    /// twice: a coroutine that a main job woke may ask for another, which then need not
    ///  wait a frame
    for (uint32_t turn = 0; turn < 2; ++turn) {
      ran += run_main_jobs(started);
      pump_coroutines();
      if (over_budget(started)) {
        break;
      }
      std::lock_guard lock{ main_mutex };
      if (none_waiting(main_waiting)) {
        break;
      }
    }
    OTHER_STAT_COUNT("jobs.main-thread-jobs", ran);
    OTHER_STAT_COUNT("jobs.threads-made", threads_made());
  }

  void job_system::shutdown() {
    PROFILE_SECTION("job_system::shutdown");
    job_system* self = this;
    serving.compare_exchange_strong(self, nullptr, std::memory_order_acq_rel);
    /// the threads first: a job may write into a coroutine that waits for it
    stop(workers);
    stop(blocking);

    for (auto& c : live_coroutines) {
      c.handle.coro_handle.destroy();
    }
    live_coroutines.clear();
    while (!pending_coroutines.empty()) {
      pending_coroutines.front().coro_handle.destroy();
      pending_coroutines.pop();
    }

    {
      std::lock_guard lock{ main_mutex };
      for (ostd::deque<ref<job>>& queue : main_waiting) {
        queue.clear();
      }
    }
    std::lock_guard lock{ live_mutex };
    live.clear();
    retired.clear();
  }

  ref<job> job_system::submit(job::descriptor desc, job::work_fn work) {
    PROFILE_SECTION("job_system::submit");
    ref<job> made = make_job(std::move(desc), std::move(work));
    enqueue(made);
    return made;
  }

  ref<job> job_system::submit(job::descriptor desc, job::work_fn work, std::span<const natural_t> dependencies) {
    ostd::vector<ref<job>> found;
    found.reserve(dependencies.size());
    {
      std::lock_guard lock{ live_mutex };
      for (const natural_t id : dependencies) {
        const auto itr = live.find(id);
        if (itr == live.end()) {
          CORE_LOG_ERROR("Dependency [{}] not found for job '{}'.", id, desc.name);
          return nullptr;
        }
        found.push_back(itr->second);
      }
    }
    return submit(std::move(desc), std::move(work), std::span<const ref<job>>{ found });
  }

  ref<job> job_system::submit(job::descriptor desc, job::work_fn work, std::span<const ref<job>> dependencies) {
    PROFILE_SECTION("job_system::submit");
    ref<job> made = make_job(std::move(desc), std::move(work));
    made->current_status.store(job::status::WAITING_FOR_DEPENDENCIES, std::memory_order_release);
    /// one more than it waits for, until all of them are asked: it cannot start half way
    made->waiting_on.store(1, std::memory_order_release);

    bool lost = false;
    for (const ref<job>& waited : dependencies) {
      ref<job> before = waited;
      OTHER_ASSERT(before != nullptr, "Job '{}' was told to wait for a job that is not there.", made->about.name);
      std::lock_guard lock{ before->after_mutex };
      if (before->ended) {
        lost = lost || before->get_status() != job::status::COMPLETED;
        continue;
      }
      made->waiting_on.fetch_add(1, std::memory_order_acq_rel);
      before->after.push_back(made);
    }

    if (lost) {
      cancel_job(made);
    } else if (made->waiting_on.fetch_sub(1, std::memory_order_acq_rel) == 1) {
      enqueue(made);
    }
    return made;
  }

  ref<job> job_system::submit_deferred(natural_t trigger_id, job::descriptor desc, job::work_fn work) {
    const natural_t waits_for[] = { trigger_id };
    return submit(std::move(desc), std::move(work), std::span<const natural_t>{ waits_for });
  }

  void job_system::post_coroutine(task&& coro) {
    PROFILE_SECTION("job_system::post_coroutine");
    /// this is to not invalidate the iterators of live_coroutines if we post a new coroutine from within a running coroutine
    if (running_coroutines) {
      std::lock_guard lck{ pending_coroutines_mutex };
      pending_coroutines.push(std::move(coro));
    } else {
      std::lock_guard lck{ live_coroutines_mutex };
      live_coroutines.push_back({ .handle = std::move(coro) });
    }
  }

  void job_system::cancel(natural_t id) {
    ref<job> found = nullptr;
    {
      std::lock_guard lock{ live_mutex };
      const auto itr = live.find(id);
      if (itr != live.end()) {
        found = itr->second;
      }
    }
    if (found != nullptr) {
      cancel_job(found);
    }
  }

  void job_system::wait(const ref<job>& waited) {
    OTHER_ASSERT(waited != nullptr, "There is no job to wait for.");
    PROFILE_SECTION("job_system::wait");
    const bool main = is_on_main_thread();
    while (!waited->done()) {
      split_loop* loop = nullptr;
      uint32_t thread = 0;
      ref<job> next = nullptr;
      {
        std::lock_guard lock{ workers.mutex };
        loop = enter_loop(thread);
        if (loop == nullptr) {
          next = take_next(workers.waiting);
        }
      }
      if (loop != nullptr) {
        run_pieces(*loop, thread);
        loop->inside.fetch_sub(1, std::memory_order_acq_rel);
        continue;
      }
      if (next == nullptr && main) {
        std::lock_guard lock{ main_mutex };
        next = take_next(main_waiting);
      }
      if (next == nullptr) {
        std::this_thread::yield();
        continue;
      }
      run(next);
    }
  }

  void job_system::serve_loops() {
    serving.store(this, std::memory_order_release);
  }

  void job_system::run_loop(size_t count, size_t grain, piece_fn run, void* work) {
    if (count == 0) {
      return;
    }
    grain = std::max<size_t>(grain, 1);
    /// one piece, or no workers yet: it is run here
    if (count <= grain || workers.most == 0) {
      run(work, 0, count, 0);
      return;
    }

    split_loop loop;
    loop.count = count;
    loop.grain = grain;
    loop.run = run;
    loop.work = work;
    const size_t others = (count - 1) / grain;
    {
      std::lock_guard lock{ workers.mutex };
      workers.loops.push_back(&loop);
    }
    if (others >= workers.most) {
      workers.wake.notify_all();
    } else {
      for (size_t i = 0; i < others; ++i) {
        workers.wake.notify_one();
      }
    }

    run_pieces(loop, 0);
    {
      std::lock_guard lock{ workers.mutex };
      std::erase(workers.loops, &loop);
    }
    /// those inside are each in their last piece: no thread is put to sleep for that
    while (loop.inside.load(std::memory_order_acquire) != 0) {
      std::this_thread::yield();
    }
  }

  void job_system::run_pieces(split_loop& loop, uint32_t thread) {
    for (;;) {
      const size_t first = loop.next.fetch_add(loop.grain, std::memory_order_acq_rel);
      if (first >= loop.count) {
        return;
      }
      loop.run(loop.work, first, std::min(first + loop.grain, loop.count), thread);
    }
  }

  job_system::split_loop* job_system::enter_loop(uint32_t& thread) {
    for (split_loop* loop : workers.loops) {
      /// a thread that waits may come in beside the workers: never more than loop_threads()
      if (loop->next.load(std::memory_order_acquire) < loop->count && loop->threads.load(std::memory_order_acquire) < loop_threads()) {
        loop->inside.fetch_add(1, std::memory_order_acq_rel);
        thread = loop->threads.fetch_add(1, std::memory_order_acq_rel);
        return loop;
      }
    }
    return nullptr;
  }

  ref<job> job_system::make_job(job::descriptor desc, job::work_fn work) {
    OTHER_ASSERT(work != nullptr, "Work function for job '{}' is null.", desc.name);
    OTHER_ASSERT(static_cast<size_t>(desc.priority) < kNumPriorities, "Job '{}' has no priority.", desc.name);
    ref<job> made = make_ref<job>();
    made->id = next_job_id.fetch_add(1, std::memory_order_acq_rel);
    made->about = std::move(desc);
    made->work = std::move(work);

    std::lock_guard lock{ live_mutex };
    live.emplace(made->id, made);
    return made;
  }

  void job_system::enqueue(ref<job> queued) {
    /// only one that still waits: a job cancelled meanwhile is not started
    for (;;) {
      job::status from = queued->get_status();
      if (from != job::status::PENDING && from != job::status::WAITING_FOR_DEPENDENCIES) {
        return;
      }
      if (queued->current_status.compare_exchange_weak(from, job::status::QUEUED, std::memory_order_acq_rel)) {
        break;
      }
    }

    const size_t rank = static_cast<size_t>(queued->about.priority);
    if (queued->about.thread_affinity == job::affinity::MAIN_THREAD) {
      std::lock_guard lock{ main_mutex };
      main_waiting[rank].push_back(queued);
      return;
    }

    lane& to = queued->about.thread_affinity == job::affinity::BLOCKING_THREAD ? blocking : workers;
    {
      std::lock_guard lock{ to.mutex };
      to.waiting[rank].push_back(queued);
      /// a blocking thread is made when none is free, up to their number, and kept
      if (to.idle == 0 && !to.stopping && to.threads.size() < to.most) {
        add_thread(to);
      }
    }
    to.wake.notify_one();
  }

  void job_system::add_thread(lane& to) {
    to.threads.emplace_back([this, &to]() { work_loop(to); });
    made_threads.fetch_add(1, std::memory_order_acq_rel);
  }

  void job_system::stop(lane& stopped) {
    ostd::vector<std::thread> joined;
    {
      std::lock_guard lock{ stopped.mutex };
      stopped.stopping = true;
      joined.swap(stopped.threads);
    }
    stopped.wake.notify_all();
    for (std::thread& thread : joined) {
      thread.join();
    }
  }

  void job_system::work_loop(lane& from) {
    const bool loops = &from == &workers;
    for (;;) {
      ref<job> next = nullptr;
      split_loop* loop = nullptr;
      uint32_t thread = 0;
      {
        std::unique_lock lock{ from.mutex };
        ++from.idle;
        from.wake.wait(lock, [&]() -> bool {
          loop = loops ? enter_loop(thread) : nullptr;
          return loop != nullptr || from.stopping || !none_waiting(from.waiting);
        });
        --from.idle;
        if (loop == nullptr) {
          next = take_next(from.waiting);
        }
      }
      /// a loop's pieces are the frame's work: before any job
      if (loop != nullptr) {
        run_pieces(*loop, thread);
        loop->inside.fetch_sub(1, std::memory_order_acq_rel);
        continue;
      }
      /// stopping, and nothing left to run
      if (next == nullptr) {
        return;
      }
      run(next);
    }
  }

  void job_system::run(ref<job> ran) {
    job::status from = job::status::QUEUED;
    if (!ran->current_status.compare_exchange_strong(from, job::status::RUNNING, std::memory_order_acq_rel)) {
      return;
    }

    PROFILE_SECTION("job_system::run");
    job::status last = job::status::COMPLETED;
    try {
      ran->work();
    } catch (const std::exception& e) {
      CORE_LOG_ERROR("Exception in job [{}] '{}': {}", ran->id, ran->about.name, e.what());
      last = job::status::FAILED;
    } catch (...) {
      CORE_LOG_ERROR("Unknown exception in job [{}] '{}'.", ran->id, ran->about.name);
      last = job::status::FAILED;
    }
    finish(ran, last);
  }

  void job_system::finish(ref<job> ended, job::status last) {
    ostd::vector<ref<job>> after;
    ostd::vector<std::atomic<bool>*> sleepers;
    {
      std::lock_guard lock{ ended->after_mutex };
      ended->current_status.store(last, std::memory_order_release);
      ended->ended = true;
      after.swap(ended->after);
      sleepers.swap(ended->sleepers);
    }

    /// what waited for it starts here and now, on this thread
    for (ref<job>& next : after) {
      if (last != job::status::COMPLETED) {
        cancel_job(next);
      } else if (next->waiting_on.fetch_sub(1, std::memory_order_acq_rel) == 1) {
        enqueue(next);
      }
    }
    for (std::atomic<bool>* asleep : sleepers) {
      asleep->store(false, std::memory_order_release);
    }

    std::lock_guard lock{ live_mutex };
    retired.push_back(ended);
  }

  void job_system::cancel_job(ref<job> cancelled) {
    for (;;) {
      job::status from = cancelled->get_status();
      if (from != job::status::PENDING && from != job::status::WAITING_FOR_DEPENDENCIES && from != job::status::QUEUED) {
        return;
      }
      if (cancelled->current_status.compare_exchange_weak(from, job::status::CANCELLED, std::memory_order_acq_rel)) {
        break;
      }
    }
    /// one already in a queue stays there, and is passed over when it is taken
    finish(cancelled, job::status::CANCELLED);
  }

  uint32_t job_system::run_main_jobs(std::chrono::steady_clock::time_point started) {
    PROFILE_SECTION("job_system::poll--main_jobs");
    uint32_t ran = 0;
    for (;;) {
      ref<job> next = nullptr;
      {
        std::lock_guard lock{ main_mutex };
        next = take_next(main_waiting);
      }
      if (next == nullptr) {
        break;
      }
      run(next);
      ++ran;
      if (over_budget(started)) {
        break;
      }
    }
    return ran;
  }

  void job_system::pump_coroutines() {
    PROFILE_SECTION("job_system::poll--coroutine_pump");
    std::lock_guard lck{ live_coroutines_mutex };
    running_coroutines = true;
    for (auto it = live_coroutines.begin(); it != live_coroutines.end();) {
      if (it->handle.coro_handle.promise().asleep.load(std::memory_order_acquire)) {
        ++it;
        continue;
      }
      it->handle();
      if (it->handle.coro_handle.done()) {
        it->handle.coro_handle.destroy();
        it = live_coroutines.erase(it);
      } else {
        ++it;
      }
    }

    {
      std::lock_guard pending{ pending_coroutines_mutex };
      while (!pending_coroutines.empty()) {
        live_coroutines.push_back({ .handle = std::move(pending_coroutines.front()) });
        pending_coroutines.pop();
      }
    }
    running_coroutines = false;
  }

  bool job_system::over_budget(std::chrono::steady_clock::time_point started) const {
    if (config.main_budget_ms <= 0.0) {
      return false;
    }
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count() >= config.main_budget_ms;
  }

}  // namespace other
