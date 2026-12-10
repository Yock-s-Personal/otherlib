/**
 * \file core/job.cpp
 **/
#include "core/job.hpp"

#include "core/logger.hpp"

namespace other {

  job::status job::get_status() const {
    return current_status.load(std::memory_order_acquire);
  }

  bool job::pending() const {
    return get_status() <= status::QUEUED;
  }

  bool job::running() const {
    return get_status() == status::RUNNING;
  }

  bool job::done() const {
    auto s = get_status();
    return s == status::COMPLETED || s == status::FAILED || s == status::CANCELLED;
  }

  bool job::succeeded() const {
    return get_status() == status::COMPLETED;
  }

  bool job::failed() const {
    return get_status() == status::FAILED;
  }

  bool job::clear_when_done(std::atomic<bool>* flag) {
    OTHER_ASSERT(flag != nullptr, "A job needs a flag to clear when it is done.");
    std::lock_guard lock{ after_mutex };
    if (ended) {
      return false;
    }
    sleepers.push_back(flag);
    return true;
  }

}  // namespace other