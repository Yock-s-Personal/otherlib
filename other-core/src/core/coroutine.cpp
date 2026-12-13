/**
 * \file core/coroutine.cpp
 **/
#include "core/coroutine.hpp"

#include "core/logger.hpp"

namespace other {

  bool task::job_awaiter::await_ready() const noexcept {
    return job_handle->done();
  }

  bool task::job_awaiter::await_suspend(std::coroutine_handle<promise_type> waiting) noexcept {
    std::atomic<bool>& asleep = waiting.promise().asleep;
    asleep.store(true, std::memory_order_release);
    /// it ended between the two asks: carry on at once
    if (!job_handle->clear_when_done(&asleep)) {
      asleep.store(false, std::memory_order_release);
      return false;
    }
    return true;
  }

  task::awaiter task::yield() {
    return awaiter{};
  }

  task task::sleep_for(std::chrono::milliseconds duration) {
    auto left = duration.count();

    auto now = std::chrono::steady_clock::now();
    auto last = now;

    while (left > 0) {
      co_await task::yield();
      now = std::chrono::steady_clock::now();
      auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - last).count();
      left -= elapsed;
      last = now;
    }
  }

  task::job_awaiter task::until_done(ref<job> job_handle) {
    OTHER_ASSERT(job_handle != nullptr, "A coroutine cannot wait for a job that is not there.");
    return job_awaiter{ std::move(job_handle) };
  }

}  // namespace other