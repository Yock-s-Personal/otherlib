/**
 * \file core/job_system_tests.cpp
 **/
#include "core/job_system_tests.hpp"

#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>
#include <vector>

#include "core/config_table.hpp"
#include "core/job_system.hpp"

namespace other {
  namespace {

    constexpr uint32_t kNumWorkers = 4;
    constexpr std::string_view kConfig =
      R"(
[application.async]
worker_count = {}
blocking-threads = {}
main-budget-ms = {}
)";

    config_table config_of(const uint32_t workers = kNumWorkers, const uint32_t blocking = 2, const double budget_ms = 0.0) {
      return config_table::load_from_source(std::format(kConfig, workers, blocking, budget_ms));
    }

    /// waits without a turn of the main thread: what is waited for must happen on the threads
    bool wait_until(const std::function<bool()>& happened) {
      const auto started = std::chrono::steady_clock::now();
      while (!happened()) {
        if (std::chrono::steady_clock::now() - started > std::chrono::seconds{ 10 }) {
          return false;
        }
        std::this_thread::yield();
      }
      return true;
    }

    job::descriptor on_worker(const job::priority priority = job::priority::MEDIUM) {
      return { .name = "Worker Job", .priority = priority, .thread_affinity = job::affinity::WORKER_THREAD };
    }

