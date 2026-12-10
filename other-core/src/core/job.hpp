/**
 * \file core/job.hpp
 **/
#ifndef OTHER_CORE_CORE_JOB_HPP
#define OTHER_CORE_CORE_JOB_HPP

#include <atomic>
#include <functional>
#include <mutex>

#include "core/defines.hpp"
#include "core/ref.hpp"
#include "core/ref_counted.hpp"
#include "data-structures/std_container.hpp"

namespace other {

  class OTHER_CLASS job : public ref_counted {
   public:
    /// the higher is taken first. HIGH and CRITICAL are the frame's own work, LOW and
    ///  MEDIUM what goes on beside it (a load): a frame's job never waits behind a load's
    enum class priority {
      LOW,
      MEDIUM,
      HIGH,
      CRITICAL,

      NUM_JOB_PRIORITIES,
      INVALID_JOB_PRIORITY = NUM_JOB_PRIORITIES,
    };
    enum class status {
      PENDING,
      QUEUED,
      WAITING_FOR_DEPENDENCIES,
      RUNNING,
      COMPLETED,
      FAILED,
      CANCELLED,

      NUM_JOB_STATUSES,
      INVALID_JOB_STATUS = NUM_JOB_STATUSES,
    };
    enum class affinity {
      ANY_THREAD,
      MAIN_THREAD,
      WORKER_THREAD,
      /// work that waits on something outside the program (a child process, a dialog, a
      ///  large file): it has kept threads of its own, so it holds no worker
      BLOCKING_THREAD,

      NUM_JOB_AFFINITIES,
      INVALID_JOB_AFFINITY = NUM_JOB_AFFINITIES,
    };
    struct descriptor {
      std::string name = "Unnamed Job";
      priority priority = priority::MEDIUM;
      affinity thread_affinity = affinity::MAIN_THREAD;
    };
    using work_fn = std::function<void()>;

    job() = default;
    ~job() = default;

    status get_status() const;
    bool pending() const;
    bool running() const;
    bool done() const;
    bool succeeded() const;
    bool failed() const;

    /// for a coroutine that waits for this job: the flag is cleared when the job ends.
    ///  false when it has ended already, and the flag is left as it was
    bool clear_when_done(std::atomic<bool>* flag);

    natural_t id = 0;
    std::atomic<status> current_status = status::PENDING;

   private:
    friend class job_system;

    descriptor about;
    work_fn work;
    /// how many jobs it still waits for, and one more while it is being submitted
    std::atomic<uint32_t> waiting_on = 0;

    /// guards what follows; ended is set with the last status, under it
    std::mutex after_mutex;
    bool ended = false;
    ostd::vector<ref<job>> after;
    ostd::vector<std::atomic<bool>*> sleepers;
  };

}  // namespace other

#endif  // OTHER_CORE_CORE_JOB_HPP
