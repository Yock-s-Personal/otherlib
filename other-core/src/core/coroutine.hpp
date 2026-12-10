/**
 * \file core/coroutine.hpp
 **/
#ifndef OTHER_CORE_CORE_COROUTINE_HPP
#define OTHER_CORE_CORE_COROUTINE_HPP

#include <atomic>
#include <chrono>
#include <coroutine>

#include "core/job.hpp"
#include "core/ref.hpp"

namespace other {

  struct null_yield {};

  using suspend_always = std::suspend_always;
  using suspend_never = std::suspend_never;

  /// C++ coroutines crash course
  /** desugars to: alloc frame, get_return_object(), try body (catch -> unhandled_exception)
      between initial_suspend/final_suspend, then delete frame and return the result */

  struct task {
    struct awaiter;
    struct final_awaiter;

    struct promise_type {
      task get_return_object() {
        return task{ std::coroutine_handle<promise_type>::from_promise(*this) };
      }

      void unhandled_exception() noexcept {}
      void return_void() noexcept {}

      /// set while it waits for a job, and cleared by whichever thread ends that job: the
      ///  job system does not run it meanwhile
      std::atomic<bool> asleep = false;

      awaiter initial_suspend() noexcept { return {}; }
      awaiter final_suspend() noexcept { return {}; }
    };

    /// identical to suspend_always
    struct awaiter {
      std::coroutine_handle<promise_type> handle;

      bool await_ready() const noexcept { return false; }
      void await_suspend(std::coroutine_handle<>) const noexcept {}
      void await_resume() const noexcept {}
    };

    /// sleeps until a job has ended, however it ended: it is not run each frame to ask
    struct job_awaiter {
      ref<job> job_handle;
      bool await_ready() const noexcept;
      bool await_suspend(std::coroutine_handle<promise_type> waiting) noexcept;
      void await_resume() const noexcept {}
    };

    std::coroutine_handle<promise_type> coro_handle;

    auto operator co_await() noexcept {
      return awaiter{ coro_handle };
    }

    void operator()() const {
      coro_handle.resume();
    }

    bool done() const {
      return coro_handle == nullptr || coro_handle.done();
    }

    /// helper tasks
    static task::awaiter yield();
    static task sleep_for(std::chrono::milliseconds duration);
    static job_awaiter until_done(ref<job> job_handle);
  };

}  // namespace other

#endif  // OTHER_CORE_CORE_COROUTINE_HPP