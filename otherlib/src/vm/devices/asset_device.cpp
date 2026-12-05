/**
 * \file vm/devices/asset_device.cpp
 **/
#include "vm/devices/asset_device.hpp"

#include "core/logger.hpp"
#include "core/profiler.hpp"
#include "file/path_helpers.hpp"

#include "driver/driver.hpp"
#include "driver/systems/asset_system.hpp"
#include "scripting/script_assets.hpp"
#include "vm/vm_error.hpp"

namespace other {
  namespace {

    /// the assets there are to ask, or the call is refused
    asset_handler* assets_or_fail(device_call& call) {
      asset_handler* assets = script_assets::handler();
      if (assets == nullptr) {
        call.fail(VM_DEVICE_UNAVAILABLE);
      }
      return assets;
    }

    /// a path and the kind it should be of: the asset, held until it is released
    void load_asset(command_device&, device_call& call) {
      PROFILE_SECTION("asset_device::load");
      call.give_asset(0);
      const natural_t held = script_assets::load(call.text(0), static_cast<asset::type>(call.integer(1)));
      if (held == 0) {
        call.fail(VM_BAD_ARGUMENT);
        return;
      }
      call.give_asset(held);
    }

    void get_asset_state(command_device&, device_call& call) {
      call.give_integer(static_cast<int64_t>(script_assets::state(call.id(0))));
    }

    void loaded(command_device&, device_call& call) {
      call.give_boolean(call.id(0) != 0 && script_assets::state(call.id(0)) == asset_state::LOADED);
    }

    void failed(command_device&, device_call& call) {
      call.give_boolean(script_assets::state(call.id(0)) == asset_state::ERROR_STATE);
    }

    void release(command_device&, device_call& call) {
      if (!script_assets::release(call.id(0))) {
        call.fail(VM_BAD_ARGUMENT);
      }
    }

    void path(command_device&, device_call& call) {
      call.give_text(script_assets::path(call.id(0)));
    }

    /// the asset of a file that is loaded or loading, with no hold taken. none otherwise
    void get_asset_id(command_device&, device_call& call) {
      call.give_asset(0);
      if (const asset_handler* assets = assets_or_fail(call); assets != nullptr) {
        /// a path that leads nowhere is the path of no asset, and so is no path at all
        const asset_path found = find_asset_path(call.text(0));
        call.give_asset(found.found() ? assets->get_asset_id_from_path(found.resolved) : 0);
      }
    }

    void unload_asset(command_device&, device_call& call) {
      asset_handler* assets = assets_or_fail(call);
      if (assets == nullptr) {
        return;
      }
      if (!assets->asset_exists(call.id(0))) {
        call.fail(VM_BAD_ARGUMENT);
        return;
      }
      /// whoever holds it or has it on a component is not asked: release is the row that asks
      CORE_LOG_WARN("[VM] asset {} is unloaded by force, whatever holds it or is drawn with it", call.id(0));
      assets->unload_asset(call.id(0));
    }

    void reload_asset(command_device&, device_call& call) {
      asset_handler* assets = assets_or_fail(call);
      if (assets == nullptr) {
        return;
      }
      if (assets->get_loaded_asset(call.id(0)) == nullptr) {
        call.fail(VM_BAD_ARGUMENT);
        return;
      }
      /// through the asset system where there is one: a file the project's files reach is
      ///  worked out again with what it reaches
      if (call.host != nullptr && call.host->get_kernel().has_core_system<asset_system>()) {
        call.host->get_kernel().get_core_system<asset_system>().reload_asset(call.id(0));
        return;
      }
      assets->reload_asset(call.id(0));
    }

