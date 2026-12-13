/**
 * \file physics/step_thread.hpp
 *  the one thread a physics step runs on, beside the frame that began it
 **/
#ifndef OTHER_PHYSICS_PHYSICS_STEP_THREAD_HPP
#define OTHER_PHYSICS_PHYSICS_STEP_THREAD_HPP

#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>

namespace other {

  /// work is given to it one piece at a time, and whoever needs what the work has in its
  ///  hands waits for it. the thread is started when work is first given
  class step_thread {
   public:
    step_thread() = default;
    ~step_thread();
    step_thread(const step_thread&) = delete;
    step_thread& operator=(const step_thread&) = delete;

    /// waits for the work before, hands this over and comes back at once
    void run(std::function<void()> work);
    /// until the work given is done: at once when there is none, and from the thread itself
    void wait() const;
    bool running() const { return busy.load(std::memory_order_acquire); }
    /// the work given is finished and the thread is ended. it is started again by more work
    void end();

   private:
    void work_loop();

    std::thread thread;
    std::mutex mutex;
    std::condition_variable asked;
    std::function<void()> given;
    bool ending = false;
    std::atomic<bool> busy = false;
  };

}  // namespace other

#endif  // OTHER_PHYSICS_PHYSICS_STEP_THREAD_HPP
