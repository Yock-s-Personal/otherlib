/**
 * \file scripting/dotnet_bindings/asset_hold_bindings.cpp
 **/
#include "scripting/dotnet_bindings/asset_hold_bindings.hpp"

#include <string_view>

#include "core/profiler.hpp"

#include "scripting/main_thread_only.hpp"
#include "scripting/script_assets.hpp"

namespace other {
  namespace bindings {

    natural_t native_asset_hold_load(const char* path, int32_t kind) {
      ASSERT_MAIN_THREAD();
      PROFILE_SECTION("bindings::native_asset_hold_load");
      return script_assets::load(path != nullptr ? std::string_view{ path } : std::string_view{}, static_cast<asset::type>(kind));
    }

    nbool32 native_asset_hold_release(natural_t asset_id) {
      ASSERT_MAIN_THREAD();
      return script_assets::release(asset_id);
    }

    int32_t native_asset_hold_state(natural_t asset_id) {
      return static_cast<int32_t>(script_assets::state(asset_id));
    }

    const char* native_asset_hold_path(natural_t asset_id) {
      return returned_string(script_assets::path(asset_id));
    }

  }  // namespace bindings
}  // namespace other
