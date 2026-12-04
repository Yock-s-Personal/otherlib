/**
 * \file vm/devices/project_device.cpp
 **/
#include "vm/devices/project_device.hpp"

#include "core/profiler.hpp"

#include "driver/driver.hpp"
#include "driver/systems/project_system.hpp"
#include "vm/vm_error.hpp"

namespace other {
  namespace {

    void loaded(command_device&, device_call& call) {
      call.give_boolean(call.host->get_kernel().get_core_system<project_system>().is_project_loaded());
    }

    void load(command_device&, device_call& call) {
      /// a path that names no project starts no load and fires no event, so a program waiting
      ///  on project.loaded would wait forever; the status is how it finds out
      const opt<filepath> project_file = project::find_project_file(call.text(0));
      if (!project_file.has_value()) {
        call.fail(VM_BAD_ARGUMENT);
        return;
      }

      driver_kernel& kernel = call.host->get_kernel();
      const project_event_data event_data{
        .type = "load",
        .project_path = project_file->string(),
      };
      kernel.get_core_system<project_system>().handle_project_event(&kernel, event_data);
    }

    constexpr value_descriptor kLoadParams[] = {
      { device_value_kind::TEXT, "directory" },
    };
    constexpr value_descriptor kNothing = { device_value_kind::NOTHING, "nothing" };
    constexpr value_descriptor kLoaded = { device_value_kind::BOOLEAN, "loaded" };

    constexpr function_descriptor kFunctions[] = {
      { project_device::LOADED, "loaded", {}, kLoaded, &loaded },
      { project_device::LOAD, "load", kLoadParams, kNothing, &load },
    };

  }  // namespace

  bool project_device::serves(driver* host) const {
    return host != nullptr && host->get_kernel().has_core_system<project_system>();
  }

  std::span<const function_descriptor> project_device::functions() const {
    return kFunctions;
  }

}  // namespace other