    task wait_for(ref<job> waited, std::atomic<uint32_t>* resumed, std::atomic<bool>* finished) {
      resumed->fetch_add(1);
      co_await task::until_done(waited);
      resumed->fetch_add(1);
      finished->store(true);
    }

  }  // namespace

  TEST_F(job_system_tests, a_main_thread_job_runs_at_the_main_threads_turn) {
    job_system js;
    js.initialize(config_of());
    ASSERT_EQ(js.get_num_workers(), kNumWorkers);

    int counter = 0;
    const std::thread::id here = std::this_thread::get_id();
    std::thread::id ran_on;
    ref<job> made = js.submit({ .name = "Job 1" }, [&]() {
      ++counter;
      ran_on = std::this_thread::get_id();
    });
    ASSERT_NE(made, nullptr);
    /// the default is the main thread: it waits for the turn
    EXPECT_EQ(made->get_status(), job::status::QUEUED);
    EXPECT_EQ(counter, 0);

    js.poll();
    EXPECT_EQ(made->get_status(), job::status::COMPLETED);
    EXPECT_EQ(counter, 1);
    EXPECT_EQ(ran_on, here);
    js.shutdown();
  }

  TEST_F(job_system_tests, a_worker_job_runs_on_another_thread_without_a_turn) {
    job_system js;
    js.initialize(config_of());

    std::atomic<int> counter = 0;
    std::thread::id ran_on;
    ref<job> made = js.submit(on_worker(), [&]() {
      ran_on = std::this_thread::get_id();
      counter.fetch_add(1);
    });
    ASSERT_NE(made, nullptr);
    ASSERT_TRUE(wait_until([&]() -> bool { return made->done(); }));
    EXPECT_EQ(made->get_status(), job::status::COMPLETED);
    EXPECT_EQ(counter.load(), 1);
    EXPECT_NE(ran_on, std::this_thread::get_id());
    js.shutdown();
  }

  TEST_F(job_system_tests, a_job_starts_when_what_it_waits_for_ends_and_not_at_the_next_turn) {
    job_system js;
    js.initialize(config_of());

    std::atomic<bool> open = false;
    std::atomic<int> order = 0;
    int first_at = 0;
    int second_at = 0;
    ref<job> first = js.submit(on_worker(), [&]() {
      while (!open.load()) {
        std::this_thread::yield();
      }
      first_at = order.fetch_add(1) + 1;
    });
    const natural_t waits_for[] = { first->id };
    ref<job> second = js.submit(on_worker(), [&]() { second_at = order.fetch_add(1) + 1; }, std::span<const natural_t>{ waits_for });
    ASSERT_NE(second, nullptr);
    EXPECT_EQ(second->get_status(), job::status::WAITING_FOR_DEPENDENCIES);

    open.store(true);
    /// no poll: the second is started by the thread that ended the first
    ASSERT_TRUE(wait_until([&]() -> bool { return second->done(); }));
    EXPECT_EQ(first_at, 1);
    EXPECT_EQ(second_at, 2);
    js.shutdown();
  }

  TEST_F(job_system_tests, a_main_job_after_a_worker_job_runs_at_the_turn_after_it) {
    job_system js;
    js.initialize(config_of());

    std::atomic<int> counter = 0;
    ref<job> first = js.submit(on_worker(), [&]() { counter.fetch_add(1); });
    ref<job> second = js.submit_deferred(first->id, { .name = "Deferred Job", .priority = job::priority::HIGH }, [&]() { counter.fetch_add(10); });
    ASSERT_NE(second, nullptr);

    ASSERT_TRUE(wait_until([&]() -> bool { return first->done(); }));
    ASSERT_TRUE(wait_until([&]() -> bool { return second->get_status() == job::status::QUEUED; }));
    EXPECT_EQ(counter.load(), 1);
    js.poll();
    EXPECT_EQ(second->get_status(), job::status::COMPLETED);
    EXPECT_EQ(counter.load(), 11);
    js.shutdown();
  }

  TEST_F(job_system_tests, a_job_that_fails_cancels_all_that_waits_for_it) {
    job_system js;
    js.initialize(config_of());

    std::atomic<int> ran = 0;
    std::atomic<bool> open = false;
    ref<job> first = js.submit(on_worker(), [&]() {
      while (!open.load()) {
        std::this_thread::yield();
      }
      throw std::runtime_error("a failure the test asks for");
    });
    const ref<job> after_first[] = { first };
    ref<job> second = js.submit(on_worker(), [&]() { ran.fetch_add(1); }, std::span<const ref<job>>{ after_first });
    const ref<job> after_second[] = { second };
    ref<job> third = js.submit({ .name = "Third" }, [&]() { ran.fetch_add(1); }, std::span<const ref<job>>{ after_second });

    open.store(true);
    ASSERT_TRUE(wait_until([&]() -> bool { return third->done(); }));
    js.poll();
    EXPECT_EQ(first->get_status(), job::status::FAILED);
    EXPECT_EQ(second->get_status(), job::status::CANCELLED);
    EXPECT_EQ(third->get_status(), job::status::CANCELLED);
    EXPECT_EQ(ran.load(), 0);

    /// and one told to wait for it afterwards
    ref<job> late = js.submit(on_worker(), [&]() { ran.fetch_add(1); }, std::span<const ref<job>>{ after_first });
    ASSERT_NE(late, nullptr);
    EXPECT_EQ(late->get_status(), job::status::CANCELLED);
    js.shutdown();
    EXPECT_EQ(ran.load(), 0);
  }

  TEST_F(job_system_tests, a_cancelled_job_is_not_run_nor_what_waits_for_it) {
    job_system js;
    js.initialize(config_of());

    int ran = 0;
    ref<job> first = js.submit({ .name = "First" }, [&]() { ++ran; });
    const ref<job> after_first[] = { first };
    ref<job> second = js.submit({ .name = "Second" }, [&]() { ++ran; }, std::span<const ref<job>>{ after_first });
    js.cancel(first->id);
    js.poll();
    js.poll();
    EXPECT_EQ(first->get_status(), job::status::CANCELLED);
    EXPECT_EQ(second->get_status(), job::status::CANCELLED);
    EXPECT_EQ(ran, 0);

    /// one that has ended is left as it ended
    ref<job> third = js.submit({ .name = "Third" }, [&]() { ++ran; });
    js.poll();
    js.cancel(third->id);
    EXPECT_EQ(third->get_status(), job::status::COMPLETED);
    EXPECT_EQ(ran, 1);
    js.shutdown();
  }

  TEST_F(job_system_tests, a_job_is_known_by_its_id_until_the_turn_after_it_ended) {
    job_system js;
    js.initialize(config_of());

    std::atomic<int> ran = 0;
    const natural_t unknown[] = { 987654 };
    EXPECT_EQ(js.submit(on_worker(), [&]() { ran.fetch_add(1); }, std::span<const natural_t>{ unknown }), nullptr);

    ref<job> first = js.submit(on_worker(), [&]() { ran.fetch_add(1); });
    ASSERT_TRUE(wait_until([&]() -> bool { return first->done(); }));
    /// ended, and still known: what waits for it is not held
    const natural_t waits_for[] = { first->id };
    ref<job> second = js.submit(on_worker(), [&]() { ran.fetch_add(1); }, std::span<const natural_t>{ waits_for });
    ASSERT_NE(second, nullptr);
    ASSERT_TRUE(wait_until([&]() -> bool { return second->done(); }));
    EXPECT_EQ(second->get_status(), job::status::COMPLETED);

    js.poll();
    EXPECT_EQ(js.submit(on_worker(), [&]() { ran.fetch_add(1); }, std::span<const natural_t>{ waits_for }), nullptr);
    /// by the job itself it can always be waited for
    const ref<job> after_first[] = { first };
    ref<job> third = js.submit(on_worker(), [&]() { ran.fetch_add(1); }, std::span<const ref<job>>{ after_first });
    ASSERT_NE(third, nullptr);
    ASSERT_TRUE(wait_until([&]() -> bool { return third->done(); }));
    EXPECT_EQ(ran.load(), 3);
    js.shutdown();
  }

  TEST_F(job_system_tests, a_job_may_submit_jobs) {
    job_system js;
    js.initialize(config_of());

    constexpr int kChildren = 200;
    std::atomic<int> ran = 0;
    std::atomic<int> refused = 0;
    ref<job> parent = js.submit(on_worker(), [&]() {
      for (int i = 0; i < kChildren; ++i) {
        if (js.submit(on_worker(), [&]() { ran.fetch_add(1); }) == nullptr) {
          refused.fetch_add(1);
        }
      }
    });
    ASSERT_TRUE(wait_until([&]() -> bool { return parent->done() && ran.load() + refused.load() == kChildren; }));
    EXPECT_EQ(parent->get_status(), job::status::COMPLETED);
    EXPECT_EQ(refused.load(), 0);
    js.shutdown();
  }

  TEST_F(job_system_tests, the_higher_priority_is_taken_first) {
    job_system js;
    js.initialize(config_of(1));

    std::atomic<bool> open = false;
    std::mutex order_mutex;
    std::vector<int> order;
    const auto note = [&](const int which) {
      std::lock_guard lock{ order_mutex };
      order.push_back(which);
    };
    /// the one worker is held while the rest are queued
    ref<job> gate = js.submit(on_worker(job::priority::CRITICAL), [&]() {
      while (!open.load()) {
        std::this_thread::yield();
      }
    });
    ASSERT_TRUE(wait_until([&]() -> bool { return gate->running(); }));
    ref<job> low = js.submit(on_worker(job::priority::LOW), [&]() { note(0); });
    ref<job> medium = js.submit(on_worker(job::priority::MEDIUM), [&]() { note(1); });
    ref<job> critical = js.submit(on_worker(job::priority::CRITICAL), [&]() { note(3); });
    ref<job> high = js.submit(on_worker(job::priority::HIGH), [&]() { note(2); });
    open.store(true);
    ASSERT_TRUE(wait_until([&]() -> bool { return low->done() && medium->done() && high->done() && critical->done(); }));
    EXPECT_EQ(order, (std::vector<int>{ 3, 2, 1, 0 }));
    js.shutdown();
  }

  TEST_F(job_system_tests, the_main_threads_turn_stops_at_its_budget_once_a_job_has_run) {
    job_system js;
    js.initialize(config_of(kNumWorkers, 2, 1.0));

    int ran = 0;
    for (int i = 0; i < 4; ++i) {
      js.submit({ .name = "Slow" }, [&]() {
        ++ran;
        std::this_thread::sleep_for(std::chrono::milliseconds{ 3 });
      });
    }
    js.poll();
    EXPECT_EQ(ran, 1);
    js.poll();
    EXPECT_EQ(ran, 2);
    js.poll();
    js.poll();
    EXPECT_EQ(ran, 4);
    js.shutdown();
  }

  TEST_F(job_system_tests, a_turn_with_no_budget_runs_every_main_job) {
    job_system js;
    js.initialize(config_of());

    int ran = 0;
    for (int i = 0; i < 50; ++i) {
      js.submit({ .name = "Quick" }, [&]() { ++ran; });
    }
    js.poll();
    EXPECT_EQ(ran, 50);
    js.shutdown();
  }

  TEST_F(job_system_tests, a_coroutine_sleeps_until_its_job_has_ended) {
    job_system js;
    js.initialize(config_of());

    std::atomic<bool> open = false;
    ref<job> held = js.submit(on_worker(), [&]() {
      while (!open.load()) {
        std::this_thread::yield();
      }
    });
    std::atomic<uint32_t> resumed = 0;
    std::atomic<bool> finished = false;
    js.post_coroutine(wait_for(held, &resumed, &finished));
    for (int i = 0; i < 20; ++i) {
      js.poll();
    }
    /// run once, to where it waits, and not again
    EXPECT_EQ(resumed.load(), 1u);
    EXPECT_FALSE(finished.load());

    open.store(true);
    ASSERT_TRUE(wait_until([&]() -> bool { return held->done(); }));
    js.poll();
    EXPECT_EQ(resumed.load(), 2u);
    EXPECT_TRUE(finished.load());

    /// one whose job has ended already does not sleep at all
    std::atomic<uint32_t> again = 0;
    std::atomic<bool> again_finished = false;
    js.post_coroutine(wait_for(held, &again, &again_finished));
    js.poll();
    EXPECT_TRUE(again_finished.load());
    js.shutdown();
  }

  TEST_F(job_system_tests, ten_thousand_jobs_from_four_threads_make_no_thread) {
    job_system js;
    js.initialize(config_of());
    ASSERT_EQ(js.threads_made(), kNumWorkers);

    constexpr int kSubmitters = 4;
    constexpr int kEach = 2500;
    std::atomic<int> ran = 0;
    std::atomic<int> chained = 0;
    std::vector<std::thread> submitters;
    for (int s = 0; s < kSubmitters; ++s) {
      submitters.emplace_back([&]() {
        ref<job> last = nullptr;
        for (int i = 0; i < kEach; ++i) {
          /// every other one waits for the one before it
          if (i % 2 == 1 && last != nullptr) {
            const ref<job> before[] = { last };
            last = js.submit(on_worker(), [&]() {
              ran.fetch_add(1);
              chained.fetch_add(1); }, std::span<const ref<job>>{ before });
          } else {
            last = js.submit(on_worker(static_cast<job::priority>(i % 4)), [&]() { ran.fetch_add(1); });
          }
        }
      });
    }
    for (std::thread& submitter : submitters) {
      submitter.join();
    }
    ASSERT_TRUE(wait_until([&]() -> bool { return ran.load() == kSubmitters * kEach; }));
    EXPECT_EQ(chained.load(), kSubmitters * kEach / 2);
    EXPECT_EQ(js.threads_made(), kNumWorkers);
    js.poll();
    js.shutdown();
    EXPECT_EQ(ran.load(), kSubmitters * kEach);
  }

  TEST_F(job_system_tests, blocking_jobs_have_kept_threads_of_their_own) {
    job_system js;
    js.initialize(config_of(kNumWorkers, 2));
    ASSERT_EQ(js.threads_made(), kNumWorkers);

    std::atomic<bool> open = false;
    std::atomic<int> ran = 0;
    std::vector<ref<job>> held;
    for (int i = 0; i < 6; ++i) {
      held.push_back(js.submit({ .name = "Blocking", .priority = job::priority::LOW, .thread_affinity = job::affinity::BLOCKING_THREAD }, [&]() {
        while (!open.load()) {
          std::this_thread::yield();
        }
        ran.fetch_add(1);
      }));
    }
    /// two of them run, on two threads made for the kind and not for the jobs
    ASSERT_TRUE(wait_until([&]() -> bool { return std::ranges::count_if(held, [](const ref<job>& one) -> bool { return one->running(); }) == 2; }));
    EXPECT_EQ(js.threads_made(), kNumWorkers + 2);

    /// and no worker is held by them
    std::atomic<int> worked = 0;
    for (uint32_t i = 0; i < kNumWorkers * 2; ++i) {
      js.submit(on_worker(), [&]() { worked.fetch_add(1); });
    }
    ASSERT_TRUE(wait_until([&]() -> bool { return worked.load() == static_cast<int>(kNumWorkers * 2); }));
    EXPECT_EQ(ran.load(), 0);

    open.store(true);
    ASSERT_TRUE(wait_until([&]() -> bool { return ran.load() == 6; }));
    for (int i = 0; i < 6; ++i) {
      js.submit({ .name = "Blocking", .priority = job::priority::LOW, .thread_affinity = job::affinity::BLOCKING_THREAD }, [&]() { ran.fetch_add(1); });
    }
    ASSERT_TRUE(wait_until([&]() -> bool { return ran.load() == 12; }));
    EXPECT_EQ(js.threads_made(), kNumWorkers + 2);
    js.shutdown();
  }

  TEST_F(job_system_tests, a_split_loop_runs_every_place_once_and_is_over_when_it_returns) {
    job_system js;
    js.initialize(config_of());
    ASSERT_EQ(js.loop_threads(), kNumWorkers + 1);

    constexpr size_t kCount = 100000;
    std::vector<uint8_t> times(kCount, 0);
    std::vector<uint64_t> by_thread(js.loop_threads(), 0);
    std::atomic<uint32_t> highest = 0;
    std::atomic<size_t> pieces = 0;
    js.parallel_for(kCount, 64, [&](const size_t first, const size_t last, const uint32_t thread) {
      pieces.fetch_add(1);
      uint32_t seen = highest.load();
      while (thread > seen && !highest.compare_exchange_weak(seen, thread)) {
      }
      if (thread >= by_thread.size()) {
        return;
      }
      for (size_t i = first; i < last; ++i) {
        ++times[i];
        /// a list a thread, with no lock: joined after
        by_thread[thread] += i;
      }
    });
    EXPECT_LT(highest.load(), js.loop_threads());
    EXPECT_EQ(pieces.load(), (kCount + 63) / 64);
    EXPECT_EQ(std::ranges::count(times, 1), static_cast<ptrdiff_t>(kCount));
    uint64_t sum = 0;
    for (const uint64_t one : by_thread) {
      sum += one;
    }
    EXPECT_EQ(sum, uint64_t{ kCount } * (kCount - 1) / 2);
    EXPECT_EQ(js.threads_made(), kNumWorkers);
    js.shutdown();
  }

  TEST_F(job_system_tests, a_split_loop_is_run_by_more_than_its_caller) {
    job_system js;
    js.initialize(config_of());

    /// each piece waits for a second thread to be in the loop: it ends only if one comes
    std::atomic<uint32_t> inside = 0;
    std::atomic<bool> two = false;
    std::atomic<bool> gave_up = false;
    js.parallel_for(8, 1, [&](size_t, size_t, uint32_t) {
      inside.fetch_add(1);
      const auto started = std::chrono::steady_clock::now();
      while (!two.load()) {
        if (inside.load() >= 2) {
          two.store(true);
        } else if (std::chrono::steady_clock::now() - started > std::chrono::seconds{ 10 }) {
          gave_up.store(true);
          break;
        }
        std::this_thread::yield();
      }
      inside.fetch_sub(1);
    });
    EXPECT_TRUE(two.load());
    EXPECT_FALSE(gave_up.load());
    js.shutdown();
  }

  TEST_F(job_system_tests, a_loop_of_one_piece_or_of_nothing_is_run_by_its_caller) {
    job_system js;
    js.initialize(config_of());

    const std::thread::id here = std::this_thread::get_id();
    int ran = 0;
    js.parallel_for(0, 16, [&](size_t, size_t, uint32_t) { ++ran; });
    EXPECT_EQ(ran, 0);
    js.parallel_for(10, 16, [&](const size_t first, const size_t last, const uint32_t thread) {
      ++ran;
      EXPECT_EQ(first, 0u);
      EXPECT_EQ(last, 10u);
      EXPECT_EQ(thread, 0u);
      EXPECT_EQ(std::this_thread::get_id(), here);
    });
    EXPECT_EQ(ran, 1);
    js.shutdown();
  }

  TEST_F(job_system_tests, a_loop_inside_a_loop_and_inside_a_job_is_run) {
    job_system js;
    js.initialize(config_of());

    std::atomic<uint64_t> sum = 0;
    ref<job> made = js.submit(on_worker(), [&]() {
      js.parallel_for(32, 1, [&](const size_t first, const size_t last, uint32_t) {
        for (size_t i = first; i < last; ++i) {
          js.parallel_for(100, 10, [&](const size_t from, const size_t to, uint32_t) { sum.fetch_add(to - from); });
        }
      });
    });
    js.wait(made);
    EXPECT_EQ(made->get_status(), job::status::COMPLETED);
    EXPECT_EQ(sum.load(), 3200u);
    js.shutdown();
  }

  TEST_F(job_system_tests, the_free_loop_is_split_by_the_job_system_that_serves_it_and_is_whole_without_one) {
    /// the fixture's own serves until this one does
    job_system js;
    js.initialize(config_of());
    js.serve_loops();
    EXPECT_EQ(parallel_threads(), kNumWorkers + 1);
    std::atomic<size_t> pieces = 0;
    std::atomic<size_t> places = 0;
    parallel_for(1000, 10, [&](const size_t first, const size_t last, uint32_t) {
      pieces.fetch_add(1);
      places.fetch_add(last - first);
    });
    EXPECT_EQ(pieces.load(), 100u);
    EXPECT_EQ(places.load(), 1000u);

    js.shutdown();
    EXPECT_EQ(parallel_threads(), 1u);
    pieces = 0;
    places = 0;
    parallel_for(1000, 10, [&](const size_t first, const size_t last, const uint32_t thread) {
      pieces.fetch_add(1);
      places.fetch_add(last - first);
      EXPECT_EQ(thread, 0u);
    });
    EXPECT_EQ(pieces.load(), 1u);
    EXPECT_EQ(places.load(), 1000u);
  }

  TEST_F(job_system_tests, a_thread_that_waits_for_a_job_runs_others_meanwhile) {
    job_system js;
    js.initialize(config_of(1));

    /// the one worker is held, so what is waited for can only be run by the one who waits
    std::atomic<bool> open = false;
    ref<job> gate = js.submit(on_worker(job::priority::CRITICAL), [&]() {
      while (!open.load()) {
        std::this_thread::yield();
      }
    });
    ASSERT_TRUE(wait_until([&]() -> bool { return gate->running(); }));
    const std::thread::id here = std::this_thread::get_id();
    std::thread::id ran_on;
    ref<job> first = js.submit(on_worker(), [&]() { ran_on = std::this_thread::get_id(); });
    /// and a job of the main thread's after it, which the main thread runs as it waits
    int after = 0;
    const ref<job> before[] = { first };
    ref<job> second = js.submit({ .name = "Main" }, [&]() { ++after; }, std::span<const ref<job>>{ before });
    js.wait(second);
    EXPECT_EQ(ran_on, here);
    EXPECT_EQ(after, 1);
    EXPECT_EQ(second->get_status(), job::status::COMPLETED);
    open.store(true);
    js.wait(gate);
    js.shutdown();
  }

  TEST_F(job_system_tests, a_shutdown_runs_what_was_given_to_the_workers) {
    job_system js;
    js.initialize(config_of());

    std::atomic<int> ran = 0;
    for (int i = 0; i < 200; ++i) {
      js.submit(on_worker(), [&]() { ran.fetch_add(1); });
    }
    js.shutdown();
    EXPECT_EQ(ran.load(), 200);
  }

}  // namespace other
