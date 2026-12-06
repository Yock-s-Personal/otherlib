/**
 * \file scripting/dotnet_bindings/asset_hold_bindings.hpp
 * what C# asks of an asset a script loads and holds (Other.AssetHold), of a file read by
 * its path (Other.Assets) and of a mesh a script made (Other.Mesh)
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
    /// read again from its file; false for one that is not loaded, or that a script made
    nbool32 native_asset_hold_reload(natural_t asset_id);

    /// the file a path leads to, read whole and kept until it is taken: how many bytes it
    ///  is, or -1, with why in the log, when none was read
    int32_t native_assets_read_file(const char* path);
    /// what was read, written out when the room is its size, and kept no longer
    void native_assets_take_file(uint8_t* out_bytes, int32_t room);

    /// the mesh a script made under a name is unloaded; false when there is none
    nbool32 native_mesh_release(const char* name);

  }  // namespace bindings
}  // namespace other

#endif  // OTHERLIB_SCRIPTING_DOTNET_BINDINGS_ASSET_HOLD_BINDINGS_HPP
