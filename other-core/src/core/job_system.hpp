/**
 * \file core/job_system.hpp
 **/
#ifndef OTHER_CORE_CORE_JOB_SYSTEM_HPP
#define OTHER_CORE_CORE_JOB_SYSTEM_HPP

#include <queue>

#include "core/coroutine.hpp"
#include "core/job.hpp"
#include "core/job_graph.hpp"
#include "core/scope.hpp"

/// pool/post plumbing lives in the cpp so this header stays asio-free
namespace asio {
  class io_context;
  class thread_pool;
}  // namespace asio

namespace other {

  class OTHER_CLASS job_system {
   public:
    /// ctor/dtor live out of line so the scope<asio::thread_pool> member only needs
    ///  the complete type inside job_system.cpp
    job_system(asio::io_context& main_ctx);
    ~job_system();

    void initialize(const config_table& cfg);
    void poll();
    void shutdown();

    ref<job> submit(job::descriptor desc, job_graph::work_fn work);
    ref<job> submit(job::descriptor desc, job_graph::work_fn work, std::span<const natural_t> dependencies);
    ref<job> submit_deferred(natural_t trigger_id, job::descriptor desc, job_graph::work_fn work);
    void post_coroutine(task&& coro);

    void cancel(natural_t id);

    inline uint32_t get_num_workers() const { return config.worker_count; }

   private:
    struct config_variables {
      constexpr static uint32_t kDefaultWorkCount = 4;
      uint32_t worker_count = 0;
    };
    struct completion_record {
      natural_t id;
      job::status status;
    };
    struct live_coroutine {
      task handle;
    };

    asio::io_context& main_io_context;

    config_variables config;
    job_graph jobs;

    scope<asio::thread_pool> pool;

    bool running_coroutines = false;
    std::mutex pending_coroutines_mutex;
    std::mutex live_coroutines_mutex;
    ostd::queue<task> pending_coroutines;
    ostd::vector<live_coroutine> live_coroutines;

    mutable std::mutex completion_mutex;
    ostd::vector<completion_record> pending_completions;

    void dispatch_ready();
    void dispatch_node(natural_t id);
    void on_job_complete(natural_t id, job::status status);
  };

}  // namespace other

#endif  // OTHER_CORE_CORE_JOB_SYSTEM_HPP