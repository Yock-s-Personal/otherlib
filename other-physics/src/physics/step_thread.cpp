/**
 * \file physics/step_thread.cpp
 **/
#include "physics/step_thread.hpp"

#include "core/engine_stats.hpp"
#include "core/profiler.hpp"

namespace other {
  namespace {

    /// the thread that steps waits for nothing of its own
    thread_local bool on_step_thread = false;

  }  // namespace

  step_thread::~step_thread() {
    end();
  }

  void step_thread::run(std::function<void()> work) {
    wait();
    /// busy from before the work is handed over: who waits right after this waits for it
    busy.store(true, std::memory_order_release);
    {
      std::lock_guard lock{ mutex };
      given = std::move(work);
      if (!thread.joinable()) {
        ending = false;
        thread = std::thread([this]() -> void { work_loop(); });
      }
    }
    asked.notify_one();
  }

  void step_thread::wait() const {
    if (!busy.load(std::memory_order_acquire) || on_step_thread) {
      return;
    }
    PROFILE_SECTION("step_thread::wait");
    OTHER_STAT_TIME("physics.step-wait");
    while (busy.load(std::memory_order_acquire)) {
      busy.wait(true, std::memory_order_acquire);
    }
  }

  void step_thread::end() {
    wait();
    {
      std::lock_guard lock{ mutex };
      ending = true;
    }
    asked.notify_one();
    if (thread.joinable()) {
      thread.join();
    }
  }

  void step_thread::work_loop() {
    on_step_thread = true;
    for (;;) {
      std::function<void()> work;
      {
        std::unique_lock lock{ mutex };
        asked.wait(lock, [this]() -> bool { return ending || given != nullptr; });
        if (given == nullptr) {
          return;
        }
        work = std::move(given);
        given = nullptr;
      }
      work();
      work = nullptr;
      busy.store(false, std::memory_order_release);
      busy.notify_all();
    }
  }

}  // namespace other
