/**
 * \file driver/systems/job_driver_system.cpp
 **/
#include "driver/systems/job_driver_system.hpp"

#include "driver/driver.hpp"

namespace other {

  void job_driver_system::initialize(driver_kernel* kernel) {
    OTHER_ASSERT(kernel != nullptr, "Driver kernel is null in job driver system initialization.");
    PROFILE_SECTION("job_driver_system::initialize");
    jobs = make_scope<job_system>();
    jobs->initialize(get_driver().configuration());
    /// the frame's loops, wherever they are written, are split over these workers
    jobs->serve_loops();
  }

  void job_driver_system::tick(driver_kernel* kernel, double dt) {
    OTHER_ASSERT(jobs != nullptr, "Job system is not initialized in job driver system tick.");
    PROFILE_SECTION("job_driver_system::tick");
    jobs->poll();
  }

  void job_driver_system::shutdown(driver_kernel* kernel) {
    OTHER_ASSERT(jobs != nullptr, "Job system is not initialized in job driver system shutdown.");
    PROFILE_SECTION("job_driver_system::shutdown");
    jobs->shutdown();
    jobs = nullptr;
  }

}  // namespace other