/**
 * \file scripting/dotnet_bindings/asset_database_bindings.hpp
 * what C# asks the asset database (Other.Assets). where the driver keeps no database each
 * answers "nothing", and each change answers that there is none to change
 **/
#ifndef OTHERLIB_SCRIPTING_DOTNET_BINDINGS_ASSET_DATABASE_BINDINGS_HPP
#define OTHERLIB_SCRIPTING_DOTNET_BINDINGS_ASSET_DATABASE_BINDINGS_HPP

#include "core/defines.hpp"

#include "dotnet/types.hpp"

namespace other {
  namespace bindings {

    nbool32 native_assets_available();
    uint64_t native_assets_revision();

    int32_t native_assets_root_count();
    /// the name its files are written under
    const char* native_assets_root_at(int32_t index, nbool32* out_writable);
    const char* native_assets_root_folder(int32_t index);

    /// asks for entries and says how many there are; listed then reads them one at a time.
    ///  root is -1 for every root. kinds has a bit for each asset::type, 0 for every kind.
    ///  flags: bit 0 everything below the folder, bit 1 folders too, bit 2 files of no
    ///  kind the engine knows
    int32_t native_assets_list(int32_t root, const char* under, const char* text, uint32_t kinds, uint32_t flags);
    /// the scenes and materials that name an entry, read as a list is
    int32_t native_assets_referrers(natural_t id);
    /// the same without reading a file now: -1 while what names it is still being read
    int32_t native_assets_referrers_when_read(natural_t id);
    /// one of what was last listed: its path under its root, and the rest of it
    const char* native_assets_listed(int32_t index, natural_t* out_id, int32_t* out_root, int32_t* out_kind, nbool32* out_folder, uint64_t* out_size, int64_t* out_modified);

    /// by what a scene writes ("mount://assets/x.png") or where the file is. 0 for none
    natural_t native_assets_find(const char* written);
    nbool32 native_assets_get(natural_t id, int32_t* out_root, int32_t* out_kind, nbool32* out_folder, uint64_t* out_size, int64_t* out_modified);
    const char* native_assets_path(natural_t id);
    const char* native_assets_written(natural_t id);
    const char* native_assets_file(natural_t id);
    /// an asset_state of the file as an asset the engine has loaded or is loading. -1
    ///  when it is not one
    int32_t native_assets_load_state(natural_t id);

    /// each answers empty when it was done, otherwise why it was not
    const char* native_assets_make_folder(int32_t root, const char* parent, const char* name);
    const char* native_assets_rename(natural_t id, const char* name);
    const char* native_assets_move(natural_t id, const char* folder);
    const char* native_assets_remove(natural_t id);
    /// looks at the disk now, where otherwise it is looked at about once a second
    void native_assets_refresh();

    const char* native_assets_kind_name(int32_t kind);

  }  // namespace bindings
}  // namespace other

#endif  // OTHERLIB_SCRIPTING_DOTNET_BINDINGS_ASSET_DATABASE_BINDINGS_HPP
