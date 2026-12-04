/**
 * \file scripting/dotnet_bindings/asset_hold_bindings.hpp
 * what C# asks of an asset a script loads and holds (Other.AssetHold)
 **/
#ifndef OTHERLIB_SCRIPTING_DOTNET_BINDINGS_ASSET_HOLD_BINDINGS_HPP
#define OTHERLIB_SCRIPTING_DOTNET_BINDINGS_ASSET_HOLD_BINDINGS_HPP

#include "core/defines.hpp"

#include "dotnet/types.hpp"

namespace other {
  namespace bindings {

    /// the asset of the file a path leads to, held once more; kind is an asset::type. 0,
    ///  with why in the log, when it is refused
    natural_t native_asset_hold_load(const char* path, int32_t kind);
    /// one hold fewer; false when there was none
    nbool32 native_asset_hold_release(natural_t asset_id);
    /// an asset_state; ERROR_STATE for an asset there is none of
    int32_t native_asset_hold_state(natural_t asset_id);
    /// as a scene saves it. empty for an asset there is none of
    const char* native_asset_hold_path(natural_t asset_id);

  }  // namespace bindings
}  // namespace other

#endif  // OTHERLIB_SCRIPTING_DOTNET_BINDINGS_ASSET_HOLD_BINDINGS_HPP
