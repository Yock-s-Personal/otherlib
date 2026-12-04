/**
 * \file vm/devices/asset_device.cpp
 **/
#include "vm/devices/asset_device.hpp"

#include "core/profiler.hpp"

#include "driver/driver.hpp"
#include "driver/systems/asset_system.hpp"
#include "vm/vm_error.hpp"

namespace other {
  namespace {

    void load_asset(command_device&, device_call& call) {
      call.give_asset(call.host->begin_asset_load(call.text(0)));
    }

    void get_asset_state(command_device&, device_call& call) {
      call.give_integer(static_cast<int64_t>(call.host->get_asset_state(call.id(0))));
    }

    void get_asset_id(command_device&, device_call& call) {
      call.give_asset(call.host->get_asset_id_from_path(call.text(0)));
    }

    void unload_asset(command_device&, device_call& call) {
      call.host->begin_asset_unload(call.id(0));
    }

    void reload_asset(command_device&, device_call& call) {
      call.host->get_kernel().get_core_system<asset_system>().reload_asset(call.id(0));
    }

    constexpr value_descriptor kPathParams[] = {
      { device_value_kind::TEXT, "path" },
    };
    constexpr value_descriptor kAssetParams[] = {
      { device_value_kind::ASSET, "asset" },
    };
    constexpr value_descriptor kNothing = { device_value_kind::NOTHING, "nothing" };
    constexpr value_descriptor kAsset = { device_value_kind::ASSET, "asset" };
    constexpr value_descriptor kState = { device_value_kind::INTEGER, "state" };

    constexpr function_descriptor kFunctions[] = {
      { asset_device::LOAD_ASSET, "load_asset", kPathParams, kAsset, &load_asset, VM_SE_WRITES_HOST | VM_SE_MAY_BLOCK },
      { asset_device::GET_ASSET_STATE, "get_asset_state", kAssetParams, kState, &get_asset_state, VM_SE_READS_HOST },
      { asset_device::GET_ASSET_ID, "get_asset_id", kPathParams, kAsset, &get_asset_id, VM_SE_READS_HOST },
      { asset_device::UNLOAD_ASSET, "unload_asset", kAssetParams, kNothing, &unload_asset, VM_SE_WRITES_HOST | VM_SE_MAY_BLOCK },
      { asset_device::RELOAD_ASSET, "reload_asset", kAssetParams, kNothing, &reload_asset, VM_SE_WRITES_HOST | VM_SE_MAY_BLOCK },
    };

  }  // namespace

  bool asset_device::serves(driver* host) const {
    return host != nullptr && host->get_kernel().has_core_system<asset_system>();
  }

  std::span<const function_descriptor> asset_device::functions() const {
    return kFunctions;
  }

}  // namespace other