    constexpr value_descriptor kPathParams[] = {
      { device_value_kind::TEXT, "path" },
    };
    constexpr value_descriptor kLoadParams[] = {
      { device_value_kind::TEXT, "path" },
      { device_value_kind::INTEGER, "kind", "AssetKind" },
    };
    constexpr value_descriptor kAssetParams[] = {
      { device_value_kind::ASSET, "asset" },
    };
    constexpr value_descriptor kNothing = { device_value_kind::NOTHING, "nothing" };
    constexpr value_descriptor kAsset = { device_value_kind::ASSET, "asset" };
    constexpr value_descriptor kState = { device_value_kind::INTEGER, "state", "AssetState" };
    constexpr value_descriptor kYes = { device_value_kind::BOOLEAN, "yes" };
    constexpr value_descriptor kPath = { device_value_kind::TEXT, "path" };

    // clang-format off
    constexpr function_descriptor kFunctions[] = {
      { asset_device::LOAD_ASSET,      "load",    kLoadParams,  kAsset,   &load_asset,      VM_SE_WRITES_HOST | VM_SE_MAY_BLOCK },
      { asset_device::GET_ASSET_STATE, "state",   kAssetParams, kState,   &get_asset_state, VM_SE_READS_HOST },
      { asset_device::GET_ASSET_ID,    "id",      kPathParams,  kAsset,   &get_asset_id,    VM_SE_READS_HOST },
      { asset_device::UNLOAD_ASSET,    "unload",  kAssetParams, kNothing, &unload_asset,    VM_SE_WRITES_HOST | VM_SE_MAY_BLOCK },
      { asset_device::RELOAD_ASSET,    "reload",  kAssetParams, kNothing, &reload_asset,    VM_SE_WRITES_HOST | VM_SE_MAY_BLOCK },
      { asset_device::LOADED,          "loaded",  kAssetParams, kYes,     &loaded,          VM_SE_READS_HOST },
      { asset_device::FAILED,          "failed",  kAssetParams, kYes,     &failed,          VM_SE_READS_HOST },
      { asset_device::RELEASE,         "release", kAssetParams, kNothing, &release,         VM_SE_WRITES_HOST },
      { asset_device::PATH,            "path",    kAssetParams, kPath,    &path,            VM_SE_READS_HOST },
    };

    constexpr enum_value_descriptor kKinds[] = {
      { "TEXTURE",   static_cast<uint64_t>(asset::TEXTURE) },
      { "MODEL",     static_cast<uint64_t>(asset::MODEL_SOURCE) },
      { "MATERIAL",  static_cast<uint64_t>(asset::MATERIAL) },
      { "SOUND",     static_cast<uint64_t>(asset::AUDIO) },
      { "ANIMATION", static_cast<uint64_t>(asset::ANIMATION) },
      { "FONT",      static_cast<uint64_t>(asset::FONT) },
      { "PREFAB",    static_cast<uint64_t>(asset::PREFAB) },
      { "ANIMATION_GRAPH", static_cast<uint64_t>(asset::ANIMATION_GRAPH) },
    };
    constexpr enum_value_descriptor kStates[] = {
      { "LOADING",           static_cast<uint64_t>(asset_state::LOADING) },
      { "LOADED",            static_cast<uint64_t>(asset_state::LOADED) },
      { "OUT_OF_DATE",       static_cast<uint64_t>(asset_state::OUT_OF_DATE) },
      { "REFRESHING_UNLOAD", static_cast<uint64_t>(asset_state::REFRESHING_UNLOAD) },
      { "REFRESHING_LOAD",   static_cast<uint64_t>(asset_state::REFRESHING_LOAD) },
      { "UNLOADING",         static_cast<uint64_t>(asset_state::UNLOADING) },
      { "UNLOADED",          static_cast<uint64_t>(asset_state::UNLOADED) },
      { "FAILED",            static_cast<uint64_t>(asset_state::ERROR_STATE) },
    };
    // clang-format on
    constexpr enum_descriptor kEnums[] = {
      { "AssetKind", kKinds },
      { "AssetState", kStates },
    };

  }  // namespace

  bool asset_device::serves(driver* host) const {
    return script_assets::handler() != nullptr || (host != nullptr && host->get_kernel().has_core_system<asset_system>());
  }

  std::span<const function_descriptor> asset_device::functions() const {
    return kFunctions;
  }

  std::span<const enum_descriptor> asset_device::enums() const {
    return kEnums;
  }

}  // namespace other
